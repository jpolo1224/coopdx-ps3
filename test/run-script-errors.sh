#!/bin/bash
# run-script-errors.sh <patched game> <scratch folder>: only on a Mac, with the game's own Lua
set -e; G=$(cd "$1"; pwd); mkdir -p "$2/se"; cd "$(dirname "$0")"
awk '/^u32 gSmLuaLogged/{on=1} /^void smlua_exec_file/{on=0} on' "$G/src/pc/lua/smlua.c" > "$2/se/pcall.inc"
cc -O2 -w -I"$2/se" -I"$G/lib/lua/include" script_errors_test.c "$G"/lib/lua/mac_arm/*.a -lm -o "$2/se/t"
"$2/se/t"
