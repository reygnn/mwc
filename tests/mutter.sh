#!/bin/bash
# vinput under Mutter, through a RemoteDesktop session and libei instead of Wayland
# protocols: what a client gets from each command, and that it has it by vinput's "ok".
# Then xdgc without xdg-decoration, which Mutter lacks.
# Needs mutter and a session bus (dbus-run-session), as in tests/Containerfile.mutter.
# Output goes to build/mutter.log.
LOG=build/mutter.log
# lib.sh watches the compositor under test: Mutter here.
MWC=$(command -v mutter) || { echo "FAIL: mutter not installed"; exit 1; }
. "$(dirname "$0")/lib.sh"

[ -n "${DBUS_SESSION_BUS_ADDRESS-}" ] || { echo "FAIL: no session bus"; exit 1; }
for tool in build/vinput build/badclient build/xdgc; do
	[ -x "$tool" ] || { echo "FAIL: $tool not built"; exit 1; }
done

# No map animation: while it runs, the window is not where it will be.
export XDG_RUNTIME_DIR=$SMOKE_DIR MUTTER_DEBUG_DISABLE_ANIMATIONS=1
unset WAYLAND_DISPLAY DISPLAY
"$MWC" --headless --wayland --no-x11 --virtual-monitor 1000x700 \
	--wayland-display wayland-0 >"$LOG" 2>&1 &
pid=$!
wait_for "Wayland socket" test -S "$SMOKE_DIR/wayland-0"

WAYLAND_DISPLAY=wayland-0 build/badclient log B >"$SMOKE_DIR/B.log" 2>&1 &
B_PID=$!
wait_for "B is mapped" grep -q '^up' "$SMOKE_DIR/B.log"
start_vinput 1000 700 us,ru

# synced: after a roundtrip of the client's, all Mutter sent it before is in the log.
synced() {
	local n
	n=$(grep -c '^synced' "$SMOKE_DIR/B.log")
	kill -USR1 "$B_PID" || fail "B is gone"
	local i
	for ((i = 0; i < TIMEOUT * 100; i++)); do
		[ "$(grep -c '^synced' "$SMOKE_DIR/B.log")" -gt "$n" ] && return 0
		sleep 0.01
	done
	fail "B didn't sync"
}
# got <description> <regex>: by vinput's "ok" Mutter has sent it, without waiting.
got() {
	synced
	grep -qE "$2" "$SMOKE_DIR/B.log" || { cat "$SMOKE_DIR/B.log"; fail "$1"; }
	echo "ok: $1"
}
answer() { # command: vinput's answer
	echo "$1" >&"${VINPUT[1]}" || fail "vinput is gone (sending: $1)"
	local a
	read -r a <&"${VINPUT[0]}" || fail "vinput is gone (sending: $1)"
	echo "$a"
}

# Mutter places the window where it likes: motion is checked by its difference. The
# pointer enters once Mutter shows the window, which may be after "up", and with a move
# after that.
step=0
moved_in() {
	do_input move $((500 + step % 2)) 350
	step=$((step + 1))
	grep -q '^enter' "$SMOKE_DIR/B.log"
}
wait_for "the pointer enters" moved_in
do_input move 505 352
got "a move" '^motion'
read -r _ x0 y0 < <(grep '^motion' "$SMOKE_DIR/B.log" | tail -1)
do_input move 515 357
got "an absolute move" "^motion $((x0 + 10)) $((y0 + 5))$"
# Each step waits for Mutter: a long glide is where its input thread would lag behind.
do_input glide 625 412 100
got "a glide" "^motion $((x0 + 120)) $((y0 + 60))$"
do_input click left
got "a click" '^button 272 up'
do_input click side
got "a side button" '^button 275 up'

# Again and again: without vinput waiting for Mutter, the client misses one at times.
for ((i = 1; i <= 100; i++)); do
	do_input key a
	synced
	[ "$(grep -c '^key 30 up' "$SMOKE_DIR/B.log")" = "$i" ] ||
		fail "key $i of 100 not there by its ok"
done
echo "ok: 100 keys, each there by its ok"

# Mutter tells a client the modifiers a key changed with the next key, not always before
# (BUGS.md): checked at the next "a".
at_a() { # description, then the modifiers the client has at the next "a"
	local what=$1
	shift
	do_input key a
	synced
	[ "$(awk '/^mods/ { m = $0 } /^key 30 down/ { k = m } END { print k }' \
		"$SMOKE_DIR/B.log")" = "mods $*" ] || fail "$what"
	echo "ok: $what"
}
do_input hold shift
at_a "a held modifier" 1 0 0 0
do_input release shift
at_a "the modifier let go" 0 0 0 0
do_input key ctrl+b
got "a combination" '^key 48 up'
at_a "its modifier let go" 0 0 0 0

do_input caps on
at_a "Caps locked" 0 0 2 0
do_input caps on
at_a "Caps still locked" 0 0 2 0
do_input caps off
at_a "Caps unlocked" 0 0 0 0
do_input caps off
at_a "Caps still unlocked" 0 0 0 0

do_input group 1
at_a "the second layout" 0 0 0 1
a=$(answer "group 2")
[ "$a" = "error: Mutter has no such group" ] || fail "a third group of two: '$a'"
echo "ok: no third group"
do_input group 0
at_a "the first layout again" 0 0 0 0

do_input wheel 1
got "the wheel" '^axis 0'
do_input scroll 30 0
got "a horizontal scroll, as wheel steps to this client" '^axis 1'

stop_vinput

# Mutter offers no xdg-decoration: xdgc needs it unless asked to do without.
xdgc() { # NAME, then options: xdgc's exit code, its output in NAME.log
	local name=$1
	shift
	WAYLAND_DISPLAY=wayland-0 build/xdgc app="$name" "$@" >"$SMOKE_DIR/$name.log" 2>&1
}
xdgc needy && fail "xdgc ran without xdg-decoration"
grep -q 'lacks a needed global' "$SMOKE_DIR/needy.log" || fail "xdgc: $(cat "$SMOKE_DIR/needy.log")"
echo "ok: xdgc needs xdg-decoration by default"
for opt in late_frame=xdg unframe_after=/nonexistent; do
	xdgc late frame=optional "$opt" && fail "xdgc ran with $opt and no xdg-decoration"
	grep -q 'offers no xdg-decoration' "$SMOKE_DIR/late.log" ||
		fail "xdgc with $opt: $(cat "$SMOKE_DIR/late.log")"
done
echo "ok: what needs xdg-decoration still does with frame=optional"
mkfifo "$SMOKE_DIR/plain.ctl"
exec {plainfd}<>"$SMOKE_DIR/plain.ctl"
xdgc plain frame=optional states=1 control="$SMOKE_DIR/plain.ctl" &
wait_for "xdgc is configured" grep -q '^configure' "$SMOKE_DIR/plain.log"
echo "title plain" >&"$plainfd"
wait_for "xdgc takes a command" grep -q '^did 1' "$SMOKE_DIR/plain.log"
echo "ok: with frame=optional xdgc runs without xdg-decoration"

echo "PASS"
