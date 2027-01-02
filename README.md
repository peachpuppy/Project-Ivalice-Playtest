# Project Ivalice: FFTA2 as a native PC game

![Project Ivalice: an open spell book beside the title](docs/images/banner.png)

Project Ivalice turns your own copy of *Final Fantasy Tactics A2* into a native game for Windows and Linux.
Setup translates and compiles the game on your PC.

I'm an FFTA2 fan learning as I go. Claude Code and OpenAI Codex write and debug much of the
code. I direct the work and playtest builds.

**Standard** shows the two original screens, one above the other. It's still the safest choice.
**Widescreen** combines battles, towns and menus into one 16:9 view. It has made a lot of improvements and now
needs some real testing. Both use the same in-game save, so you can switch at any time.

**New in v0.4.10**

- Setup is much faster: about 4 to 6 minutes on our Windows test laptop instead of 19.
- A public package for Linux and SteamOS, with a Setup that starts with a double click.
- The game folder can be moved or renamed after Setup. On Linux, open Setup in it once more afterwards.
- In Widescreen, the Save and Load pages always have the 16:9 layout now, and the wood behind the menus is there on the
  first visit.
- In Widescreen, the buttons of the Clan page and the Judge's panel show **L3** (left stick click). On the keyboard it
  is **J**, as before.
- After an update, the launcher also looks into the folders beside the new one. If an old version (v0.4.7 or newer)
  stopped unexpectedly, the progress you had saved in the game is brought back.
- If the game cannot start, a message says why and what to do. A damaged save never replaces a good one.
- If you ran the Setup of v0.4.9 as administrator, the game did not start normally afterwards. This is repaired.
- Change Jobs, Change Equipment, the Fitting Room, the Item List and the Auction House show the right letters,
  highlights and values while the picture changes or Help is open.

Earlier release notes: [v0.4.9](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.9) | [v0.4.8](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.8) | [v0.4.7, the large Widescreen update](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.7)

## Download and play (Windows 10/11, 64-bit)

> [!IMPORTANT]
> **Updating from an earlier version?** In the old version, save in the game and quit. Save states (F5) do not load
> in a new version: if your newest progress is only in one, load it in the old version
> (F8) and **save in the game** first. If the old version stopped unexpectedly, start it once more and close it.
> Extract the new ZIP into a new folder beside the old one and run its Setup. Your saves and controls are used
> automatically. Delete the old folder only after you have checked your progress in the new version.
> Open only one copy of the game at a time.

**Required game version:** You need your own legally obtained North American (USA) DS
cartridge of *Final Fantasy Tactics A2: Grimoire of the Rift*. Make an unmodified `.nds` dump
from that cartridge. This is the only version we’ve tested. Setup checks the file’s SHA-256
checksum and rejects other dumps. We don’t supply ROMs or game files.
[Check your dump’s checksum](PLAYTESTING.md#1-check-your-copy-of-the-game).

1. Download **Project-Ivalice-Playtest.zip** from the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest) and extract it into a new
   folder of your own, for example on the desktop. Do not use "Program Files". You can move or
   rename the folder later.
2. Double-click `Setup.cmd` and pick your game file. Start Setup normally, not as administrator. It takes about 4 to 6
   minutes on our test laptop, plugged in. Slower PCs, and laptops on battery, can need 20 minutes or more. It needs
   about 6 GB of free space, and 1 GB afterwards. Setup runs locally and downloads nothing.
3. Double-click **`Project Ivalice (Standard).exe`** (the two original screens) or
   `Project Ivalice (Widescreen).exe` (16:9, please test it; see Known issues below). Setup
   creates both on your PC.

In the game window, hold **Esc** for about 1.5 seconds to quit, hold **Tab** or **R2 / RT** to fast-forward, and press
**F5 / F8** to save / load a save state. In Widescreen, **F11** is full screen, **L3** (left stick click) or **J**
opens the Clan page or the Judge's panel, and **R3** (right stick click) or **I** shows both original screens. Change
buttons in **Settings > Controls**. The full list is in [docs/CONTROLS.md](docs/CONTROLS.md).

