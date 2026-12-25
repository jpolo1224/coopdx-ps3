#!/bin/bash
# run-lua-lists.sh <patched game> <scratch folder>: only on a Mac, with the game's own Lua
set -e; G=$(cd "$1"; pwd); mkdir -p "$2"; cd "$(dirname "$0")"
cc -O1 -g -fsanitize=address,undefined -w -I"$G/lib/lua/include" lua_lists_test.c "$G"/lib/lua/mac_arm/*.a -lm -o "$2/lists"; "$2/lists"
