#!/bin/bash
# Headless test of tiling: the layout, what the title bar buttons do in it, which
# windows stay out, the settings, and getting back out of it all.
# Output goes to build/tile.log. Exits non-zero on failure.
LOG=build/tile.log
. "$(dirname "$0")/lib.sh"

require_tools grim
for tool in build/vinput build/pngtool build/xdgc build/layerc build/outputc build/fifoc; do
	[ -x "$tool" ] || { echo "FAIL: $tool not built"; exit 1; }
done

export MWC_TEST_STATE=$SMOKE_DIR/state
RC=$XDG_CONFIG_HOME/mwc/mwmrc
mkdir -p "$(dirname "$RC")"

begin() { # [startup env is already set]
	start_mwc 'exec sleep 300'
	start_vinput
	refresh
	B=$(global theme border)
	T=$(global theme title)
}
finish() {
	stop_vinput
	stop_mwc
}
wayland() {
	local name=$1
	shift
	WAYLAND_DISPLAY=wayland-0 build/xdgc app="$name" "$@" >"$SMOKE_DIR/$name.events" 2>&1 &
	eval "PID_$name=$!"
	check "$name is mapped" "[ -n \"\$(get $name x)\" ]"
}
stop() {
	local var="PID_$1"
	kill "${!var}" 2>/dev/null
	wait "${!var}" 2>/dev/null
	check "$1 is gone" "[ -z \"\$(get $1 x)\" ]"
}
settle() { sleep 0.45; }

frame_w() { echo $(($(get "$1" w) + 2 * $(get "$1" bw))); }
# The height of the frame on screen, which is what a shaded window has left.
frame_h() { echo $(($(get "$1" fh))); }

cell_is() { # description app x y w h: the frame's box
	check "$1" "[ \"\$(get $2 tiled)\" = 1 ] && [ \"\$(get $2 x)\" = $3 ] && \
		[ \"\$(get $2 y)\" = $4 ] && [ \"\$(frame_w $2)\" = $5 ] && [ \"\$(frame_h $2)\" = $6 ]"
}
floats_at() { # description app x y w h: the client's size
	check "$1" "[ \"\$(get $2 tiled)\" = 0 ] && [ \"\$(get $2 x)\" = $3 ] && \
		[ \"\$(get $2 y)\" = $4 ] && [ \"\$(get $2 w)\" = $5 ] && [ \"\$(get $2 h)\" = $6 ]"
}
button() { # app min|max: click a title bar button
	refresh
	local right=$(($(get "$1" x) + $(frame_w "$1") - $(get "$1" bw)))
	local y=$(($(get "$1" y) + $(get "$1" bw) + $(get "$1" th) / 2)) x
	if [ "$2" = max ]; then
		x=$((right - $(get "$1" th) / 2))
	else
		x=$((right - $(get "$1" th) - $(get "$1" th) / 2))
	fi
	settle
	do_input move "$x" "$y"
	do_input click left
}
click_title() { # app
	refresh
	settle
	do_input move $(($(get "$1" x) + $(frame_w "$1") / 2)) $(($(get "$1" y) + $(get "$1" bw) + 4))
	do_input click left
}
window_menu_is() { # description app expected, leaving out the entries for tabs and desktops
	do_input key alt+space
	check "$1" "[ \"\$(global menu sensitive | tr -d TePD1234O)\" = $3 ]"
	do_input key Escape
}
root_menu_is() { # description expected
	settle
	do_input move 1279 719
	do_input click right
	check "$1" "[ \"\$(global menu sensitive)\" = $2 ]"
	do_input key Escape
}

# With the default width on 1280x720: gaps of 8, main 690 wide on the right, stack
# 566 on the left.
MAIN_X=582 MAIN_W=690 STACK_W=566 FULL_H=704

# ---- the layout ------------------------------------------------------------------

# Windows that start at a known place.
PLACES='Mwm*a*geometry: +40+40
Mwm*b*geometry: +200+200
Mwm*c*geometry: +400+350
Mwm*fixed*geometry: +800+300'
echo "$PLACES" >"$RC"
begin
wayland a size=300x200
wayland b size=300x200
wayland c size=300x200
root_menu_is "the root menu offers tiling" NUDTRQ

