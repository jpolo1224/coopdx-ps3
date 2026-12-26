#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <sysutil/video.h>
#include <sysutil/sysutil.h>
#include "geo_jobs.h"
#include "slow_log.h"
#include "rsx_video.h"

// Main memory the GPU can see: the library's small command buffer, ours, then the read-back copy.
#ifdef RSX_READBACK
#define HOST_BYTES     (8 * 1024 * 1024)
#else
#define HOST_BYTES     (3 * 1024 * 1024) // the game itself never reads the picture back
#endif
#define LIBRARY_BYTES  (64 * 1024)
#define SEGMENTS       4
#define SEGMENT_BYTES  (512 * 1024)
#define SEGMENT_START  (1024 * 1024)
#define READBACK_START (4 * 1024 * 1024)
#define COMMAND_ROOM   4096 // words always left for whatever comes between two rsx_video_make_room calls
#define BUFFERS 2 // for corners
#define SCREENS 3 // one is shown, one waits to be, one is drawn: with two, the chip stands still until the next refresh
#define LABEL 255

gcmContextData *gRsx;
uint32_t gRsxWidth, gRsxHeight;
static uint32_t sPitch; // from one row of the picture to the next

static uint32_t *sColor[SCREENS], *sReadBack, sScreen;
static uint32_t sColorOffset[SCREENS], sDepthOffset, sReadBackOffset;
static uint8_t *sVertex[BUFFERS];
static uint32_t sVertexOffset[BUFFERS], sVertexUsed;
static uint32_t *sPoints[BUFFERS], sPointOffset[BUFFERS], sPointsUsed, sPointsGeneration = 1;
static uint32_t sBack, sLabel = 1, sFrameLabel[BUFFERS];
static bool sFlipPending, sQuit;
static uint32_t *sSegment[SEGMENTS], sSegmentOffset[SEGMENTS], sSegmentLabel[SEGMENTS];
static int sCurrentSegment = SEGMENTS - 1;
static void on_refresh(const u32 head), on_shown(const u32 head);

void (*gRsxSystemEvent)(u64 status);

static void on_system_event(u64 status, u64 param, void *user) {
    (void) param; (void) user;
    if (gRsxSystemEvent) gRsxSystemEvent(status);
    if (status == SYSUTIL_EXIT_GAME) sQuit = true;
}

// Commands up to here are not sent yet, as an SPU is still writing points they use
static uint32_t sAheadPut, sAheadJobs;

// Sends all commands, once the points they use are there
static void flush(void) {
    geo_jobs_wait();
    sAheadPut = 0;
    rsxFlushBuffer(gRsx);
}

// Sends what can be sent without waiting, to keep the graphics chip busy
void rsx_video_submit(void) {
    if (sAheadPut && geo_jobs_finished(sAheadJobs)) {
        __asm__ volatile("sync");
        ((volatile gcmControlRegister *) gcmGetControlRegister())->put = sAheadPut;
        sAheadPut = 0;
    }
    if (sAheadPut) return;
    if (geo_jobs_finished(geo_jobs_added())) { flush(); return; }
    u32 offset;
    if (rsxAddressToOffset(gRsx->current, &offset)) return;
    geo_jobs_kick();
    sAheadPut = offset;
    sAheadJobs = geo_jobs_added();
}

static uint32_t put_label(void) {
    rsxSetWriteBackendLabel(gRsx, LABEL, ++sLabel);
    flush();
    return sLabel;
}

static void wait_label(uint32_t value) {
    volatile uint32_t *label = (volatile uint32_t *) gcmGetLabelAddress(LABEL);
    while ((int32_t) (*label - value) < 0) usleep(50);
}

void rsx_video_finish(void) { wait_label(put_label()); }

// Commands go through four blocks in turn. The library would do the same inside one buffer, but
// its wrap-around hangs, so blocks are switched here, well before it would notice one is full.
static void next_segment(bool first) {
    int next = (sCurrentSegment + 1) % SEGMENTS;
    if (!first) sSegmentLabel[sCurrentSegment] = put_label();
    if (sSegmentLabel[next]) wait_label(sSegmentLabel[next]);
    rsxSetJumpCommand(gRsx, sSegmentOffset[next]);
    gRsx->begin = gRsx->current = sSegment[next];
    gRsx->end = sSegment[next] + SEGMENT_BYTES / 4 - 4;
    sCurrentSegment = next;
    flush();
}

