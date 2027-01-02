#!/usr/bin/env bash
# Project Ivalice (widescreen): one 16:9 screen with redrawn layouts, much improved and in need of testing.
# Saves and controls: ~/.local/share/project-ivalice. Add this file to Steam as a non-Steam game
# to play it from SteamOS Gaming Mode (see README-LINUX.txt).
# The text of the last session is in last-session.txt beside this file.
ROOT="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
exec python3 -B "$ROOT/game/tools/linux_launcher.py" --root "$ROOT" --version widescreen "$@"
