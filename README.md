# Project Ivalice: FFTA2 as a native PC game

This is a hobby project to bring *Final Fantasy Tactics A2* to PC properly. Not an emulator: the
game's own code gets translated and compiled into a real Windows program, on your own PC, from
your own cartridge copy.

I’m an FFTA2 fan, not a developer. I’m making this port with AI coding tools (Claude Code and OpenAI Codex).

The big extra is an optional **widescreen mode**: one 16:9 screen with the battle, town and menu
layouts redrawn to fit, instead of two little DS screens side by side. Widescreen is a work in
progress: for a polished playthrough from start to finish, play the original two-screen layout.

It's playable from New Game well into the story, and I'm looking for playtesters to find what
breaks.

**New in v0.4.1:** In Widescreen, Clan pages put lists beside their details. The System
menu shows the selected save slot and asks before overwriting. Shops and the Item List
give item descriptions their own space. The Shop card keeps the merchant visible and makes AP
and equipped and held quantities easier to read. The Fitting Room compares the equipment
you are trying on, changed stats, skills and the actual cost. During an auction you can see
the standings, round progress and each clan's tokens together. The token buttons follow
the same diamond as the buttons on your controller.

Panels keep their proportions when you resize the window or switch to full screen. The
Judge card waits through unit deployment, and the battle lightning effect reaches both edges.
Full list: [v0.4.1 release notes](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.1).

## Download and play (Windows 10/11, 64-bit)

> [!WARNING]
> **Widescreen mode is an early work in progress.** Many screens are still being converted, some
> menus use placeholder layouts, and some effects or panels may look wrong. If you want a polished
> game from start to finish, **play Standard (the original two screens)**. Try Widescreen if you're
> curious how it looks, and please report what you find.


**Required game version:** You need your own legally obtained North American (USA) DS
cartridge of *Final Fantasy Tactics A2: Grimoire of the Rift*. Make an unmodified `.nds` dump
from that cartridge. This is the only version we’ve tested. Setup checks the file’s SHA-256
checksum and rejects other dumps. We don’t supply ROMs or game files.
[Check your dump’s checksum](PLAYTESTING.md#1-check-your-copy-of-the-game).

1. Download **Project-Ivalice-Playtest.zip** from the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest)
   (about 145 MB) and unzip it.
2. Double-click `Setup.cmd`, pick your own game file and wait for the progress bar (about
   5-15 minutes, once). It needs about 6 GB of free space while building and about 1 GB
   afterwards. Nothing is downloaded. Setup uses all CPU cores at low priority, so your PC stays usable
   but fans may get loud.
3. Double-click **`Project Ivalice (Standard).exe`** (the original two screens; recommended) or
   `Project Ivalice (Widescreen).exe` (16:9, early work in progress; see the warning above). Setup
   creates both on your PC.

In the game window: hold **Esc** for about 1.5 seconds to quit, **F11** for full screen,
**F5 / F8** to save / load a quick state (also in the State menu), and **Settings > Controls** to
change keyboard or gamepad buttons. Your saves are kept in `%LOCALAPPDATA%\ProjectIvalice`, with
automatic backups; sessions have no time limit. Quick states are a convenience: always save in the
game too, because states don't carry over to a new version. More details are in the ZIP's `README.txt`. Building from
source instead: [PLAYTESTING.md](PLAYTESTING.md).

**Antivirus warnings:** Setup creates new, unsigned programs on your PC. Some antivirus tools
flag brand-new unsigned programs by mistake, often under a generic name like "Malware.AI".
If yours does, please open an issue with the antivirus name and the file name. Only restore
the file if you downloaded the ZIP from this page's Releases. The source of everything Setup
builds is in this repository.

## Known issues

- **Widescreen is a work in progress.** Some screens and effects still show their 4:3 origins;
  please report them (see below).
- **Widescreen shops:** opening or leaving Item Info briefly shows the wrong card for a fraction
  of a second. Fixed in the next update.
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
(2D/3D graphics, sound, timers, cartridge) is modelled by a small runtime, and every speed-up is
checked against a reference interpreter: same instruction counts, same screens, same save bytes.
For example, the battle test runs 1,769,923,743 game instructions and must match to the last one.
That proves the game logic is unchanged; it can't catch an awkward menu, a hitch or a sound
problem, which is what playtesters and real-window checks are for. Widescreen changes one thing the
game calculates (how much of the battlefield it draws), so it is checked against its own reference.

**No game data is included and no ROMs will ever be provided.** You build it from your own cartridge.
**Want to play? See [PLAYTESTING.md](PLAYTESTING.md).**

## Status

| | |
|---|---|
| Story | Played from New Game well into the campaign in one continuous developer run (23 quests, job changes, ability mastery). The ending and credits were checked only with imported late-game saves. |
| Windows x86-64 | Main platform; fully playable. |
| Linux / SteamOS | Builds natively by hand on one handheld PC and matches Windows exactly in our tests; no Linux package or player setup yet. |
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
