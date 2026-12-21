#!/bin/bash
# run-script-order.sh <compiler> <name> [runner]
set -e; cd "$(dirname "$0")/.."; G=ext/sm64coopdx
$1 -O2 -fno-strict-aliasing -w -DVERSION_US -DNON_MATCHING -DAVOID_UB -D_LANGUAGE_C -DF3DEX_GBI_2E \
  -Itest/stub -I$G/include -I$G/src -I$G/lib/lua/include -I$G -Ibuild test/script_order.c $G/src/engine/graph_node_manager.c -o order-$2 -lm
$3 ./order-$2 > $2.txt
