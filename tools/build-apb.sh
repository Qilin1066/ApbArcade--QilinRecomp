#!/bin/sh
# Builds apb in one go on Linux or macOS: the recompiler, the lift of both
# CPUs from your ROMs, then the game. Run it again after a `git pull`: only
# what changed is rebuilt (the lift leaves unchanged files alone).
#
#   tools/build-apb.sh [rom-dir] [--run]
#
# With no rom-dir it uses the folder apb last used (apb.ini). The lifted
# code goes to gen/ and gen-sound/, which git ignores: it's made from your
# ROMs and never leaves your computer.
set -eu
# (CDPATH cleared: with it set, cd prints the folder and root would hold it twice.)
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
roms=""
run=0
usage="usage: tools/build-apb.sh [rom-dir] [--run]   (the folder with your APB ROMs)"
for arg in "$@"; do
    case "$arg" in
        --run) run=1 ;;
        -h|--help) echo "$usage"; exit 0 ;;
        -*) echo "unknown option: $arg" >&2; echo "$usage" >&2; exit 2 ;;
        *)
            # (Two folders: say so, rather than quietly building from the last one.)
            if [ -n "$roms" ]; then echo "more than one ROM folder given: $roms and $arg" >&2; exit 2; fi
            roms=$arg ;;
    esac
done
if ! command -v cmake >/dev/null 2>&1; then
    echo "cmake isn't installed (or isn't on the PATH): the build needs CMake 3.25 or newer" >&2
    exit 1
fi
# (An older one, a distribution's own, stopped the configure with CMake's own words only.)
cmake_version=$(cmake --version 2>/dev/null | sed -n '1s/^[^0-9]*\([0-9][0-9]*\)\.\([0-9][0-9]*\).*/\1 \2/p')
set -- $cmake_version
if [ $# -ne 2 ] || [ "$1" -lt 3 ] || { [ "$1" -eq 3 ] && [ "$2" -lt 25 ]; }; then
    echo "the build needs CMake 3.25 or newer; $(command -v cmake) is: $(cmake --version 2>/dev/null | head -n 1)" >&2
    exit 1
fi
if ! command -v git >/dev/null 2>&1; then   # (CMake fetches SDL3 with it when the system has none)
    echo "note: git isn't installed: the build can't fetch SDL3 if this system has no SDL3 of its own" >&2
fi

if [ -z "$roms" ]; then
    # The game's data folder (qilin/apb; Qilin/apb up to v0.21.0, which the
    # game moves across the first time it runs).
    case "$(uname)" in
        Darwin) data="$HOME/Library/Application Support" ;;
        *) data="${XDG_DATA_HOME:-$HOME/.local/share}" ;;
    esac
    ini="$data/qilin/apb/apb.ini"
    [ -f "$ini" ] || ini="$data/Qilin/apb/apb.ini"
    if [ -f "$ini" ]; then
        # (As apb reads it: any spacing or case, a CR left by a Windows editor,
        # a byte-order mark, spaces after the path, and the last of two.)
        bom=$(printf '\357\273\277')
        roms=$(sed -e "1s/^$bom//" -n -e 's/^[[:space:]]*[Rr][Oo][Mm]_[Dd][Ii][Rr][[:space:]]*=[[:space:]]*//p' "$ini" |
               tr -d '\r' | sed 's/[[:space:]]*$//' | tail -n 1)
    fi
fi
if [ -z "$roms" ]; then
    echo "$usage" >&2
    exit 2
fi
if [ ! -d "$roms" ]; then
    echo "no such folder: $roms" >&2
    exit 1
fi

# How many files to compile at once: one for each processor, and no more than
# the memory holds at a gigabyte each. (`cmake --build --parallel` alone has
# make start all the files at once.)
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-}
if [ -z "$jobs" ]; then
    jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)
    if [ -r /proc/meminfo ]; then
        room=$(awk '/^MemAvailable:/ { print int($2 / 1048576) }' /proc/meminfo)
    else
        room=$(sysctl -n hw.memsize 2>/dev/null | awk '{ print int($1 / 1073741824) - 2 }')
    fi
    if [ -n "$room" ] && [ "$room" -lt "$jobs" ]; then jobs=$room; fi
    [ "$jobs" -ge 1 ] || jobs=1
fi

step() { printf '\n== %s\n' "$1"; }
build="$root/build-apb"
step "Configuring"
cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
step "Building the recompiler"
cmake --build "$build" --target qilin --parallel "$jobs"
step "Checking the ROMs"
if ! "$build/qilin" verify "$roms"; then
    echo "$roms isn't a complete APB ROM set. For a split set, keep the extracted apb folder beside it." >&2
    echo "The files above are the ones missing or different. Give the folder that holds the right set." >&2
    exit 1
fi
step "Lifting the main CPU (T-11)"
"$build/qilin" lift "$roms" --out "$root/gen"
step "Lifting the sound CPU (6502)"
"$build/qilin" lift "$roms" --cpu sound --out "$root/gen-sound"
step "Configuring with the lifted code"
cmake -S "$root" -B "$build" -DQILIN_GEN_DIR="$root/gen" -DQILIN_SOUND_GEN_DIR="$root/gen-sound"
step "Building apb (the first time takes a while)"
cmake --build "$build" --target apb --parallel "$jobs"

printf '\nBuilt: %s\nRun it with: "%s"   (it remembers the ROM folder)\n' "$build/apb" "$build/apb"
if [ "$run" = 1 ]; then exec "$build/apb" "$roms"; fi