do_input key super+t
check "Super+T switches it on" "[ \"\$(global tiling on)\" = 1 ]"
cell_is "the newest window is the main one, on the right" c "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
cell_is "the others stack on the left" b 8 8 "$STACK_W" 348
cell_is "sharing the height" a 8 364 "$STACK_W" 348
pixel_is "the desktop stays in reach in the gaps" 4 360 7189a3
window_menu_is "the main window can't move, resize or maximize" c nLC
root_menu_is "the root menu offers the way back" NUDtRQ

# Nothing moves a tiled window.
settle
do_input move $((MAIN_X + 300)) $((8 + B + T / 2))
do_input down left
do_input move $((MAIN_X + 100)) 200
do_input up left
do_input key alt+F7
do_input key alt+F8
check "Alt+F7 and Alt+F8 do nothing" "[ \"\$(global cursor mode)\" = 0 ]"
do_input hold alt
do_input move $((MAIN_X + 300)) 300
do_input down left
do_input move $((MAIN_X + 200)) 200
do_input up left
do_input release alt
do_input move $((MAIN_X + 2)) 360
do_input down left
do_input move $((MAIN_X - 100)) 360
do_input up left
do_input key super+Left
do_input key super+shift+Left
do_input key alt+F10
cell_is "and nothing moves it: not drag, border, Alt, Super or Alt+F10" c "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
check "no grab is left" "[ \"\$(global cursor mode)\" = 0 ] && [ \"\$(global outline shown)\" = 0 ]"

# ---- the buttons -----------------------------------------------------------------

button a min
SHADED=$((2 * B + T))
check "minimize on a stack window shades it" "[ \"\$(get a shaded)\" = 1 ] && [ \"\$(get a min)\" = 0 ]"
cell_is "it keeps its title bar" a 8 $((8 + 696 - SHADED + 8)) "$STACK_W" "$SHADED"
cell_is "the other one takes the room" b 8 8 "$STACK_W" $((696 - SHADED))
pixel_is "what shows below it is the desktop" 300 $((8 + 696 - SHADED + 8 + SHADED + 2)) 7189a3
check "the client keeps its height for later" "[ \"\$(get a h)\" -gt 100 ]"
window_menu_is "with a window shaded, the main window's menu is the same" c nLC
click_title a
check "a click on it unrolls it" "[ \"\$(get a shaded)\" = 0 ] && [ \"\$(get a active)\" = 1 ]"
cell_is "back to sharing" a 8 364 "$STACK_W" 348
window_menu_is "a stack window can shade and maximize" a nxLC

button a min
check "shaded again, and it lost the focus" "[ \"\$(get a shaded)\" = 1 ] && [ \"\$(get a active)\" = 0 ]"
button a min
check "the click on its minimize button only unrolls it" "[ \"\$(get a shaded)\" = 0 ]"
button a min
for _ in 1 2 3; do
	refresh
	[ "$(get a active)" = 1 ] && break
	do_input key alt+Tab
done
check "Alt+Tab reaches it and unrolls it" "[ \"\$(get a shaded)\" = 0 ] && [ \"\$(get a active)\" = 1 ]"
button a min
button b min
check "the other stack window is shaded too" "[ \"\$(get b shaded)\" = 1 ]"
do_input key alt+Tab
button b max
cell_is "maximize on a stack window makes it the main one" b "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
check "unrolled" "[ \"\$(get b shaded)\" = 0 ] && [ \"\$(get b active)\" = 1 ]"
check "the old main window goes to its place" "[ \"\$(get c tile_main)\" = 0 ] && [ \"\$(get c x)\" = 8 ]"
button b max
cell_is "maximize on the main window does nothing" b "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
click_title a
do_input key alt+F5
check "Alt+F5 unrolls" "[ \"\$(get a shaded)\" = 0 ]"
button b min
cell_is "minimize on the main window sends it into the stack" c "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
check "the first stack window takes its place" "[ \"\$(get b tile_main)\" = 0 ] && [ \"\$(get b x)\" = 8 ]"

