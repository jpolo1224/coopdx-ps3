#!/bin/bash
# The PC side of the two-player test, from the same gen/ sources as the PS3 build.
set -e
cd "$(dirname "$0")/.."
python3 tools/prepare.py
rm -rf build-mac && mkdir build-mac
F="-O2 -g -w -Igen/include -Igen/include/juice -Ips3 -DJUICE_STATIC -DNO_SERVER -DOSX_BUILD=1 -DLOGGING=1"
for c in gen/src/*.c; do clang $F -c "$c" -o build-mac/$(basename "$c").o; done
for c in gen/src/*.cpp source/*.cpp; do clang++ -std=gnu++17 $F -c "$c" -o build-mac/$(basename "$c").o; done
clang++ build-mac/*.o -o build-mac/peertest
