#!/bin/bash
# run-lua-same.sh <compiler> <runner or ""> <Lua's sources> <scratch folder>
# The Lua engine with tools/lua-fast.sh must print the same as without it.
set -e; R=$(cd "$(dirname "$0")/.." && pwd); CC=$1; RUN=$2; L=$3; O=$4; mkdir -p "$O"
for v in plain fast; do rm -rf "$O/$v"; cp -r "$L" "$O/$v"; done
bash "$R/tools/lua-fast.sh" "$O/fast" "$R/game/ps3"
one() { $CC -O2 -w -DLUA_COMPAT_5_2 "-Dluai_makeseed()=0" -I"$O/$1" -I"$R/test" -I"$R/game/ps3" "$R/test/lua_same.c" $(ls "$O/$1"/*.c | grep -vE '/(lua|luac)\.c$') -lm -o "$O/same-$1"
  $RUN "$O/same-$1" "$R/test/lua_same.lua" test 2>&1 | sed -E 's/0x[0-9a-f]+/address/g' > "$O/$1.txt"; }
one plain & a=$!; one fast & b=$!; wait $a; wait $b
[ "$(wc -l < "$O/plain.txt")" -gt 9000 ]; cmp "$O/plain.txt" "$O/fast.txt" || { diff "$O/plain.txt" "$O/fast.txt" | head -40 | cut -c1-240; exit 1; }; echo "Lua: $(wc -l < "$O/fast.txt" | tr -d ' ') lines the same"
# a point's fields, set and read by the engine itself and by functions as before
for v in plain fast; do ( $CC -O2 -w -DLUA_COMPAT_5_2 -I"$O/$v" -I"$R/game/ps3" "$R/test/lua_points_test.c" $(ls "$O/$v"/*.c | grep -vE '/(lua|luac)\.c$') -lm -o "$O/points-$v"
  $RUN "$O/points-$v" > "$O/points-$v.txt" ) & done; wait
[ "$(wc -l < "$O/points-plain.txt")" -gt 300 ]; for v in plain fast; do grep -v ^time "$O/points-$v.txt" > "$O/points-$v.same"; done; cmp "$O/points-plain.same" "$O/points-fast.same" || { diff "$O/points-plain.same" "$O/points-fast.same" | head -20; exit 1; }; echo "points: the same"; grep -h ^time "$O"/points-{plain,fast}.txt
# the test's script, compiled: for a run with the bytes the other way round, by run-lua-compiled.sh
$CC -O2 -w -DLUA_COMPAT_5_2 -I"$O/plain" "$O/plain/luac.c" $(ls "$O/plain"/*.c | grep -vE '/(lua|luac)\.c$') -lm -o "$O/luac"; $RUN "$O/luac" -o "$O/same.luac" "$R/test/lua_same.lua"
