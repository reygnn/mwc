# Rules

What the modules `tests/unit` checks promise. So far `tilelayout.c`; the others follow
as work reaches them. What must hold for the window state at any moment is in
`tests/invariants.awk`, what clients see in the scripts of `tests/`, what an mwmrc
resource means in README.md. A rule has a name (`TILELAYOUT3`) that a comment at the
code and a test name.


## 1. Model

### 1.1 What has a rule

What a user, a client or another module can tell: what a function of `mwc.h` answers,
what is drawn, what is read from a file or the environment. How it is done inside has
none.

- Code does what a rule says. A test holds what a rule says, and nothing else.
- Where no rule says what is right, the rule is written first, as a question in
  section 4, and the test waits for the answer. The answer becomes the rule's text,
  with its reason, and the question goes.
- Code for a case mwc does not reach has a rule that says what the case is, or it
  goes.

### 1.2 Names

- A rule's name is its module's file name in capitals and a number: `TILELAYOUT3` is
  in `tilelayout.c` and in `tilelayout_test.c`.
- A number is given once. A rule that goes leaves its number unused, and its line
  stays, saying when it went. A new rule gets the next number of its module.
- A rule's words may be made clearer under its name. When what holds changes, the
  rule keeps its name and says what holds now.


## 2. Rules

### 2.1 tilelayout: the tiling layout's arithmetic

`tile_parse_pct()`, `tile_area()` and `tile_plan()` in `mwc.h`; `tilelayout.c`,
`tilelayout_test.c`. `tile.c` hands it the windows, main window first, then the stack
from the top, and acts on its answer.

- **TILELAYOUT1.** `tileMainWidth` and `MWC_TILE_MAIN_WIDTH` are a whole number from
  10 to 90, a `%` after it optional. Anything else is ignored, and the log says so
  with the name and the value. Unset says nothing.
- **TILELAYOUT2.** The layout's area is the output's without the strip along the edge
  the icons pile up from, out to the innermost icon or icon box. The other edges
  stay.
- **TILELAYOUT3.** However many icons, the area keeps two gaps and a pixel each way,
  so that no cell is negative. With that little room every window is a misfit
  (TILELAYOUT10).
- **TILELAYOUT4.** A gap of `MWC_GAP` lies between cells, and between a cell and the
  area's edge.
- **TILELAYOUT5.** A window alone takes the whole area within the gaps.
- **TILELAYOUT6.** Of two or more, the main window is on the right and the stack on
  the left, both as tall as the area within the gaps. The main cell is the area's
  width less three gaps times the share, rounded down; the stack column the rest.
- **TILELAYOUT7.** The stack fills its column from the top in the order given, a gap
  between windows. One rolled up takes its title bar. The open ones share what is
  left equally, rounded down, and the last of them takes what rounding left, so the
  column ends a gap above the area's bottom.
- **TILELAYOUT8.** While that share is less than the largest smallest height of the
  open stack windows, one more rolls up: the lowest that has a title bar and is not
  focused, else the focused one, since it is the one in use. The main window never
  rolls up.
- **TILELAYOUT9.** What the layout rolled up opens again at the next round, and rolls
  up again only if the room is still short. What the user rolled up stays, unless it
  has lost its title bar since, which leaves nothing to roll up to nor a button to
  unroll it. The main window opens.
- **TILELAYOUT10.** A misfit is a window whose smallest frame is wider than its cell
  or taller than the area within the gaps. The first one in the order given is the
  answer, before anything rolls up and before TILELAYOUT11: it floats, and the others
  get its room. One taller than the column rolled up instead could never be unrolled.
- **TILELAYOUT11.** When the stack does not fit even with every window rolled up that
  can be, the answer is the last window of the stack, the oldest, and the overflow is
  set: it becomes an icon.


## 3. What the tests check

- **CHECK1. Names.** Every rule of section 2 is named in a comment of its module's
  `.c` and in its module's test.
- **CHECK2. Broken once.** When a rule is written, each case it lists is broken in the
  code once, and a test fails for it.


## 4. Open questions

Where no rule says what is right (1.1): the question, what the code does today, and
what else there is.

- **TILELAYOUT8, the share.** The stack rolls up while the equal share is below the
  largest smallest height among its open windows. A stack of windows with different
  smallest heights might fit open with unequal shares. Today: equal shares, as dwm and
  xmonad, which ignore the smallest sizes altogether. Equal shares, or shares by
  smallest height?
- **TILELAYOUT1, blanks and a sign.** The mwmrc hands values over trimmed, the
  environment does not: `MWC_TILE_MAIN_WIDTH=" 60"` and `"+60"` are taken, `"60 "` is
  not. No test holds any of them. Should the environment's value be trimmed as the
  mwmrc's, and a sign be refused? The answer is likely one for every number mwc reads
  (`config.c`, `outputrc.c`, `iconbox.c`, `input.c`).
