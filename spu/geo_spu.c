// The SPU side of game/ps3/geo_jobs.c: sleeps until there are points to copy to graphics memory.
#ifndef GEO_TEST
#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#include <sys/spu_thread.h>
#endif
#include "../game/ps3/geo_jobs.h"

#define POINTS 512 // in a batch
#define GET 1      // tags; the two halves of the buffers take turns, so this one and the next
#define PUT 3
#define DONE 5

static struct GeoJob jobs[2][GEO_BATCH] __attribute__((aligned(128)));
static uint8_t in[2][POINTS * GEO_POINT + GEO_BATCH * 32] __attribute__((aligned(128)));
static uint8_t out[2][POINTS * GEO_POINT + 128] __attribute__((aligned(128)));
static uint32_t place[2][GEO_BATCH];
static struct GeoDone done __attribute__((aligned(128)));

static void wait_for(uint32_t tags) { mfc_write_tag_mask(tags); mfc_read_tag_status_all(); }

// Starts reading up to n jobs' points; returns how many. The first job without points ends it all.
static uint32_t begin(int half, uint32_t ring, uint32_t first, uint32_t n) {
    struct GeoJob *j = jobs[half];
    if (n > GEO_BATCH) n = GEO_BATCH;
    if (n > GEO_JOBS - first % GEO_JOBS) n = GEO_JOBS - first % GEO_JOBS;
    mfc_get(j, ring + first % GEO_JOBS * sizeof(*j), n * sizeof(*j), GET + half, 0, 0);
    wait_for(1 << (GET + half));
    uint32_t used = 0, points = 0, i;
    for (i = 0; i < n && j[i].count; i++) {
        // what is written at once has to lie in one piece
        if (points + j[i].count > POINTS || (i && j[i].to != j[i - 1].to + j[i - 1].count * GEO_POINT)) break;
        const uint32_t skip = j[i].from & 15, bytes = (skip + j[i].count * GEO_POINT + 15) & ~15u;
        mfc_get(in[half] + used, j[i].from - skip, bytes, GET + half, 0, 0);
        place[half][i] = used + skip;
        used += bytes;
        points += j[i].count;
    }
    return i;
}

static void finish(int half, uint32_t n) {
    const struct GeoJob *j = jobs[half];
    const uint32_t start = j[0].to, skip = start & 15;
    uint8_t *to = out[half] + skip;
    wait_for(1 << (GET + half) | 1 << (PUT + half)); // this batch's points, and the last writes from this half
    for (uint32_t i = 0; i < n; i++) {
        geo_convert((GeoEight *) to, (const GeoEight *) (in[half] + place[half][i]), j[i].count, j[i].number);
        to += j[i].count * GEO_POINT;
    }
    uint8_t *from = out[half] + skip;
    uint32_t left = to - from, at = start;
    if (skip) { mfc_put(from, at, 8, PUT + half, 0, 0); from += 8; at += 8; left -= 8; }
    if (left & ~15u) { mfc_put(from, at, left & ~15u, PUT + half, 0, 0); from += left & ~15u; at += left & ~15u; }
    if (left & 8) mfc_put(from, at, 8, PUT + half, 0, 0);
}

int main(uint64_t ring, uint64_t result, uint64_t c, uint64_t d) {
    (void) c; (void) d;
    uint32_t taken = 0; // jobs begun
    for (;;) {
        uint32_t added = spu_read_signal1();
        if (added == taken) continue;
        spu_write_decrementer(0xFFFFFFFF);
        const uint32_t before = done.busy;
        int half = 0;
        uint32_t n = begin(half, ring, taken, added - taken);
        while (n) {
            taken += n;
            // the next batch is on its way while this one is converted
            const uint32_t next = taken != added ? begin(!half, ring, taken, added - taken) : 0;
            finish(half, n);
            wait_for(1 << (PUT + half));
            done.jobs = taken;
            done.busy = before + (0xFFFFFFFF - spu_read_decrementer());
            mfc_put(&done, result, sizeof(done), DONE, 0, 0);
            wait_for(1 << DONE);
            half = !half;
            n = next;
        }
        if (taken != added) spu_thread_exit(0); // a job without points
    }
}