# ---- windows coming and going -------------------------------------------------------

wayland d size=300x200
cell_is "a new window becomes the main one" d "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
check "with the focus" "[ \"\$(get d active)\" = 1 ]"
stop d
cell_is "when the main window goes, the next one takes over" c "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
check "and the focus goes somewhere" "[ \"\$(global focus any)\" = 1 ]"
stop a
cell_is "the stack closes the gap" b 8 8 "$STACK_W" "$FULL_H"
stop b
cell_is "alone, a window gets all of it" c 8 8 1264 "$FULL_H"
window_menu_is "alone, there is nothing to go to" c LC
button c min
cell_is "and minimize does nothing" c 8 8 1264 "$FULL_H"
do_input key super+t
floats_at "switched off, it goes back to where it floated" c 400 350 300 200
check "Super+T off" "[ \"\$(global tiling on)\" = 0 ]"
window_menu_is "and may move and resize again" c MSnxLC
do_input key super+t
do_input key alt+F11
check "from the layout to fullscreen" "[ \"\$(get c full)\" = 1 ] && [ \"\$(get c w)\" = 1280 ] && [ \"\$(get c tiled)\" = 0 ]"
do_input key alt+F11
cell_is "and back into the layout" c 8 8 1264 "$FULL_H"
do_input key super+t
floats_at "its floating place survives even that" c 400 350 300 200

# A maximized or snapped window comes back like that.
do_input key alt+F10
do_input key super+t
cell_is "a maximized window tiles" c 8 8 1264 "$FULL_H"
do_input key super+t
check "and is maximized again afterwards" "[ \"\$(get c max)\" = 1 ] && [ \"\$(get c w)\" = $((1280 - 2 * B)) ]"
do_input key alt+F10
floats_at "and knows its place" c 400 350 300 200
do_input key super+Left
do_input key super+t
cell_is "a snapped window tiles" c 8 8 1264 "$FULL_H"
do_input key super+t
check "and is snapped again afterwards" "[ \"\$(get c snap)\" != 0 ] && [ \"\$(get c x)\" = 8 ] && [ \"\$(frame_w c)\" = 628 ]"
do_input key alt+F5
floats_at "and knows its place" c 400 350 300 200

# ---- windows that stay out -----------------------------------------------------------

do_input key super+t
WAYLAND_DISPLAY=wayland-0 build/xdgc app=dlgmain size=300x200 dialog=dlg \
	>"$SMOKE_DIR/dlgmain.events" 2>&1 &
PID_dlgmain=$!
check "a dialog floats" "[ \"\$(get dlg tiled)\" = 0 ] && [ \"\$(get dlgmain tiled)\" = 1 ]"
check "over its window" "[ \"\$(stack_pos dlg)\" = 0 ]"
cell_is "its window is the main one" dlgmain "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
do_input key alt+F4
check "the dialog is gone" "[ -z \"\$(get dlg x)\" ]"
stop dlgmain

wayland fixed size=200x100 min=200x100 max=200x100
floats_at "a fixed size floats" fixed 800 300 200 100
cell_is "and the layout ignores it" c 8 8 1264 "$FULL_H"
stop fixed

wayland toowide size=900x200 min=900x100
check "too wide for the stack, it floats" "[ \"\$(get toowide tiled)\" = 0 ]"
cell_is "and the other keeps the room" c 8 8 1264 "$FULL_H"
# Being moved, it stays floating through the next layout round: trying it in the layout
# again would end the move.
tx=$(($(get toowide x) + 300)) ty=$(($(get toowide y) + $(get toowide th) + 50))
do_input hold alt
do_input move $tx $ty
do_input down left
do_input move $((tx + 40)) $((ty + 30))
check "the one that floats is being moved" "[ \"\$(global cursor mode)\" = 1 ]"
wayland newcomer size=200x150
check "a new window starts a layout round" "[ \"\$(get newcomer tiled)\" = 1 ]"
sleep 0.2
refresh
[ "$(global cursor mode)" = 1 ] || fail "the layout round ended the move"
echo "ok: the move goes on"
do_input move $((tx + 80)) $((ty + 60))
do_input up left
do_input release alt
check "dropped, it still floats" "[ \"\$(get toowide tiled)\" = 0 ] && [ \"\$(global cursor mode)\" = 0 ]"
stop newcomer
stop toowide

