#!/bin/bash
set -e
cd "$(dirname "$0")/.."
G=ext/sm64coopdx; mkdir -p build-mac
clang -O2 -w -fno-fast-math -ffp-contract=off -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -D_LANGUAGE_C -Ips3/sdl -I$G/lib/lua/include -I$G/build/us_pc -I$G/build/us_pc/include \
  -I$G/include -I$G/src -I$G -Igame test/fp_test.c game/ps3/rsx_fp.c game/ps3/fp_tidy.c $G/src/pc/gfx/gfx_cc.c -o build-mac/fp_test -lm
time ./build-mac/fp_test
