#!/bin/bash
# Builds coopdx for PS3: build-game.sh <root of this repository> [compile N of M | link]. With no
# second argument it does everything. Needs ext/sm64coopdx (patched and
# generated), gen/ (prepare.py) and ext/lua (Lua 5.3.5, the version coopdx ships). No ROM involved.
set -o pipefail
R=$1; MODE=$2; PART=${3:-0}; PARTS=${5:-1}; G=$R/ext/sm64coopdx; O=$R/build-game; mkdir -p "$O"; cd "$G"
DIRS="src src/engine src/game src/audio src/menu src/buffers actors levels bin data assets sound src/pc src/pc/gfx src/pc/audio src/pc/controller src/pc/fs src/pc/fs/packtypes src/pc/mods src/pc/dev src/pc/network src/pc/network/packets src/pc/network/socket src/pc/network/coopnet src/pc/utils src/pc/utils/miniz src/pc/djui src/pc/lua src/pc/lua/utils src/goddard src/goddard/dynlists"
{ for d in $DIRS; do ls $d/*.c $d/*.cpp 2>/dev/null; done; ls levels/*/{leveldata,script,geo}.c build/us_pc/assets/*.c 2>/dev/null
  for f in alBnkfNew guLookAtRef guMtxF2L guNormalize guOrthoF guPerspectiveF guRotateF guScaleF guTranslateF ldiv; do echo lib/src/$f.c; done
} | sort -u | grep -vE 'src/game/main\.c|gfx_(opengl|sdl|direct3d|dxgi)|audio_sdl|controller_sdl|controller_mouse|update_checker' > "$O/files"
{ ls "$R"/game/ps3/*.c "$R"/ps3/compat/ps3compat.c "$R"/ps3/compat/copy.c "$R"/gen/src/*.c "$R"/gen/src/*.cpp; ls "$R"/ext/lua/src/*.c | grep -vE '/(lua|luac)\.c$'; } >> "$O/files"
# string.pack uses the byte order of a PC unless told otherwise: mods send the result to players on a PC
sed -i 's/h->islittle = nativeendian\.little;/h->islittle = 1;/' "$R/ext/lua/src/lstrlib.c"
[ "$(grep -c 'h->islittle = 1;' "$R/ext/lua/src/lstrlib.c")" = 3 ] || { echo "FAIL lstrlib.c: byte order"; exit 1; }
# The line numbers of a function with more than 8192 instructions, a table of data, are dropped: 9 MB in one mod
sed -i 's/^  luaM_reallocvector(L, f->lineinfo, f->sizelineinfo, fs->pc, int);$/  int lines = fs->pc > 8192 ? 0 : fs->pc;\n  luaM_reallocvector(L, f->lineinfo, f->sizelineinfo, lines, int);/; s/^  f->sizelineinfo = fs->pc;$/  f->sizelineinfo = lines;/' "$R/ext/lua/src/lparser.c"
[ "$(grep -c 'sizelineinfo = lines;\|int lines = fs->pc > 8192' "$R/ext/lua/src/lparser.c")" = 2 ] || { echo "FAIL lparser.c: line numbers"; exit 1; }
# Whole numbers become text without snprintf
sed -i 's/len = lua_integer2str(buff, sizeof(buff), ivalue(obj));/len = ps3_integer2str(buff, ivalue(obj));/; s/^#include "lvm.h"$/#include "lvm.h"\n#include "lua_numbers.h"/' "$R/ext/lua/src/lobject.c"
[ "$(grep -c 'ps3_integer2str\|lua_numbers.h' "$R/ext/lua/src/lobject.c")" = 2 ] || { echo "FAIL lobject.c: numbers"; exit 1; }
grep -q ps3_integer2str "$R/ext/lua/src/ltablib.c" || bash "$R/tools/lua-fast.sh" "$R/ext/lua/src" "$R/game/ps3" || exit 1
export O R CCACHE=$(command -v ccache)
WRAP="-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free" # game/ps3/memory_blocks.c
if [ "$MODE" != link ]; then
{ bash "$R/tools/build-spu.sh" "$R" "$O" tex_spu && bash "$R/tools/build-spu.sh" "$R" "$O" geo_spu; } > "$O/spu.log" 2>&1 || { cat "$O/spu.log"; exit 1; }
# biggest files first, dealt out in turn, so the parts take about as long as each other
xargs ls -S < "$O/files" | awk -v p="$PART" -v n="$PARTS" '(NR-1)%n==p%n' > "$O/part"
export FLAGS="-O2 -g1 -w -mcpu=cell -mminimal-toc -fno-strict-aliasing -fwrapv -fsigned-char -include $R/ps3/compat/ps3compat.h -I$R/ps3/compat -I$R/ps3 -I$R/ps3/sdl -I$R/game/ps3 -I$O -DLLONG_MAX=__LONG_LONG_MAX__ -DLLONG_MIN=-__LONG_LONG_MAX__-1LL -DULLONG_MAX=__LONG_LONG_MAX__*2ULL+1ULL -Iinclude -Ibuild/us_pc -Ibuild/us_pc/include -Isrc -I. -Isound -Ilib/lua/include -Ilib/coopnet/include -I$PSL1GHT/ppu/include -I$PS3DEV/portlibs/ppu/include -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -DCOOPNET -DTARGET_PS3=1 -D_LANGUAGE_C -DNO_SEGMENTED_MEMORY -DPS3_THREAD_STACK=1048576 -DMA_NO_RUNTIME_LINKING -DMA_NO_DEVICE_IO -DMA_NO_RESOURCE_MANAGER -DMA_NO_GENERATION -DMA_NO_ENCODING -DSTB_VORBIS_BIG_ENDIAN -DJSON_HAS_FILESYSTEM=0 -DJSON_HAS_EXPERIMENTAL_FILESYSTEM=0"
export NET="-O2 -g1 -w -mcpu=cell -mminimal-toc -include $R/ps3/compat/ps3compat.h -I$R/ps3/compat -I$R/ps3 -I$R/gen/include -I$R/gen/include/juice -I$PSL1GHT/ppu/include -I$PS3DEV/portlibs/ppu/include -DJUICE_STATIC -DNO_SERVER -DSHA_BIG_ENDIAN=1 -DPS3_THREAD_STACK=1048576"
# LUA_COMPAT_5_2: the older functions coopdx has on every system, such as math.atan2
one() { f=$1; n=${f#$R/}; n=${n//\//_}
  case $f in "$R"/gen/*|"$R"/ps3/*) F=($NET '-DPS3_EXECUTABLE="/dev_hdd0/game/COOPDX001/USRDIR/EBOOT.BIN"');; "$R"/ext/lua/*) F=(${FLAGS/-O2 /-O3 }); F=("${F[@]/-mminimal-toc/}"); F=(${F[*]} -DLUA_COMPAT_5_2);; *) F=($FLAGS);; esac
  case $f in *.cpp) c="$CCACHE $PS3DEV/ppu/bin/ppu-g++ -std=gnu++17 -include $R/ps3/compat/ps3_mutex.hpp";; *) c="$CCACHE $PS3DEV/ppu/bin/ppu-gcc -std=gnu17 -fno-asynchronous-unwind-tables -fno-unwind-tables";; esac
  if $c "${F[@]}" -c "$f" -o "$O/$n.o" 2> "$O/$n.err"; then echo "OK $f"; else echo "FAIL $f"; grep -m4 -E "error|Error" "$O/$n.err"; fi; }
export -f one
xargs -P "$(nproc)" -I{} bash -c 'one {}' < "$O/part" > "$O/result"
echo "== $(grep -c ^OK "$O/result") of $(wc -l < "$O/part") files compile"
grep -v ^OK "$O/result" && exit 1
fi
[ "$MODE" = compile ] && exit 0
n=$(ls "$O"/*.o | wc -l); [ "$n" = "$(wc -l < "$O/files")" ] || { echo "== $n objects for $(wc -l < "$O/files") files"; exit 1; }
ls "$O"/*.o > "$O/objs"
"$PS3DEV"/ppu/bin/ppu-g++ -mcpu=cell -mhard-float -fmodulo-sched -ffunction-sections -fdata-sections -Wl,-Map,"$O/coopdx.map" -Wl,--wrap=fopen $WRAP -o "$R/coopdx.elf" @"$O/objs" \
  -L"$PSL1GHT/ppu/lib" -L"$PS3DEV/portlibs/ppu/lib" -lrsx -lgcm_sys -lio -laudio -lnetctl -lnet -lsysmodule -lsysutil -lz -lrt -llv2 -lm > "$O/link.log" 2>&1
rc=$?
if [ $rc != 0 ]; then echo "== link failed"; grep -oE "undefined reference to .*|cannot find .*|relocation truncated.*|multiple definition of [^;]*" "$O/link.log" | sort | uniq -c | sort -rn | head -80; tail -5 "$O/link.log"; exit 1; fi
grep -qa atan2 "$O"/ext_lua_src_lmathlib.c.o || { echo "FAIL Lua without its older functions"; exit 1; }
# A PS3 stops the program at a float that is not at a multiple of 4; an emulator does not
"$PS3DEV"/ppu/bin/ppu-objdump -d --no-show-raw-insn "$R/coopdx.elf" | python3 "$R/tools/check-floats.py" || exit 1
# our own memcpy (ps3/compat/copy.c), not the toolkit's, which goes one byte at a time
"$PS3DEV"/ppu/bin/ppu-objdump -d --no-show-raw-insn "$R/coopdx.elf" | awk '/^[0-9a-f]+ <\.?memcpy>:$/{on=1;next} on&&/^$/{on=0} on&&/lvx|vperm/{ours=1} END{exit !ours}' || { echo "FAIL the toolkit's memcpy"; exit 1; }
"$PS3DEV"/ppu/bin/ppu-size "$R/coopdx.elf"