# Panels: the layout stays inside the usable area.
WAYLAND_DISPLAY=wayland-0 build/layerc anchor=top,left,right size=0x40 exclusive=40 \
	>"$SMOKE_DIR/panel.events" 2>&1 &
PID_panel=$!
cell_is "below a panel" c 8 48 1264 664
kill "$PID_panel"
wait "$PID_panel" 2>/dev/null
cell_is "and back when it goes" c 8 8 1264 "$FULL_H"
do_input key super+t

# ---- limits ---------------------------------------------------------------------------

do_input key super+t

# Too many for the column: lower ones roll up, then the oldest become icons.
wayland w1 size=200x200 min=100x280
wayland w2 size=200x200 min=100x280
wayland w3 size=200x200 min=100x280
wayland w4 size=200x200 min=100x280
check "lower windows roll up to make room" \
	"[ \"\$(get w1 shaded)\" = 1 ] || [ \"\$(get c shaded)\" = 1 ]"
check "the main window never does" "[ \"\$(get w4 shaded)\" = 0 ] && [ \"\$(get w4 tile_main)\" = 1 ]"
for n in 5 6 7 8 9 10 11 12 13 14 15 16 17; do
	wayland "w$n" size=200x200 min=100x280
done
check "when even that isn't enough, the oldest becomes an icon" "[ \"\$(get c min)\" = 1 ]"
check "the layout ends above the icons" \
	"[ \$((\$(get w17 y) + \$(frame_h w17))) -le \$(get c icon_y) ]"
ICON_X=$(get c icon_x) ICON_Y=$(get c icon_y)
for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17; do
	stop "w$n"
done
settle
do_input move $((ICON_X + 30)) $((ICON_Y + 30))
do_input click left
do_input click left
cell_is "back from the icon, it joins again" c 8 8 1264 "$FULL_H"
do_input key super+t

# ---- raising and lowering the layout --------------------------------------------------

do_input key super+t
stop c
# The floating window's title bar in green tells which one is in front.
printf 'Mwm*DoNotTile: floaty\nMwm*floaty*geometry: +600+100\n%s\n%s\n' \
	'Mwm*floaty*activeBackground: #00ff00' 'Mwm*floaty*background: #00ff00' >"$RC"
reload_mwc
wayland tiled1 size=300x200
wayland floaty size=300x200
check "DoNotTile floats" "[ \"\$(get floaty tiled)\" = 0 ] && [ \"\$(get tiled1 tiled)\" = 1 ]"
root_menu_is "a floating window on top: Raise Tiled Windows" NUDtaRQ
PX=$((600 + B + T + 6)) PY=$((100 + B + T / 2))
pixel_is "it lies above the layout" $PX $PY 00ff00
settle
do_input move 1279 719
do_input click right
do_input key a
check "the layout comes to the front, with the focus" \
	"[ \"\$(stack_pos tiled1)\" = 0 ] && [ \"\$(get tiled1 active)\" = 1 ]"
pixel_isnt "above the floating window" $PX $PY 00ff00
root_menu_is "now: Lower Tiled Windows" NUDtLRQ
settle
do_input move 1279 719
do_input click right
do_input key l
check "and goes below again" "[ \"\$(stack_pos floaty)\" = 0 ] && [ \"\$(get floaty active)\" = 1 ]"
pixel_is "behind the floating window" $PX $PY 00ff00
stop floaty
stop tiled1

# ---- Wayland clients -------------------------------------------------------------------