Your save is `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin`. The 20 saves before it are in the `backups` folder
beside it. Sessions have no time limit. The ZIP's `README.txt` explains saves, backups, messages and how to remove the
game. To build from the source instead, see [PLAYTESTING.md](PLAYTESTING.md).

**If Setup stops**, its window says why. After a full disk, for example, make space, extract the ZIP into another new
folder and run Setup there. **If the game could not save**, fix the problem and start the game again from the same
folder: it brings back what you had saved.

## Download and play (SteamOS / Linux, 64-bit)

You need the same game file as on Windows (see "Required game version" above).

1. Download **project-ivalice-linux.tar.gz** from the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest). On SteamOS, switch to
   Desktop Mode, right-click the file and choose Extract > Extract here.
2. Open the folder, double-click **Project Ivalice Setup**, choose Launch and pick your game file. The first time, Setup
   asks before it downloads a compiler (about 250 MB). On a Legion Go S it took 10 to 15 minutes, plus that download.
   Allow about 10 GB of free space and keep a handheld plugged in.
3. At the end Setup offers to add the game to Steam. Then you can start it from Gaming Mode.

It was tested on one Legion Go S. **If you have a Steam Deck or another handheld, please tell us how it goes.** The
README in the folder explains saves, updates, other distributions and how to remove the game. Your save is
`~/.local/share/project-ivalice/saves/current.bin`.

## Antivirus warnings


If Windows or your antivirus flags a file, leave the warning in place. Don't override it.
If the release notes list a SHA-256, compare it with the ZIP's checksum. A matching checksum confirms the download
matches the release. It does not prove a file is safe. Report the product, warning and filename
without personal paths.

## Known issues

- In Widescreen, some story scenes can have side borders. The summons Gaia's Wrath and Tornado end in a straight cut at the sides.
- Setup, the launcher, the window's own menus and the Controls window are in English only.
- When someone wants to join your clan, View Equipment and View Abilities still show the two original screens in Widescreen.
- **No wireless or online features yet.** The game's wireless part is behind **Trade** on the title menu and needs a second DS nearby. It doesn't work here: if you choose "Sure, I'll enter!", the game has to stop and a message says why. Your save is kept.
- **No bonus for the older GBA game.** The DS could see *Final Fantasy Tactics Advance* in its GBA slot. Here that slot is always empty.
- Brief slowdowns are possible during busy enemy turns on slower PCs.
- Emulator saves were tested with melonDS 1.1 and DeSmuME 0.9.13 only; flashcarts are untested.
- On Linux, only SteamOS on a Legion Go S was tried (see Status).

## Reporting problems

