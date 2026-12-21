#!/bin/bash
# Host-side step of the coopdx build: the files its Makefile generates before compiling
# (texts, custom textures, sound tables, level headers). Needs no ROM.
set -e
T=$(cd "$(dirname "$0")" && pwd)
cd "$1"
L=$(mktemp -d)
B=build/us_pc
make -n >/dev/null 2>&1 || true
for g in $(grep -rhoE '#include "[^"]+\.inc\.c"' src bin sound levels actors data assets | cut -d'"' -f2 | sort -u); do
  [ -e "$g" ] && continue
  case "$g" in
    textures/*|actors/*|levels/*) [ -e "${g%.inc.c}.png" ] && echo "$B/$g" ;;
    text/*|sound/*) echo "$B/$g" ;;
  esac
done > $L/gen-targets
echo "$B/assets/mario_anim_data.c $B/assets/demo_data.c $B/include/level_headers.h" >> $L/gen-targets
for t in $(cat $L/gen-targets); do mkdir -p "$(dirname "$t")"; done
make -k -j4 $(cat $L/gen-targets) > $L/gen.log 2>&1 || true
n=0; for t in $(cat $L/gen-targets); do [ -e "$t" ] || { echo "not generated: $t"; n=$((n+1)); }; done
echo "generated $(wc -w < $L/gen-targets) targets, $n missing"
[ $n = 0 ] || tail -15 $L/gen.log
python3 "$T/sound-be.py" $B/sound
python3 "$T/pack-pixels.py" $B/textures
