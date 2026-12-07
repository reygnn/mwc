#!/bin/bash
# vinput under KWin, with KDE's fake input instead of wlroots' virtual devices: what
# a client gets from each command. Needs kwin_wayland and a session bus (dbus-run-session),
# as in tests/Containerfile.kwin. Output goes to build/kwin.log.
LOG=build/kwin.log
# lib.sh watches the compositor under test: KWin here.
MWC=$(command -v kwin_wayland) || { echo "FAIL: kwin_wayland not installed"; exit 1; }
. "$(dirname "$0")/lib.sh"

require_tools dbus-send
[ -n "${DBUS_SESSION_BUS_ADDRESS-}" ] || { echo "FAIL: no session bus"; exit 1; }
for tool in build/vinput build/badclient; do
	[ -x "$tool" ] || { echo "FAIL: $tool not built"; exit 1; }
done

# KWin's keymap from these alone, not from kxkbrc or locale1.
export XDG_RUNTIME_DIR=$SMOKE_DIR KWIN_XKB_DEFAULT_KEYMAP=1 XKB_DEFAULT_LAYOUT=us,ru
export QT_QPA_PLATFORM=offscreen
unset WAYLAND_DISPLAY DISPLAY
"$MWC" --virtual --width 1000 --height 700 --no-lockscreen --socket wayland-0 \
	>"$LOG" 2>&1 &
pid=$!
wait_for "Wayland socket" test -S "$SMOKE_DIR/wayland-0"

WAYLAND_DISPLAY=wayland-0 build/badclient log B >"$SMOKE_DIR/B.log" 2>&1 &
B_PID=$!
wait_for "B is mapped" grep -q '^up' "$SMOKE_DIR/B.log"
start_vinput 1000 700 us,ru

# has <regex>: the client logged a line like it; mods <D L LOCK G>: its last modifiers.
has() { grep -qE "$1" "$SMOKE_DIR/B.log"; }
mods() { [ "$(grep '^mods' "$SMOKE_DIR/B.log" | tail -1)" = "mods $*" ]; }
# synced: after a roundtrip of the client's, all KWin sent it before is in the log.
synced() {
	local n
	n=$(grep -c '^synced' "$SMOKE_DIR/B.log")
	kill -USR1 "$B_PID" || fail "B is gone"
	wait_for "B synced" eval "[ \$(grep -c '^synced' \"$SMOKE_DIR/B.log\") -gt $n ]"
}
still() { # description, then mods' arguments
	local what=$1
	shift
	synced
	mods "$@" || fail "$what: $(grep '^mods' "$SMOKE_DIR/B.log" | tail -1)"
	echo "ok: $what"
}
answer() { # command: vinput's answer
	echo "$1" >&"${VINPUT[1]}" || fail "vinput is gone (sending: $1)"
	local a
	read -r a <&"${VINPUT[0]}" || fail "vinput is gone (sending: $1)"
	echo "$a"
}

# KWin places the window where it likes: motion is checked by its difference.
do_input move 500 350
wait_for "the pointer enters" has '^motion'
read -r _ x0 y0 < <(grep '^motion' "$SMOKE_DIR/B.log" | tail -1)
do_input move 510 355
wait_for "an absolute move" has "^motion $((x0 + 10)) $((y0 + 5))$"
do_input click left
wait_for "a click" eval "has '^button 272 down' && has '^button 272 up'"
do_input click side
wait_for "a side button" has '^button 275 up'

do_input key a
wait_for "a key" has '^key 30 up'
do_input hold shift
wait_for "a held modifier" mods 1 0 0 0
do_input release shift
wait_for "the modifier let go" mods 0 0 0 0
do_input key ctrl+b
wait_for "a combination" has '^key 48 up'
wait_for "its modifier let go" mods 0 0 0 0

do_input caps on
wait_for "Caps locked" mods 0 0 2 0
do_input caps on
still "Caps still locked" 0 0 2 0
do_input caps off
wait_for "Caps unlocked" mods 0 0 0 0
do_input caps off
still "Caps still unlocked" 0 0 0 0

do_input group 1
wait_for "the second layout" mods 0 0 0 1
a=$(answer "group 2")
[ "$a" = "error: KWin has no such group" ] || fail "a third group of two: '$a'"
echo "ok: no third group"
do_input group 0
wait_for "the first layout again" mods 0 0 0 0

do_input wheel 1
wait_for "the wheel" has '^axis 0'
do_input scroll 3 0
wait_for "a horizontal scroll" has '^axis 1'

out=$(WAYLAND_DISPLAY=wayland-0 build/vinput 1000 700 us </dev/null 2>&1) &&
	fail "vinput took other layouts than KWin's"
case $out in
*"other layouts than us"*) echo "ok: other layouts refused" ;;
*) fail "other layouts: $out" ;;
esac

stop_vinput
echo "PASS"
