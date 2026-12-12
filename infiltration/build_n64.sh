#!/bin/bash
# GoldenEye Infiltration for the N64, built on Linux or WSL from your own ROM:
#   bash infiltration/build_n64.sh BASEROM.z64 OUT.z64
#
# The original decomp + the randomizer's game.patch (no seed, so the randomizer
# stays off; it brings the 16K EEPROM support and the 1.2 default controls)
# + infiltration.c and its hooks. Needs what randomizer/n64/build_base.sh
# needs, and that script run once (it sets up ~/ge-n64: compiler and assets).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
ROM=$1
OUT=$2
WORK=${GE_N64_WORK:-$HOME/ge-n64}
UPSTREAM=ef209c11
DATA_ROOM=$((0x14000))   # game.patch's c_data_array size

if [ -z "$OUT" ] || [ "$(sha1sum < "$ROM" | cut -c1-40)" != abe01e4aeb033b6c0836819f549c791b26cfde83 ]; then
    echo "usage: build_n64.sh BASEROM.z64 OUT.z64   (BASEROM: GoldenEye 007 US, .z64)"; exit 1
fi
OUT=$(realpath "$OUT")
[ -f "$WORK/.rando-assets-extracted" ] || { echo "run randomizer/n64/build_base.sh once first"; exit 1; }
cd "$WORK"
git checkout -q -f "$UPSTREAM"
git apply "$REPO/randomizer/n64/game.patch"
python3 "$HERE/hooks.py" . --n64
for f in rando infiltration; do
    tr -d '\r' < "$REPO/src/game/$f.c" > src/game/$f.c
    tr -d '\r' < "$REPO/src/game/$f.h" > src/game/$f.h
done
tr -d '\r' < "$REPO/randomizer/n64/rando_load.c" > src/rando_load.c

DEFS="-DVERSION_US -DLANG_US -DREFRESH_NTSC -DLEFTOVERDEBUG -DLEFTOVERSPECTRUM -DBUGFIX_R0 -DBYTEMATCH -DGE_RANDOMIZER -DGE_INFILTRATION $EXTRA_DEFS"
LOG=/tmp/ge-infil-build.log
make -j"${JOBS:-$(nproc)}" VERSION=US COMPARE=0 "LCDEFS=$DEFS" > $LOG 2>&1 \
    || make -j"${JOBS:-$(nproc)}" VERSION=US COMPARE=0 "LCDEFS=$DEFS" > $LOG 2>&1 \
    || { grep -E "Error|error|undefined|\*\*\*" $LOG | head -20; FAILED=1; }
if [ -z "$FAILED" ]; then
    # too big, it would overwrite the decompressor and the ROM hangs at boot
    RZ=$(stat -c%s build/u/data_seg.rz)
    [ "$RZ" -le "$DATA_ROOM" ] || { echo "compressed data $RZ bytes, room for $DATA_ROOM"; FAILED=1; }
fi
[ -n "$FAILED" ] || { cp build/u/ge007.u.z64 "$OUT"; cp build/u/ge007.u.map "$OUT.map" 2>/dev/null || true
                      echo "$OUT (compressed data $RZ of $DATA_ROOM bytes)"; }
rm -f src/rando_load.c src/game/infiltration.c src/game/infiltration.h
git checkout -q -f "$UPSTREAM"
[ -z "$FAILED" ]
