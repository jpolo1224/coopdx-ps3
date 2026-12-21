#!/bin/bash
# Draws the same made-up scenes with and without the short paths in game/ps3/gfx_quick.h and compares them.
# run-draw-compare.sh <patched coopdx folder> <scratch folder> [folder with ppu-types.h]
set -e
cd "$(dirname "$0")/.."; G=$1; O=$2; mkdir -p "$O"
F="-std=gnu17 -O2 -w -fno-strict-aliasing -fwrapv -fsigned-char -ffunction-sections -DTARGET_PS3=1 -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -D_LANGUAGE_C -DNO_SEGMENTED_MEMORY -I${3:-.} -Itest/stub -Igame/ps3 -I$G/include -I$G/build/us_pc/include -I$G/src -I$G -I$G/lib/lua/include"
for half in 0 1; do
  for kind in long quick; do
    D=; [ $kind = long ] && D=-DNO_QUICK
    ${CC:-cc} $F $D -DZHALF=$half -DGFX_PC='"src/pc/gfx/gfx_pc.c"' test/draw_compare.c test/draw_compare_stubs.c "$G/src/pc/gfx/gfx_cc.c" -lm -o "$O/$kind"
    echo -n "$kind: "; "$O/$kind" "$O/$kind.bin"
  done
  python3 -I test/draw_compare.py "$O/long.bin" "$O/quick.bin"
done
