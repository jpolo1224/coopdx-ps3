#!/bin/bash
# run-object-cache.sh <patched game> <scratch folder>: only on a Mac, with the game's own Lua
set -e; G=$(cd "$1"; pwd); mkdir -p "$2/oc"; cd "$(dirname "$0")"
sed -n '/^    \/\/ Create object pools/,/gSmLuaCPointers = luaL_ref/p' "$G/src/pc/lua/smlua_cobject.c" > "$2/oc/cache.inc"
cc -O2 -w -I"$2/oc" -I"$G/lib/lua/include" object_cache_test.c "$G"/lib/lua/mac_arm/*.a -lm -o "$2/oc/t"
"$2/oc/t"
