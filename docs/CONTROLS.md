# Controls: quitting, the menu bar, changing buttons and the window

These apply to the game window (Windows viewer and the Linux/SDL viewer).
Headless runs have no window and are not affected.

## Quitting

- **Hold Esc for about 1.5 seconds** to end the session. While Esc is held, a
  box says "Keep holding Esc to quit" and a bar fills (the SDL viewer shows the
  bar and puts the text in the title bar). Letting go earlier cancels, so a
  stray tap no longer ends the game.
- **Closing the window** (its X button, or Alt+F4) still ends the session at
  once.
- Both end the session the same way, so the launcher keeps the game's save
  exactly as before. As always, only the game's own in-game save is kept.

## Menu bar (Windows)

The game window has an ordinary menu bar. Opening it (with the mouse, Alt or
F10) pauses the game until the menu closes, and lets go of every held key, so
nothing stays pressed afterwards. The menu bar is hidden in full screen. It
sits above the picture: the picture keeps exactly the same size (for example
1280x720 in the 16:9 window), and the window is taller by the menu's height.

- **File > Quit:** ends the session at once, exactly like closing the window
  (the launcher keeps the save the same way).
- **State** lets you save a state (F5) or load it (F8) with the default keys.
- **Settings > Controls...:** the Controls window (below).
- **View:** Full screen (F11), Show DS screens (I), Objective panel / Clan
  page (J). Items the current layout cannot use are greyed out, as their
  keys do nothing there.
- **Help > Controls:** the current keys and buttons. **Help > About:** the
  version.

The Linux/SDL window has no menu bar. Use the keyboard shortcuts and edit
the controls file directly.

### The Controls window

Lists every DS button with its keyboard keys and gamepad buttons, followed by
the two keyboard-only save-state shortcuts. The game waits while it is open.

- Click a keyboard or gamepad box, then press the new key or pad button. The
  change works at once. Ctrl+click adds a key or button instead of replacing.
  Esc cancels. A key that already belonged to another DS button moves (the
  status line says from where), so one key never presses two buttons by
  accident.
- Keys and buttons the window itself uses are refused with a message (see the
  list below).
- **Reset to defaults** puts back the built-in controls at once.
- **Save** writes them to the controls file (`IVALICE_DEV_CONTROLS`). Only the
  value after each `=` changes; comments, blank lines and anything else in the
  file stay as they were. Buttons with no line yet are added at the end.
- **Close** with unsaved changes asks whether to save. Unsaved changes still
  last until the game closes.
- Without `IVALICE_DEV_CONTROLS`, Save is greyed out and changes last for this
  session only.

## Window size and place (Windows)

- **First start:** the window opens on the monitor the mouse pointer is on,
  centred, as large as fits about 85% of that monitor's free area (the screen
  minus the taskbar). The picture keeps its exact shape, 16:9 in Widescreen
  and two 4:3 screens in Standard.
- **Windows scaling (125%, 150%, ...):** the window works in real screen
  pixels, so the picture is sharp and fits the screen. Windows scales the
  title bar and menu bar itself; the Controls window and Standard's help line
  scale with it. Dragging the window to a monitor with other scaling keeps the
  picture the same size relative to the screen.