void rsx_video_make_room(void) {
    if (gRsx->end - gRsx->current < COMMAND_ROOM) next_segment(false);
}

static bool set_mode(void) {
    static const u32 modes[] = { VIDEO_RESOLUTION_720, VIDEO_RESOLUTION_1080, VIDEO_RESOLUTION_480, VIDEO_RESOLUTION_576 };
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        videoResolution res;
        if (videoGetResolutionAvailability(VIDEO_PRIMARY, modes[i], VIDEO_ASPECT_AUTO, 0) != 1) continue;
        if (videoGetResolution(modes[i], &res)) continue;
        videoConfiguration config;
        memset(&config, 0, sizeof(config));
        config.resolution = modes[i];
        config.format = VIDEO_BUFFER_FORMAT_XRGB;
        config.aspect = VIDEO_ASPECT_AUTO;
        config.pitch = gcmGetTiledPitchSize(res.width * 4); // 1080 lines need rows a little longer than they are
        if (videoConfigure(VIDEO_PRIMARY, &config, NULL, 0)) continue;
        gRsxWidth = res.width;
        gRsxHeight = res.height;
        sPitch = config.pitch;
        return true;
    }
    return false;
}

static void set_target(uint32_t i) {
    gcmSurface s;
    memset(&s, 0, sizeof(s));
    // Not X8R8G8B8: blending there makes RPCS3-based emulators read the screen back in the shader.
    s.colorFormat = GCM_SURFACE_A8R8G8B8;
    s.colorTarget = GCM_SURFACE_TARGET_0;
    for (int c = 0; c < 4; c++) { s.colorLocation[c] = GCM_LOCATION_RSX; s.colorPitch[c] = 64; }
    s.colorOffset[0] = sColorOffset[i];
    s.colorPitch[0] = sPitch;
    s.depthFormat = GCM_SURFACE_ZETA_Z24S8;
    s.depthLocation = GCM_LOCATION_RSX;
    s.depthOffset = sDepthOffset;
    s.depthPitch = sPitch;
    s.type = GCM_SURFACE_TYPE_LINEAR;
    s.antiAlias = GCM_SURFACE_CENTER_1;
    s.width = gRsxWidth;
    s.height = gRsxHeight;
    rsxSetSurface(gRsx, &s);
}

// Rows laid out in tiles, which the RSX draws into with far fewer trips to memory
static void *alloc_picture(int region, bool depth, bool *tiles) {
    enum { TILE = 64 * 1024 };
    uint32_t bytes = (sPitch * ((gRsxHeight + 63) & ~63) + TILE - 1) & ~(TILE - 1);
    void *p = rsxMemalign(TILE, bytes);
    u32 offset = 0;
    if (!p) return NULL;
    rsxAddressToOffset(p, &offset);
    *tiles = !(offset & (TILE - 1)) && !gcmSetTileInfo(region, GCM_LOCATION_RSX, offset, bytes, sPitch, GCM_COMPMODE_DISABLED, 0, depth ? 2 : 0)
          && !gcmBindTile(region);
    return p;
}

