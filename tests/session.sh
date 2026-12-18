#!/bin/bash
# Headless test of session settings: monitors and keyboard from mwmrc, and the
# environment programs get.
# Output goes to build/session.log. Exits non-zero on failure.
LOG=build/session.log
. "$(dirname "$0")/lib.sh"

require_tools grim
for tool in build/vinput build/pngtool build/xdgc build/powerc build/outputc build/capturec build/idlec; do
	[ -x "$tool" ] || { echo "FAIL: $tool not built"; exit 1; }
done

export MWC_TEST_STATE=$SMOKE_DIR/state
unset XDG_SESSION_TYPE XKB_DEFAULT_LAYOUT # the session around the test has its own
RC=$XDG_CONFIG_HOME/mwc/mwmrc
mkdir -p "$(dirname "$RC")"

# The environment as a whole: written elsewhere, then moved.
STARTUP='env > "$SMOKE_DIR/env.new" && mv "$SMOKE_DIR/env.new" "$SMOKE_DIR/env"; exec sleep 300'
begin() { # [vinput width height]
	rm -f "$SMOKE_DIR/env"
	start_mwc "$STARTUP"
	wait_for "the startup command ran" test -s "$SMOKE_DIR/env"
	start_vinput "$@"
	refresh
	B=$(global theme border)
	T=$(global theme title)
}
finish() {
	stop_vinput
	stop_mwc
}
output_is() { # description name x y w h [scale]
	check "$1" "[ \"\$(global output_$2 x)\" = $3 ] && [ \"\$(global output_$2 y)\" = $4 ] && \
		[ \"\$(global output_$2 w)\" = $5 ] && [ \"\$(global output_$2 h)\" = $6 ] && \
		[ \"\$(global output_$2 scale)\" = ${7:-100} ]"
}
log_has() { # description text: polling, mwc may get there after the check began
	wait_for "$1" grep -q -- "$2" "$LOG"
}

# ---- what programs find ----------------------------------------------------------

begin
log_has "the output's name is logged, for mwmrc" "new output HEADLESS-1"
# Qt asks for server-side frames through xdg-decoration; the variable would take away
# its own frame where no compositor draws one.
grep -q '^QT_WAYLAND_DISABLE_WINDOWDECORATION=' "$SMOKE_DIR/env" &&
	fail "Qt's own decorations are switched off"
echo "ok: Qt is left to xdg-decoration"
grep -q '^XDG_SESSION_TYPE=wayland$' "$SMOKE_DIR/env" && fail "nested, the session type isn't ours to set"
echo "ok: outside a real session the activation environment stays alone"

finish

export QT_WAYLAND_DISABLE_WINDOWDECORATION=0
begin
grep -q '^QT_WAYLAND_DISABLE_WINDOWDECORATION=0$' "$SMOKE_DIR/env" ||
	fail "the user's Qt setting must stay"
echo "ok: a value set by the user stays"
finish
unset QT_WAYLAND_DISABLE_WINDOWDECORATION

# No X server of mwc's own: a DISPLAY from around it isn't for its programs.
rm -f "$SMOKE_DIR/env"
DISPLAY=:99 "$MWC" -s "$STARTUP" >"$LOG" 2>&1 &
pid=$!
wait_for "the startup command ran" test -s "$SMOKE_DIR/env"
grep -q '^DISPLAY=' "$SMOKE_DIR/env" && fail "a program mwc starts has DISPLAY"
echo "ok: a program mwc starts has no DISPLAY"
stop_mwc

# ---- monitors -----------------------------------------------------------------------

cat >"$RC" <<'RC'
Mwm*HEADLESS-1*outputMode: 1024x600
RC
begin
output_is "outputMode" HEADLESS-1 0 0 1024 600

cat >"$RC" <<'RC'
Mwm*HEADLESS-1*outputMode: 800x500@30
Mwm*HEADLESS-1*outputScale: 2
RC
kill -HUP "$pid"
output_is "a reload: new mode and outputScale, the layout counts in scaled pixels" \
	HEADLESS-1 0 0 400 250 200

WAYLAND_DISPLAY=wayland-0 build/xdgc app=follows size=100x60 >/dev/null 2>&1 &
PID_follows=$!
check "a window" "[ -n \"\$(get follows x)\" ]"
do_input key alt+F10
check "maximized, it fills what there is" \
	"[ \"\$(get follows max)\" = 1 ] && [ \$((\$(get follows w) + 2 * B)) = 400 ]"
