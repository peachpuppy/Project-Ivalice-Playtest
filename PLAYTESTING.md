# Playtesting Project Ivalice

Project Ivalice turns *Final Fantasy Tactics A2: Grimoire of the Rift* (DS) into a native PC
program. The game's own code is translated to C and compiled on **your** computer. It is not
an emulator, although some DS hardware (graphics, sound, timers) is still modelled by our runtime.

**This repository contains no game code, graphics, sound or text, and we will never provide
a ROM.** You build the game yourself from a copy of a cartridge you own.

## Easiest: the Windows playtest package

Extract **Project-Ivalice-Playtest.zip** into a new folder that you can write to, for example on the Desktop. Run `Setup.cmd`, select your own
supported game dump, then launch `Project Ivalice (Standard).exe` or try the experimental
`Project Ivalice (Widescreen).exe`. Setup bundles the compiler, Python and translator.
A fresh install usually takes 20 to 30 minutes on our test laptop. Your time will vary.
The ZIP's `README.txt` has the controls and save instructions.

Before updating, save normally in the game and close it. Keep your previous installation
until you've checked that your save loads. Quick states don't carry over between versions.
Only open one copy at a time. Different layouts and installations share the same regular save.
If two sessions change the same save, the first to close is
kept. The later one is stored in the `review` folder beside your save, so nothing is overwritten.
Versions before v0.4.7 don't have this protection.

The rest of this page builds from the repository instead (for developers).

## What you need

- **Your own FFTA2 cartridge (North American release)**, copied to a `.nds` file with your own
  hardware (for example a 3DS or DSi with homebrew dump tools). Please do not ask for, or post,
  ROM files in issues.
- **Windows 10 or 11, 64-bit.** Linux / SteamOS (including Steam Deck) is **not supported yet**;
  the release ZIP and Setup are Windows only (see below).
- A reasonably modern CPU (4+ cores recommended) and about 6 GB of free disk space.
- [Git](https://git-scm.com/downloads), [Python 3.8 or newer](https://www.python.org/downloads/),
  [CMake 3.20 or newer](https://cmake.org/download/) and
  [Visual Studio 2026](https://visualstudio.microsoft.com/downloads/) (Community edition is free) with the
  "Desktop development with C++" workload, which includes CMake and Ninja.

## Choose a version

| Version | What it is |
|---|---|
| **Standard** | The original two 4:3 screens side by side, unchanged. The most polished way to play. |
| Widescreen (work in progress) | One 16:9 screen with layouts redrawn for it: battles, towns, shops, menus. Some screens still rough. |
| SteamOS / Linux | Not supported yet. A developer build runs on one handheld, but there is no Linux package or Setup. Planned. |

All three use the same save format, so you can switch between them.

## 1. Check your copy of the game

Only one exact version works. In PowerShell:

```powershell
Get-FileHash "C:\path\to\your\ffta2.nds" -Algorithm SHA256
```

The result must be
`3B5D469AAE5D351DE31A89CF2BF592C98CB5B68CB4EFC30B34426A119FEE2372`. If it differs, the build
script will refuse it (other regions and modified copies are not supported yet).

## 2. Get the code

Open **Developer PowerShell for VS 2026** and run:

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
against the expected fingerprint, and compiles. It takes about 15 minutes on an 8-core PC. It stops with a clear message if anything
does not match. Nothing leaves your computer.

## 4. Play

```powershell
python tools/play.py --build ..\ivalice-build
```

Add `--version standard` for the original two-screen layout.

Controls (keyboard, or any connected gamepad):

| Key | DS button |
|---|---|
| Arrow keys | D-pad |
| Z or A | A (confirm) |
| X or B | B (back) |
| S | X |
| Y | Y |
| Q / W | L / R |
| Enter / Shift | Start / Select |
| Hold Tab | Fast-forward |
| Hold Esc (about 1.5 s) | End the session (a quick tap does nothing) |
| F11 | Full screen |

**Changing buttons:** use **Settings > Controls** in the game window's menu bar, or edit
`controls.ini` next to your saves (created on the first run); see [docs/CONTROLS.md](docs/CONTROLS.md).

**Saving:** save inside the game as you normally would, then close the window. Your save is kept
in `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin` (Linux: `~/.local/share/project-ivalice/saves/`).
The previous 20 saves are kept in `backups/` as `save-DATE-TIME.bin` (the date and time each one was
replaced). A session has no time limit; it runs until you quit. If the game, its console window or
the PC closes unexpectedly after the game said your data was saved, the next start keeps that save
and says so.

## SteamOS / Linux

The v0.4.8 game source passes all 294 of its automatic tests on native Linux in a developer environment.
The Windows ZIP does not include a Linux installer. Physical controls, touch and audible
sound on a SteamOS handheld still need testing on this version.

## Reporting problems

Open an issue and include:

- which version (widescreen, standard or SteamOS) and the commit (`git rev-parse --short HEAD`);
- what you did, what you expected, and what happened, with a screenshot if you can;
- the `stderr.log` and `process.json` from the newest `run-...` folder inside
  `ivalice-build\DevBoot\startup-...\` (the five newest sessions are kept).

Useful things to look for:

- crashes or freezes;
- wrong graphics, especially at the edges of the widescreen layout;
- sound problems;
- slowdowns, and where they happen;
- saves that do not load.

Please never attach ROMs or other game files.

## Known limits

- Only the North American version of the game is supported.
- Speed: most scenes run at full speed. Busy enemy turns in battle can still slow down briefly
  on slower CPUs.
- The widescreen layout is still being extended. Some screens (for example some cutscenes)
  still show the original framing.