bool rsx_video_init(void) {
    void *host = memalign(1024 * 1024, HOST_BYTES);
    if (!host) return false;
    rsxInit(&gRsx, LIBRARY_BYTES, HOST_BYTES, host);
    if (!gRsx) return false;
    for (int i = 0; i < SEGMENTS; i++) {
        u32 offset;
        sSegment[i] = (uint32_t *) ((uint8_t *) host + SEGMENT_START + i * SEGMENT_BYTES);
        rsxAddressToOffset(sSegment[i], &offset);
        sSegmentOffset[i] = offset;
    }
    next_segment(true);
    if (!set_mode()) return false;
    gcmSetFlipMode(GCM_FLIP_VSYNC);
    gcmSetVBlankHandler(on_refresh);
    gcmSetFlipHandler(on_shown);

    bool tiles[SCREENS + 1] = { false };
    rsx_video_finish();
    for (int i = 0; i < SCREENS; i++) {
        sColor[i] = alloc_picture(i, false, &tiles[i]);
        if (!sColor[i]) return false;
        rsxAddressToOffset(sColor[i], &sColorOffset[i]);
        gcmSetDisplayBuffer(i, sColorOffset[i], sPitch, gRsxWidth, gRsxHeight);
    }
    for (int i = 0; i < BUFFERS; i++) {
        sVertex[i] = rsxMemalign(128, RSX_VERTEX_BYTES);
        sPoints[i] = rsxMemalign(128, RSX_MAX_POINTS * RSX_POINT_WORDS * 4);
        if (!sVertex[i] || !sPoints[i]) return false;
        rsxAddressToOffset(sPoints[i], &sPointOffset[i]);
        rsxAddressToOffset(sVertex[i], &sVertexOffset[i]);
    }
    void *depth = alloc_picture(SCREENS, true, &tiles[SCREENS]);
    if (!depth) return false;
    rsxAddressToOffset(depth, &sDepthOffset);

#ifdef RSX_READBACK
    // only fits for the resolutions up to 720p; larger ones simply have no read-back
    if (gRsxWidth * 4 * gRsxHeight <= HOST_BYTES - READBACK_START) {
        sReadBack = (uint32_t *) ((uint8_t *) host + READBACK_START);
        rsxAddressToOffset(sReadBack, &sReadBackOffset);
    }
#endif
    geo_jobs_init();
    sysUtilRegisterCallback(0, on_system_event, NULL);
    gcmResetFlipStatus();
    set_target(sScreen);
    printf("rsx: %ux%u, tiles %d%d%d%d\n", gRsxWidth, gRsxHeight, tiles[0], tiles[1], tiles[2], tiles[3]);
    return true;
}

// ---------------------------------------------------------------- in step with the screen
// The game takes 30 steps a second, a screen shows 29.97 times two refreshes. Left alone the two drift past each other,
// and whenever they meet, pictures stay for one or three refreshes instead of two: the picture stutters although nothing
// is slow, for as long as it takes the steps to drift on. So the steps follow the screen, and a picture that is ready
// early waits until the one before it has been there for its time.
#define TICKS 79800000.0
static volatile uint32_t sRefreshAt, sRefreshes, sRefreshTicks, sShownAt;
volatile uint32_t gShown[4]; // pictures that stayed for one refresh, two, three, more: for the log
#ifdef PACE_TEST
int gPaceOff;
#endif
static int sHold;            // refreshes that each picture stays, 0: as it comes

static void on_refresh(const u32 head) {
    static u32 first = 0xffffffff; // of the two outputs only one counts
    if (first == 0xffffffff) first = head;
    if (head != first) return;
    const uint32_t now = slow_now(), took = now - sRefreshAt;
    sRefreshAt = now;
    if (took > (uint32_t) (TICKS / 80) && took < (uint32_t) (TICKS / 40)) sRefreshTicks = sRefreshTicks ? sRefreshTicks + ((int32_t) (took - sRefreshTicks) >> 5) : took;
    sRefreshes++;
}

static void on_shown(const u32 head) {
    (void) head;
    const uint32_t now = slow_now(), one = sRefreshTicks;
#ifdef PACE_TEST
    // The emulator shows a picture as soon as it is told to; a screen does at its next refresh. Counted as on a screen
    static uint32_t shown;
    const uint32_t at = sRefreshes + 1, stayed = at - shown;
    shown = at;
    gShown[stayed < 1 ? 0 : stayed > 4 ? 3 : stayed - 1]++;
    sShownAt = sRefreshAt + one;
    (void) now;
#else
    if (sShownAt && one) { uint32_t n = (now - sShownAt + one / 2) / one; gShown[n < 1 ? 0 : n > 4 ? 3 : n - 1]++; }
    sShownAt = now;
#endif
}