Open a [GitHub issue](https://github.com/peachpuppy/Project-Ivalice-Playtest/issues) and say:
Widescreen or Standard, what you did, what you expected, what happened, and the exact error
message (a screenshot of the game helps).

Please **don't attach whole log files**, saves or any game files. Logs such as `setup-log.txt` can
contain your Windows user name and folder names. If more detail is needed, we'll ask for a short
excerpt; replace personal folder names with `...` before posting it. Security problems: please
report them privately, as described in [SECURITY.md](.github/SECURITY.md).

**Spotted something in Widescreen mode that still looks 4:3** (bars, a flash of the old screen, something
not centred or drawn on top of something else)? Please report it with the
["Widescreen spot still in 4:3"](https://github.com/peachpuppy/Project-Ivalice-Playtest/issues/new?template=widescreen_4x3.md)
form and a screenshot: it helps us find every screen that still needs converting.

## Technical summary

Project Ivalice is a static recompilation of *Final Fantasy Tactics A2: Grimoire of the Rift*
(DS). The game's own ARM9 and ARM7 machine code is translated to C ahead of time and
compiled into a native x86-64 program. There is no emulator CPU in the play loop. DS hardware
(2D/3D graphics, sound, timers and cartridge) is modelled by a runtime.

## How we checked v0.4.10

- The whole story was replayed automatically in Widescreen, in 74 parts that each start from their own save. That was on
  Windows; 48 of the parts also ran on a Legion Go S with a slightly earlier build. Every part reached the right end with
  the right save. About 3.6 million pictures were compared with that build. Only the dragon Gilmunto looks different:
  its portrait was repaired.
- On a second Windows PC, with a slightly earlier package: a full Setup in 3 minutes 10 seconds, a Setup stopped halfway and done
  again, and an update from v0.4.9. The test save and the changed controls were still there.
- The Linux download was installed on a Legion Go S, added to Steam and started from there. A save from v0.4.9 loaded, and
  the map and menus answered to button presses sent by a script.
- All automatic tests passed: 561 on Windows and 355 on Linux.
- The launcher's recovery after a crash was tested with invented saves.

These checks cover specific routes. Nobody has yet played this version from start to finish, tried it with a
real controller, or checked the sound by ear.

**No game data is included and no ROMs will ever be provided.** You build it from your own cartridge.
**Want to play? See [PLAYTESTING.md](PLAYTESTING.md).**

## Status

| | |
|---|---|
| Story | An earlier developer run went from New Game through the credits and reloaded a Game Complete save after restarting. Some battles used test assists. Nobody has yet played v0.4.10 from start to finish without them. |
| Windows x86-64 | The downloadable playtest targets Windows 10 and 11. |
| Linux / SteamOS | **project-ivalice-linux.tar.gz** on the [release page](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest), for x86-64. The README in it explains Setup. Tested automatically on a Legion Go S. I've played earlier versions there now and then, and buttons, touch screen, sound and the start from Steam were fine. No other handheld was tried. |
| Widescreen 16:9 | Much improved, in need of testing: one screen with redrawn layouts for battles, towns, shops and most menus. Some screens still rough. |
| Speed | An earlier laptop test reached about 60 fps in a busy battle; brief slowdowns possible in busy enemy turns on slower PCs. |

## How it works (short version)

1. `tools/build_from_rom.py` checks your ROM, then cuts the code ranges listed in
   `release/recipe-966/` out of it.
2. The pinned [ndsrecomp](https://github.com/RetroPortingToolKit/ndsrecomp) translator
   (commit 54967a4) turns those ranges into C. Hot loops are stitched into larger native
   blocks by `tools/prepare_region_blocks.py`.
3. The Windows ZIP uses its bundled compiler to build the game and runtime. On Linux, Setup uses a compiler in an Ubuntu
   container. The developer build uses CMake.

The recipe holds only addresses, names, fingerprints and small edit instructions for the
generated C (line numbers plus short declarations), never game bytes.

## For contributors

- Third-party code and licences: [docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md)
- Local folder settings for development tools: `tools/ivalice_paths.py`

Please do not commit ROMs, BIOS or firmware dumps, saves, extracted assets, generated code
banks or built binaries.

## Licence

Project Ivalice's original code is Copyright (C) 2026 Project Ivalice contributors and licensed under the GNU General
Public License v3.0 or later ([LICENSE](LICENSE)). It is fully open source:
you may read, change and share it, and changes you share must stay under the same licence.
Contributions are welcome.

The Windows and Linux downloads also include third-party tools with their own licences. In particular,
the bundled `ndsrecomp` translator uses the PolyForm Noncommercial License 1.0.0, with separate
terms for its MIT- and GPL-licensed components, so the playtest may only be used and shared for
noncommercial purposes. That translator is source-available rather than open source; it is
not part of this repository. The Windows ZIP also bundles the llvm-mingw compiler (Apache-2.0 with LLVM
exception, plus MinGW-w64 runtime terms) and the Python embeddable package (PSF License). See the
[third-party notices](docs/THIRD_PARTY_NOTICES.md) for a table of every component, its licence and
where its notices and source are.

The original game and its assets remain the property of their respective rights holders.
*Final Fantasy Tactics A2* is a trademark of Square Enix. This is an unofficial fan project, not
affiliated with or endorsed by Square Enix or any platform holder. It supplies no ROM: to play,
provide an unmodified dump of your own legally obtained North American DS cartridge.
