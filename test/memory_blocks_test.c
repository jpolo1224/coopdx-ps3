// Random work for game/ps3/memory_blocks.c, checking that nothing overwrites anything and that all of it goes back
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif
void *ps3_lua_alloc(void *, void *, size_t, size_t);
void *__wrap_malloc(size_t); void *__wrap_calloc(size_t, size_t); void *__wrap_realloc(void *, size_t); void __wrap_free(void *);
void ps3_memory_blocks(size_t *, size_t *);
static size_t limit = (size_t) -1, inSystem; static long heapCount;
static struct { void *p; size_t n; } given[4096];
void system_wait(void) {}
void *system_get(size_t n) {
    if (n & 0xffff) abort();
    if (inSystem + n > limit) return NULL;
    int i = 0; while (given[i].p) i++;
    void *p; if (posix_memalign(&p, 65536, n)) return NULL;
    memset(p, 0xa5, n); given[i].p = p; given[i].n = n; inSystem += n; return p;
}
void system_give(void *p) { for (int i = 0; i < 4096; i++) if (given[i].p == p) { inSystem -= given[i].n; given[i].p = NULL; memset(p, 0x5a, 64); free(p); return; } abort(); }
static int heapFull; // the heap gives nothing more either
void *__real_malloc(size_t n) { if (heapFull) return NULL; void *p = malloc(n); heapCount += !!p; return p; }
void *__real_calloc(size_t a, size_t b) { if (heapFull) return NULL; void *p = calloc(a, b); heapCount += !!p; return p; }
void *__real_realloc(void *p, size_t n) { if (heapFull && n) return NULL; if (!p) heapCount++; else if (!n) heapCount--; return realloc(p, n); }
void *memalign(size_t a, size_t n) { if (heapFull) return NULL; void *p; if (posix_memalign(&p, a, n)) return NULL; heapCount++; return p; }
void __real_free(void *p) { if (p) { heapCount--; free(p); } }
#ifdef __APPLE__
size_t malloc_usable_size(void *p) { return malloc_size(p); }
#endif

#define N 20000
static struct { uint8_t *p; size_t n; uint8_t v; } item[N];
static uint32_t seed = 1; static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static size_t size(void) { uint32_t k = rnd() % 1000; return 1 + (k < 900 ? rnd() % 600 : k < 990 ? rnd() % 60000 : k < 998 ? rnd() % 600000 : rnd() % 5000000); }
static void check(int i, size_t n) { for (size_t k = 0; k < n; k += (n > 4096 ? 509 : 1)) if (item[i].p[k] != item[i].v) { printf("FAIL: item %d of %zu changed at %zu\n", i, item[i].n, k); exit(1); } if (n && item[i].p[n - 1] != item[i].v) { puts("FAIL: end"); exit(1); } }
void ps3_memory_put_aside(void); int ps3_memory_was_short(void); int ps3_memory_short(void);
#define NEED(x) do { if (!(x)) { printf("FAIL: line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
// Nothing left anywhere but what was put aside
static void spare(void) {
    enum { ASIDE = 3 << 20, MB = 1 << 20 };
    void *p, *q;
    for (int kind = 0; kind < 4; kind++) {
        ps3_memory_put_aside(); ps3_memory_put_aside();
        NEED(inSystem == ASIDE && !ps3_memory_short());
        p = kind == 2 ? __wrap_malloc(MB) : kind == 3 ? ps3_lua_alloc(0, 0, 0, MB) : NULL;
        if (p) memset(p, 7, MB);
        limit = inSystem; heapFull = 1;
        if (kind == 0) q = __wrap_malloc(MB);
        else if (kind == 1) { q = __wrap_calloc(1, MB); NEED(q); for (int i = 0; i < MB; i++) NEED(!((char *) q)[i]); }
        else if (kind == 2) q = __wrap_realloc(p, 2 * MB);
        else { // Lua is refused once, so that it clears up first; making something smaller meanwhile is not an answer to that
            NEED(!ps3_lua_alloc(0, p, MB, 2 * MB) && !ps3_memory_short());
            void *small = ps3_lua_alloc(0, p, MB, MB - 100); NEED(small == p);
            q = ps3_lua_alloc(0, p, MB - 100, 2 * MB);
        }
        NEED(q && ps3_memory_short() && ps3_memory_was_short() && !ps3_memory_was_short());
        if (p) for (int i = 0; i < MB - 100; i++) NEED(((char *) q)[i] == 7);
        NEED(!__wrap_malloc(4 * MB) && ps3_memory_was_short()); // all gone: told so, and no more
        limit = (size_t) -1; heapFull = 0;
        if (kind == 3) ps3_lua_alloc(0, q, 2 * MB, 0); else __wrap_free(q);
        NEED(!inSystem && !heapCount);
    }
    puts("put aside: ok");
}

int main(void) {
    spare();
    for (int lua = 0; lua < 2; lua++) for (int round = 0; round < 3; round++) {
        limit = round == 1 ? 8 << 20 : (size_t) -1; // the second time the system has little left
        for (long step = 0; step < 2000000; step++) {
            int i = rnd() % N; size_t n = rnd() % 3 ? size() : 0;
            if (item[i].p) check(i, item[i].n);
            uint8_t *p;
            if (lua) p = ps3_lua_alloc(0, item[i].p, item[i].p ? item[i].n : rnd() % 9, n);
            else if (!n) { __wrap_free(item[i].p); p = NULL; }
            else if (!item[i].p && rnd() % 2) { p = __wrap_calloc(1, n); for (size_t k = 0; k < n; k += 97) if (p[k]) { puts("FAIL: calloc"); return 1; } }
            else p = __wrap_realloc(item[i].p, n);
            if (n && !p) { puts("FAIL: no memory"); return 1; }
            if (n && item[i].p) { size_t keep = n < item[i].n ? n : item[i].n; item[i].p = p; check(i, keep); }
            if (n && lua && ((uintptr_t) p & 15)) { puts("FAIL: not on 16"); return 1; }
            item[i].p = p; item[i].n = n; item[i].v = rnd();
            if (p) memset(p, item[i].v, n);
        }
        for (int i = 0; i < N; i++) if (item[i].p) { check(i, item[i].n); if (lua) ps3_lua_alloc(0, item[i].p, item[i].n, 0); else __wrap_free(item[i].p); item[i].p = NULL; }
        size_t big, pages; ps3_memory_blocks(&big, &pages);
        if (inSystem || heapCount || big || pages) { printf("FAIL: left over: %zu in the system, %ld in the heap, %zu big, %zu pages\n", inSystem, heapCount, big, pages); return 1; }
        printf("%s, round %d: ok\n", lua ? "Lua" : "C", round);
    }
    puts("PASS"); return 0;
}