wayland wa size=300x200
wayland wb size=300x200
cell_is "Wayland: the main window" wb "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
cell_is "Wayland: the stack" wa 8 8 "$STACK_W" "$FULL_H"
button wa min
cell_is "Wayland: shading keeps the title bar" wa 8 8 "$STACK_W" "$SHADED"
pixel_is "Wayland: nothing of the client shows" 300 $((8 + SHADED + 3)) 7189a3
click_title wa
check "Wayland: a click unrolls it" "[ \"\$(get wa shaded)\" = 0 ]"
cell_is "Wayland: back to its cell" wa 8 8 "$STACK_W" "$FULL_H"
button wa max
cell_is "Wayland: promoted" wa "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
wayland wlim size=300x200 max=400x300
check "Wayland: a maximum size stays at the right edge" \
	"[ \"\$(get wlim w)\" = 400 ] && [ \$((\$(get wlim x) + \$(frame_w wlim))) = $((MAIN_X + MAIN_W)) ]"
stop wlim
stop wa
stop wb
do_input key super+t
finish

# ---- a round that changes nothing for a window ---------------------------------------------

# A window already in its cell at the size last asked of it gets no configure when the
# layout is worked out again, here for a floating window coming and going.
begin
do_input key super+t
wayland ta states=1
wayland tb states=1
check "both are tiled" "[ \"\$(get ta tiled)\" = 1 ] && [ \"\$(get tb tiled)\" = 1 ]"
settle
before=$(grep -c '^configure' "$SMOKE_DIR/ta.events")
wayland fixed size=200x100 min=200x100 max=200x100
check "a window that can't be resized floats" "[ \"\$(get fixed tiled)\" = 0 ]"
stop fixed
settle
after=$(grep -c '^configure' "$SMOKE_DIR/ta.events")
[ "$after" = "$before" ] ||
	fail "the tiled window got $((after - before)) configures for a layout that didn't change"
echo "ok: the tiled window gets no configure while its cell stays the same"
stop ta
stop tb
do_input key super+t
finish

# ---- how often the layout is worked out ----------------------------------------------------

# tile_arrange() is called from wherever something a layout depends on changes, and a
# window coming or going passes several such places. They add up to one round each time:
# a second one would send clients sizes that hold for a moment only.
rounds_since() { # description, the count before, how many more are allowed
	refresh
	local now
	now=$(global tiling rounds)
	[ $((now - $2)) -le "$3" ] || fail "$1: $((now - $2)) rounds of the layout, not $3"
	[ "$now" -gt "$2" ] || fail "$1: no round of the layout at all"
	echo "ok: $1: $((now - $2)) of at most $3"
}
begin
do_input key super+t
wayland ra
wayland rb
check "both are tiled" "[ \"\$(get ra tiled)\" = 1 ] && [ \"\$(get rb tiled)\" = 1 ]"
settle
refresh
n=$(global tiling rounds)
wayland rc
check "a third joins the layout" "[ \"\$(get rc tile_main)\" = 1 ]"
settle
rounds_since "a window mapped" "$n" 1
refresh
n=$(global tiling rounds)
stop rc
check "the layout closes up" "[ \"\$(get rb tile_main)\" = 1 ]"
settle
rounds_since "a window gone" "$n" 1
stop ra
stop rb
do_input key super+t
finish

# ---- the settings -----------------------------------------------------------------------

cat >"$RC" <<'EOF'
Mwm*tiling: true
Mwm*tileMainWidth: 70%
EOF
begin
wayland a size=300x200
wayland b size=300x200
check "Mwm*tiling: true starts with tiling on" "[ \"\$(global tiling on)\" = 1 ]"
# inner 1256: 70 % is 879, leaving 377
cell_is "tileMainWidth: main" b $((2 * 8 + 377)) 8 879 "$FULL_H"
cell_is "tileMainWidth: stack" a 8 8 377 "$FULL_H"

echo 'Mwm*tileMainWidth: 40' >"$RC"
kill -HUP "$pid"
# 40 % is 502, leaving 754. No Mwm*tiling any more, but a reload keeps the choice.
cell_is "a reload applies the new width and keeps tiling on" b $((2 * 8 + 754)) 8 502 "$FULL_H"

