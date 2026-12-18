# Caveats

Decisions in mwc's code where no clear rule says what is right. What goes wrong, in mwc
or outside it, is in BUGS.md.


## Protocols open to every client

As in most wlroots compositors, any client may use these, and mwc asks nobody:
wlr-screencopy and ext-image-copy-capture-v1 read the screen, ext-data-control-v1 and
wlr-data-control read and set the clipboard, wlr-layer-shell covers the screen, and
ext-workspace-v1 switches the desktop. wlr-output-power-management lets any client
switch monitors off; input brings them back only when all are off, else only a client
does (wlopm or a screen saver such as displayOff). Virtual keyboard and pointer are the exception:
they exist only with `MWC_VIRTUAL_INPUT=1` or in the tests.


## Output management

wlr-output-management is off unless `Mwm*outputManagement: true`: wlroots before
0.20.3 aborts with two clients of it (BUGS.md). With it on, any client can change the
monitors, and switch all of them off; then only such a client brings them back.


## Programs mwc starts

`terminal`, `runDialog`, `screenSaver`, the screenshot commands and `rootMenuItem` run
through `/bin/sh -c`. A command the shell doesn't find or may not run within a second
shows a toast ("name: not found") and a line in mwc's log. One that fails otherwise,
or later, shows nothing: only its own messages are in mwc's log. Nor does a missing
command inside the autostart file. A wrapper that passes on its program's 127, as
`foot -e`, is named whole, not the program inside it.


## Desktops and what clients see

Clients aren't told about desktops, and a capture of a monitor sees the current desktop
only. A capture within a second of a switch has the toast "Desktop N" in it.

The icon of a window on all desktops takes a slot no icon of any desktop has, so on one
desktop its row may show a gap where an icon of another desktop sits.


## The first monitor

The tiling layout, the icon box and the dock use the first monitor only. In tiling
mode every window that tiles is laid out there, also one opened on another monitor;
the others keep only floating windows.


## Dock

Beside the dock only snapping, Super+Shift+arrows and placing use its strip. A
maximized window, the tiling layout and the icon box keep to the area without the whole
strip. Snapping uses it only beside a dock along the bottom or top: beside a column, a
quarter in a row clear of it would overlap the half next to it.


## Placement by geometry

`geometry` does not apply to a window that starts maximized or fullscreen, nor to a
client that sets its `app_id` only after its window has appeared.


## X11 programs

There is no Xwayland: programs that speak only X11 (xterm, Motif programs, Wine, older
Java) don't start. `DISPLAY` is unset for programs mwc starts, so that nested in an X
session they don't open there.


## Files from mwm-x11

`fontList` takes Pango names such as `Sans Bold 10`. Forms like `Sans:bold:size=10` or
`Sans-12` from an mwm-x11 file are logged and ignored.


## Static analysis

`make analyze` doesn't follow every path. Where a function has too many, GCC's
analyzer stops there and reports nothing about the rest; `-Wanalyzer-too-complex`
shows where. With the limits `make analyze` sets, twice GCC's own, that is part of
`config.c`, `desktop.c`, `draw.c`, `frame.c`, `iconbox.c`, `input.c`, `main.c`,
`menu.c`, `output.c`, `tabs.c`, `testhook.c`, `tile.c`, `tilelayout.c` and inline
functions of `mwc.h`.

Four times the limits take `input.c` and five more to the end, but take 33 seconds
instead of 20 and report an overread in `config.c` that can't happen: the analyzer doesn't see
that `n_root_items` stays at most 20 between calls. Ten times leaves `config.c`,
`main.c`, `menu.c`, `testhook.c` and `tile.c` unfinished still, in 105 seconds.
