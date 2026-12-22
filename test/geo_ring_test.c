// Runs game/ps3/geo_jobs.c with a pretend SPU that works at random moments and knows only what it was told.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GEO_TEST
typedef uint64_t u64; typedef uint32_t u32;
typedef struct { int a; const char *b; int c; struct { int x; } d; } sysSpuThreadGroupAttribute;
typedef struct { const char *a; int b, c; } sysSpuThreadAttribute;
typedef struct { u64 a, b, c, d; } sysSpuThreadArgument;
typedef int sys_spu_thread_t, sys_spu_group_t, sysSpuImage;
#define SPU_THREAD_ATTR_NONE 0
#define sysSpuInitialize(a, b) 0
#define sysSpuImageImport(a, b, c) 0
#define sysSpuThreadGroupCreate(a, b, c, d) (*(a) = 0, (void) (d), 0)
#define sysSpuImageClose(a) 0
#define sysSpuThreadInitialize(a, b, c, d, e, f) (*(a) = 0, (void) (e), (void) (f), 0)
#define sysSpuThreadGroupStart(a) 0
#define sysSpuThreadGroupDestroy(a) 0
#define sysSpuThreadGroupJoin(a, b, c) (*(b) = *(c) = 0)
static uint32_t told, clock_; static int gone; static void work(int all);
static int sysSpuThreadWriteSignal(int t, int n, uint32_t v);
#define sysUsleep(x) ((void) 0)
#define barrier(name) work(rand() % 3 == 0)
static uint32_t ticks(void) { return clock_ += 7; }
static uint8_t src[4 << 20] __attribute__((aligned(4096))), dst[4 << 20] __attribute__((aligned(4096))), want[4 << 20];
#define at(a) ((GeoEight *) ((a) - (uint32_t) (uintptr_t) src < sizeof(src) ? src + ((a) - (uint32_t) (uintptr_t) src) : dst + ((a) - (uint32_t) (uintptr_t) dst)))
#include "../game/ps3/geo_jobs.c"
static struct GeoJob seen[GEO_JOBS]; static uint32_t taken, jobs; // as they were when it was told
static int sysSpuThreadWriteSignal(int t, int n, uint32_t v) {
    if (gone) return 1;
    assert(v - sDone.jobs <= GEO_JOBS);
    for (uint32_t i = told; i != v; i++) seen[i % GEO_JOBS] = sRing[i % GEO_JOBS];
    told = v; return 0;
}
static void work(int all) {
    for (int n = all ? GEO_JOBS : rand() % 40; n && taken != told; n--, taken++, jobs++) {
        struct GeoJob *j = &sRing[taken % GEO_JOBS];
        assert(!memcmp(j, &seen[taken % GEO_JOBS], sizeof(*j)) && j->count && j->count <= GEO_MOST);
        geo_convert((GeoEight *) (dst + (j->to - (uint32_t) (uintptr_t) dst)), (GeoEight *) (src + (j->from - (uint32_t) (uintptr_t) src)), j->count, j->number);
        sDone.jobs = taken + 1;
    }
}
int main(void) {
    srand(3); for (uint32_t i = 0; i < sizeof(src); i++) src[i] = rand() >> 7;
    assert(geo_jobs_init()); long pieces = 0;
    for (int f = 0; f < 700; f++) {
        if (f == 650) gone = 1; // the PPU has to finish what it did not
        geo_jobs_frame(false); uint32_t to = 0, from = 0, number = 0, n = rand() % 6000;
        for (uint32_t i = 0; i < n; i++, pieces++) {
            uint32_t count = rand() % 64 + 1; if (rand() % 12 == 0) from = rand() % 400000 * 8; if (rand() % 90 == 0) number = rand() % 32; if (rand() % 400 == 0) to += 8 * (rand() % 3);
            uint32_t odd = rand() % 500 == 0 ? 4 : 0; // not where an SPU can read
            if (from + odd + count * 24 > sizeof(src)) from = 0; if (to + count * 24 > sizeof(dst)) break;
            geo_convert((GeoEight *) (want + to), (GeoEight *) (src + from + odd), count, number);
            geo_jobs_copy(dst + to, src + from + odd, count, number);
            to += count * 24; from += count * 24;
            if (rand() % 50 == 0) work(0);
            if (rand() % 700 == 0) { geo_jobs_kick(); uint32_t a = geo_jobs_added(); if (rand() % 2) { geo_jobs_wait(); assert(geo_jobs_finished(a)); assert(!memcmp(dst, want, to)); } }
        }
        geo_jobs_wait(); assert(!memcmp(dst, want, to)); geo_jobs_frame(true);
    }
    printf("PASS: %ld pieces became %u jobs\n", pieces, jobs); return 0;
}