echo 'Mwm*tileMainWidth: 95' >"$RC"
kill -HUP "$pid"
cell_is "out of range: the default" b "$MAIN_X" 8 "$MAIN_W" "$FULL_H"
grep -q 'ignoring tileMainWidth value "95"' "$LOG" || fail "the bad width is not reported"
echo "ok: the bad width is reported"

# The filters, by class or instance and ignoring case, the later line winning.
echo 'Mwm*DoNotTile: Nothing, A' >"$RC"
kill -HUP "$pid"
check "DoNotTile: a reload takes it out" "[ \"\$(get a tiled)\" = 0 ] && [ \"\$(get b tiled)\" = 1 ]"
printf 'Mwm*DoNotTile: a\nMwm*TileOnly: a\n' >"$RC"
kill -HUP "$pid"
check "TileOnly, the later one wins" "[ \"\$(get a tiled)\" = 1 ] && [ \"\$(get b tiled)\" = 0 ]"
printf 'Mwm*TileOnly: a\nMwm*DoNotTile:\n' >"$RC"
kill -HUP "$pid"
check "an empty value switches the filter off" "[ \"\$(get a tiled)\" = 1 ] && [ \"\$(get b tiled)\" = 1 ]"
stop a
stop b
finish

printf 'Mwm*tiling: true\nMwm*tileMainWidth: 70\n' >"$RC"
export MWC_TILING=0 MWC_TILE_MAIN_WIDTH=30
begin
check "MWC_TILING=0 beats the file" "[ \"\$(global tiling on)\" = 0 ]"
do_input key super+t
wayland a size=300x200
wayland b size=300x200
# 30 % of 1256 is 376, leaving 880
cell_is "MWC_TILE_MAIN_WIDTH beats the file" b $((2 * 8 + 880)) 8 376 "$FULL_H"
stop a
stop b
finish
unset MWC_TILING MWC_TILE_MAIN_WIDTH

# A game rolled up in the stack is out of sight: about one update a second (wp_fifo_v1,
# see fifo.sh). Its surface keeps its output in wlroots; mwc goes by the shading.
echo 'Mwm*tiling: true' >"$RC"
begin
rm -f "$SMOKE_DIR/go"
FIFOC_GO=$SMOKE_DIR/go WAYLAND_DISPLAY=wayland-0 timeout 20 build/fifoc cued 5 \
	>"$SMOKE_DIR/cued.out" 2>&1 &
cued=$!
wait_for "a game is mapped" grep -q '^mapped' "$SMOKE_DIR/cued.out"
wayland other size=300x200
check "the game is in the stack" "[ \"\$(get fifoc tiled)\" = 1 ] && [ \"\$(get fifoc tile_main)\" = 0 ]"
# Too narrow for title buttons at its own size: Alt+F9 does the same.
do_input key alt+Tab
check "the game has the focus" "[ \"\$(get fifoc active)\" = 1 ]"
do_input key alt+F9
check "rolled up" "[ \"\$(get fifoc shaded)\" = 1 ]"
touch "$SMOKE_DIR/go"
wait "$cued" || fail "fifoc cued: $(cat "$SMOKE_DIR/cued.out")"
t=$(sed -n 's/^seconds=\([0-9.]*\).*/\1/p' "$SMOKE_DIR/cued.out")
awk -v t="${t:-0}" 'BEGIN { exit !(t >= 2.5 && t <= 6) }' ||
	fail "rolled up: ${t:-no result} s for five updates, expected 2.5 to 6"
echo "ok: a game rolled up in the stack gets about one update a second ($t s)"
stop other
finish

# Tiling covers the oldest monitor in the layout. One a wlr-output-management client
# switched off, as a docking profile does, has no area: the windows go to the other
# monitor instead of into nothing, where they'd become icons one by one.
export WLR_HEADLESS_OUTPUTS=2
printf 'Mwm*outputManagement: true\nMwm*tiling: true\nMwm*HEADLESS-1*outputPosition: 0,0\nMwm*HEADLESS-2*outputPosition: 1280,0\n' >"$RC"
begin
wayland a size=300x200
wayland b size=300x200
check "both tiled" "[ \"\$(get a tiled)\" = 1 ] && [ \"\$(get b tiled)\" = 1 ]"
if [ "$(get a x)" -lt 1280 ]; then
	tiled_on=HEADLESS-1 lo=1280 hi=2560
