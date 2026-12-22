#!/bin/bash
# run-memory-blocks.sh <scratch folder>
set -e; cd "$(dirname "$0")/.."; mkdir -p "$1/mb"
[ "$(uname)" = Darwin ] && echo '#include <stdlib.h>' > "$1/mb/malloc.h"
one() { cc $2 -w -DMEMORY_TEST -I"$1/mb" game/ps3/memory_blocks.c test/memory_blocks_test.c -o "$1/mb/$3" && "$1/mb/$3"; }
one "$1" "-O2" fast & a=$!; one "$1" "-O1 -g -fsanitize=undefined -fno-sanitize-recover=all" checked & b=$!
wait $a; wait $b
