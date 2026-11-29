# Project Ivalice: FFTA2 as a native PC game

This is a hobby project to bring *Final Fantasy Tactics A2* to PC properly. Not an emulator: the
game's own code gets translated and compiled into a real Windows program, on your own PC, from
your own cartridge copy.

I’m an FFTA2 fan, not a developer. I’m making this port with AI coding tools (Claude Code and OpenAI Codex).

The big extra is an optional **widescreen mode**: one 16:9 screen with the battle, town and menu
layouts redrawn to fit, instead of two little DS screens side by side. You can still play the
original two-screen layout if you prefer.

It's playable from New Game well into the story, and I'm looking for playtesters to find what
breaks.

## Download and play (Windows 10/11, 64-bit)

**Required game version:** You need your own legally obtained North American (USA) Nintendo DS
cartridge of *Final Fantasy Tactics A2: Grimoire of the Rift*. Make an unmodified `.nds` dump
from that cartridge. This is the only version we’ve tested. Setup checks the file’s SHA-256
checksum and rejects other dumps. We don’t supply ROMs or game files.
[Check your dump’s checksum](PLAYTESTING.md#1-check-your-copy-of-the-game).

1. Download **Project-Ivalice-Playtest.zip** from the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest)
   (145 MB) and unzip it.
2. Run `Setup.cmd` and pick your own game file (North American release, `.nds`). It builds the
   game on your PC in about 10-30 minutes and needs about 6 GB of free disk space. Nothing is
   downloaded.
3. Run `Play Widescreen.cmd` (recommended) or `Play Standard.cmd`.

Controls, saves and how to report problems are in the ZIP's `README.txt`. Building from source
instead: [PLAYTESTING.md](PLAYTESTING.md).

## Technical summary

Project Ivalice is a static recompilation of *Final Fantasy Tactics A2: Grimoire of the Rift*
(DS). The game's own ARM9 and ARM7 machine code is translated to C ahead of time and
compiled into a native x86-64 program. There is no emulator CPU in the play loop. DS hardware
(2D/3D graphics, sound, timers, cartridge) is modelled by a small runtime, and every speed-up is
checked against a reference interpreter: same instruction counts, same screens, same save bytes.

**No game data is included and no ROMs will ever be provided.** You build it from your own cartridge.
**Want to play? See [PLAYTESTING.md](PLAYTESTING.md).**

## Status

| | |
|---|---|
| Story | Played from New Game well into the campaign (17 quests, job changes, ability mastery). Credits not reached yet. |
| Windows x86-64 | Main platform; fully playable. |
| Linux / SteamOS | Builds and runs on one handheld PC by hand; the build script is not yet tested on Linux. |
| Widescreen 16:9 | Opt-in, recommended: one screen with redrawn layouts. Still being extended. |
| Speed | Full speed in most scenes; brief slowdowns during busy enemy turns. |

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

Project Ivalice's original code is Copyright (C) 2026 Chuckdog, licensed under the GNU General
Public License v3.0 or later ([LICENSE](LICENSE)). Third-party components keep their own licences
and credits; see [docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md). The separate ndsrecomp
translator is PolyForm Noncommercial (with MIT and GPL parts) and is not part of this repository.

*Final Fantasy Tactics A2* is a trademark of Square Enix. This is an unofficial fan project and
is not affiliated with or endorsed by Square Enix or any platform holder.
