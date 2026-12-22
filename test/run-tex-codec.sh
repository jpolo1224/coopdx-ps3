#!/bin/bash
# run-tex-codec.sh <scratch folder> [pack files...]: checks the picture converter, all parts at once.
# The made-up pictures are kept in the scratch folder and only made again when their script changes.
S=$1; shift; cd "$(dirname "$0")/.." || exit 1
I="-w -Igame/ps3 -Iext/sm64coopdx/include"
[ "$S/synth.bin" -nt test/make_pngs.py ] || python3 -I test/make_pngs.py "$S/synth.bin" & a=$!
clang -O2 $I test/tex_codec_test.c -o "$S/tctest" -lm & b=$!
clang -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $I test/tex_codec_test.c -o "$S/tctest-san" -lm & c=$!
wait $a && wait $b && wait $c || { echo "FAIL: did not build"; exit 1; }
p=(); "$S/tctest-san" "$S/synth.bin" > "$S/tc-made-up" 2>&1 & p+=($!)
if [ $# -gt 0 ]; then
  "$S/tctest" "$@" > "$S/tc-pack" 2>&1 & p+=($!)
  for k in 0 1 2; do printf '%s\0' "$@" | python3 -c "import sys,os;a=sys.stdin.buffer.read().split(b'\0')[:-1][$k::3];a and os.execv(sys.argv[1],[sys.argv[1].encode()]+a)" "$S/tctest-san" > "$S/tc-san$k" 2>&1 & p+=($!); done
fi
rc=0; for x in "${p[@]}"; do wait "$x" || rc=1; done
for f in "$S"/tc-made-up "$S"/tc-pack "$S"/tc-san?; do [ -f "$f" ] && { echo "== ${f##*/}"; grep -v "^stretched\|^  middle" "$f" | tail -4; }; done
[ $rc = 0 ] && echo PASS || echo FAIL; exit $rc
