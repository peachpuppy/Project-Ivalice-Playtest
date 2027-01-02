# Controls: quitting, the menu bar, changing buttons and the window

**Standard** stacks the two original screens. **Widescreen** has three
shortcuts of its own, on both Windows and Linux:

- **L3** (click the left stick), or **J** on the keyboard: the Clan page on the
  maps, the Judge's objective panel in battle.
- **R3** (click the right stick), or **I** on the keyboard: both original
  screens side by side.
- **F11**: full screen.

Press the same control again to return. The game picture always says L3, also
when you play with the keyboard.

## Quitting

- **Hold Esc for about 1.5 seconds** to end the session. The game shows
  "Keep holding Esc to quit" and a filling bar. Release early to cancel.
- **Closing the window** (its X button, or Alt+F4) still ends the session at
  once.
- Both ways keep what you saved in the game. What you did after that is not
  saved, so save in the game first.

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
- **View:** Full screen (F11), Show DS screens (R3 / I), Objective panel /
  Clan page (L3 / J). Items the current layout cannot use are greyed out, as
  their keys do nothing there.
- **Help > Controls:** the current keys and buttons. **Help > About Project Ivalice:**
  the version.

The Linux window has no menu bar. Use the keyboard shortcuts, and change
buttons in the controls file.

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
- **Save** writes them to `controls.ini` (see below). Only the
  value after each `=` changes; comments, blank lines and anything else in the
  file stay as they were. Buttons with no line yet are added at the end.
- **Close** with unsaved changes asks whether to save. Unsaved changes still
  last until the game closes.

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
- The Linux window does not remember its size and place.

## Changing buttons in the file

Your buttons are in a text file with explanations inside. The game writes it on
the first start:

- Windows: `%LOCALAPPDATA%\ProjectIvalice\controls.ini`
- Linux: `~/.local/share/project-ivalice/controls.ini` (an absolute
  `$XDG_DATA_HOME` replaces `~/.local/share`)

Quit the game, edit the file with any text editor, save it, and start the game
again. To restore defaults, move the shared `controls.ini` somewhere safe.
If you launch with `--controls`, the file you name must exist. Omit that
option to use the shared file.

On Linux, letter keys follow their positions on a US QWERTY keyboard.
For example, on a French AZERTY keyboard, press the key marked **W**
for the default **Z** shortcut.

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
  defaults. If a button appears twice, the last valid line wins.
- Names are not case-sensitive.
- A key may press two DS buttons at once.
- `SaveState = F5` and `LoadState = F8` are the default keyboard shortcuts.
  Use `none` to disable either shortcut. Give each action its own key because
  these shortcuts take priority over DS buttons. If you assign both SaveState
  and LoadState to the same key in the file, the game logs the conflict and
  disables both shortcuts on that key. Their other keys still work.

**Keyboard keys:** `A`-`H`, `K`-`Z`, `0`-`9`, `F1`, `F3`-`F9`, `F12`, `Up Down Left Right`,
`Enter`, `Space`, `Backspace`, `Shift`, `Ctrl`, `Insert Delete Home End PageUp
PageDown`, `Num0`-`Num9`, `Comma Period Slash Semicolon Quote LeftBracket
RightBracket Minus Equals Backslash Backquote`.
Aliases: `Return`, `Control`, `Del`, `Ins`, `PgUp`, `PgDn`, `Apostrophe`,
`Grave`, `Plus`.
Kept for the window and refused: `Esc` (hold to quit), `Tab` (fast-forward),
`I` (both DS screens), `J` (objective panel or Clan page), `F11` (full screen),
and `F10`/`Alt` (Windows uses them for its menu). `F2` is refused too, but does
nothing.

**Gamepad buttons**, by position, so Xbox and PlayStation pads behave the same:
`South`/`Cross`, `East`/`Circle`, `West`/`Square`, `North`/`Triangle`,
`L1`/`LB`, `R1`/`RB`, `L2`/`LT`, `R2`/`RT`, `Start`/`Options`/`Menu`,
`Select`/`Back`/`Create`/`Share`/`View`, and the D-pad `DUp DDown DLeft DRight`
(or `Up Down Left Right`). Moving the left stick also moves the D-pad.

In Widescreen, press the stick into the controller until it clicks.

| Stick click | Keyboard | What opens |
| --- | --- | --- |
| Left stick (`L3`) | `J` | Clan page on the area and world maps, or the Judge's objective panel in battle |
| Right stick (`R3`) | `I` | Both original screens side by side |

Press the same control again to return. DS **B** also closes the Clan page.
By default, the controller's Back button maps to DS Select.
Both stick clicks are reserved in either layout.

### Built-in controls (as long as you change nothing)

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

### Which gamepads work

- **Windows:** controllers that Windows treats as an Xbox controller (XInput),
  and the PlayStation 5 controller (DualSense), by cable or Bluetooth.
- **Linux:** controllers that the SDL2 library knows.

You can plug a controller in while the game runs. If yours does nothing, please
report its name.

### Mistakes in the file

Mistakes inside the file do not prevent startup. If a button does
not do what you wrote, look into the game's log: `stderr.log` in the newest
`run-` folder, inside `build` > `DevBoot` > `startup-...` of the game folder. It
names each problem with its line number, for example:

```text
IVALICE_DEV_CONTROLS: ...\controls.ini line 2: B: unknown key "Bogus"; line ignored
```

A line with any unknown or refused name is ignored as a whole. The button
keeps its earlier valid setting, or its default if there was none.
An unreadable file gives you the built-in controls.

## For developers

- `IVALICE_DEV_CONTROLS` is the path of the controls file; `tools/play.py` sets it.
  Without it the game uses the built-in controls, Save in the Controls window is
  greyed out, and changes last for that session only. The log sums the file up in
  one line, such as `DEV_WINDOW_CONTROLS source=file lines_applied=1 problems=3`.
- `IVALICE_DEV_WINDOW_STATE` overrides where `window.ini` is kept; `off`
  disables remembering. Without it and without `IVALICE_DEV_CONTROLS`, nothing
  is remembered. Runs without a window never read or write it.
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
