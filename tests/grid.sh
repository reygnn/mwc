#!/bin/bash
# Headless test of mwc_size_grid_v1: a window that says which sizes it can use, as a
# terminal with its cells, gets one of them from every resize, with the outline and
# with moveOpaque; what fills a place keeps that place's size.
# Output goes to build/grid.log. Exits non-zero on failure.
LOG=build/grid.log
. "$(dirname "$0")/lib.sh"

for tool in build/vinput build/xdgc build/badclient; do
	[ -x "$tool" ] || { echo "FAIL: $tool not built"; exit 1; }
done

export MWC_TEST_STATE=$SMOKE_DIR/state
RC=$XDG_CONFIG_HOME/mwc/mwmrc
mkdir -p "$(dirname "$RC")"

start_mwc 'exec sleep 300'
start_vinput
refresh
B=$(global theme border)
T=$(global theme title)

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
geometry_is() { # description app x y w h
	check "$1" "[ \"\$(get $2 x)\" = $3 ] && [ \"\$(get $2 y)\" = $4 ] && \
		[ \"\$(get $2 w)\" = $5 ] && [ \"\$(get $2 h)\" = $6 ]"
}
size_is() { # description app w h
	check "$1" "[ \"\$(get $2 w)\" = $3 ] && [ \"\$(get $2 h)\" = $4 ]"
}
outline_is() { # description x y w h
	check "$1" "[ \"\$(global outline shown)\" = 1 ] && [ \"\$(global outline x)\" = $2 ] && \
		[ \"\$(global outline y)\" = $3 ] && [ \"\$(global outline w)\" = $4 ] && \
		[ \"\$(global outline h)\" = $5 ]"
}
feedback_is() { # description text, with _ for spaces
	check "$1" "[ \"\$(global feedback text)\" = '$2' ]"
}
alive() { kill -0 "$pid" 2>/dev/null || fail "mwc died: $1"; echo "ok: mwc lives: $1"; }
# The frame's bottom right corner, from the window's place and client size.
corner() { # app
	CX=$(($(get "$1" x) + $(get "$1" w) + 2 * B - 2))
	CY=$(($(get "$1" y) + $(get "$1" h) + 2 * B + T - 2))
}
# Drag the bottom right corner by dx, dy and let go.
drag_corner() { # app dx dy
	corner "$1"
	do_input move "$CX" "$CY"
	do_input down left
	do_input move $((CX + $2)) $((CY + $3))
	do_input up left
}

mkfifo "$SMOKE_DIR/cells.ctl"
exec {cellsfd}<>"$SMOKE_DIR/cells.ctl"
send() { local fd="${1}fd"; echo "$2" >&"${!fd}"; }
did() { grep -q "^did $1\$" "$SMOKE_DIR/cells.events"; }

# ---- with the outline -----------------------------------------------------------

# A base of 4x6 and cells of 9x18: 40x12 of them.
wayland cells size=364x222 grid=4x6+9x18 control="$SMOKE_DIR/cells.ctl"
refresh
X=$(get cells x) Y=$(get cells y)
corner cells
do_input move "$CX" "$CY"
do_input down left
do_input move $((CX + 50)) $((CY + 30))
# 414x252 under the pointer: 45 cells make 409, 13 make 240.
outline_is "the outline stops at whole cells" "$X" "$Y" $((409 + 2 * B)) $((240 + 2 * B + T))
feedback_is "the box counts cells" "45_x_13"
do_input move $((CX + 53)) $((CY + 35))
outline_is "less than a cell further changes nothing" "$X" "$Y" $((409 + 2 * B)) \
	$((240 + 2 * B + T))
do_input move $((CX + 54)) $((CY + 36))
outline_is "a whole cell further is the next size" "$X" "$Y" $((418 + 2 * B)) \
	$((258 + 2 * B + T))
do_input move $((CX + 50)) $((CY + 30))
do_input up left
geometry_is "released, the window has whole cells" cells "$X" "$Y" 409 240

do_input move $((X + 1)) $((Y + 1))
do_input down left
do_input move $((X + 1 + 20)) $((Y + 1 + 25))
do_input up left
# 389x215 under the pointer: 42 cells make 382, 11 make 204.
geometry_is "from the top left, the opposite corner stays" cells $((X + 27)) $((Y + 36)) 382 204
X=$((X + 27)) Y=$((Y + 36))

do_input key alt+F8
do_input key Right
feedback_is "the keyboard: an arrow is a cell" "43_x_11"
do_input key shift+Down
feedback_is "the keyboard: with Shift too" "43_x_12"
do_input key Return
geometry_is "Return confirms that size" cells "$X" "$Y" 391 222