else
	tiled_on=HEADLESS-2 lo=0 hi=1280
fi
WAYLAND_DISPLAY=wayland-0 build/outputc apply "$tiled_on" off ||
	fail "a client switching off the monitor tiling covers"
for w in a b; do
	check "$w is tiled on the monitor that is left" \
		"[ \"\$(get $w tiled)\" = 1 ] && [ \"\$(get $w min)\" = 0 ] && \
		[ \"\$(get $w x)\" -ge $lo ] && [ \"\$(get $w x)\" -lt $hi ]"
done
stop a
stop b
finish
unset WLR_HEADLESS_OUTPUTS

# A shaded stack window that loses its frame has nothing left to roll up to, nor a
# button to unroll it: it opens again. (A border without a title bar is X11 only.)
printf 'Mwm*tiling: true\n' >"$RC"
begin
wayland nf size=300x200 unframe_after="$SMOKE_DIR/nf"
wayland nb size=300x200
wayland nm size=300x200
check "nm is the main window" "[ \"\$(get nm tile_main)\" = 1 ]"
button nf min
check "the stack window nf is shaded" \
	"[ \"\$(get nf shaded)\" = 1 ] && [ \"\$(get nf th)\" -gt 0 ]"
touch "$SMOKE_DIR/nf"
wait_for "nf dropped its frame" grep -q unframed "$SMOKE_DIR/nf.events"
check "without any frame, it is open again" \
	"[ \"\$(get nf th)\" = 0 ] && [ \"\$(get nf bw)\" = 0 ] && [ \"\$(get nf shaded)\" = 0 ]"
check "and shares the column, its frame its cell" \
	"[ \$((\$(frame_h nb) + \$(frame_h nf) + 8)) = $FULL_H ] && \
	 [ \"\$(frame_h nf)\" -gt 100 ] && [ \"\$(get nf h)\" = \$(frame_h nf) ]"
stop nm
stop nb
stop nf
finish

# A window being moved is tried in the layout without being taken into it. When it
# would be the oldest of a stack too long even rolled up, the try rolls it up too: what
# it leaves behind must not stick to the window, which floats on.
printf 'Mwm*tiling: true\n' >"$RC"
begin
wayland held size=900x200 min=900x100
for n in $(seq 1 17); do
	wayland "s$n" size=200x200 min=100x280
done
check "held is too wide for the stack and floats" "[ \"\$(get held tiled)\" = 0 ]"
check "the column holds the others, rolled up" \
	"[ \"\$(get s1 min)\" = 0 ] && [ \"\$(get s1 tiled)\" = 1 ] && [ \"\$(get s17 tile_main)\" = 1 ]"
# The windows mapped after it cover it: Alt+Tab raises it.
do_input hold alt
for ((i = 0; i < 20; i++)); do
	do_input key Tab
	refresh
	[ "$(get held active)" = 1 ] && break
done
do_input release alt
check "held has the focus, on top" "[ \"\$(get held active)\" = 1 ]"
hx=$(($(get held x) + 300)) hy=$(($(get held y) + $(get held th) + 50))
do_input hold alt
do_input move $hx $hy
do_input down left
do_input move $((hx + 40)) $((hy + 30))
check "held is being moved" "[ \"\$(global cursor mode)\" = 1 ]"
# 10 %: the stack is wide enough for held now, and with it too long: 17 rolled up are
# 17 * 35 + 16 * 8 = 723 of 704.
printf 'Mwm*tiling: true\nMwm*tileMainWidth: 10\n' >"$RC"
reload_mwc
check "held still floats, open" "[ \"\$(get held tiled)\" = 0 ] && [ \"\$(get held shaded)\" = 0 ]"
do_input up left
do_input release alt
check "dropped, it is still open" "[ \"\$(get held tiled)\" = 0 ] && [ \"\$(get held shaded)\" = 0 ]"
stop held
for n in $(seq 1 17); do
	stop "s$n"
done
finish

echo "PASS: tile"
