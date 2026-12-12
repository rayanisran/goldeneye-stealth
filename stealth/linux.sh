#!/bin/bash
# GoldenEye Stealth on Linux: the N64 ROM and the PC game, from your own ROM.
#   bash stealth/linux.sh ROM.z64 [n64|pc]      (default: both)
set -e
cd "$(dirname "$0")/.."
ROM=$1
WHAT=${2:-both}
DEST=data/ge007.ntsc-final.z64

need() {    # command package...
    command -v "$1" > /dev/null || MISSING="$MISSING ${*:2}"
}
need python3 python3
need git git
need make build-essential
need gcc build-essential
if [ "$WHAT" != pc ]; then
    need mips-linux-gnu-as binutils-mips-linux-gnu
    need curl curl
fi
if [ "$WHAT" != n64 ]; then
    need cmake cmake
    [ -e /usr/include/SDL2/SDL.h ] || MISSING="$MISSING libsdl2-dev"
    [ -e /usr/include/zlib.h ] || MISSING="$MISSING zlib1g-dev"
    [ -e /usr/include/GL/gl.h ] || MISSING="$MISSING libgl1-mesa-dev"
fi
if [ -n "$MISSING" ]; then
    echo "Install these first, then run this again:"
    echo "  sudo apt install$(echo "$MISSING" | tr ' ' '\n' | sort -u | tr '\n' ' ' | sed 's/^ */ /')"
    exit 1
fi
if [ ! -f "$ROM" ] || [ "$(sha1sum < "$ROM" | cut -c1-40)" != abe01e4aeb033b6c0836819f549c791b26cfde83 ]; then
    echo "usage: bash stealth/linux.sh ROM.z64 [n64|pc]   (ROM: GoldenEye 007 US, .z64)"; exit 1
fi
mkdir -p data
[ ! -d data/infiltration ] || [ -d data/stealth ] || mv data/infiltration data/stealth   # scores from before the rename
[ "$(realpath "$ROM")" = "$(realpath -m "$DEST")" ] || cp "$ROM" "$DEST"

if [ "$WHAT" != pc ]; then
    if [ ! -f "${GE_N64_WORK:-$HOME/ge-n64}/.rando-assets-extracted" ]; then
        echo "N64: first-time setup (several minutes)"
        bash randomizer/n64/build_base.sh "$PWD/$DEST" "$PWD/randomizer/n64/build/ge007-rando-base.z64"
    fi
    echo "N64: building"
    bash stealth/build_n64.sh "$DEST" data/stealth-base.z64
    python3 stealth/finish_rom.py data/stealth-base.z64 "GoldenEye Stealth.z64"
fi
if [ "$WHAT" != n64 ]; then
    if [ ! -f data/pccg-ntsc-final/pccg.bin ] || [ ! -f data/pcmodels-ntsc-final/pcmodels.bin ]; then
        echo "PC: converting the ROM's models and levels (once)"
        python3 tools_pc/d43_emit.py ntsc-final > /dev/null
        python3 tools_pc/d69_emit.py ntsc-final > /dev/null
        python3 tools_pc/d88_emit.py ntsc-final --regen > /dev/null
    fi
    echo "PC: building"
    ./build-pc.sh ntsc-final > data/build-pc.log 2>&1 || { tail -20 data/build-pc.log; exit 1; }
fi

echo
[ "$WHAT" = pc ] || echo "N64 ROM:  $PWD/GoldenEye Stealth.z64"
[ "$WHAT" = n64 ] || echo "PC game:  ./build-pc/ge007.$(uname -m)   (run it from $PWD)"