# The frame needs room for its buttons, three title heights and 24 pixels: the first
# size of whole cells that has it, not the one below. One cell is the least there is.
MINW=$((4 + (3 * T + 24 - 4 + 8) / 9 * 9))
drag_corner cells -600 -600
size_is "the smallest: the cells that still hold the frame's buttons, and one row" \
	cells "$MINW" 24
drag_corner cells $((364 - MINW)) $((222 - 24))
size_is "and back" cells 364 222

# ---- what fills a place ---------------------------------------------------------

UW=$(global output uw) UH=$(global output uh)
send cells maximize
# The usable area less the frame: not whole cells wide.
size_is "maximized, it fills the area, whole cells or not" cells $((UW - 2 * B)) \
	$((UH - 2 * B - T))
send cells unmaximize
size_is "back from there it has the size it had" cells 364 222
send cells fullscreen
size_is "fullscreen, it fills the output" cells "$UW" "$UH"
send cells unfullscreen
size_is "and back" cells 364 222

# Snapped, then one edge dragged: that way goes onto the grid, the other keeps the
# height of the half, whole rows or not.
do_input key super+Left
check "snapped to the left, at the half's size" \
	"[ \"\$(get cells snap)\" != 0 ] && [ \"\$(get cells w)\" != 364 ]"
SW=$(get cells w) SH=$(get cells h)
EX=$(($(get cells x) + SW + 2 * B - 2)) EY=$(($(get cells y) + (SH + 2 * B + T) / 2))
do_input move "$EX" "$EY"
do_input down left
do_input move $((EX + 40)) "$EY"
do_input up left
size_is "the edge dragged: whole cells that way, the other as it was" cells \
	$((4 + (SW + 40 - 4) / 9 * 9)) "$SH"
drag_corner cells $((364 - (4 + (SW + 40 - 4) / 9 * 9))) $((222 - SH))
size_is "and back to whole cells" cells 364 222

# A tab group takes the shown tab's cells, and the tab behind it shares that size.
wayland plain size=300x200
wayland tabbed size=364x222 grid=4x6+9x18
do_input key super+g
check "a group, the one with cells shown" "[ \"\$(get tabbed tab)\" != -1 ] && \
	[ \"\$(get tabbed tab_hidden)\" = 0 ]"
size_is "in the place of the other, at its size" tabbed 300 200
do_input key alt+F8
do_input key Right
do_input key Down
do_input key Return
# 309x218 under the pointer: 33 cells make 301, 11 rows 204.
size_is "resized, the group is on the shown tab's cells" tabbed 301 204
size_is "and the tab behind it has that size" plain 301 204
stop tabbed
stop plain

# A size the client keeps against a configure is not taken over: the configures
# after it carry mwc's.
wayland own size=364x222 grid=4x6+9x18 own_size=1 states=1
drag_corner own 50 30
size_is "the client keeps its own size" own 364 222
wayland other size=200x100
check "and the configure that takes its focus away has mwc's size" \
	"[ \"\$(get own active)\" = 0 ] && \
	[ \"\$(grep '^configure' $SMOKE_DIR/own.events | tail -n 1)\" = 'configure free 409x240' ]"
stop other
stop own

# Unmapped and mapped again, it keeps its grid.
wayland remap size=364x222 grid=4x6+9x18 rehide_after="$SMOKE_DIR/remap.hide" \
	reshow_after="$SMOKE_DIR/remap.show"
touch "$SMOKE_DIR/remap.hide"
check "it is hidden" "[ -z \"\$(get remap x)\" ]"
touch "$SMOKE_DIR/remap.show"
check "and shown again" "[ -n \"\$(get remap x)\" ]"
drag_corner remap 50 30
size_is "its grid still holds" remap 409 240
stop remap

# ---- the client's limits hold before the grid -----------------------------------

wayland limited size=364x222 grid=4x6+9x18 min=200x150 max=400x230
drag_corner limited 300 300
# 400 is 44 cells; the tallest of whole cells up to 230 is 12 rows.
size_is "a largest size: the cells within it" limited 400 222
drag_corner limited -400 -400
# 200 is not on the grid, the next size up is; 150 is 8 rows.
size_is "a smallest size: the cells that reach it" limited 202 150
stop limited

wayland narrow size=371x222 grid=4x6+9x18 min=370x100 max=372x400
drag_corner narrow 60 36
# No whole cells between 370 and 372 wide: the limits decide that way.
size_is "limits that leave no whole cells: the limits hold" narrow 372 258
stop narrow

