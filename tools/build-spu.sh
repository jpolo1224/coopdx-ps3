#!/bin/bash
# build-spu.sh <root> <folder> <name>: builds spu/<name>.c and writes it as <folder>/<name>_bin.h
set -eo pipefail
R=$1; O=$2; N=$3; B=$PS3DEV/spu/bin
"$B"/spu-gcc -O2 -Wall -std=gnu17 -ffast-math -ffunction-sections -fdata-sections -I"$PSL1GHT/spu/include" -Wl,--gc-sections -Wl,-Map,"$O/$N.map" -o "$O/$N.elf" "$R/spu/$N.c" -L"$PSL1GHT/spu/lib" -lsputhread
"$B"/spu-size "$O/$N.elf"
# what is left of the 256 KB is the stack: insist on 16 KB
used=$("$B"/spu-size "$O/$N.elf" | awk 'NR==2{print $4}')
[ "$used" -le $((240 * 1024)) ] || { echo "$N is too big: $used bytes"; exit 1; }
"$B"/spu-strip "$O/$N.elf"
python3 - "$O" "$N" <<'P'
import sys
o, n = sys.argv[1:]
b = open(f'{o}/{n}.elf', 'rb').read()
open(f'{o}/{n}_bin.h', 'w').write(f'static const unsigned char {n}_bin[] __attribute__((aligned(128))) = {{' + ','.join(map(str, b)) + '};\n')
P
