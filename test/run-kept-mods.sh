#!/bin/bash
# run-kept-mods.sh <scratch folder>: deletes a made-up folder of downloaded mods, and nothing beside it
set -e; cd "$(dirname "$0")/.."; W=$(mktemp -d "$1/kept.XXXXXX")
clang -g -w -O1 -DPRESENCE_TEST -fsanitize=address,undefined -Igame/ps3 test/kept_mods_test.c game/ps3/kept_mods.c game/ps3/presence.c -o "$W/t"
mkdir -p "$W/user/mods/mine" "$W/user/sav"; echo a > "$W/user/mods/mine/main.lua"; echo b > "$W/user/mod.cache"
for l in 7E6582 ADE2B6 EMPTY; do mkdir -p "$W/user/.tmp/$l"; done
for i in $(seq 300); do mkdir -p "$W/user/.tmp/7E6582/mod$((i % 20))/actors/.x"; printf 12345 > "$W/user/.tmp/7E6582/mod$((i % 20))/actors/.x/$i.bin"; done
printf 1234567 > "$W/user/.tmp/ADE2B6/main.lua"
echo c > "$W/user/mods/one.lua"
"$W/t" "$W/user/.tmp" "$W/user/mods/one.lua" | tee "$W/out"
[ "$(head -2 "$W/out" | sort -u)" = "301 1507" ]
[ ! -e "$W/user/.tmp" ] && [ ! -e "$W/user/mods/one.lua" ] && [ -s "$W/user/mods/mine/main.lua" ] && [ -s "$W/user/mod.cache" ] && [ -d "$W/user/sav" ]
echo PASS
