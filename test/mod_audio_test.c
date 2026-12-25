// Plays the same random commands with mod sounds the way smlua_audio_utils.c does, and prints what comes
// out. run-mod-audio.sh builds it with the original file and with the port's, and compares.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef float f32; typedef f32 Vec3f[3]; typedef f32 Mat4[4][4];
#define UNUSED __attribute__((unused))
#define PROPERTY(...)
#define SYS_MAX_PATH 1024
#define LOG_ERROR(...) (printf(__VA_ARGS__), puts(""))
#define LOG_LUA_LINE(...) (printf(__VA_ARGS__), puts(""))
#define SOUND_MODE_MONO 3
#include "audio_header.h"
struct ModFile { char relativePath[SYS_MAX_PATH]; const char *cachedPath; };
struct Mod { struct ModFile *files; u16 fileCount; } gMod, *gLuaActiveMod = &gMod;
struct DynamicPoolNode { void *ptr; u32 size; struct DynamicPoolNode *prev; };
struct DynamicPool { u32 usedSpace; struct DynamicPoolNode *tail, *nextToFree; };
static struct DynamicPool *dynamic_pool_init(void) { return calloc(1, sizeof(struct DynamicPool)); }
static void *dynamic_pool_alloc(struct DynamicPool *p, u32 size) {
    struct DynamicPoolNode *n = calloc(1, sizeof(*n)); n->ptr = calloc(1, size); n->prev = p->tail; p->tail = n; return n->ptr;
}
static void dynamic_pool_free(struct DynamicPool *p, void *ptr) { (void) p; (void) ptr; abort(); }
static void dynamic_pool_free_pool(struct DynamicPool *p) { (void) p; }
struct { Vec3f pos; Mat4 mtx; } *gCamera;
static float gMasterVolume = 1, gLuaVolumeMaster = 127, gLuaVolumeLevel = 127, gLuaVolumeSfx = 127, gLuaVolumeEnv = 127;
static unsigned configMasterVolume = 100, configMusicVolume = 90, configSfxVolume = 80, configEnvVolume = 70; static int configSoundOutput = 3; static bool configMuteFocusLoss;
static struct { bool (*has_focus)(void); } *gWindowApi;
static void mtxf_translate(Mat4 m, Vec3f p) { (void) m; (void) p; } static void mtxf_mul(Mat4 a, Mat4 b, Mat4 c) { (void) a; (void) b; (void) c; }
static f32 get_sound_pan(f32 a, f32 b) { (void) a; (void) b; return .5f; } static f32 sound_get_level_intensity(f32 d) { (void) d; return 1; }
static bool path_ends_with(const char *p, const char *e) { size_t a = strlen(p), b = strlen(e); return a >= b && !strcmp(p + a - b, e); }
static bool is_mod_fs_file(const char *f) { (void) f; return false; } static bool mod_fs_read_file_from_uri(const char *f, void **b, u32 *n) { (void) f; (void) b; (void) n; return false; }
static void normalize_path(char *p) { (void) p; }
#define f_open_r(p) fopen(p, "rb")
#define f_seek fseek
#define f_tell ftell
#define f_rewind rewind
#define f_read fread
#define f_close fclose
#define f_delete(f) ((void) (f))
// Memory is always short here, so that files are given back and read again all the time
u32 ps3_system_memory(void) { return 0; }
#ifdef KEEPS
void smlua_audio_trim(u32 most);
#define TRIM(frame) if (!(frame % 40)) smlua_audio_trim(frame % 120 ? 100000 : 0)
#else
#define TRIM(frame)
#endif
#include "audio_part.c"

int main(int c, char **v) {
    int n = c - 1; gMod.files = calloc(n, sizeof(struct ModFile)); gMod.fileCount = n;
    struct ModAudio **a = calloc(n, sizeof(*a)); bool *stream = calloc(n, 1);
    for (int i = 0; i < n; i++) { snprintf(gMod.files[i].relativePath, SYS_MAX_PATH, "%s", v[i + 1]); gMod.files[i].cachedPath = v[i + 1]; }
    unsigned r = 1; int plays = 0;
#define RND (r = r * 1103515245 + 12345, (r >> 16) & 0x7fff)
    for (int i = 0; i < n; i++) { stream[i] = RND % 4 == 0; a[i] = stream[i] ? audio_stream_load(v[i + 1]) : audio_sample_load(v[i + 1]); if (!a[i]) return 1; }
    u64 quiet = 0; FILE *pcm = fopen(getenv("PCM"), "wb");
    for (int frame = 0; frame < 60 * 60 * 3; frame++) {
        TRIM(frame);
        for (int k = RND % 5 == 0 ? 1 + RND % 3 : 0; k; k--) {
            int i = RND % n; struct ModAudio *x = a[i]; Vec3f at = { 0 }; f32 vol = (RND % 100) / 100.f; if (RND % 3) i %= 12, x = a[i];
            if (!x) continue;
            if (stream[i]) switch (RND % 14) {
                case 0: case 1: case 2: audio_stream_play(x, RND % 2, vol); plays++; break;
                case 3: audio_stream_pause(x); break;
                case 4: audio_stream_stop(x); break;
                case 5: printf("%d at %.4f\n", i, audio_stream_get_position(x)); break;
                case 6: audio_stream_set_position(x, vol); break;
                case 7: audio_stream_set_looping(x, RND % 2); break;
                case 8: printf("%d loop %d\n", i, audio_stream_get_looping(x)); break;
                case 9: audio_stream_set_loop_points(x, 1000, 9000); break;
                case 10: audio_stream_set_frequency(x, .5f + vol + .003f); break; // never back to exactly 1: miniaudio rounds the speed from then on, a reopened sound does not
                case 11: printf("%d pitch %.4f volume %.4f\n", i, audio_stream_get_frequency(x), audio_stream_get_volume(x)); break;
                case 12: audio_stream_set_volume(x, vol); break;
                case 13: audio_stream_set_volume_channel(x, RND % 4); break;
            } else if (RND % 6) audio_sample_play(x, at, vol), plays++; else if (RND % 4) audio_sample_stop(x);
            else if (RND % 8 == 0) { audio_sample_destroy(x); a[i] = audio_sample_load(v[i + 1]); }
        }
        if (frame % 777 == 0) { configMusicVolume = RND % 128; audio_custom_update_volume(); }
        audio_sample_destroy_pending_copies();
        float out[1600] = { 0 }; for (int p = 0; p < 1600; p += 320) smlua_audio_custom_mix(out + p, 160);
        bool any = false;
        for (int i = 0; i < 1600; i++) { any |= out[i] != 0; }
        fwrite(out, 4, 1600, pcm); quiet += !any;
    }
    printf("%d sounds, %d plays, %llu of %d pictures silent\n", n, plays, (unsigned long long) quiet, 60 * 60 * 3);
#ifdef MOD_AUDIO_MOST_OPEN
    fprintf(stderr, "open at the end: %u\n", sModAudioOpen);
#endif
    fclose(pcm); smlua_audio_custom_deinit();
#ifdef MOD_AUDIO_MOST_OPEN
    if (sModAudioOpen) { puts("left open"); return 1; }
#endif
    return 0;
}