cat >"$RC" <<'RC'
Mwm*HEADLESS-1*outputMode: 1280x720
Mwm*HEADLESS-1*outputTransform: 90
RC
kill -HUP "$pid"
output_is "outputTransform: it stands on its side" HEADLESS-1 0 0 720 1280
check "and the maximized window follows" "[ \$((\$(get follows w) + 2 * B)) = 720 ]"
kill "$PID_follows"
wait "$PID_follows" 2>/dev/null

rm "$RC"
kill -HUP "$pid"
output_is "without the file: back to the defaults" HEADLESS-1 0 0 1280 720
finish

# Nonsense is reported and changes nothing.
cat >"$RC" <<'RC'
Mwm*HEADLESS-1*outputMode: banana
Mwm*HEADLESS-1*outputScale: -1
Mwm*HEADLESS-1*outputTransform: 45
Mwm*HEADLESS-1*outputPosition: here
RC
begin
output_is "nonsense changes nothing" HEADLESS-1 0 0 1280 720
log_has "a bad mode is reported" 'ignoring outputMode "banana"'
log_has "a bad scale is reported" 'ignoring outputScale "-1"'
log_has "a bad transform is reported" 'ignoring outputTransform "45"'
log_has "a bad position is reported" 'ignoring outputPosition "here"'
finish

# Values a plain range check lets through, at startup and on a reload.
for scale in nan 1e-9 1e-300 inf; do
	echo "Mwm*HEADLESS-1*outputScale: $scale" >"$RC"
	begin
	output_is "outputScale $scale at startup changes nothing" HEADLESS-1 0 0 1280 720
	log_has "and is reported" "ignoring outputScale \"$scale\""
	reload_mwc
	output_is "nor on a reload" HEADLESS-1 0 0 1280 720
	finish
done
echo 'Mwm*HEADLESS-1*outputPosition: 2147483647,2147483647' >"$RC"
begin
output_is "a position nothing can add to changes nothing" HEADLESS-1 0 0 1280 720
log_has "and is reported" 'ignoring outputPosition "2147483647,2147483647"'
finish
# Past the range of int: not taken as what is left of it, 5 here.
for pos in 4294967301,0 -2147483648,0; do
	echo "Mwm*HEADLESS-1*outputPosition: $pos" >"$RC"
	begin
	log_has "$pos is reported" "ignoring outputPosition \"$pos\""
	output_is "and changes nothing" HEADLESS-1 0 0 1280 720
	finish
done

# A monitor someone switched off stays off, and gets what it missed when it comes back.
power() { WAYLAND_DISPLAY=wayland-0 build/powerc "$1" || fail "powerc $1"; }
: >"$RC"
begin
power off
check "a tool switches the monitor off" "[ \"\$(global output on)\" = 0 ]"
reloads=$(grep -c 'reloading the configuration' "$LOG")
reloaded() { [ "$(grep -c 'reloading the configuration' "$LOG")" -gt "$reloads" ]; }
echo 'Mwm*HEADLESS-1*outputMode: 1024x600' >"$RC"
kill -HUP "$pid"
wait_for "the reload" reloaded
sleep 0.5
check "a reload leaves it off" "[ \"\$(global output on)\" = 0 ]"
power on
check "switched on again" "[ \"\$(global output on)\" = 1 ]"
output_is "with the mode the reload brought" HEADLESS-1 0 0 1024 600
echo 'Mwm*HEADLESS-1*outputMode: 800x500' >"$RC"
kill -HUP "$pid"
output_is "a reload still applies to a monitor that is on" HEADLESS-1 0 0 800 500
check "and leaves it on" "[ \"\$(global output on)\" = 1 ]"
# With every monitor off, input brings them back: no client has to. Not in the first
# second, see past_dark.
past_dark() { sleep 1.1; }
power off
check "off again" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input move 200 200
check "the pointer moves: all were off, so it wakes" "[ \"\$(global output on)\" = 1 ]"
output_is "with its mode" HEADLESS-1 0 0 800 500
log_has "and says why" "input wakes the monitors"
power off
check "off once more" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input key a
check "a key wakes it too" "[ \"\$(global output on)\" = 1 ]"
finish

# The key or click that wakes does nothing else: it would hit what nobody sees. A key
# or button let go of doesn't wake, it may be what switched them off.
: >"$RC"
begin
foot -a typer -W 40x4 sh -c "stty raw -echo; exec cat > '$SMOKE_DIR/typed'" \
	>>"$LOG" 2>&1 &
