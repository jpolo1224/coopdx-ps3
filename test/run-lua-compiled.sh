#!/bin/bash
# run-lua-compiled.sh <runner or ""> <scratch folder of run-lua-same.sh> <a compiled same.luac of the other byte order>
# A script compiled on the other kind of computer must do the same as its text; the engine as it was must refuse it.
set -e; R=$(cd "$(dirname "$0")/.." && pwd); RUN=$1; O=$2; F=$3
head -c 25 "$F" | cmp -s - <(head -c 25 "$O/same.luac") && { echo "the byte order is the same, this tests nothing"; exit 1; }
$RUN "$O/same-fast" "$F" test 2>&1 | sed -E 's/0x[0-9a-f]+/address/g' > "$O/compiled.txt"
[ "$(wc -l < "$O/compiled.txt")" -gt 9000 ]; cmp "$O/fast.txt" "$O/compiled.txt" || { diff "$O/fast.txt" "$O/compiled.txt" | head -20 | cut -c1-240; exit 1; }
$RUN "$O/same-plain" "$F" test > "$O/refused.txt" 2>&1 || true; grep -q endianness "$O/refused.txt" || { echo "the engine as it was took it"; exit 1; }
echo "compiled on the other kind: $(wc -l < "$O/compiled.txt" | tr -d ' ') lines the same"
