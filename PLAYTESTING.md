# Playtesting Project Ivalice

Project Ivalice turns *Final Fantasy Tactics A2: Grimoire of the Rift* (DS) into a native PC
program. The game's own code is translated to C and compiled on **your** computer. It is not
an emulator, although some DS hardware (graphics, sound, timers) is still modelled by our runtime.

**This repository contains no game code, graphics, sound or text, and we will never provide
a ROM.** You build the game yourself from a copy of a cartridge you own.

I'm an FFTA2 fan learning as I go. Claude Code and OpenAI Codex write and debug much of the
code. I direct the work and playtest builds.

## Windows playtest package (v0.4.9)

**Before switching versions or uninstalling**, reopen the old installation after an unexpected close.
Let it check for completed saves and verify your progress before saving. If your latest
progress is in an F5 state, load it in the old version and layout. Save in the game and
quit. When updating, keep the old installation until your progress loads in the new one.
Quick states depend on the build and layout. Installations sharing the same user data
share one slot. Saving a new state (F5 by default) replaces the old one across layouts.

Extract **Project-Ivalice-Playtest.zip** into a new folder that you can write to, for example on the Desktop. Run `Setup.cmd`, select your own
legally dumped, unmodified North American game file, then launch `Project Ivalice (Standard).exe` or try the experimental
`Project Ivalice (Widescreen).exe`. Setup bundles the compiler, Python and translator.
Allow about half an hour for a fresh Windows install. Slower PCs may need longer.
The ZIP's `README.txt` has the controls and save instructions.

Only open one copy at a time. Different layouts and installations share the same regular save.
If another session changes your main save, check the `review` folder beside it for
conflicting progress. An interrupted write may be lost.
Versions before v0.4.7 don't have this protection.

If Windows or your antivirus flags a file, leave the warning in place. Don't override it.
If the release notes list a SHA-256, compare it with the ZIP's checksum. A matching checksum confirms the download
matches the release. It does not prove a file is safe. Report the product, warning and filename
without personal paths.

See [the verification summary](README.md#how-we-checked-v049) for what we tested.
The build instructions below are for developers. ZIP users can skip to [controls and saves](#4-play).

## What you need

- **Your own FFTA2 cartridge (North American release)**, copied to a `.nds` file with your own
  hardware (for example a 3DS or DSi with homebrew dump tools). Please do not ask for, or post,
  ROM files in issues.
- **Windows 10 or 11, 64-bit.** Linux / SteamOS (including Steam Deck) is **not supported yet**;
  the release ZIP and Setup are Windows only (see below).
- A reasonably modern CPU (4+ cores recommended) and about 6 GB of free disk space.
- [Git](https://git-scm.com/downloads), [Python 3.8 or newer](https://www.python.org/downloads/),
  [CMake 3.25 or newer](https://cmake.org/download/) and
  [Visual Studio 2026](https://visualstudio.microsoft.com/downloads/) (Community edition is free) with the
  "Desktop development with C++" workload, which includes CMake and Ninja.

## Choose a version

| Version | What it is |
|---|---|
| **Standard** | The original two 4:3 screens side by side, unchanged. The most polished way to play. |
| Widescreen (work in progress) | One 16:9 screen with layouts redrawn for it: battles, towns, shops, menus. Some screens still rough. |
| SteamOS / Linux | A private installer has been tested on SteamOS. The Windows ZIP contains no Linux installer. |

Standard and Widescreen share your regular save on the same Windows account. F5 states are specific to the build and layout.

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

Default controls (keyboard or supported gamepad)

| Key | DS button |
|---|---|
| Arrow keys | D-pad |
| Z or A | A (confirm) |
| X or B | B (back) |
| S | X |
| Y | Y |
| Q / W | L / R |
| Enter / Shift | Start / Select |
| Hold Tab or R2 / RT | Fast-forward unless the trigger is assigned to a DS button. Tab always works. |
| I or R3 | Show both DS screens in Widescreen |
| J or L3 | Show the battle objective or area map clan page in Widescreen |
| F5 / F8 | Save / load a quick state (default keyboard shortcuts) |
| Hold Esc (about 1.5 s) | End the session (a quick tap does nothing) |
| F11 | Full screen |

**Changing buttons:** use **Settings > Controls** in the game window's menu bar, or edit
`%LOCALAPPDATA%\ProjectIvalice\controls.ini` (created on the first run); see [docs/CONTROLS.md](docs/CONTROLS.md).

**Saving:** save inside the game as you normally would, then close the window. Your save is kept
in `%LOCALAPPDATA%\ProjectIvalice\saves\current.bin` (Linux: `~/.local/share/project-ivalice/saves/`).
Up to 20 previous saves are kept in `backups/` as `save-DATE-TIME.bin` (the date and time each one was
replaced). A session has no time limit; it runs until you quit. After an unexpected close, reopen the
same installation so the launcher can check for completed saves. Keep that folder until
you have loaded your progress in the game. An unfinished save may be lost.
If a storage error interrupted play, fix the problem and restart the same installation.
If it interrupted Setup, fix the problem and retry in a fresh extraction.

## SteamOS / Linux

Use Up and Down to read long Linux launcher warnings.
An earlier test build on a Legion Go S loaded both a regular v0.4.8 save and an in-battle
Quick Save in offscreen replays. In the Quick Save replay, a Widescreen banner
differed for 66 lower-screen frames. Standard matched v0.4.8 after loading that Quick Save.
The Windows ZIP does not include a Linux installer. Physical controls, touch and audible
sound on a SteamOS handheld still need testing on this version.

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

- The selection crystal can pause or disappear briefly after loading Equipment Help in Widescreen.
- Only the North American version of the game is supported.
- Speed: most scenes run at full speed. Busy enemy turns in battle can still slow down briefly
  on slower CPUs.
- The widescreen layout is still being extended. Some screens (for example some cutscenes)
  still show the original framing.