PID_typer=$!
check "the typing window has the focus" "[ \"\$(get typer kbfocus)\" = 1 ]"
do_input press b
power off
check "dark" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input lift b
sleep 0.3
check "a key let go of doesn't wake" "[ \"\$(global output on)\" = 0 ]"
do_input key a
check "a key wakes" "[ \"\$(global output on)\" = 1 ]"
do_input key c
wait_for "the next key reaches the window" grep -q c "$SMOKE_DIR/typed"
grep -q a "$SMOKE_DIR/typed" && fail "the waking key reached the window: $(cat "$SMOKE_DIR/typed")"
echo "ok: the waking key didn't"
# Keys pressed while the waking one is held only wake too, as Super+Return must open no
# terminal: Shift+d types nothing.
power off
check "dark for Shift" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input key shift+d
check "Shift wakes" "[ \"\$(global output on)\" = 1 ]"
do_input key e
wait_for "the next key reaches the window" grep -q e "$SMOKE_DIR/typed"
grep -q -i d "$SMOKE_DIR/typed" && fail "a key pressed with the waking one reached the window: $(cat "$SMOKE_DIR/typed")"
echo "ok: a key pressed with the waking one didn't"
kill "$PID_typer"
wait "$PID_typer" 2>/dev/null
check "the window is gone" "[ -z \"\$(get typer x)\" ]"
do_input move 700 20
power off
check "dark for a click" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input click left
check "a click wakes" "[ \"\$(global output on)\" = 1 ]"
sleep 0.3
check "and does nothing else: no root menu" "[ \"\$(global menu open)\" = 0 ]"
do_input click left
check "the next click opens it" "[ \"\$(global menu open)\" = 1 ]"
# Its release too: in an open menu it would pick the item under the pointer.
do_input move $(($(global menu x) + 20)) $(($(global menu y) + $(global menu h) / 3))
check "an item is armed" "[ \"\$(global menu armed)\" -ge 0 ]"
power off
check "dark with the menu open" "[ \"\$(global output on)\" = 0 ]"
past_dark
do_input click left
check "a click in the menu wakes" "[ \"\$(global output on)\" = 1 ]"
sleep 0.3
check "and leaves the menu open" "[ \"\$(global menu open)\" = 1 ]"
do_input key Escape
finish

# Every mode change throws away the output's buffers. src/shmalloc.c tells the renderer
# and the scene that they are gone. wlroots 0.19.2's own allocator didn't: renderer and
# scene wrote into them when mwc ended, and now and then glibc aborted. Whether that
# hits glibc's bookkeeping depends on the heap's layout, so this runs mwc under
# valgrind, which sees every such write (its report lands in the log): without valgrind
# it only checks that mwc ends cleanly.
echo 'Mwm*outputManagement: true' >"$RC"
# Not with a sanitizer build (make check), where valgrind doesn't work, nor under
# make valgrind, which runs mwc in it already.
if command -v valgrind >/dev/null && [ -z "${MWC_SANITIZED-}" ] &&
		[ -z "${MWC_VALGRIND-}" ]; then
	cat >"$SMOKE_DIR/mwc-valgrind" <<VG
#!/bin/sh
exec valgrind -q --error-exitcode=99 "$(readlink -f "$MWC")" "\$@"
VG
	chmod +x "$SMOKE_DIR/mwc-valgrind"
	mwc_plain=$MWC MWC=$SMOKE_DIR/mwc-valgrind
fi
begin
for mode in 1024x600 1600x900 800x500 1280x720 640x480 1920x1080 1024x768 1280x720; do
	echo "Mwm*HEADLESS-1*outputMode: $mode" >"$RC"
	kill -HUP "$pid"
	for ((i = 0; i < 200; i++)); do
		refresh
		[ "$(global output_HEADLESS-1 w)x$(global output_HEADLESS-1 h)" = "$mode" ] && break
		sleep 0.05
	done
	[ "$i" -lt 200 ] || fail "the mode change to $mode never came"
done
echo "ok: eight mode changes"
# The same through wlr-output-management, which commits through the backend.
for mode in 1600x900 800x600 1280x720; do
	WAYLAND_DISPLAY=wayland-0 build/outputc apply HEADLESS-1 "$mode" ||
		fail "a client setting $mode"
done
echo "ok: and three set by a client"
finish
if [ -n "${mwc_plain-}" ]; then
	MWC=$mwc_plain
	unset mwc_plain
	echo "ok: and valgrind finds nothing when mwc ends"
else
	echo "ok: and mwc ends cleanly (no valgrind: not checked for writes into freed memory)"
fi

# ---- an output larger than /dev/shm --------------------------------------------------

# wlroots' shm allocator puts an output's buffers in /dev/shm, and one larger than what
# is free there kills mwc with SIGBUS at the first frame; src/shmalloc.c takes memfds.
# mwc gets a /dev/shm of 8 MiB in a mount namespace of its own. Where none can be made
# (a container may forbid user namespaces), the output outgrows the /dev/shm there is,
# in a container by default 64 MiB (Docker) or 62.5 (Podman).
shm_kb=8192
if unshare -rm sh -c "mount -t tmpfs -o size=${shm_kb}k tmpfs /dev/shm" 2>/dev/null; then
	cat >"$SMOKE_DIR/mwc-smallshm" <<SH
