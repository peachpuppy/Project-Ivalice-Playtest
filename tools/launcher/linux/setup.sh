#!/usr/bin/env bash
# Project Ivalice playtest setup for Linux / SteamOS (x86-64): builds the game on THIS computer
# from YOUR OWN copy of the game. The Linux twin of the Windows Setup.cmd.
#
#   ./setup.sh                    asks for your .nds file (a file picker if one is available)
#   ./setup.sh /path/to/game.nds  uses that file
#   ./setup.sh --yes ...          answers "yes" to the one download question (see below)
#   ./setup.sh --check            checks the installation requirements without choosing a game file
#   ./setup.sh --offline ...      forbids downloads, even with --yes
#   ./setup.sh --window           the same with windows; "Project Ivalice Setup.desktop" starts it
#
# Which compiler is used:
#   1. This computer's own tools, when all of these are installed: a C/C++ compiler (cc, c++),
#      CMake 3.25 or newer, Python 3.8 or newer and the SDL2 development files
#      (Ubuntu/Debian: sudo apt install build-essential cmake python3 libsdl2-dev;
#       Fedora: sudo dnf install gcc-c++ cmake python3 SDL2-devel;
#       Arch: sudo pacman -S base-devel cmake python sdl2).
#   2. Otherwise (SteamOS, where nothing can be installed on the system): a container with
#      podman, which SteamOS already includes. The first time, it downloads a public Ubuntu 24.04
#      image plus its compiler packages (about 250 MB, 1.6 GB on the disk) and keeps them as the podman image
#      localhost/project-ivalice-build:ubuntu-24.04 (remove it later with:
#      podman rmi localhost/project-ivalice-build:ubuntu-24.04). Setup asks before downloading.
#      Your game file never leaves this computer and the build itself runs with networking off.
#      IVALICE_BUILD_IMAGE=<image> uses an image you already have (needs gcc, g++, cmake,
#      python3 and libsdl2-dev); IVALICE_SETUP_HOST=1 / IVALICE_SETUP_CONTAINER=1 force a route.
#
# Your saves and controls live in ~/.local/share/project-ivalice, never in this folder.
# Compiled files are kept in ~/.cache/project-ivalice/setup (about 3.5 GB), so the next version's setup
# only recompiles what changed. Only clear the cache when no installation is running.
# Allow about 10 GB free during setup. IVALICE_SETUP_CACHE=off turns the cache off.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME="$ROOT/game"; BUILD="$ROOT/build"; LOG="$ROOT/setup-log.txt"; TOOLS="$ROOT/tools"
EXPECTED=3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372
IMAGE="${IVALICE_BUILD_IMAGE:-localhost/project-ivalice-build:ubuntu-24.04}"
RELEASE="$(head -n 1 "$ROOT/VERSION.txt" 2>/dev/null || echo 'Project Ivalice')"
if [ "${1:-}" = --window ]; then
    WINDOWS="$GAME/tools/launcher/linux/setup_window.py"
    if [ -f "$WINDOWS" ] && python3 -B -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null; then
        exec python3 -B "$WINDOWS" --root "$ROOT"
    fi
    PROBLEM="Setup cannot start. It needs Python 3.8 or newer and the complete Linux archive, extracted into one folder."
    zenity --error --title="$RELEASE - Setup" --text="$PROBLEM" 2>/dev/null \
        || kdialog --title "$RELEASE - Setup" --error "$PROBLEM" 2>/dev/null || echo "$PROBLEM"
    exit 7
fi
YES=0; ROM=""; CHECK=0; OFFLINE=0
for arg in "$@"; do
    case "$arg" in
        --yes|-y) YES=1 ;;
        --check) CHECK=1 ;;
        --offline) OFFLINE=1 ;;
        -h|--help) sed -n '2,/^set -/ { /^#/p; }' "$0"; exit 0 ;;
        -*) echo "Unknown option: $arg. Run ./setup.sh --help."; exit 1 ;;
        *) [ -z "$ROM" ] || { echo "Choose only one game file."; exit 1; }; ROM="$arg" ;;
    esac
