#!/bin/bash
# run-mod-sound.sh <compiler> <name> <runner or ""> <sound files...>
set -e; cd "$(dirname "$0")/.."; G=ext/sm64coopdx
CC=$1 NAME=$2 RUN=$3; shift 3
$CC -O2 -w -ffp-contract=off -fno-strict-aliasing -DMA_NO_DEVICE_IO -DMA_NO_RESOURCE_MANAGER -DMA_NO_GENERATION -DMA_NO_ENCODING $EXTRA \
  -I$G test/mod_sound.c $G/src/pc/utils/miniaudio.c $G/src/pc/utils/stb_vorbis.c -o sound-$NAME -lm -lpthread
for f in "$@"; do $RUN ./sound-$NAME $NAME-$(basename "$f").pcm "$f"; done
$RUN ./sound-$NAME $NAME-all.pcm "$@"