double rsx_video_keep_step(double start, double now, double step, int pictures) {
    sHold = 0;
#ifdef PACE_TEST
    if (gPaceOff) return start;
#endif
    const uint32_t ticks = sRefreshTicks;
    if (pictures != 1 || sRefreshes < 120 || !ticks) return start;
    const double one = ticks / TICKS;
    const int n = (int) (step / one + 0.5);
    if (n < 2 || step - n * one > step * 0.01 || n * one - step > step * 0.01) return start;
    sHold = n;
    // where the start lies between two refreshes; it belongs a millisecond behind one
    double off = start - (now - (uint32_t) (slow_now() - sRefreshAt) / TICKS) - 0.001;
    off -= one * (int) (off / one);
    if (off > one / 2) off -= one;
    if (off < -one / 2) off += one;
    return start - (off > 0.0003 ? 0.0003 : off < -0.0003 ? -0.0003 : off);
}

static void hold_picture(void) {
    const uint32_t ticks = sRefreshTicks;
    if (!sHold || !ticks) return;
    const int32_t until = ticks * (sHold - 1) + ticks / 8;
    for (int i = 0; (int32_t) (slow_now() - sShownAt) < until && i < 400; i++) usleep(100);
}

void rsx_video_begin_frame(void) {
    // the GPU may still be reading the vertices written two frames ago
    if (sFrameLabel[sBack]) SLOW(SLOW_CHIP, wait_label(sFrameLabel[sBack]));
    sVertexUsed = 0;
    sPointsUsed = 0;
    sPointsGeneration++;
    rsx_video_make_room();
    set_target(sScreen);
}

void rsx_video_end_frame(void) {
    rsx_video_make_room();
    // Not without end: the PS button's menu takes the screen for itself, and the word that a picture is shown can get lost there
    if (sFlipPending) SLOW(SLOW_FLIP, for (int i = 0; gcmGetFlipStatus() && i < 5000; i++) usleep(100));
    gcmResetFlipStatus();
    sFrameLabel[sBack] = put_label();
    flush();
    SLOW(SLOW_PAUSE, hold_picture());
    gcmSetFlip(gRsx, sScreen);
    flush();
    sFlipPending = true;
    sBack ^= 1;
    sScreen = (sScreen + 1) % SCREENS; // no longer shown: the picture before this one has been waited for above
    sysUtilCheckCallback();
}

bool rsx_video_quit_requested(void) { return sQuit; }

float *rsx_vertex_alloc(uint32_t bytes, uint32_t *offset) {
    bytes = (bytes + 63) & ~63;
    if (bytes > RSX_VERTEX_BYTES) return NULL;
    if (sVertexUsed + bytes > RSX_VERTEX_BYTES) { rsx_video_finish(); sVertexUsed = 0; }
    *offset = sVertexOffset[sBack] + sVertexUsed;
    float *p = (float *) (sVertex[sBack] + sVertexUsed);
    sVertexUsed += bytes;
    return p;
}

uint32_t rsx_points_generation(void) { return sPointsGeneration; }
uint32_t rsx_points_used(void) { return sPointsUsed; }
bool rsx_points_fit(uint32_t count) { return sPointsUsed + count <= RSX_MAX_POINTS; }
uint32_t rsx_points_offset(uint32_t first) { return sPointOffset[sBack] + first * RSX_POINT_WORDS * 4; }

void rsx_points_restart(void) {
    rsx_video_finish();
    sPointsUsed = 0;
    sPointsGeneration++;
}

uint32_t rsx_points_write(const void *vertices, uint32_t count, uint32_t number) {
    const uint32_t first = sPointsUsed;
    geo_jobs_copy(sPoints[sBack] + first * RSX_POINT_WORDS, vertices, count, number);
    sPointsUsed += count;
    return first;
}

const uint32_t *rsx_video_read_back(void) {
    if (!sReadBack) return NULL;
    rsxSetTransferImage(gRsx, GCM_TRANSFER_LOCAL_TO_MAIN, sReadBackOffset, gRsxWidth * 4, 0, 0,
                        sColorOffset[sScreen], sPitch, 0, 0, gRsxWidth, gRsxHeight, 4);
    rsx_video_finish();
    return sReadBack;
}
