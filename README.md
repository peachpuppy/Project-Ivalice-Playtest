# Project Ivalice: FFTA2 as a native PC game

Project Ivalice turns your own copy of *Final Fantasy Tactics A2* into a native Windows game.
Setup translates and compiles the game on your PC.

I'm an FFTA2 fan learning as I go. Claude Code and OpenAI Codex write and debug much of the
code. I direct the work and playtest builds.

**Standard** keeps the two original screens side by side. I recommend it for a full playthrough.
**Widescreen** combines battles, towns and menus into one 16:9 view. It's still experimental.

**New in v0.4.9** — Loading a widescreen save state restores more of the picture. This includes
Shop item details, Bazaar recipe names, the Clan Territory background and the strip on the maps.
The Unit Menu and Equipment Help also keep their layout when you load a new state.

When you hold both Tab and an unassigned right trigger, fast-forward now continues until you release both. The Optimize prompt stops accepting taps once you answer, even while it is closing.

If the launcher cannot check a pending save, it keeps the recovery record for another attempt. After a crash, reopen the same installation before switching versions. The launcher checks for completed saves from that installation. An interrupted write may be lost. Check the `review` and `backups` folders for other progress.

Setup now stops if it finds a build or setup files from an earlier attempt. Extract the ZIP into a fresh folder and keep the old one until you've checked your save.

[Previous v0.4.8 release notes](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.8) | [v0.4.7, the large Widescreen update](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/tag/v0.4.7)

## Download and play (Windows 10/11, 64-bit)

> [!IMPORTANT]
> **Before switching or uninstalling**, reopen the old installation after an unexpected close.
> Let it check for completed saves and verify your progress before saving.
> If your latest progress is in an F5 state, load it in the old version and layout first.
> Save in the game and quit. For an update, extract the new ZIP into a fresh folder.
> Keep the old installation until you've checked your save. Don't rely on F5 states
> across versions. Saving a new state in another installation or layout on this Windows account
> overwrites the shared state slot. Open only one copy of the game at a time, even across versions
> or layouts. Since v0.4.7 the launcher checks for conflicting progress. Older versions
> can overwrite newer progress.

**Required game version:** You need your own legally obtained North American (USA) DS
cartridge of *Final Fantasy Tactics A2: Grimoire of the Rift*. Make an unmodified `.nds` dump
from that cartridge. This is the only version we’ve tested. Setup checks the file’s SHA-256
checksum and rejects other dumps. We don’t supply ROMs or game files.
[Check your dump’s checksum](PLAYTESTING.md#1-check-your-copy-of-the-game).

1. Use your supplied **Project-Ivalice-Playtest.zip** or check the
   [latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest)
   for public builds. Check the version before extracting the ZIP into a new folder.
2. Double-click `Setup.cmd` and pick your game file. Allow about half an hour for a fresh
   Windows install. Slower PCs may need longer. Allow about 6 GB of
   free space during setup and 1 GB afterwards. Setup runs locally and downloads nothing.
3. Double-click **`Project Ivalice (Standard).exe`** (the original two screens; recommended) or
   `Project Ivalice (Widescreen).exe` (16:9, early work in progress; see Known issues below). Setup
   creates both on your PC.

In the game window: hold **Esc** for about 1.5 seconds to quit, **F11** for full screen,
**F5 / F8** to save / load a quick state (also in the State menu), and **Settings > Controls** to
change keyboard or gamepad buttons. Your regular save is `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin`.
The launcher keeps up to 20 previous saves in the adjacent `backups` folder. Sessions have no time limit.
See the ZIP's `README.txt` for controls and [PLAYTESTING.md](PLAYTESTING.md) for source builds.

**If the disk fills up or a folder cannot be written**, fix the storage problem first.
If Setup stopped, extract a fresh copy and retry there. If the game could not save,
keep the affected installation and reopen it to check for recoverable progress.

**Antivirus warnings**

If Windows or your antivirus flags a file, leave the warning in place. Don't override it.
If the release notes list a SHA-256, compare it with the ZIP's checksum. A matching checksum confirms the download
matches the release. It does not prove a file is safe. Report the product, warning and filename
without personal paths.

## Known issues

- After loading Equipment Help, the selection crystal can pause or disappear for a frame or two.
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

## How we checked v0.4.9

Fresh Setup took about 22 minutes on our Windows laptop. A separate
offline Linux test took about 14 minutes on a Legion Go S with the
compiler tools already available. Your time will vary.

On a Windows laptop and a Legion Go S, we compared recorded play before
and after loading a state. We checked both original screens, the final save
and the instruction count. We also checked the picture you see in Widescreen.
That last check caught a duplicate portrait that the original screens missed.

We tested loading regular saves from v0.4.8 and continuing from an in-game
Quick Save on earlier development builds. A Widescreen battle banner looked
different for 66 frames after Continue. The save and instruction count still
matched. Separate launcher tests used simulated saves to check recovery
after an interruption, restoring an older backup and saving twice.

These checks cover specific routes. A full unassisted playthrough, physical
controller testing and listening checks on this version are still open.

**No game data is included and no ROMs will ever be provided.** You build it from your own cartridge.
**Want to play? See [PLAYTESTING.md](PLAYTESTING.md).**

## Status

| | |
|---|---|
| Story | An earlier developer run went from New Game through the credits and reloaded a Game Complete save after restarting. Some battles used test assists. A full unassisted run on v0.4.9 is unverified. |
| Windows x86-64 | The downloadable playtest targets Windows 10 and 11. |
| Linux / SteamOS | We tested a separate Linux build on a Legion Go S. This ZIP includes Windows Setup only. Handheld controls, touch and audio still need testing on this version. |
| Widescreen 16:9 | Opt-in, work in progress: one screen with redrawn layouts for battles, towns, shops and most menus. Some screens still rough. |
| Speed | An earlier laptop test reached about 60 fps in a busy battle; brief slowdowns possible in busy enemy turns on slower PCs. |

## How it works (short version)

1. `tools/build_from_rom.py` checks your ROM, then cuts the code ranges listed in
   `release/recipe-966/` out of it.
2. The pinned [ndsrecomp](https://github.com/RetroPortingToolKit/ndsrecomp) translator
   (commit 54967a4) turns those ranges into C. Hot loops are stitched into larger native
   blocks by `tools/prepare_region_blocks.py`.
3. The Windows ZIP uses its bundled compiler to build the game and runtime. The developer build uses CMake.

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