#!/bin/sh
exec unshare -rm sh -c 'mount -t tmpfs -o size=${shm_kb}k tmpfs /dev/shm && exec "\$0" "\$@"' \
	"$(readlink -f "$MWC")" "\$@"
SH
	chmod +x "$SMOKE_DIR/mwc-smallshm"
	mwc_plain=$MWC MWC=$SMOKE_DIR/mwc-smallshm
else
	shm_kb=$(df -k --output=avail /dev/shm | tail -n 1 | tr -d ' ')
	[[ $shm_kb =~ ^[0-9]+$ ]] || fail "df tells no free space for /dev/shm: '$shm_kb'"
fi
# 4096 pixels of 4 bytes make a row of 16 KiB; 16 rows more than fit. Up to 8K pixels,
# 135 MiB a buffer, as for an output set over wlr-output-management: more takes memory
# a test machine may not have.
shm_h=$((shm_kb / 16 + 16))
[ "$shm_h" -le 8640 ] || fail "can't be tested here: /dev/shm has $shm_kb KiB free,\
 and unshare -rm can't mount a smaller one"
cp "$RC" "$RC.kept"
printf '%s\n' "Mwm*HEADLESS-1*outputMode: 4096x$shm_h" 'Mwm*rootBackground: #204060' >"$RC"
begin 4096 "$shm_h"
output_is "a 4096x$shm_h output, larger than /dev/shm's $shm_kb KiB" HEADLESS-1 0 0 4096 "$shm_h"
# Not with grim, whose own buffer would be in /dev/shm too: capturec takes a memfd.
bottom_drawn() {
	local got
	WAYLAND_DISPLAY=wayland-0 build/capturec frame HEADLESS-1 "$SMOKE_DIR/big.png" \
		>/dev/null 2>&1 || return 1
	got=$(build/pngtool pixel "$SMOKE_DIR/big.png" 2048 $((shm_h - 1)))
	[ "$got" = 204060 ]
}
wait_for "and it is drawn to the bottom" bottom_drawn
finish
mv "$RC.kept" "$RC"
if [ -n "${mwc_plain-}" ]; then
	MWC=$mwc_plain
	unset mwc_plain
fi

# ---- idle ---------------------------------------------------------------------------

idles() { grep -c '^idle' "$SMOKE_DIR/watch.events"; }
begin
# The clients are started straight, not through a shell function: $! must be the
# program itself, for kill.
WAYLAND_DISPLAY=wayland-0 build/idlec watch 400 >"$SMOKE_DIR/watch.events" 2>&1 &
PID_watch=$!
wait_for "nobody does anything: idle" eval '[ "$(idles)" -ge 1 ]'
do_input move 300 300
wait_for "the pointer moves: resumed" grep -q '^resumed' "$SMOKE_DIR/watch.events"

# A window asking not to be idle, as a video player does, keeps it away, also minimized.
WAYLAND_DISPLAY=wayland-0 build/idlec inhibit >"$SMOKE_DIR/inhibit.events" 2>&1 &
PID_inhibit=$!
wait_for "a window inhibits idle" grep -q '^inhibiting' "$SMOKE_DIR/inhibit.events"
check "it is mapped and has the focus" "[ \"\$(get idlec active)\" = 1 ]"
do_input key alt+F9
check "and minimized" "[ \"\$(get idlec min)\" = 1 ]"
n=$(idles)
sleep 1.2 # three times the timeout: idle would have come by now
[ "$(idles)" = "$n" ] || fail "idle came while a window inhibited it"
echo "ok: no idle while it inhibits, minimized or not"
kill "$PID_inhibit"
wait "$PID_inhibit" 2>/dev/null
wait_for "it goes: idle comes" eval '[ "$(idles)" -gt "$n" ]'

# An inhibitor on a surface that never appears doesn't count: nobody could see why the
# screen stays on.
do_input move 320 320
WAYLAND_DISPLAY=wayland-0 build/idlec inhibit-unmapped >"$SMOKE_DIR/unmapped.events" 2>&1 &
PID_unmapped=$!
wait_for "an unmapped surface inhibits" grep -q '^inhibiting' "$SMOKE_DIR/unmapped.events"
n=$(idles)
wait_for "idle comes all the same" eval '[ "$(idles)" -gt "$n" ]'
kill "$PID_unmapped" "$PID_watch"
wait "$PID_unmapped" "$PID_watch" 2>/dev/null
finish

