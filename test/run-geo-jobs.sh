#!/bin/bash
# run-geo-jobs.sh <scratch folder>
set -e; cd "$(dirname "$0")/.."
clang -O1 -g -w -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all test/geo_jobs_test.c -o "$1/geotest" && "$1/geotest"