# ---- a grid changed or given up -------------------------------------------------

X=$(get cells x) Y=$(get cells y)
send cells "grid 0x0+50x50"
wait_for "the grid changed" did 5
geometry_is "a new grid changes no size by itself" cells "$X" "$Y" 364 222
drag_corner cells 100 100
size_is "the next resize is on the new grid" cells 450 300
send cells ungrid
wait_for "the grid is given up" did 6
drag_corner cells 13 7
size_is "without a grid any size goes again" cells 463 307
corner cells
do_input move "$CX" "$CY"
do_input down left
do_input move $((CX + 1)) $((CY + 1))
feedback_is "and the box counts pixels" "464_x_308"
do_input key Escape
do_input up left
send cells "grid 4x6+9x18"
wait_for "the grid is back" did 7

# ---- moveOpaque: the window itself ----------------------------------------------

echo 'Mwm*moveOpaque: true' >"$RC"
reload_mwc
drag_corner cells -99 -85
size_is "the grid again, from a size not on it" cells 364 222
X=$(get cells x) Y=$(get cells y)
corner cells
do_input move "$CX" "$CY"
do_input down left
do_input move $((CX + 50)) $((CY + 30))
geometry_is "moveOpaque: the window grows by whole cells while dragged" cells "$X" "$Y" 409 240
feedback_is "moveOpaque: the box counts cells" "45_x_13"
# Faster than the client draws: sizes it hasn't caught up with wait, the last one counts.
for i in $(seq 1 30); do
	do_input move $((CX + 50 + 3 * i)) $((CY + 30 + 2 * i))
done
do_input up left
# 504x312 under the pointer.
geometry_is "moveOpaque: many steps end at the cells of the last one" cells "$X" "$Y" 499 312
do_input move $((X + 1)) $((Y + 1))
do_input down left
do_input move $((X + 1 + 20)) $((Y + 1 + 25))
geometry_is "moveOpaque: from the top left, the opposite corner stays" cells \
	$((X + 27)) $((Y + 36)) 472 276
do_input key Escape
geometry_is "moveOpaque: Escape restores it" cells "$X" "$Y" 499 312
do_input up left
rm -f "$RC"
reload_mwc

# ---- what a client may not ask ---------------------------------------------------

send cells grid_again
wait_for "a second grid object for one window ends the client: already_exists" \
	grep -qx 'error: Protocol error: mwc_size_grid_manager_v1 0' "$SMOKE_DIR/cells.events"
check "its window is gone" "[ -z \"\$(get cells x)\" ]"
alive "a second size grid object"

mkfifo "$SMOKE_DIR/wrong.ctl"
exec {wrongfd}<>"$SMOKE_DIR/wrong.ctl"
for bad in -1x0+9x18 0x-1+9x18 4x6+0x18 4x6+9x0; do
	WAYLAND_DISPLAY=wayland-0 build/xdgc app=wrong size=300x200 \
		control="$SMOKE_DIR/wrong.ctl" >"$SMOKE_DIR/wrong.events" 2>&1 &
	PID_wrong=$!
	check "wrong is mapped" "[ -n \"\$(get wrong x)\" ]"
	send wrong "grid $bad"
	wait_for "the grid $bad ends the client: invalid_grid" \
		grep -qx 'error: Protocol error: mwc_size_grid_v1 0' "$SMOKE_DIR/wrong.events"
	wait "$PID_wrong" 2>/dev/null
	check "its window is gone" "[ -z \"\$(get wrong x)\" ]"
done
alive "grids that are none"

# The largest numbers there are: taken, and no size comes of them.
wayland huge size=300x200 grid=2147483647x2147483647+2147483647x2147483647
drag_corner huge 40 30
size_is "a grid beyond every size leaves the size to the pointer" huge 340 230
stop huge

# ---- a grid object that outlives its window ---------------------------------------

WAYLAND_DISPLAY=wayland-0 build/badclient grid >"$SMOKE_DIR/orphan.events" 2>&1 &
PID_orphan=$!
wait_for "the client set a grid for a toplevel that is gone" grep -q '^done' \
	"$SMOKE_DIR/orphan.events"
alive "a size grid set after its toplevel is gone"
kill "$PID_orphan"
wait "$PID_orphan" 2>/dev/null
wayland after size=300x200
alive "and that client gone"
stop after

stop_vinput
stop_mwc

echo "PASS: grid"
