#!/bin/bash
# run-mod-audio.sh <coopdx with the sounds always open> <coopdx as patched now> <scratch folder> <sound files...>
T=$(cd "$(dirname "$0")" && pwd); A=$1 B=$2 O=$3; shift 3
for k in a b; do [ $k = a ] && G=$A || G=$B; mkdir -p "$O/$k"
  sed '/#include "pc/d' "$G/src/pc/lua/utils/smlua_audio_utils.h" > "$O/$k/audio_header.h"; sed -i.bak '1,/^#define SMLUA/ s/^#define SMLUA.*/&\n/' "$O/$k/audio_header.h"
  { echo '#include "src/pc/utils/miniaudio.h"'; cat "$O/$k/audio_header.h"; } > "$O/$k/h" && mv "$O/$k/h" "$O/$k/audio_header.h"
  sed -n '/^\/\/ Optimization: disable spatialization/,$p' "$G/src/pc/lua/utils/smlua_audio_utils.c" > "$O/$k/audio_part.c"
  # A sound that starts again first plays up to 10 ms it had left over from last time. One that was closed
  # has no such rest, so neither side gets it here.
  sed 's|^    /\* If the sound is at the end it means we want to start from the start again. \*/|    { ma_node_base *n = (ma_node_base *) pSound; n->cachedFrameCountOut = n->cachedFrameCountIn = n->consumedFrameCountIn = 0; pSound->processingCacheFramesRemaining = 0; ma_resampler_reset(\&pSound->engineNode.resampler); }|; s|"miniaudio.h"|"src/pc/utils/miniaudio.h"|; s|"stb_vorbis.c"|"src/pc/utils/stb_vorbis.c"|' "$G/src/pc/utils/miniaudio.c" > "$O/$k/miniaudio.c"
  grep -q 'consumedFrameCountIn = 0; pSound' "$O/$k/miniaudio.c" || { echo "FAIL: miniaudio changed"; exit 1; }
  D=; [ $k = b ] && D=-DKEEPS
  cc $D -O2 -g -w -fsanitize=${SAN:-address} -DMA_NO_DEVICE_IO -DMA_NO_RESOURCE_MANAGER -DMA_NO_GENERATION -DMA_NO_ENCODING -I"$O/$k" -I"$G" "$T/mod_audio_test.c" "$O/$k/miniaudio.c" "$G/src/pc/utils/stb_vorbis.c" -o "$O/$k/test" -lm -lpthread &
done; wait
PCM="$O/a/pcm" "$O/a/test" "$@" > "$O/a/log" & A=$!; PCM="$O/b/pcm" "$O/b/test" "$@" > "$O/b/log" & B=$!
wait $A && wait $B || { echo "FAIL: stopped"; exit 1; }
tail -1 "$O/a/log"; diff "$O/a/log" "$O/b/log" | head -20
python3 - "$O/a/pcm" "$O/b/pcm" <<'P'
import array, sys
a, b = (array.array("f", open(f, "rb").read()) for f in sys.argv[1:])
most = max(map(lambda x, y: abs(x - y), a, b)); loud = max(map(abs, a))
first = next((i for i, (x, y) in enumerate(zip(a, b)) if abs(x - y) > 1e-5), None)
print("%d samples, loudest %.2f, largest difference %.8f, first at picture %s" % (len(a), loud, most, first and first // 1600))
sys.exit(len(a) != len(b) or most > 1e-5)
P
[ $? = 0 ] && cmp -s "$O/a/log" "$O/b/log" && echo "PASS: the same sound" || { echo FAIL; exit 1; }