# ---- outputs set by a client, as a VNC or RDP server sets them ----------------------

outputc() { WAYLAND_DISPLAY=wayland-0 build/outputc "$@"; }
# refused <outputc args>: mwc says no, not a timeout or a lost connection.
refused() {
	local before status
	before=$(grep -c 'refusing an output configuration' "$LOG")
	outputc "$@" 2>/dev/null
	status=$?
	[ "$status" = 1 ] && [ "$(grep -c 'refusing an output configuration' "$LOG")" -gt "$before" ]
}
reload() {
	local before
	before=$(grep -c 'reloading the configuration' "$LOG")
	kill -HUP "$pid"
	wait_for "the reload" eval '[ "$(grep -c "reloading the configuration" "$LOG")" -gt '"$before"' ]'
	sleep 0.3
}
printf 'Mwm*outputManagement: true\nMwm*HEADLESS-1*outputMode: 1024x600\n' >"$RC"
begin
outputc list | grep -q '^HEADLESS-1 on=1 w=1024 h=600 x=0 y=0 scale=100$' ||
	fail "a client isn't told the output's size: $(outputc list)"
echo "ok: a client is told the output's size"
outputc test HEADLESS-1 1600x900 || fail "testing a mode"
output_is "a test changes nothing" HEADLESS-1 0 0 1024 600
outputc apply HEADLESS-1 1600x900 || fail "applying a mode"
output_is "a client sets a mode" HEADLESS-1 0 0 1600 900
outputc list | grep -q '^HEADLESS-1 on=1 w=1600 h=900 ' || fail "clients aren't told: $(outputc list)"
echo "ok: and clients are told"
reload
output_is "a reload leaves it as the client set it" HEADLESS-1 0 0 1600 900
power off
check "switched off" "[ \"\$(global output on)\" = 0 ]"
check "off for the time being: on for clients, with its mode" \
	"outputc list | grep -q '^HEADLESS-1 on=1 w=1600 h=900 '"
power on
check "switched on again" "[ \"\$(global output on)\" = 1 ]"
output_is "and on again: as the client set it" HEADLESS-1 0 0 1600 900
power off
outputc apply HEADLESS-1 1280x800 || fail "a client setting a mode while it is dark"
sleep 0.3
check "it stays dark" "[ \"\$(global output on)\" = 0 ]"
check "clients are told what it comes back with" \
	"outputc list | grep -q '^HEADLESS-1 on=1 w=1280 h=800 '"
power on
output_is "and it comes back with it" HEADLESS-1 0 0 1280 800
echo 'Mwm*HEADLESS-1*outputMode: 800x500' >"$RC"
reload
output_is "a change in mwmrc wins" HEADLESS-1 0 0 800 500
check "and clients are told" "outputc list | grep -q '^HEADLESS-1 on=1 w=800 h=500 '"
reload
output_is "and stays" HEADLESS-1 0 0 800 500
outputc apply HEADLESS-1 1280x720 scale 2 || fail "applying a scale"
output_is "a client sets a scale" HEADLESS-1 0 0 640 360 200
outputc apply HEADLESS-1 1280x720 scale 1 || fail "the scale back"
refused apply HEADLESS-1 99999x720 || fail "a size the renderer can't allocate is taken"
refused apply HEADLESS-1 20000x100 || fail "a side over 16384 is taken"
refused apply HEADLESS-1 1280x720@2000 || fail "a refresh over 1000 Hz is taken"
refused apply HEADLESS-1 1280x720 scale 20 || fail "a scale over 10 is taken"
refused apply HEADLESS-1 1280x720 at 0,2000000 || fail "a y the layout overflows with is taken"
refused apply HEADLESS-1 1000x1 scale 2 || fail "an output less than a pixel high is taken"
refused apply HEADLESS-1 16384x16384 || fail "a size of 1 GiB a buffer is taken"
refused test HEADLESS-1 16384x16384 || fail "a test of 1 GiB a buffer passes"
refused apply HEADLESS-1 1280x720@0.001 || fail "a refresh of a frame every quarter hour is taken"
refused apply HEADLESS-1 1x1 scale 10 || fail "an output of less than a pixel is taken"
refused apply HEADLESS-1 1280x720 scale 0.01 || fail "a scale the layout overflows with is taken"
refused apply HEADLESS-1 1280x720 at 2000000,0 || fail "a position the layout overflows with is taken"
echo "ok: mwc refuses what it can't take, also when only asked to test it"
output_is "what mwc refuses changes nothing" HEADLESS-1 0 0 1280 720
outputc apply HEADLESS-1 off || fail "switching it off"
check "a client switches it off" "[ \"\$(global output on)\" = 0 ]"
reload
check "a reload leaves it off" "[ \"\$(global output on)\" = 0 ]"
power on
sleep 0.3
check "and a power on too: a client switched it off" "[ \"\$(global output on)\" = 0 ]"
sleep 1.1 # past the second in which input doesn't wake
do_input move 210 210
sleep 0.3
check "and input: only such a client turns it on" "[ \"\$(global output on)\" = 0 ]"
outputc apply HEADLESS-1 on 1024x768 || fail "switching it on"
check "and on" "[ \"\$(global output on)\" = 1 ]"
output_is "with the mode it asked for" HEADLESS-1 0 0 1024 768
kill -0 "$pid" || fail "mwc died"
finish

