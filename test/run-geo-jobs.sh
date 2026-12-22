#!/bin/bash
# run-geo-jobs.sh <scratch folder>
set -e; cd "$(dirname "$0")/.."
F="-O1 -g -w -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
mkdir -p "$1/geoinc/sys"; : > "$1/geoinc/sys/spu.h"; : > "$1/geoinc/sys/systime.h"; echo "static int geo_spu_bin[1];" > "$1/geoinc/geo_spu_bin.h"
clang $F test/geo_jobs_test.c -o "$1/geotest"
clang $F -fno-sanitize=alignment -I"$1/geoinc" test/geo_ring_test.c -o "$1/geotest2"
"$1/geotest" & a=$!; "$1/geotest2" & b=$!; wait $a; wait $b
