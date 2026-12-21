#!/bin/bash
# Compile every coopdx source file for PS3 on its own and report what fails and why.
G=$1; OUT=$2; mkdir -p "$OUT/o"; cd "$G"
DIRS="src src/engine src/game src/audio src/menu src/buffers actors levels bin data assets sound src/pc src/pc/gfx src/pc/audio src/pc/controller src/pc/fs src/pc/mods src/pc/network src/pc/network/packets src/pc/network/socket src/pc/network/coopnet src/pc/utils src/pc/utils/miniz src/pc/djui src/pc/lua src/pc/lua/utils src/goddard src/goddard/dynlists"
{ for d in $DIRS; do ls $d/*.c $d/*.cpp 2>/dev/null; done; ls data/dynos*.c data/dynos*.cpp levels/*/{leveldata,script,geo}.c lib/src/*.c build/us_pc/assets/*.c 2>/dev/null; } | sort -u | grep -vE 'src/game/main\.c|gfx_(opengl|sdl|direct3d|dxgi)|audio_sdl|controller_sdl|controller_mouse' > "$OUT/files"
export OUT
export FLAGS="-O2 -w -mcpu=cell -fno-strict-aliasing -fwrapv -fsigned-char -include $3/ps3/compat/ps3compat.h -I$3/ps3/compat -I$3/ps3 -I$3/ps3/sdl -DLLONG_MAX=__LONG_LONG_MAX__ -DLLONG_MIN=-__LONG_LONG_MAX__-1LL -DULLONG_MAX=__LONG_LONG_MAX__*2ULL+1ULL -Iinclude -Ibuild/us_pc -Ibuild/us_pc/include -Isrc -I. -Isound -Ilib/lua/include -Ilib/coopnet/include -I$PSL1GHT/ppu/include -I$PS3DEV/portlibs/ppu/include -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -DCOOPNET -DTARGET_PS3=1 -D_LANGUAGE_C -DNO_SEGMENTED_MEMORY"
one() { f=$1; n=${f//\//_}; case $f in *.cpp) c="$PS3DEV/ppu/bin/ppu-g++ -std=gnu++17 -include $R/ps3/compat/ps3_mutex.hpp";; *) c="$PS3DEV/ppu/bin/ppu-gcc -std=gnu17";; esac
  if $c $FLAGS -c "$f" -o "$OUT/o/$n.o" 2> "$OUT/o/$n.err"; then echo "OK $f"; else echo "FAIL $f"; fi; }
export -f one; export R=$3
xargs -P "$(nproc)" -I{} bash -c 'one {}' < "$OUT/files" > "$OUT/result"
echo "== $(grep -c ^OK "$OUT/result") of $(wc -l < "$OUT/files") files compile"
grep ^FAIL "$OUT/result" | sort
echo "== first error in each failing file, grouped"
for e in $(grep ^FAIL "$OUT/result" | awk '{print $2}'); do grep -m1 -E "error:|Error:" "$OUT/o/${e//\//_}.err" | sed -E 's/^[^ ]+: //'; done | sort | uniq -c | sort -rn | head -60
echo "== sizes of what compiled"; "$PS3DEV"/ppu/bin/ppu-size "$OUT"/o/*.o | awk 'NR>1{t+=$1;d+=$2;b+=$3} END{printf "code %.1f MB, data %.1f MB, zeroed %.1f MB\n",t/1e6,d/1e6,b/1e6}'
"$PS3DEV"/ppu/bin/ppu-nm "$OUT"/o/src_pc_main.c.o 2>/dev/null | head -0
