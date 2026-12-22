#!/bin/bash
# run-texture-room.sh <scratch folder>
cd "$(dirname "$0")/.." || exit 1; set -e
awk '/^static void free_old_textures/{p=1} /^static uint32_t gfx_rsx_new_texture/{p=0} p' game/ps3/gfx_rsx.c > "$1/room.inc"
clang -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=all -I"$1" test/texture_room_test.c -o "$1/roomtest" && "$1/roomtest"
