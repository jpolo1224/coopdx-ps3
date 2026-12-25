#!/bin/bash
# run-lua-census.sh <patched game> <scratch folder>: only on a Mac, with the game's own Lua
set -e; G=$(cd "$1"; pwd); mkdir -p "$2"; cd "$(dirname "$0")"
cc -O1 -g -fsanitize=address,undefined -w -I"$G/lib/lua/include" lua_census_test.c "$G"/lib/lua/mac_arm/*.a -lm -o "$2/census"
"$2/census" | tee "$2/census.txt"; grep -q "in .*/keep/rays$" "$2/census.txt"; grep -q "in .*/mod/state/log$" "$2/census.txt"; echo PASS
