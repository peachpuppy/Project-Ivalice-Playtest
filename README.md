# Project Ivalice: FFTA2 as a native PC game

Project Ivalice turns your own copy of *Final Fantasy Tactics A2* into a native Windows game.
Setup translates and compiles the game on your PC.

I’m an FFTA2 fan learning as I go. Claude Code and OpenAI Codex write and debug much of the
code. I direct the work and playtest builds.

**Standard** keeps the two original screens side by side. I recommend it for a full playthrough.
**Widescreen** combines battles, towns and menus into one 16:9 view. It's still experimental.

**New in v0.4.8** (December 24, 2026) — Repairs. In Widescreen, v0.4.7 could close by itself in a battle.
Setup and the game now work in folders with letters such as é or Ł. A save that the disk refuses no longer
closes the game, and sound comes back after an error of the sound device. Your saves are kept.

**New in v0.4.7** — Widescreen now covers the title screen, credits, summons,
Shop, Fitting Room, Dispatch, Auction House, Bazaar and quest pages, with far fewer flashes of the
old menus. A second open copy of the game can no longer overwrite newer
progress.

[v0.4.8 release notes](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.8) | [v0.4.7, the large Widescreen update](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.7)

## Download and play (Windows 10/11, 64-bit)

> [!IMPORTANT]
> **Updating?** Save in the game, close it and extract the new ZIP into a fresh folder.
> Keep the old installation until you've checked your save. F5 quick states don't carry
> over between versions. Open only one copy of the game at a time, even across versions
> or layouts. v0.4.7 and later keep the first save and put a later one in a
> `review` folder, but older versions can still overwrite newer progress.


**Required game version:** You need your own legally obtained North American (USA) DS
cartridge of *Final Fantasy Tactics A2: Grimoire of the Rift*. Make an unmodified `.nds` dump
from that cartridge. This is the only version we’ve tested. Setup checks the file’s SHA-256
checksum and rejects other dumps. We don’t supply ROMs or game files.
[Check your dump’s checksum](PLAYTESTING.md#1-check-your-copy-of-the-game).

1. Download **Project-Ivalice-Playtest.zip** from the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest)
   (about 150 MB) and unzip it.
2. Double-click `Setup.cmd` and pick your game file. A fresh install usually takes
   **20 to 30 minutes** on our test laptop. Your time will vary. Allow about 6 GB of
   free space during setup and 1 GB afterwards. Setup runs locally and downloads nothing.
3. Double-click **`Project Ivalice (Standard).exe`** (the original two screens; recommended) or
   `Project Ivalice (Widescreen).exe` (16:9, early work in progress; see the warning above). Setup
   creates both on your PC.

In the game window: hold **Esc** for about 1.5 seconds to quit, **F11** for full screen,
**F5 / F8** to save / load a quick state (also in the State menu), and **Settings > Controls** to
change keyboard or gamepad buttons. Your regular save is `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin`.
The launcher keeps up to 20 previous saves in the adjacent `backups` folder. Sessions have no time limit.
See the ZIP's `README.txt` for controls and [PLAYTESTING.md](PLAYTESTING.md) for source builds.

**Antivirus warnings** — Setup creates unsigned programs on your PC. If you see a warning,
pause installation and report the antivirus product, detection name and filename in an issue.
You can compare the ZIP's SHA-256 checksum with the one in the release notes.

## Known issues

- In Widescreen, some story scenes can have side borders, and a few battles show a black gap in the sky at the side. In the far east of the world map, a strip at the right edge can stay black. The summons Gaia's Wrath and Tornado end in a straight cut at the sides.
- Setup, the launcher, the window's own menus and the Controls window are in English only.
- When someone wants to join your clan, View Equipment and View Abilities still show the two original screens in Widescreen.
- **Trade** on the title menu doesn't work, because it needs a second DS. If you choose "Sure, I'll enter!", the game stops after a few seconds. Your save isn't affected.
- Brief slowdowns are possible during busy enemy turns on slower PCs.
- Emulator saves were tested with melonDS 1.1 and DeSmuME 0.9.13 only; flashcarts are untested.
- Windows only for now (see Status).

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

For v0.4.8, 123 C++ test programs and 34 Python test files passed on Windows, and all 294 tests on native Linux. We also replayed
recorded play on the finished build: towns, menus, battles, saving and loading again. These checks cover specific
sequences. They can't establish how every menu looks or how the game feels to play.
Widescreen draws extra terrain, so recorded inputs can play out differently from Standard.

**No game data is included and no ROMs will ever be provided.** You build it from your own cartridge.
**Want to play? See [PLAYTESTING.md](PLAYTESTING.md).**

## Status

| | |
|---|---|
| Story | An earlier developer run went from New Game through the credits and reloaded a Game Complete save after restarting. Some battles used test assists. A full unassisted run on v0.4.8 is unverified. |
| Windows x86-64 | The downloadable playtest targets Windows 10 and 11. |
| Linux / SteamOS | The source passes its automatic tests on native Linux. The ZIP and Setup are Windows-only. Handheld controls, touch and audio still need testing on this version. |
| Widescreen 16:9 | Opt-in, work in progress: one screen with redrawn layouts for battles, towns, shops and most menus. Some screens still rough. |
| Speed | Full speed on a typical laptop (about 60 fps in our busiest battle test); brief slowdowns possible in busy enemy turns on slower PCs. |

## How it works (short version)

1. `tools/build_from_rom.py` checks your ROM, then cuts the code ranges listed in
   `release/recipe-966/` out of it.
2. The pinned [ndsrecomp](https://github.com/RetroPortingToolKit/ndsrecomp) translator
   (commit 54967a4) turns those ranges into C. Hot loops are stitched into larger native
   blocks by `tools/prepare_region_blocks.py`.
3. CMake compiles the generated code together with the runtime in `runtime/`.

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

The Windows playtest ZIP also includes third-party tools with their own licences. In particular,
the bundled `ndsrecomp` translator uses the PolyForm Noncommercial License 1.0.0, with separate
terms for its MIT- and GPL-licensed components, so the playtest may only be used and shared for
noncommercial purposes. That translator is source-available rather than open source; it is
not part of this repository. The ZIP also bundles the llvm-mingw compiler (Apache-2.0 with LLVM
exception, plus MinGW-w64 runtime terms) and the Python embeddable package (PSF License). See the
[third-party notices](docs/THIRD_PARTY_NOTICES.md) for a table of every component, its licence and
where its notices and source are.

The original game and its assets remain the property of their respective rights holders.
*Final Fantasy Tactics A2* is a trademark of Square Enix. This is an unofficial fan project, not
affiliated with or endorsed by Square Enix or any platform holder. It supplies no ROM: to play,
provide an unmodified dump of your own legally obtained North American DS cartridge.
