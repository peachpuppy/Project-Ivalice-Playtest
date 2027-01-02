# Playtesting Project Ivalice

Project Ivalice turns *Final Fantasy Tactics A2: Grimoire of the Rift* (DS) into a native PC
program. The game's own code is translated to C and compiled on **your** computer. It is not
an emulator, although some DS hardware (graphics, sound, timers) is still modelled by our runtime.

**This repository contains no game code, graphics, sound or text, and we will never provide
a ROM.** You build the game yourself from a copy of a cartridge you own.

I'm an FFTA2 fan learning as I go. Claude Code and OpenAI Codex write and debug much of the
code. I direct the work and playtest builds.

## Windows playtest package (v0.4.10)

You only want to play? Extract **Project-Ivalice-Playtest.zip** into a new folder of your own, for example on the
desktop, and run `Setup.cmd` (not as administrator). Select your own unmodified North American game file. Then start
`Project Ivalice (Standard).exe`, or `Project Ivalice (Widescreen).exe`.
You can move or rename the folder later.
Setup brings its own compiler, Python and translator. It takes about 4 to 6 minutes on our test laptop, plugged in;
slower PCs, and laptops on battery, can need 20 minutes or more. The ZIP's `README.txt` explains controls, saves, updates and messages.

**Updating:** save in the game and quit the old version. Save states (F5) do not load in a new version: if your newest
progress is only in one, load it in the old version (F8) and save in the game first. If the old
version stopped unexpectedly, start it once more and close it. Extract the new ZIP into a new folder beside the old
one. Keep the old folder until you have checked your progress in the new version.

Open only one copy at a time. Standard, Widescreen and all versions share the same save. If two copies change it,
the first one you close is kept as your main save and the other goes to the `review` folder beside it.
Versions before v0.4.7 don't have this protection.

If Windows or your antivirus flags a file, leave the warning in place. Don't override it.
If the release notes list a SHA-256, compare it with the ZIP's checksum. A matching checksum confirms the download
matches the release. It does not prove a file is safe. Report the product, warning and filename
without personal paths.