done
say() { printf '%s\n' "$*"; }
finish() { say ""; say "$1"; exit "$2"; }
warn_if_low_space() {
    # The install drive estimate includes the cache. Only check a second
    # drive when Setup actually selected a cache folder there.
    local free_kib install_device cache_device recommended_kib=$((10000000000 / 1024))
    if [[ -n "${2:-}" ]]; then
        install_device="$(stat -Lc %d -- "$2" 2>/dev/null)" || return 0
        cache_device="$(stat -Lc %d -- "$1" 2>/dev/null)" || return 0
        [[ "$install_device" != "$cache_device" ]] || return 0
        recommended_kib=$((4000000000 / 1024))
    fi
    free_kib="$(LC_ALL=C df -Pk -- "$1" 2>/dev/null | awk 'NR == 2 {print $4}')" || return 0
    if [[ "$free_kib" =~ ^[0-9]+$ ]] && (( 10#$free_kib < recommended_kib )); then
        if [[ -n "${2:-}" ]]; then
            say "Space warning: the separate build cache drive has less than 4 GB free."
            say "The cache can use about 3.5 GB. To skip it, set IVALICE_SETUP_CACHE=off before starting Setup."
        else
            say "Space warning: this drive has less than 10 GB free. A first install may need about 10 GB."
        fi
        say "Setup can continue. Updates that reuse compiled files may need less space."
    fi
}
# Why the build stopped, and what the player can do. why_stopped LOG BUILD CACHE CODE
why_stopped() {
    local log="$1" compile reason folder="$3" code="${4:-1}"
    compile="$(cat "$2"/DevBoot/startup-*/native-build-*/configure.log "$2"/DevBoot/startup-*/native-build-*/build.log 2>/dev/null || true)"
    if grep -qs 'No space left on device' "$log" || grep -q 'No space left on device' <<<"$compile"; then
        say "Reason: the disk is full."
        say "What to do: allow about 10 GB free, extract a fresh copy and run setup.sh again."
        return
    fi
    if grep -qs '^another setup is using ' "$log"; then
        say "Another installation is using the setup cache. Leave the cache in place."
        say "Wait for that installation to finish, then run setup.sh in a freshly extracted folder."
        return
    fi
    # Ended by a signal: the build itself (128 + HUP, INT, KILL or TERM), or one compiler, which then reports it.
    if [[ "$code" =~ ^(129|130|137|143)$ ]] || grep -qE '(Killed|Terminated) signal terminated program' <<<"$compile"; then
        say "Reason: the build was stopped from outside. Often the computer had too little free memory."
        say "What to do: close games and other large programs, extract a fresh copy and run setup.sh again."
        if [ -n "$folder" ] && [ -e "$folder/work/BUILD_IN_PROGRESS" ]; then # build_from_rom.py empties it then
            say "It then compiles everything again (15-30 minutes)."
        elif [ -n "$folder" ] && [ -f "$folder/IVALICE_SETUP_CACHE" ] && [ -d "$folder/work/build" ]; then
            say "Files that are already compiled are kept, so it goes on from there."
        fi
        return
    fi
    # Use the files to identify the stage even if CMake speaks another language.
    local config
    for config in "$2"/DevBoot/startup-*/native-build-*/configure.log; do
        [[ -f "$config" && ! -e "${config%/*}/build.log" ]] || continue
        say "Reason: Setup stopped before compilation. See configure.log under build/DevBoot/startup-*/native-build-01."
        if grep -q 'Cannot find source file:' <<<"$compile"; then
            say "A source file is missing. Extract the complete package into a fresh folder and run setup.sh again."
            say "If this repeats, report the missing file name without sharing personal paths."
        else
            say "Check the first error there or in setup-log.txt before retrying in a fresh folder."
        fi
        return
    done
    reason="$(grep -E '^[A-Za-z]*(Error|Exception): ' "$log" 2>/dev/null | tail -n 1 | sed -E 's/^[A-Za-z]+: //' || true)"
    [ -n "$reason" ] || reason="$(grep -m 1 -E 'error: |CMake Error|Killed|undefined reference' <<<"$compile" || true)"
    [ -n "$reason" ] || reason="$(grep -v '^[[:space:]]*$' "$log" 2>/dev/null | tail -n 1 || true)"
    say "Reason: ${reason:-not known}"
    if [[ "$reason" == *"run Setup again"* ]]; then
        say "The next setup needs a freshly extracted copy."
    elif [ -n "$folder" ] && [ -f "$folder/IVALICE_SETUP_CACHE" ]; then # only ever name a folder Setup made
        say "What to do: extract a fresh copy and run setup.sh again. If it stops at the same point, delete the folder"
        say "  $folder"
        say "first. It only holds compiled files, not your game or saves; the next setup then takes 15-30 minutes."
    else
        say "What to do: extract a fresh copy and run setup.sh again."
    fi
}

say "$RELEASE - Setup (Linux)"
say "Builds the game on this computer from your own copy. Uses all CPU cores at low priority:"
say "the computer stays usable, but fans may get loud. Please keep this window open."
say ""
[ "$(uname -s)" = Linux ] && [ "$(uname -m)" = x86_64 ] || finish "This package requires 64-bit x86 Linux." 7
# With sudo the game would belong to root, and a normal start could not write into its folder.
if [ "$(id -u)" = 0 ] && [ "${SUDO_UID:-0}" != 0 ]; then finish "Please run ./setup.sh without sudo. Nothing was changed." 7; fi
python3 -B -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null || finish "Python 3.8 or newer is required to play." 7
python3 -B -c 'import ctypes; ctypes.CDLL("libSDL2-2.0.so.0")' 2>/dev/null || finish "SDL2 runtime missing. Install SDL2 before building." 7
for file in game/tools/build_from_rom.py game/tools/play.py tools/Containerfile tools/ndsrecomp/IVALICE_UPSTREAM_FILES.json play-standard.sh play-widescreen.sh; do
    [ -f "$ROOT/$file" ] || finish "Missing $file. Extract the complete Linux archive." 7
done
[ -x "$TOOLS/ndsrecomp/recompiler/build-ivalice/nds_recompile" ] || finish "Translator missing or not executable. Extract on an executable Linux filesystem." 7
[ -w "$ROOT" ] || finish "Extract into a writable folder in your home directory." 7
warn_if_low_space "$ROOT"
if [ -e "$BUILD" ] || [ -L "$BUILD" ]; then
    finish "This folder already has a build. Keep it and extract the archive into a fresh folder before installing." 6
fi
if [ "${IVALICE_SETUP_CONTAINER:-0}" = 1 ] && [ "${IVALICE_SETUP_HOST:-0}" = 1 ]; then
    finish "Select only one compiler route." 4
fi

# ---------- 1. the game file ----------
if [ -z "$ROM" ] && [ "$CHECK" = 0 ]; then
    if { [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; } && command -v zenity >/dev/null 2>&1; then
        ROM="$(zenity --file-selection --title='Select your own FFTA2 game file (North American release, .nds)' \
               --file-filter='DS game files (*.nds) | *.nds *.NDS' 2>/dev/null || true)"
    elif { [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; } && command -v kdialog >/dev/null 2>&1; then
        ROM="$(kdialog --title 'Select your own FFTA2 game file (North American release, .nds)' \
               --getopenfilename "$HOME" '*.nds *.NDS|DS game files' 2>/dev/null || true)"
    else
        read -r -p "Path to your own FFTA2 game file (.nds, North American release): " ROM || true
    fi
fi
if [ -n "$ROM" ] || [ "$CHECK" = 0 ]; then
    [ -n "$ROM" ] || finish "No file selected. Nothing was changed." 1
    [ -f "$ROM" ] && [ -r "$ROM" ] || finish "Choose a readable game file." 1
    ROM="$(realpath -- "$ROM")"
    say "Checking your game file..."
    HASH="$(sha256sum < "$ROM" | cut -d' ' -f1)"
    [ "$HASH" = "$EXPECTED" ] || finish "This file is not the supported version (North American release, unmodified). Other regions, patched or trimmed copies are not supported yet. Nothing was changed." 2
fi

# ---------- 2. the compiler ----------
host_tools() {
    command -v cc >/dev/null && command -v c++ >/dev/null && command -v cmake >/dev/null && command -v make >/dev/null || return 1
    local v; v="$(cmake --version | head -n 1)"
    [[ "$v" =~ ^cmake\ version\ ([0-9]+)\.([0-9]+) ]] || return 1
    (( BASH_REMATCH[1] > 3 || (BASH_REMATCH[1] == 3 && BASH_REMATCH[2] >= 25) )) || return 1
    { command -v pkg-config >/dev/null && pkg-config --exists sdl2; } || command -v sdl2-config >/dev/null || return 1
}
ROUTE=""
if [ "${IVALICE_SETUP_CONTAINER:-0}" != 1 ] && host_tools; then
    ROUTE=host
elif [ "${IVALICE_SETUP_HOST:-0}" = 1 ]; then
    finish "Host build requested. Check cc, c++, make, CMake 3.25+ and SDL2 development files." 4
elif command -v podman >/dev/null 2>&1; then
    ROUTE=container
else
    finish "No compiler found. Install a C/C++ compiler, CMake 3.25+, Python 3 and the SDL2 development files (see the top of setup.sh), or podman, then run setup.sh again. Nothing was changed." 4
fi
half_made() { # containers of image builds that did not finish; podman keeps them without showing them
    podman ps -a --external --format '{{.ID}} {{.Image}} {{.Status}}' 2>/dev/null \
        | awk '$2 == "docker.io/library/ubuntu:24.04" && $3 == "Storage" {print $1}' || true
}
stop_image_build() { # remove what this stopped build left on the disk, and only that
    local id
    for id in $(half_made); do
        grep -qx "$id" <<<"$EARLIER" || podman rm --force "$id" >/dev/null 2>&1 || true
    done
}
if [ "$ROUTE" = container ] && ! podman image exists "$IMAGE"; then
    [ "$OFFLINE" = 0 ] && [ "$CHECK" = 0 ] || finish "No local compiler image $IMAGE. No download attempted." 4
    [ -z "${IVALICE_BUILD_IMAGE:-}" ] || finish "The image $IMAGE (IVALICE_BUILD_IMAGE) was not found in podman. Nothing was changed." 4
    say ""
    say "This computer has no compiler of its own (normal on SteamOS). Setup can download a public"
    say "Ubuntu 24.04 image and its compiler packages (about 250 MB, once; 1.6 GB on the disk) into podman as"
    say "$IMAGE. Only that is downloaded; your game file stays here."
    if [ "$YES" != 1 ]; then
        read -r -p "Download it now? [y/N] " answer || answer=""
        case "$answer" in y|Y|yes|YES) ;; *) finish "Nothing was downloaded or changed." 4 ;; esac
    fi
    say "Downloading and preparing the compiler image (a few minutes)..."
    EARLIER="$(half_made)"
    trap 'trap "" INT TERM; stop_image_build; finish "Setup was stopped. Nothing was changed." 8' INT TERM
    podman build --pull=missing -t "$IMAGE" -f "$TOOLS/Containerfile" "$TOOLS" >"$ROOT/setup-image-log.txt" 2>&1 \
        || finish "Preparing the compiler image failed; details are in setup-image-log.txt. Nothing else was changed." 4
    trap - INT TERM
fi
say "Compiler: $( [ "$ROUTE" = host ] && echo "this computer's own tools" || echo "podman image $IMAGE")"
[ "$CHECK" = 0 ] || finish "Requirements found. No build or download started." 0

# ---------- 3. translate and compile (the long part) ----------
# A second setup must never replace a running or previously installed build.
mkdir -- "$BUILD" || finish "Cannot reserve the build folder. Extract into a fresh location." 6
# Every CPU thread, but at most one job per 1.5 GB of memory.
CPUS="$(nproc)"; MEM_GB="$(awk '/MemTotal/ {printf "%d", $2/1048576}' /proc/meminfo)"
JOBS="$(python3 -c "print(max(1, min($CPUS, int($MEM_GB / 1.5))))" 2>/dev/null || echo "$CPUS")"
INPUT="$ROM"
if [ "$ROUTE" = container ]; then INPUT=/tmp/player-input.nds; fi
ARGS=(-B "$GAME/tools/build_from_rom.py" --rom "$INPUT" --ndsrecomp "$TOOLS/ndsrecomp" --jobs "$JOBS" --out "$BUILD")
CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/project-ivalice/setup"
if [ "${IVALICE_SETUP_CACHE:-on}" != off ] && grep -q -- '--cache' "$GAME/tools/build_from_rom.py" && mkdir -p "$CACHE" 2>/dev/null; then
    ARGS+=(--cache "$CACHE")
    warn_if_low_space "$CACHE" "$ROOT"
else
    CACHE=""
fi
CACHEVOL=(); [ -n "$CACHE" ] && CACHEVOL=(--volume "$CACHE:$CACHE:rw")
STARTED=$(date +%s)
say "Translating and compiling the game (first time about 15-30 minutes on a handheld, an update 1-2 minutes)..."
CONTAINER="project-ivalice-setup-$$"
set +e
if [ "$ROUTE" = host ]; then
    nice -n 10 python3 "${ARGS[@]}" >"$LOG" 2>&1 &
else
    nice -n 10 podman run --rm --name "$CONTAINER" --pull=never --network=none --userns=keep-id --security-opt label=disable \
        --volume "$GAME:$GAME:ro" --volume "$TOOLS:$TOOLS:ro" --volume "$BUILD:$BUILD:rw" \
        --volume "$ROM:/tmp/player-input.nds:ro" --workdir "$ROOT" -e IVALICE_JOBS="$JOBS" "${CACHEVOL[@]}" \
        $( [ -e /etc/localtime ] && echo "--volume /etc/localtime:/etc/localtime:ro" ) \
        "$IMAGE" python3 "${ARGS[@]}" >"$LOG" 2>&1 &
fi
BUILDER=$!
stop_builder() { # nothing may stay behind when Setup is stopped
    local second
    kill "$BUILDER" 2>/dev/null
    for ((second=0; second<8; second++)); do
        kill -0 "$BUILDER" 2>/dev/null || return 0
        sleep 1
    done
    # Before the compilers start, the first program in the container does not react to the signal above.
    [ "$ROUTE" = host ] || podman kill "$CONTAINER" >/dev/null 2>&1
    kill -KILL "$BUILDER" 2>/dev/null
    # That program would have removed the container. Without this line it sometimes stayed in podman's list.
    [ "$ROUTE" = host ] || podman rm --force "$CONTAINER" >/dev/null 2>&1
}
# CMake can print 100% while compilers are still running. Report the step and elapsed time instead.
trap 'trap "" INT TERM; stop_builder; finish "Setup was stopped. Extract a fresh copy before trying again." 8' INT TERM
SHOWN=""; CACHE_SAID=0; LAST=$(date +%s)
cache_line() { # what happened to the compiled files of earlier setups: one plain sentence, once
    [ "$CACHE_SAID" = 0 ] || return 0
    case "$(grep -m 1 -E 'setup cache: (starting|reusing)' "$LOG" 2>/dev/null || true)" in
        *starting*) say "  The compiled files of an earlier setup cannot be used, so everything is compiled again (about 15-30 minutes)."; CACHE_SAID=1 ;;
        *reusing*) say "  Reusing compiled files from an earlier setup ($CACHE)."; CACHE_SAID=1 ;;
    esac
}
# Keep the 20-second reporting interval, but finish promptly on success or failure.
wait_for_progress() {
    local tick
    for ((tick=0; tick<20; tick++)); do
        kill -0 "$BUILDER" 2>/dev/null || return 0
        sleep 1
    done
}
while kill -0 "$BUILDER" 2>/dev/null; do
    cache_line
    # Match the start of build_from_rom.py's timestamped messages, not words in a folder name.
    STEP="$(grep -E '^[0-9]{2}:[0-9]{2}:[0-9]{2} (translated [0-9]+/[0-9]+ banks|package ready|compiling |built )' \
        "$LOG" 2>/dev/null | tail -n 1 | cut -d' ' -f2-)"
    NOW="$STEP"
    if [[ "$STEP" == "built "* ]]; then
        # The executable is ready, but the builder still prepares optional files.
        NOW="Finishing setup."
    elif [[ "$STEP" == compiling* ]]; then
        NOW="Compiling the game. Some files take several minutes."
        if grep -qE 'Linking (C|CXX) executable (.*/)?ivalice_dev_boot$' \
            "$BUILD"/DevBoot/startup-*/native-build-*/build.log 2>/dev/null; then
            NOW="Linking the game."
        fi
    fi
    MIN=$(( ($(date +%s) - STARTED) / 60 ))
    if [ -n "$NOW" ] && [ "$NOW" != "$SHOWN" ]; then
        say "  $MIN min: $NOW"; SHOWN="$NOW"; LAST=$(date +%s)
    elif [ $(( $(date +%s) - LAST )) -ge 60 ]; then
        say "  $MIN min: Still working. Please keep this window open."
        LAST=$(date +%s)
    fi
    wait_for_progress
