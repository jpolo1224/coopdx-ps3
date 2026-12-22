// Test builds only (tools/memtrack.on): which code asked for the memory that is in use, and what grew.
#ifdef MEMTRACK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <malloc.h>
#include <sys/systime.h>

void *__real_malloc(size_t n); void *__real_calloc(size_t a, size_t b); void *__real_realloc(void *p, size_t n);
void *__real_memalign(size_t a, size_t n); void __real_free(void *p);
extern int luaL_newstate(void);

#define BLOCKS (1u << 18)
#define SITES 8192
#define DEPTH 5
static struct { uint32_t at, size, site; } sBlock[BLOCKS];
static struct { uint32_t from[DEPTH]; int32_t bytes, count, bytesThen, countThen; } sSite[SITES];
static uint32_t sBlocks, sSites, sLost;
static volatile int sLock;
static volatile int sOn; // starting up alone uses thousands of places once
void memtrack_start(void) { sOn = 1; }

static void lock(void) { while (__sync_lock_test_and_set(&sLock, 1)) sysUsleep(30); }
static void unlock(void) { __sync_lock_release(&sLock); }
static uint32_t place(uint32_t at) { return ((at >> 4) * 2654435761u) >> 14; }

static uint32_t site(uint64_t *frame) {
    uint32_t from[DEPTH] = { 0 };
    for (int i = 0; i < DEPTH; i++) {
        uint64_t *up = (uint64_t *) frame[0];
        if ((uint64_t) up <= (uint64_t) frame || (uint64_t) up > 0xf0000000ull || ((uint64_t) up & 7)) break;
        from[i] = (uint32_t) up[2];
        frame = up;
    }
    if (!from[0]) from[0] = 1; // not known
    uint32_t h = 0;
    for (int i = 0; i < DEPTH; i++) h = (h ^ from[i]) * 16777619u;
    for (uint32_t i = h % SITES, n = 0; n < SITES; i = (i + 1) % SITES, n++) {
        if (!sSite[i].from[0]) { if (sSites > SITES - 64) break; sSites++; memcpy(sSite[i].from, from, sizeof(from)); return i; }
        if (!memcmp(sSite[i].from, from, sizeof(from))) return i;
    }
    return SITES;
}

static void add(void *p, size_t n, uint64_t *frame) {
    if (!p || !sOn) return;
    lock();
    uint32_t s = site(frame);
    if (s == SITES || sBlocks > BLOCKS / 4 * 3) sLost += n;
    else {
        uint32_t i = place((uint32_t)(uintptr_t) p);
        while (sBlock[i].at) i = (i + 1) & (BLOCKS - 1);
        sBlock[i].at = (uint32_t)(uintptr_t) p; sBlock[i].size = n; sBlock[i].site = s;
        sBlocks++; sSite[s].bytes += n; sSite[s].count++;
    }
    unlock();
}

static void drop(void *p) {
    uint32_t at = (uint32_t)(uintptr_t) p;
    if (!at || !sOn) return;
    lock();
    uint32_t i = place(at);
    while (sBlock[i].at && sBlock[i].at != at) i = (i + 1) & (BLOCKS - 1);
    if (sBlock[i].at) {
        sSite[sBlock[i].site].bytes -= sBlock[i].size; sSite[sBlock[i].site].count--; sBlocks--;
        for (uint32_t j = i;;) { // close the gap
            sBlock[i].at = 0;
            for (;;) {
                j = (j + 1) & (BLOCKS - 1);
                if (!sBlock[j].at) goto done;
                uint32_t k = place(sBlock[j].at);
                if (i <= j ? (i < k && k <= j) : (i < k || k <= j)) continue;
                break;
            }
            sBlock[i] = sBlock[j]; i = j;
        }
    }
done:
    unlock();
}

#define FRAME ((uint64_t *) __builtin_frame_address(0))
// Lua counts its own memory. Its allocator sits right beside luaL_newstate.
static int lua(void *from) {
    uint32_t *entry = (uint32_t *) (void *) luaL_newstate; // a function pointer leads to its address, in 32 or 64 bits
    int64_t d = (int64_t)(uintptr_t) from - (int64_t) (entry[0] ? entry[0] : entry[1]);
    return d > -0x600 && d < 0x600;
}

void *__wrap_malloc(size_t n) { void *p = __real_malloc(n); add(p, n, FRAME); return p; }
void *__wrap_calloc(size_t a, size_t b) { void *p = __real_calloc(a, b); add(p, a * b, FRAME); return p; }
void *__wrap_memalign(size_t a, size_t n) { void *p = __real_memalign(a, n); add(p, n, FRAME); return p; }
void __wrap_free(void *p) { drop(p); __real_free(p); }
void *__wrap_realloc(void *p, size_t n) {
    if (lua(__builtin_return_address(0))) return __real_realloc(p, n);
    drop(p);
    void *q = __real_realloc(p, n);
    if (q || n) add(q, n, FRAME);
    return q;
}

// what: 0 remember, 1 what grew since then
void memtrack_report(int grew) {
    static uint32_t shown[SITES / 32];
    memset(shown, 0, sizeof(shown));
    int64_t all = 0;
    lock();
    for (int i = 0; i < SITES; i++) { all += sSite[i].bytes; if (!grew) { sSite[i].bytesThen = sSite[i].bytes; sSite[i].countThen = sSite[i].count; } }
    unlock();
    printf("track: %.1f MB known in %u blocks, %u places, %u bytes lost\n", all / 1048576.0, sBlocks, sSites, sLost);
    for (int n = 0; n < 24; n++) {
        int best = -1; int32_t most = 16384;
        for (int i = 0; i < SITES; i++) {
            int32_t v = grew ? sSite[i].bytes - sSite[i].bytesThen : sSite[i].bytes;
            if (v > most && !(shown[i / 32] >> (i % 32) & 1)) { most = v; best = i; }
        }
        if (best < 0) break;
        shown[best / 32] |= 1u << (best % 32);
        printf("track %s %d KB in %d:", grew ? "+" : "=", most >> 10, grew ? sSite[best].count - sSite[best].countThen : sSite[best].count);
        for (int k = 0; k < DEPTH; k++) printf(" 0x%08x", sSite[best].from[k]);
        printf("\n");
    }
}
#endif
