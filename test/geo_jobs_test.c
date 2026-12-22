// Runs spu/geo_spu.c on this computer, with memory transfers that hold it to the real rules, and with
// the ring filled the way game/ps3/geo_jobs.c does.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#define GEO_TEST
static uint8_t mem[24 << 20] __attribute__((aligned(4096))); // addresses are places in here
static uint32_t pendingSignal, tagsAsked, transfers; static jmp_buf stopped, slept; static int asleep;
// Reads happen as late as allowed, when their tag is waited for; writes too
static struct { int put, tag; void *ls; uint32_t ea, n; uint8_t was[16384]; } q[256]; static int nq;
static void rules(void *ls, uint64_t ea, uint32_t n) {
    assert(((uintptr_t) ls & 15) == (ea & 15) && n <= 16384 && ea + n <= sizeof(mem));
    assert(n == 1 || n == 2 || n == 4 || n == 8 ? (ea & (n - 1)) == 0 : n && !(n & 15) && !(ea & 15));
}
static void xfer(int put, void *ls, uint64_t ea, uint32_t n, int tag) { rules(ls, ea, n); assert(nq < 256); q[nq].put = put; q[nq].tag = tag; q[nq].ls = ls; q[nq].ea = ea; q[nq].n = n; if (put) memcpy(q[nq].was, ls, n); nq++; transfers++; }
#define mfc_get(ls, ea, n, tag, a, b) xfer(0, ls, ea, n, tag)
#define mfc_put(ls, ea, n, tag, a, b) xfer(1, ls, ea, n, tag)
#define mfc_write_tag_mask(m) (tagsAsked = (m))
static void mfc_read_tag_status_all(void) {
    int k = 0;
    for (int i = 0; i < nq; i++) {
        if (!(tagsAsked >> q[i].tag & 1)) { if (k != i) q[k] = q[i]; k++; continue; }
        if (q[i].put) { assert(!memcmp(q[i].was, q[i].ls, q[i].n)); memcpy(mem + q[i].ea, q[i].ls, q[i].n); } // not touched while on its way
        else memcpy(q[i].ls, mem + q[i].ea, q[i].n);
    }
    nq = k;
}
static uint32_t nextSignal(void);
#define spu_read_signal1 nextSignal
#define spu_write_decrementer(x) ((void) 0)
#define spu_read_decrementer() 0xFFFFFFF0u
#define spu_thread_exit(x) longjmp(stopped, 1)
#define main spu_main
#include "../spu/geo_spu.c"
#undef main

enum { RING = 0, RESULT = 128 * 1024, SRC = 1 << 20, DST = 12 << 20 };
static uint8_t want[12 << 20]; static uint32_t added, to = DST; static int round_, rounds = 3000; static long points;
static uint32_t rnd(uint32_t n) { return rand() % n; }
static uint32_t nextSignal(void) {
    assert(nq == 0);
    const struct GeoDone *d = (void *) (mem + RESULT);
    assert(d->jobs == added); // all done before it sleeps
    if (round_ % 50 == 0) { assert(!memcmp(mem + DST, want, sizeof(want))); }
    struct GeoJob *ring = (void *) (mem + RING);
    if (round_++ == rounds) { ring[added % GEO_JOBS].count = 0; return ++added; }
    if (rnd(8) == 0) to = DST + rnd(1000) * 8 + rnd(2) * (4 << 20); // the other frame's half, or a gap
    int n = rnd(10) == 0 ? GEO_JOBS - 1 : rnd(300) + 1; if (rnd(20) == 0) return added; // told twice
    for (int i = 0; i < n; i++) {
        uint32_t count = rnd(6) == 0 ? 1 : rnd(64) + 1; if (rnd(20) == 0) count = rnd(3) ? rnd(GEO_MOST) + 1 : GEO_MOST;
        if (to + count * 24 > DST + (12 << 20) - 4096) to = DST;
        if (rnd(300) == 0) to += 8 * (rnd(4) + 1); // a job the PPU did itself
        struct GeoJob *j = &ring[added % GEO_JOBS];
        j->from = SRC + rnd((8 << 20) / 8) * 8; j->to = to; j->count = count; j->number = rnd(32) * 13;
        for (uint32_t k = 0; k < count; k++) { // told by the fields, not by the code under test
            const uint8_t *v = mem + j->from + k * 24; uint8_t *w = want + (to - DST) + k * 24;
            memcpy(w, v, 12); memcpy(w + 12, &j->number, 2); memcpy(w + 14, v + 14, 2); memcpy(w + 16, v + 16, 2); w[18] = w[19] = 0; memcpy(w + 20, v + 18, 4);
        }
        to += count * 24; points += count; added++;
    }
    return added;
}
int main(void) {
    srand(5); for (uint32_t i = SRC; i < DST; i++) mem[i] = rand() >> 7;
    ((struct GeoDone *) (mem + RESULT))->jobs = 0;
    if (!setjmp(stopped)) spu_main(RING, RESULT, 0, 0);
    printf("PASS: %u jobs, %ld points, %u transfers\n", added, points, transfers); return 0;
}