# ---- capturing the screen, as a VNC or RDP server does -------------------------------

capturec() { WAYLAND_DISPLAY=wayland-0 build/capturec "$@"; }
captured_is() { # description file x y rrggbb
	local got
	got=$(build/pngtool pixel "$2" "$3" "$4")
	[ "$got" = "$5" ] || fail "$1: pixel $3,$4 is $got, expected $5"
	echo "ok: $1"
}
echo 'Mwm*rootBackground: #204060' >"$RC"
# The first capture of a monitor that is off: wlroots 0.19 before 0.19.3 kept
# the source it made then, with no size and no formats, after the monitor came back.
if wlroots_fixed; then
	begin
	power off
	check "the monitor is off" "[ \"\$(global output on)\" = 0 ]"
	capturec frame HEADLESS-1 "$SMOKE_DIR/dark.png" >>"$LOG" 2>&1
	power on
	check "and on again" "[ \"\$(global output on)\" = 1 ]"
	capturec frame HEADLESS-1 "$SMOKE_DIR/lit.png" || fail "capturing after it came back"
	captured_is "a capture first asked for while it was off brings it once it is on" \
		"$SMOKE_DIR/lit.png" 600 300 204060
	finish
else
	echo "skip: a capture first asked for while the monitor was off, wlroots without the fix"
fi
begin
WAYLAND_DISPLAY=wayland-0 build/outputc list 2>&1 | grep -q 'no output manager' ||
	fail "wlr-output-management is offered without Mwm*outputManagement"
echo "ok: wlr-output-management only with Mwm*outputManagement"
do_input move 400 300
pixel_is "the desktop under the pointer" 600 300 204060
capturec frame HEADLESS-1 "$SMOKE_DIR/frame.png" || fail "capturing a frame"
captured_is "ext-image-copy-capture brings the desktop" "$SMOKE_DIR/frame.png" 600 300 204060
captured_is "without the pointer" "$SMOKE_DIR/frame.png" 401 301 204060
# Before any capture with the pointer painted in: wlroots draws it in software after
# that one, and has no image of its own for it until the pointer's image changes.
capturec cursor HEADLESS-1 "$SMOKE_DIR/cursor.png" >"$SMOKE_DIR/cursor.txt" ||
	fail "capturing the pointer"
