# Bugs

What goes wrong and is not fixed yet. A bug fixed leaves this file with its fix, which
has a test that fails without it. Decisions where no clear rule says what is right are
in CAVEATS.md.


## In mwc

### Several keyboards

Each keyboard keeps its own modifiers. Alt held on one keyboard and Tab pressed on
another is no Alt+Tab, and Shift on one doesn't make capitals on the other. This
includes the virtual keyboard of an RDP server such as wayrdp next to a local one.
Typing on one keyboard at a time is not affected.

Lifting it would take a `wlr_keyboard_group` for the physical keyboards.

### Pointer capture

mwc offers neither pointer-constraints-unstable-v1 nor relative-pointer-unstable-v1.
A program cannot lock the pointer in its window or get raw motion:

* In a VM or RDP viewer the pointer can leave the window while the guest still
  expects it, and the guest's own pointer may lag behind or drift.
* Games that turn the view with the mouse, and Blender's view rotation and sculpting,
  stop at the edge of the screen.

Planned in TODO.

### Shortcuts in VM and RDP viewers

mwc offers no keyboard-shortcuts-inhibit-unstable-v1. A VM or RDP viewer cannot take
over the window manager's keys: Alt+Tab, Alt+F4, Alt+F9 and the other bindings act on
mwc's windows, not inside the guest or the remote session. Keys mwc doesn't bind reach
the viewer as usual. Planned in TODO.

### Games out of sight

A window using wp_fifo_v1 (SDL 3, Mesa's Vulkan FIFO mode) that nobody sees gets about
one update a second. When it shows again, the update held at that moment can take up
to that second to come: mwc looks at whether it is seen when an update arrives, not
when the window comes back.

### Scaled monitors

Frames, menus, icons and the desktop toast are drawn at 1x. With `outputScale` above 1
they look soft. Planned in TODO.

### Dock

The dock sits at the monitor's edge, also where a panel is: the two overlap. A docked
tool larger than the monitor sticks out of it.

### Many icons

Icons on the desktop take their places one after another, each checked against all the
others. With a few hundred icons, a change of the usable area (a panel coming or going)
takes noticeably long. The icon box is not affected.


## Outside mwc

Each with the program and version it was seen with, and where it is fixed upstream.

Ubuntu 26.04 has wlroots 0.19.2, which lacks two fixes of 0.19.3 (0.20 has them). mwc
doesn't work around them; the cases in `tests/session.sh` and `tests/pointer.sh` are
skipped there (`wlroots_fixed` in `tests/lib.sh`).

* A screen capture first asked for while the monitor is off (grim, wayvnc or wayrdp
  during DPMS off) gets no picture once the monitor is on, until its mode changes
  (`outputc apply`, wlr-randr). Fixed in wlroots 0.19.3 (commit 0f9a1f1).
* With `MWC_VIRTUAL_INPUT=1`, a virtual pointer that scrolls on both axes in one frame
  with an axis source other than the wheel ends the session, as Ubuntu builds wlroots
  with assertions. Fixed in wlroots 0.19.3 (commit 878aebf).

wlroots 0.19 and 0.20 before 0.20.3 abort in `head_send_state` when one client of
wlr-output-management has an object for a mode that another lacks. Any client can
bring that about, most easily on headless and nested monitors, the ones a VNC or RDP
server uses. Fixed in wlroots 0.20.3 (commit 0866c182, 40640950 on master), in no
release of 0.19. Hence `outputManagement` is off by default (CAVEATS.md).

After a capture with the pointer painted in (`grim -c`, `wayrdp -r`, wayvnc with
`--render-cursor`), wlroots 0.19.2 and 0.20.3 keep drawing the pointer in software
until its image changes: a viewer that gets the pointer apart (wayrdp without `-r`,
wayvnc) has none, and captures that don't ask for it have it in them. Over a window it
comes back when the pointer moves to another surface or changes shape. Known upstream
(wlroots issues 1254 and 4143); merge request 5443, not merged, fixes it for
ext-image-copy-capture. Planned in TODO.

Mutter 51.2, both also on Mutter's main (commit fda760c), seen with `tests/vinput.c`
through its RemoteDesktop session:

* `SetKeymap` with a memfd that is not sealed crashes Mutter: the error of
  `meta_sealed_fd_new_from_handle` goes unchecked. vinput seals its keymap.
* A modifier pressed or let go on its own may reach a client only with the next key,
  in 2 of 200 tries. `tests/mutter.sh` checks the modifiers at the next key.

GTK4 and libadwaita programs (Nautilus, Ptyxis, GNOME Text Editor) always draw their own
title bar and stay without a Motif frame: GTK 4 does not ask for server-side
decorations. GNOME's choice, so there is nothing to report.