See [the verification summary](README.md#how-we-checked-v0410) for what we tested.
The build instructions below are for developers. ZIP users can skip to [the controls](#default-controls).

## What you need

- **An unmodified `.nds` file of your own FFTA2 cartridge (North American release).** Please do not ask for, or
  post, game files in issues.
- **Windows 10 or 11, 64-bit** for the release ZIP and the build steps below.
- A reasonably modern CPU (4+ cores recommended) and about 6 GB of free disk space.
- [Git](https://git-scm.com/downloads), [Python 3.8 or newer](https://www.python.org/downloads/),
  [CMake 3.25 or newer](https://cmake.org/download/) and
  [Visual Studio 2026](https://visualstudio.microsoft.com/downloads/) (Community edition is free) with the
  "Desktop development with C++" workload, which includes CMake and Ninja.

## Choose a version

| Version | What it is |
|---|---|
| **Standard** | The two original 4:3 screens, one above the other. The safest choice. |
| **Widescreen** | One 16:9 screen with layouts redrawn for it: battles, towns, shops, menus. Much improved, and now needs some real testing. |

Standard and Widescreen share the save you make in the game. A save state (F5) loads only in the version and layout that made it.

## 1. Check your copy of the game

Only one exact version works. In PowerShell:

```powershell
Get-FileHash "C:\path\to\your\ffta2.nds" -Algorithm SHA256
```

The result must be
`3B5D469AAE5D351DE31A89CF2BF592C98CB5B68CB4EFC30B34426A119FEE2372`. If it differs, the build
script will refuse it (other regions and modified copies are not supported yet).

## 2. Get the code

These commands fetch the public source, which may differ from a private test build. Open **Developer PowerShell for VS 2026** and run them in a fresh folder.

```powershell
git clone https://github.com/peachpuppy/Project-Ivalice-Playtest.git Project-Ivalice
git clone --recurse-submodules https://github.com/RetroPortingToolKit/ndsrecomp.git
git -C ndsrecomp checkout 54967a4e26bcd6ad46445d51bab3214decc3fd59
git -C ndsrecomp submodule update --init --recursive
```

`ndsrecomp` is the translator that turns DS machine code into C. It is a separate project with
its own licence (PolyForm Noncommercial, with MIT and GPL parts): personal, non-commercial use only.

Build the translator once:

```powershell
cmake -S ndsrecomp/recompiler -B ndsrecomp/recompiler/build-ivalice -G Ninja -DCMAKE_BUILD_TYPE=Release
powershell -ExecutionPolicy Bypass -File Project-Ivalice/tools/fix_ndsrecomp_msvc.ps1 -Repo ndsrecomp
```

The second command adds a five-line compatibility shim for Microsoft's compiler to one
translator header (a backup of the original is kept next to it), builds the translator and runs
its own tests.

## 3. Build the game

In the same Developer PowerShell window:

```powershell
cd Project-Ivalice
python tools/build_from_rom.py --rom "C:\path\to\your\ffta2.nds" --ndsrecomp ..\ndsrecomp --out ..\ivalice-build
```

The script checks your game copy, translates the game code, checks every generated file
against the expected fingerprint, and compiles. Build time depends on your PC. It stops with a clear message if anything
does not match. Nothing leaves your computer.

## 4. Play

```powershell
python tools/play.py --build ..\ivalice-build
```

Add `--version standard` for the original two-screen layout.

### Default controls

| Key | Gamepad | What it does |
|---|---|---|
| Arrow keys | D-pad, left stick | D-pad |
| Z or A | South (Cross / Xbox A) | A (confirm) |
| X or B | East (Circle / Xbox B) | B (back) |
| S | North (Triangle / Xbox Y) | X |
| Y | West (Square / Xbox X) | Y |
| Q / W | L1 / R1 | L / R |
| Enter / Shift | Start / Select | Start / Select |
| Hold Tab | Hold R2 / RT | Fast-forward, up to 3x. If you give R2 to a DS button, only Tab does it. |
| F5 / F8 | | Save / load a save state. Windows also has a State menu. |
| Hold Esc (about 1.5 s) | | Quit (a quick tap does nothing) |
| J | L3 (left stick click) | Widescreen: Clan page on the maps, the Judge's panel in battle |
| I | R3 (right stick click) | Widescreen: both original screens side by side |
| F11 | | Widescreen: full screen |

**Changing buttons:** On Windows, use **Settings > Controls** in the game window's menu bar, or edit
`%LOCALAPPDATA%\ProjectIvalice\controls.ini` (created on the first run); see [docs/CONTROLS.md](docs/CONTROLS.md).

**Saving:** save inside the game as you normally would, then close the window. Your save is kept
in `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin` (Linux: `~/.local/share/project-ivalice/saves/`).
The 20 saves before it are kept in `backups/` as `save-DATE-TIME.bin` (the date and time each one was
replaced). A session has no time limit. If the game stops unexpectedly, start it again from the same folder: it
brings back what you had saved in the game. A save that was not finished may be lost.

## SteamOS / Linux

Download **project-ivalice-linux.tar.gz** from the
[latest release](https://github.com/peachpuppy/Project-Ivalice-Playtest/releases/latest). On SteamOS, in Desktop Mode,
right-click it and choose Extract > Extract here. Open the folder, double-click **Project Ivalice Setup** and choose
Launch. The first time, Setup asks before it downloads a compiler (about 250 MB). The README in the folder explains
the rest, also for other x86-64 distributions.

It was tested automatically on one Legion Go S. I've played earlier versions there now and then, and buttons, touch screen, sound and the
start from Steam were fine. No other handheld was tried.

## Reporting problems

Open a [GitHub issue](https://github.com/peachpuppy/Project-Ivalice-Playtest/issues) with the release
version, operating system, layout, steps to reproduce, expected result and what happened.
If you built from source, include the commit. A cropped screenshot or the exact error message helps.

**Do not upload full logs, saves, ROMs or other game files.** Logs can expose account names and
folder paths. If asked, share only the relevant lines and replace personal details with `...`.
Report security issues privately using [SECURITY.md](.github/SECURITY.md).

Useful things to look for:

- crashes or freezes;
- wrong graphics, especially at the edges of the widescreen layout;
- sound problems;
- slowdowns, and where they happen;
- saves that do not load.

## Known limits

- Only the North American version of the game is supported.
- No wireless or online features yet: **Trade** on the title menu doesn't work. Please don't choose it.
- No bonus for having *Final Fantasy Tactics Advance* in the DS's GBA slot: that slot is always empty here.
- Speed: most scenes run at full speed. Busy enemy turns in battle can still slow down briefly
  on slower CPUs.
- The widescreen layout is still being extended. Some screens (for example some cutscenes)
  still show the original framing.
