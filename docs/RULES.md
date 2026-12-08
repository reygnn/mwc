# Rules

What the modules `tests/unit` checks promise. So far `tilelayout.c` and `number.c`;
the others follow as work reaches them. What must hold for the window state at any moment is in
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

- **TILELAYOUT1.** `tileMainWidth` and `MWC_TILE_MAIN_WIDTH` are a whole number
  (NUMBER1) from 10 to 90, a `%` right after it optional. Anything else is ignored,
  and the log says so with the name and the value in quotes, so that a blank shows.
  Unset or empty says nothing, as for every setting.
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
  left equally; one whose smallest height is more than its share gets that height,
  and the others share what then is left equally, until none of them needs more. The
  share is rounded down, the last of those sharing takes what rounding left, so the
  column ends a gap above the area's bottom. Where no smallest height is more than the
  equal share rounded down, the stack looks as with equal shares; only a window that
  needs more makes it unequal, since a smaller window still shows its content and a
  rolled up one none.
- **TILELAYOUT8.** While the smallest heights of the open stack windows add up to more
  than that room, one more rolls up: the lowest that has a title bar and is not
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


### 2.2 number: numbers mwc reads

`number_whole()`, `number_decimal()` and `number_setting()` in `mwc.h`; `number.c`,
`number_test.c`. One rule for every number of the mwmrc and of mwc's environment, as
strict as the colours and geometries of `config.c` already are. The mwmrc hands over
each value trimmed; the environment's is taken as it is, as `config_bool` does.

- **NUMBER1.** A whole number is decimal digits, a `-` before them only where its
  range goes below 0. Nothing else: no blank, no `+`, no `0x`.
- **NUMBER2.** A value that is a number alone is all of it one whole number within its
  range, else refused: `iconBoxSize`, `keyboardRepeatRate` and `keyboardRepeatDelay`,
  `resizeBorderWidth` and `frameBorderWidth`. `-0` is refused where the range starts
  at 0.
- **NUMBER3.** A decimal is digits, then optionally a `.` and at least one digit: no
  `.5`, no `1.`, no exponent, no `0x`. At most 31 characters, which no scale or rate
  needs. mwc never calls `setlocale`, so the point is `.`.
- **NUMBER4.** Within a longer value (`outputMode` `WxH@Hz`, `outputPosition` `X,Y`, a
  `%` after `tileMainWidth`) a number ends at the first character not its own, and
  the value's own rule says what may follow. Past `long`'s range a whole number is
  `LONG_MIN` or `LONG_MAX`, outside every range.

Not under these rules: `XCURSOR_SIZE`, libXcursor's variable, which it reads with
`atoi` as mwc does; the `+x+y` of a geometry, where the sign is syntax and `config.c`
checks the digits itself; `MWC_TOAST_MS`, for the tests only and ignored without a
word.


## 3. What the tests check

- **CHECK1. Names.** Every rule of section 2 is named in a comment of its module's
  `.c` and in its module's test.
- **CHECK2. Broken once.** When a rule is written, each case it lists is broken in the
  code once, and a test fails for it.


## 4. Open questions

Where no rule says what is right (1.1): the question, what the code does today, and
what else there is.

None.
