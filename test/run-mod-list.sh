#!/bin/bash
# run-mod-list.sh <patched coopdx> <scratch folder>
R=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$2"; cd "$1" || exit 1
cc -std=gnu17 -w -g -O1 -fsanitize=address -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -DCOOPNET -D_LANGUAGE_C -DNO_SEGMENTED_MEMORY -I"$R/ps3/sdl" -Iinclude -Ibuild/us_pc -Ibuild/us_pc/include -Isrc -I. -Isound -Ilib/lua/include -Ilib/coopnet/include -I"$R/game/ps3" "$R/test/mod_list_test.c" src/pc/network/packets/packet_mod_list.c -o "$2/mod_list_test" && "$2/mod_list_test"