read -r _ x y hotspot w h opaque <"$SMOKE_DIR/cursor.txt"
x=${x#x=} y=${y#y=}
[ "$x" -ge 400 ] && [ "$x" -le 401 ] && [ "$y" -ge 300 ] && [ "$y" -le 301 ] || fail "the pointer's position: $(cat "$SMOKE_DIR/cursor.txt")"
echo "ok: the pointer's position comes with it"
[ "${opaque#opaque=}" -gt 0 ] 2>/dev/null || fail "the pointer's image is empty: $(cat "$SMOKE_DIR/cursor.txt")"
echo "ok: and its image ($w $h $hotspot)"
capturec frame HEADLESS-1 "$SMOKE_DIR/painted.png" cursors || fail "capturing with the pointer"
[ "$(build/pngtool count "$SMOKE_DIR/painted.png" 390 290 30 30 204060)" -lt 900 ] ||
	fail "the pointer isn't painted in when asked"
captured_is "painted in when asked, on the desktop" "$SMOKE_DIR/painted.png" 600 300 204060
finish
rm "$RC"

# Two outputs, the other way round.
export WLR_HEADLESS_OUTPUTS=2
cat >"$RC" <<'RC'
Mwm*outputManagement: true
Mwm*HEADLESS-1*outputPosition: 1280,0
Mwm*HEADLESS-2*outputPosition: 0,0
RC
begin 2560 720
output_is "outputPosition: the first output on the right" HEADLESS-1 1280 0 1280 720
output_is "the second on the left" HEADLESS-2 0 0 1280 720
cat >"$RC" <<'RC'
Mwm*HEADLESS-2*outputPosition: 1280,100
Mwm*HEADLESS-1*outputPosition: 0,0
RC
kill -HUP "$pid"
output_is "a reload swaps them" HEADLESS-1 0 0 1280 720
output_is "with an offset" HEADLESS-2 1280 100 1280 720
outputc apply HEADLESS-2 at 0,720 || fail "a client moving an output"
output_is "a client moves one" HEADLESS-2 0 720 1280 720
output_is "the other stays" HEADLESS-1 0 0 1280 720
reload
output_is "a reload leaves it where the client put it" HEADLESS-2 0 720 1280 720
outputc apply HEADLESS-2 off || fail "a client switching one of two off"
check "it is off" "outputc list | grep -q '^HEADLESS-2 on=0'"
# Unlike a dark one it leaves the layout: the pointer can't go where it was.
output_is "and leaves the layout" HEADLESS-2 0 0 0 0
do_input move 100 700
check "the pointer stays on the other" "[ \"\$(global cursor y)\" -lt 720 ]"
reload
output_is "a reload leaves it out" HEADLESS-2 0 0 0 0
outputc apply HEADLESS-2 on || fail "and on again"
check "on again in its place" "outputc list | grep -q '^HEADLESS-2 on=1 w=1280 h=720 x=0 y=720 '"
# A client that got the monitor while it was on keeps its mode; the one switching it
# on again came while it was off and has none. wlroots before 0.20.3 aborted then.
if wlroots_output_management_fixed; then
	outputc hold >"$SMOKE_DIR/hold.txt" 2>&1 &
	holder=$!
	check "a client holding the outputs" "grep -q ready '$SMOKE_DIR/hold.txt'"
	outputc apply HEADLESS-2 off || fail "switching it off with a client holding it"
	outputc apply HEADLESS-2 on || fail "and on again from a client that came meanwhile"
	check "mwc stays, the monitor on" "outputc list | grep -q '^HEADLESS-2 on=1 '"
	kill "$holder"
	wait "$holder" 2>/dev/null
else
	echo "skip: two clients of wlr-output-management, wlroots without the fix"
fi
finish
# Placed by wlroots, without outputPosition. A client changing one of them, naming all
# as wlr-randr does or only that one, must leave the other where it is.
echo 'Mwm*outputManagement: true' >"$RC"
begin 2560 720
# The right one: naming the left one would leave the other where it is anyway.
right=$(outputc list | awk '{ x = $5; sub("x=", "", x)
	if (n == "" || x + 0 > max) { max = x + 0; n = $1 } } END { print n }')
left=$(outputc list | grep -v "^$right ")
[ -n "$right" ] && [ -n "$left" ] || fail "two outputs: $(outputc list)"
right_line=$(outputc list | grep "^$right ")
left_name=${left%% *}
# wlroots' master turns leaving outputs out into a protocol error (f9d2520f): this
# then has to expect outputc to fail.
outputc apply "$right" alone || fail "a client naming one output alone"
check "the other output stays where wlroots put it" "[ \"\$(outputc list | grep -v '^$right ')\" = \"$left\" ]"
outputc apply "$left_name" 640x480 || fail "a client changing the left one's mode"
check "the right one stays where it was" \
	"[ \"\$(outputc list | grep '^$right ')\" = \"$right_line\" ]"
outputc apply "$right" at 0,720 || fail "a client moving the right one"
check "it goes where the client says" "outputc list | grep -q '^$right on=1 w=1280 h=720 x=0 y=720 '"
check "and the left one stays" "outputc list | grep -q '^$left_name on=1 w=640 h=480 x=0 y=0 '"
finish
# A client switching off the newest monitor while the other isn't at 0,0, as a docking
# profile does: its windows go to the monitor that is left, not to where it was. Then it
# comes back elsewhere, and its picture comes from there.
printf 'Mwm*outputManagement: true\nMwm*rootBackground: #204060\nMwm*HEADLESS-1*outputPosition: 0,0\nMwm*HEADLESS-2*outputPosition: 1280,0\n' >"$RC"
begin 2560 720
# New windows open on the output under the pointer.
do_input move 640 360
check "the pointer on HEADLESS-1" "[ \"\$(global cursor x)\" -lt 1280 ]"
WAYLAND_DISPLAY=wayland-0 build/xdgc app=stranded size=300x200 >/dev/null 2>&1 &
PID_stranded=$!
check "a window on HEADLESS-1" "[ -n \"\$(get stranded x)\" ] && [ \"\$(get stranded x)\" -lt 1280 ]"
outputc apply HEADLESS-1 off || fail "a client switching off the newest monitor"
check "the window goes to the monitor that is left" \
	"[ \"\$(get stranded x)\" -ge 1280 ] && [ \"\$(get stranded x)\" -lt 2560 ]"
outputc apply HEADLESS-1 on at 2560,0 || fail "on again, elsewhere"
check "it comes back where the client says" \
	"outputc list | grep -q '^HEADLESS-1 on=1 w=1280 h=720 x=2560 y=0 '"
# The pointer's range is the layout's box, now from 1280 to 3840.
do_input move 2000 360
check "the pointer on HEADLESS-1" "[ \"\$(global cursor x)\" -ge 2560 ]"
WAYLAND_DISPLAY=wayland-0 build/xdgc app=there size=300x200 >/dev/null 2>&1 &
PID_there=$!
check "a window where it is now" "[ -n \"\$(get there x)\" ] && [ \"\$(get there x)\" -ge 2560 ]"
sleep 0.3
capturec frame HEADLESS-1 "$SMOKE_DIR/back.png" || fail "capturing it"
[ "$(build/pngtool pixel "$SMOKE_DIR/back.png" 1000 600)" = 204060 ] ||
	fail "its desktop isn't where it is: $(build/pngtool pixel "$SMOKE_DIR/back.png" 1000 600)"
tx=$(($(get there x) - 2560 + 100)) ty=$(($(get there y) + 100))
[ "$(build/pngtool pixel "$SMOKE_DIR/back.png" $tx $ty)" != 204060 ] ||
	fail "its picture isn't from where it is now: no window at $tx,$ty"
echo "ok: and its picture comes from there"
kill "$PID_stranded" "$PID_there" 2>/dev/null
finish
unset WLR_HEADLESS_OUTPUTS

# ---- the keyboard -----------------------------------------------------------------------

# The headless backend has no keyboard of its own. A virtual one brings its keymap, but
# what mwc compiled for it first is in the log.
echo 'Mwm*keyboardLayout: de' >"$RC"
begin
log_has "keyboardLayout" 'keymap compiled, layout German'
finish
export XKB_DEFAULT_LAYOUT=fr
begin
log_has "the environment wins" 'keymap compiled, layout French'
finish
unset XKB_DEFAULT_LAYOUT

# Layout and variant belong together, wherever each comes from.
echo 'Mwm*keyboardVariant: dvorak' >"$RC"
begin
log_has "a variant alone goes with the default layout" 'keymap compiled, layout English (Dvorak)'
finish
echo 'Mwm*keyboardVariant: nodeadkeys' >"$RC"
export XKB_DEFAULT_LAYOUT=de
begin
log_has "a variant from the file with a layout from the environment" \
	'keymap compiled, layout German (no dead keys)'
finish
unset XKB_DEFAULT_LAYOUT
echo 'Mwm*keyboardLayout: de' >"$RC"
export XKB_DEFAULT_VARIANT=nodeadkeys
begin
log_has "a layout from the file with a variant from the environment" \
	'keymap compiled, layout German (no dead keys)'
finish
unset XKB_DEFAULT_VARIANT

# A new keymap resets the locks, so only a change brings one.
echo 'Mwm*keyboardLayout: de' >"$RC"
begin
# The virtual keyboard's keymap first: before it, any reload counts as a change.
log_has "the keymap is compiled" 'keymap compiled, layout German'
echo 'Mwm*rootBackground: #102030' >>"$RC"
reload_mwc
grep -q 'keymap settings changed' "$LOG" && fail "a reload for a colour rebuilt the keymap"
echo "ok: a reload for a colour leaves the keymap alone"
# Every keyboard gets the same keymap: with one of its own, each switch between them
# would send the keymap to every client again.
WAYLAND_DISPLAY=wayland-0 build/vinput 1280 720 </dev/null >/dev/null 2>&1 ||
	fail "a second vinput"
[ "$(grep -c 'keymap compiled' "$LOG")" = 1 ] || fail "a second keyboard compiled a keymap"
echo "ok: a second keyboard shares the keymap"
# The seat says it has a keyboard while it has one, and only then.
check "with vinput's keyboard: pointer and keyboard" "[ \"\$(global seat caps)\" = 3 ]"
stop_vinput
check "without a keyboard the seat says so" "[ \"\$(global seat caps)\" = 1 ]"
start_vinput
check "and with one again" "[ \"\$(global seat caps)\" = 3 ]"
echo 'Mwm*keyboardLayout: fr' >"$RC"
kill -HUP "$pid"
wait_for "a reload for the layout" grep -q 'keymap settings changed' "$LOG"
finish
echo 'Mwm*keyboardLayout: no-such-layout' >"$RC"
begin
wait_for "a layout that doesn't exist falls back" grep -q 'falling back to the us layout' "$LOG"
do_input key a
kill -0 "$pid" || fail "mwc died from a bad layout"
finish
rm "$RC"

echo "PASS: session"
