#!/bin/bash
# build-spu.sh <root> <folder>: builds spu/tex_spu.c and writes it as <folder>/tex_spu_bin.h
set -eo pipefail
R=$1; O=$2; B=$PS3DEV/spu/bin
"$B"/spu-gcc -O2 -Wall -std=gnu17 -ffast-math -ffunction-sections -fdata-sections -I"$PSL1GHT/spu/include" -Wl,--gc-sections -Wl,-Map,"$O/tex_spu.map" -o "$O/tex_spu.elf" "$R/spu/tex_spu.c" -L"$PSL1GHT/spu/lib" -lsputhread
"$B"/spu-size "$O/tex_spu.elf"
# what is left of the 256 KB is the stack: insist on 16 KB
used=$("$B"/spu-size "$O/tex_spu.elf" | awk 'NR==2{print $4}')
[ "$used" -le $((240 * 1024)) ] || { echo "tex_spu is too big: $used bytes"; exit 1; }
"$B"/spu-strip "$O/tex_spu.elf"
python3 - "$O" <<'P'
import sys
o = sys.argv[1]
b = open(o + '/tex_spu.elf', 'rb').read()
open(o + '/tex_spu_bin.h', 'w').write('static const unsigned char tex_spu_bin[] __attribute__((aligned(128))) = {' + ','.join(map(str, b)) + '};\n')
P
