// Plays sound files the way mods do and writes the mixed 48 kHz stereo, always little-endian.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "src/pc/utils/miniaudio.h"

int main(int argc, char **argv) {
    static ma_engine engine; static ma_sound sound[8]; static ma_decoder decoder[8];
    ma_engine_config config = ma_engine_config_init();
    config.channels = 2; config.sampleRate = 48000;
    int rc = ma_engine_init(&config, &engine);
    if (rc) { fprintf(stderr, "engine: %d\n", rc); return 1; }
    int n = argc - 2;
    for (int i = 0; i < n; i++) {
        FILE *f = fopen(argv[i + 2], "rb"); if (!f) return 2;
        fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f);
        void *data = malloc(size); if (fread(data, 1, size, f) != (size_t) size) return 2; fclose(f);
        if ((rc = ma_decoder_init_memory(data, size, NULL, &decoder[i]))) { fprintf(stderr, "%s: decode %d\n", argv[i + 2], rc); return 3; }
        ma_uint32 flags = MA_SOUND_FLAG_NO_SPATIALIZATION | (i & 1 ? MA_SOUND_FLAG_NO_PITCH | MA_SOUND_FLAG_DECODE : MA_SOUND_FLAG_STREAM);
        if ((rc = ma_sound_init_from_data_source(&engine, &decoder[i], flags, NULL, &sound[i]))) { fprintf(stderr, "sound %d\n", rc); return 4; }
        ma_sound_set_volume(&sound[i], 0.5f);
        if (i & 1) ma_sound_set_pan(&sound[i], 0.4f); else { ma_sound_set_looping(&sound[i], 1); if (n > 1) ma_sound_set_pitch(&sound[i], 1.1f); }
        ma_sound_start(&sound[i]);
    }
    FILE *out = fopen(argv[1], "wb");
    for (int b = 0; b < 48000 * 8 / 256; b++) {
        float mix[512]; ma_uint64 got = 0;
        if (b == 700) ma_sound_seek_to_pcm_frame(&sound[0], 0);
        if (ma_engine_read_pcm_frames(&engine, mix, 256, &got) || got != 256) return 5;
        for (int i = 0; i < 512; i++) {
            float v = mix[i] > 1 ? 1 : mix[i] < -1 ? -1 : mix[i]; int s = (int) (v * 32767);
            fputc(s & 255, out); fputc((s >> 8) & 255, out);
        }
    }
    fclose(out);
    for (int i = 0; i < n; i++) { ma_sound_uninit(&sound[i]); ma_decoder_uninit(&decoder[i]); }
    ma_engine_uninit(&engine);
    return 0;
}