done
wait "$BUILDER"; CODE=$?
trap - INT TERM
set -e
MINUTES=$(( ($(date +%s) - STARTED + 30) / 60 )) # rounded: an update can take less than a minute
cache_line
if [ "$CODE" != 0 ]; then
    say ""; why_stopped "$LOG" "$BUILD" "$CACHE" "$CODE"
    finish "Setup stopped (code $CODE) after $MINUTES min. Details are in setup-log.txt (see \"Reporting problems\" in README-LINUX.txt)." 3
fi

# ---------- 4. clean up what only the build needed ----------
say "Cleaning up build files..."
EXE="$(find "$BUILD/DevBoot" -path '*/native-build-*/ivalice_dev_boot' -type f | head -n 1)"
[ -n "$EXE" ] || finish "The build finished but the game program was not found. Details are in setup-log.txt." 5
PACKAGE="$(dirname "$(dirname "$EXE")")"
for d in "$BUILD"/DevBoot/startup-*; do [ "$d" = "$PACKAGE" ] || rm -rf -- "$d"; done
rm -rf -- "$BUILD"/DevBoot/incremental-native-*
find "$PACKAGE" -maxdepth 1 -type f \( -name '*.c' -o -name '*.h' -o -name '*.inc' \) -delete
chmod +x "$ROOT/play-widescreen.sh" "$ROOT/play-standard.sh" 2>/dev/null || true
finish "Done in $MINUTES min! Start the game with ./play-widescreen.sh (16:9, much improved, please test) or ./play-standard.sh (the original two screens). Your saves are kept in ~/.local/share/project-ivalice/saves. SteamOS Gaming Mode: see README-LINUX.txt." 0
