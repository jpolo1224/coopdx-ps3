#!/bin/bash
# Draws the same made-up scenes in three ways and compares them: the original code, the short paths of
# game/ps3/gfx_quick.h, and points handled by the graphics chip (gfx_gpu.h, with rsx_vp.c's program run here).
# run-draw-compare.sh <patched coopdx folder> <scratch folder> [folder with ppu-types.h]
set -e
cd "$(dirname "$0")/.."; G=$1; O=$2; mkdir -p "$O"; rm -f "$O"/{long,quick,gpu}[01]{,.bin}
F="-std=gnu17 -O2 -w -fno-strict-aliasing -fwrapv -fsigned-char -ffunction-sections -DTARGET_PS3=1 -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -D_LANGUAGE_C -DNO_SEGMENTED_MEMORY -I${3:-.} -Itest/stub -Igame/ps3 -I$G/include -I$G/build/us_pc/include -I$G/src -I$G -I$G/lib/lua/include"
${CC:-cc} -O2 test/draw_compare_diff.c -lm -o "$O/diff"
for half in 0 1; do
  for kind in long quick gpu; do
    D=; [ $kind = long ] && D="-DNO_QUICK -DNO_GPU"; [ $kind = quick ] && D=-DNO_GPU
    ( ${CC:-cc} $F $D -DZHALF=$half -DGFX_PC='"src/pc/gfx/gfx_pc.c"' test/draw_compare.c test/draw_compare_stubs.c game/ps3/rsx_vp.c "$G/src/pc/gfx/gfx_cc.c" -lm -o "$O/$kind$half"
    echo "$kind: $("$O/$kind$half" "$O/$kind$half.bin")" ) &
  done
  wait
  "$O/diff" "$O/long$half.bin" "$O/quick$half.bin" 0.00397
  # reflections round down to 1/32 of a texel here and toward zero there, up to 1/8 with these textures
  "$O/diff" "$O/long$half.bin" "$O/gpu$half.bin" 0.13
done