- **Remembered:** when the game closes, it writes the window's last size,
  place and maximized state to `window.ini` next to `controls.ini` (the
  launcher's user folder, e.g. `%LOCALAPPDATA%\ProjectIvalice\window.ini`), and
  uses it next time. Widescreen and Standard each remember
  their own. Full screen itself is not remembered (F11 again). A place that is
  no longer on any screen (a monitor that was unplugged, or less than about
  100 pixels of title bar left to grab) is ignored and the first-start rule is
  used; a size that no longer fits is made smaller. Delete `window.ini` to get
  the first-start size and place back.
- `IVALICE_DEV_WINDOW_STATE` overrides where `window.ini` is kept; `off`
  disables remembering. Without it and without `IVALICE_DEV_CONTROLS`, nothing
  is remembered. Headless runs have no window and never read or write it.
- The Linux/SDL window keeps its own sizing in v0.3.0 (unchanged).

## Changing buttons in the file

Set the environment variable `IVALICE_DEV_CONTROLS` to the path of a controls
file. The playtest launcher (`play.py`) does this for you: on the first run it
writes a fully commented `controls.ini` next to your saves
(`%LOCALAPPDATA%\ProjectIvalice\controls.ini` on Windows,
`~/.local/share/project-ivalice/controls.ini` on Linux by default) and passes it every
time. On Linux an absolute `$XDG_DATA_HOME` replaces `~/.local/share`.
Edit it with any text editor, save, and start the game again. Delete it
to get the defaults back.

Without the variable (or with an empty one) the game uses exactly the built-in
controls below.

### Format

```ini
# a '#' or ';' starts a comment
[keyboard]            ; section lines are allowed and ignored
A = Z, A              ; DS button = keyboard keys, separated by commas
Start = Enter, Space
Select = none         ; "none" leaves a DS button without keys
pad.A = South         ; pad.<DS button> = gamepad buttons
pad.L = L1, L2
```

- DS buttons: `A B X Y L R Start Select Up Down Left Right`.
- Each line replaces the whole list for that one DS button (keyboard and
  gamepad are separate lists). Buttons the file does not mention keep their
  defaults. If the same button appears twice, the later line wins.
- Names are not case-sensitive.
- A key may press two DS buttons at once; the game log notes it.
- `SaveState = F5` and `LoadState = F8` are the default keyboard shortcuts.
  Use `none` to disable either shortcut. Give each action its own key because
  these shortcuts take priority over DS buttons.

**Keyboard keys:** `A`-`Z`, `0`-`9`, `F1`-`F9`, `F12`, `Up Down Left Right`,
`Enter`, `Space`, `Backspace`, `Shift`, `Ctrl`, `Insert Delete Home End PageUp
PageDown`, `Num0`-`Num9`, `Comma Period Slash Semicolon Quote LeftBracket
RightBracket Minus Equals Backslash Backquote`.
Aliases: `Return`, `Control`, `Del`, `Ins`, `PgUp`, `PgDn`, `Apostrophe`,
`Grave`, `Plus`.
Kept for the window and refused: `Esc` (hold to quit), `Tab` (fast-forward),
`I` (both DS screens), `J` (objective panel or clan page), `F11` (full screen),
and `F10`/`Alt` (Windows uses them for its menu). `F2` remains reserved but
no longer changes the layout.

**Gamepad buttons**, by position, so Xbox and PlayStation pads behave the same:
`South`/`Cross`, `East`/`Circle`, `West`/`Square`, `North`/`Triangle`,
`L1`/`LB`, `R1`/`RB`, `L2`/`LT`, `R2`/`RT`, `Start`/`Options`/`Menu`,
`Select`/`Back`/`Create`/`Share`/`View`, and the D-pad `DUp DDown DLeft DRight`
(or `Up Down Left Right`). In Widescreen, `L3` works like `J` (objective panel
in battle, clan page on the area map) and `R3` works like `I` (both DS screens).
Both stick clicks are reserved in either layout.
The left stick always also moves the D-pad.

### Built-in controls (no file, or an untouched launcher file)

| DS button | Keyboard | Gamepad |
| --- | --- | --- |
| A (confirm) | Z, A | South (Cross / Xbox A) |
| B (back) | X, B | East (Circle / Xbox B) |
| X | S | North (Triangle / Xbox Y) |
| Y | Y | West (Square / Xbox X) |
| L / R | Q / W | L1 / R1 |
| Start | Enter | Start / Options |
| Select | Shift | Select / Back / Create |
| D-pad | arrow keys | D-pad, left stick |

Hold `Tab` or `R2`/`RT` to fast-forward up to 3× normal speed. Assigning
`R2` to any DS button disables fast-forward on that trigger. `Tab` still works.
`L2`/`LT` is unassigned by default.

### Mistakes in the file

The game never refuses to start because of the controls file. Each problem is
written to the game's error output (the run's log) with the line number, for
example:

```text
IVALICE_DEV_CONTROLS: ...\controls.ini line 2: B: unknown key "Bogus"; keeping the default
```

A line with any unknown or refused name is ignored as a whole, and that DS
button keeps its default. A file that cannot be read means the built-in
controls. One summary line follows, such as
`DEV_WINDOW_CONTROLS source=file lines_applied=1 problems=3`.

## For developers

- Parser, built-in map and hold timing: `runtime/dev_window_controls.hpp`
  (portable; no Windows or SDL calls except reading the variable and file).
- Gamepads: `viewer_pad::PadMap` in `runtime/dev_window_gamepad.hpp` maps
  position bits to DS buttons; XInput, DualSense HID and SDL all go through it.
- Menu bar and Controls window: `runtime/dev_window_win32.cpp` and
  `runtime/dev_window_controls_win32.hpp` (user32/gdi32 only, no resource
  script). File rewrite that keeps comments: `viewer_controls::rewrite`.
  The version in Help > About comes from `tools/launcher/ivalice_version.h`,
  the same file that names it in the launchers.
- Window size, DPI and `window.ini`: rules in `runtime/dev_window_placement.hpp`
  (portable, test `tests/dev_window_placement_test.cpp`, CTest
  `authored_dev_window_placement`); Windows DPI calls in
  `runtime/dev_window_dpi_win32.hpp`. The log shows `DEV_WINDOW_DPI` (awareness,
  DPI, where the place came from), `DEV_WINDOW_LAYOUT ... client=WxH dpi=N`,
  `DEV_WINDOW_LAYOUT dpi_changed=...` and `DEV_WINDOW_PLACE saved ...`.
- Test: `tests/dev_window_controls_test.cpp` (CTest
  `authored_dev_window_controls`). It checks that the built-in map equals the
  v0.1 hard-coded mapping for every Win32 key code, SDL scancode and pad
  button, the parser's error handling, the hold timing, assigning keys, and
  that saving keeps the file's comments. Given a file path
  argument, it also checks that the file parses cleanly to the built-in map.
