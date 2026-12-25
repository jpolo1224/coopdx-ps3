// Memory that does not go to pieces. The C library's heap only ever grows: what is given back stays in it, in
// pieces between the things still in use. After a few big lobbies 108 MB were free and a model of 4 MB did not
// fit. So:
//  - anything of 256 KB or more comes from the system and goes straight back to it;
//  - Lua's many small things live in pages of their own, which go back as soon as they are empty;
//  - a little is put aside. When nothing else is left it is handed out, and the game leaves the lobby at the
//    next picture instead of ending at the first thing that did not get its memory.
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <malloc.h>

#ifdef MEMORY_TEST
void *system_get(size_t size); void system_give(void *at); void system_wait(void);
size_t malloc_usable_size(void *p);
#else
#include <ppu-lv2.h>
#include <sys/systime.h>
static void *system_get(size_t size) { // whole steps of 64 KB
    volatile uint32_t at = 0;
    lv2syscall3(348, size, 0x200, (uint64_t) (uintptr_t) &at);
    return (int32_t) p1 ? NULL : (void *) (uintptr_t) at;
}
static void system_give(void *at) { lv2syscall1(349, (uint64_t) (uintptr_t) at); }
static void system_wait(void) { sysUsleep(30); }
#endif

void *__real_malloc(size_t n); void *__real_calloc(size_t a, size_t b); void *__real_realloc(void *p, size_t n);
void *memalign(size_t a, size_t n); void __real_free(void *p);

// ---------------------------------------------------------------- big blocks
#define BIG (256 * 1024)
#define STEP 0x10000
#define BLOCKS 512
static struct { void *at; size_t size; } sBig[BLOCKS];
static int sBigs; // the highest one in use, plus one
static size_t sBigBytes;
static volatile int sLock;
static void lock(void) { while (__sync_lock_test_and_set(&sLock, 1)) system_wait(); }
static void unlock(void) { __sync_lock_release(&sLock); }

// ---------------------------------------------------------------- what is put aside
#define SPARE (3 * 1024 * 1024)
static void *sSpare;
static volatile int sShort;

void ps3_memory_put_aside(void) {
    if (sSpare) return;
    void *at = system_get(SPARE);
    lock(); if (!sSpare) { sSpare = at; at = NULL; } unlock();
    if (at) system_give(at);
}

static int use_spare(void) {
    lock(); void *at = sSpare; sSpare = NULL; unlock();
    sShort = 1;
    if (at) system_give(at);
    return at != NULL;
}

// Whether something did not get its memory since the last time this was asked
int ps3_memory_was_short(void) { return __sync_lock_test_and_set(&sShort, 0); }
int ps3_memory_short(void) { return sShort; }

static void *big_get(size_t n) {
    size_t size = (n + STEP - 1) & ~(size_t) (STEP - 1);
    if (size < n) return NULL;
    lock();
    int i = 0;
    while (i < sBigs && sBig[i].at) i++;
    void *at = i < BLOCKS ? system_get(size) : NULL;
    if (at) {
        sBig[i].at = at; sBig[i].size = size; sBigBytes += size;
        if (i == sBigs) sBigs++;
    }
    unlock();
    return at;
}

// The size of a big block, 0 for anything else
static size_t big_size(void *p, int give) {
    if (!p || ((uintptr_t) p & (STEP - 1))) return 0;
    size_t size = 0;
    lock();
    for (int i = 0; i < sBigs; i++) {
        if (sBig[i].at != p) continue;
        size = sBig[i].size;
        if (give) {
            system_give(p);
            sBig[i].at = NULL; sBigBytes -= size;
            while (sBigs && !sBig[sBigs - 1].at) sBigs--;
        }
        break;
    }
    unlock();
    return size;
}

static void *get(size_t n) {
    void *p = n >= BIG ? big_get(n) : NULL;
    return p ? p : __real_malloc(n);
}

void *__wrap_malloc(size_t n) {
    void *p = get(n);
    if (!p && n && use_spare()) p = get(n);
    return p;
}

void *__wrap_calloc(size_t a, size_t b) {
    size_t n;
    if (__builtin_mul_overflow(a, b, &n)) return NULL;
    void *p = n >= BIG ? big_get(n) : NULL;
    if (p) return memset(p, 0, n);
    p = __real_calloc(a, b);
    if (!p && n && use_spare()) { p = get(n); if (p) memset(p, 0, n); }
    return p;
}

void __wrap_free(void *p) { if (!big_size(p, 1)) __real_free(p); }

static void *resize(void *p, size_t n) {
    if (!p) return get(n);
    size_t was = big_size(p, 0);
    if (!was && n < BIG) return __real_realloc(p, n);
    if (!n) { __wrap_free(p); return NULL; }
    if (was && n <= was && n > was / 2) return p;
    if (!was) {
        void *q = big_get(n);
        if (!q) return __real_realloc(p, n);
        was = malloc_usable_size(p);
        memcpy(q, p, was < n ? was : n);
        __real_free(p);
        return q;
    }
    void *q = get(n);
    if (!q) return n <= was ? p : NULL;
    memcpy(q, p, was < n ? was : n);
    __wrap_free(p);
    return q;
}

void *__wrap_realloc(void *p, size_t n) {
    void *q = resize(p, n);
    if (!q && n && use_spare()) q = resize(p, n);
    return q;
}

// ---------------------------------------------------------------- Lua
#define PAGE 16384
#define SMALL 512 // up to here in pages, by size in steps of 16
#define KINDS (SMALL / 16)
#define CHUNKS 512
typedef struct Page { struct Page *next, *prev; void *free; uint16_t kind, used, fresh, chunk; } Page; // fresh: never used yet
#define FIRST ((sizeof(Page) + 15) & ~15u)
typedef struct { Page *free; uint8_t *at; uint16_t pages, spare; uint8_t fromHeap; } Chunk;
static Chunk sChunk[CHUNKS];
static int sChunks;
static Page *sOpen[KINDS]; // pages with room
static size_t sPageBytes;

static void link_page(Page **list, Page *page) {
    page->prev = NULL; page->next = *list;
    if (*list) (*list)->prev = page;
    *list = page;
}
static void unlink_page(Page **list, Page *page) {
    if (page->prev) page->prev->next = page->next; else *list = page->next;
    if (page->next) page->next->prev = page->prev;
}

static Page *new_page(void) {
    // the fullest chunk first, so that the others can empty
    Chunk *best = NULL;
    for (int i = 0; i < sChunks; i++) {
        Chunk *c = &sChunk[i];
        if (c->at && c->spare && (!best || c->spare < best->spare)) best = c;
    }
    if (!best) {
        int i = 0;
        while (i < sChunks && sChunk[i].at) i++;
        if (i == CHUNKS) return NULL;
        size_t size = 1024 * 1024;
        uint8_t *at = system_get(size);
        int fromHeap = !at;
        // nothing left there: the pieces in the heap will do, whatever their size
        while (!at && size >= PAGE) { at = memalign(PAGE, size); if (!at) size /= 4; }
        if (!at) return NULL;
        best = &sChunk[i];
        *best = (Chunk) { NULL, at, size / PAGE, size / PAGE, fromHeap };
        for (int k = best->pages; k--;) { Page *page = (Page *) (at + k * PAGE); page->chunk = i; link_page(&best->free, page); }
        if (i == sChunks) sChunks++;
        sPageBytes += size;
    }
    Page *page = best->free;
    unlink_page(&best->free, page);
    best->spare--;
    return page;
}

static void drop_page(Page *page) {
    Chunk *c = &sChunk[page->chunk];
    link_page(&c->free, page);
    if (++c->spare < c->pages) return;
    if (c->fromHeap) __real_free(c->at); else system_give(c->at);
    sPageBytes -= (size_t) c->pages * PAGE;
    c->at = NULL;
    while (sChunks && !sChunk[sChunks - 1].at) sChunks--;
}

static unsigned sMany[SMALL / 16]; // how many things of each size

static void *small_get(size_t n) {
    int kind = (n - 1) / 16;
    size_t size = (kind + 1) * 16;
    Page *page = sOpen[kind];
    if (!page) {
        page = new_page();
        if (!page) return NULL;
        page->free = NULL; page->kind = kind; page->used = 0; page->fresh = (PAGE - FIRST) / size;
        link_page(&sOpen[kind], page);
    }
    void *p = page->free;
    if (p) page->free = *(void **) p; else p = (uint8_t *) page + FIRST + --page->fresh * size;
    page->used++;
    sMany[kind]++;
    if (!page->free && !page->fresh) unlink_page(&sOpen[kind], page);
    return p;
}

static void small_give(void *p) {
    Page *page = (Page *) ((uintptr_t) p & ~(uintptr_t) (PAGE - 1));
    int full = !page->free && !page->fresh;
    *(void **) p = page->free;
    page->free = p;
    sMany[page->kind]--;
    if (full) link_page(&sOpen[page->kind], page);
    if (!--page->used) { unlink_page(&sOpen[page->kind], page); drop_page(page); }
}

// While scripts load, this is called now and then. (A Lua count hook would do, but slows down every instruction.)
void (*ps3_lua_busy)(void);

// Lua always knows how big a thing was, so nothing has to be written down beside it
static void *lua_get(void *p, size_t was, size_t n) {
    static unsigned calls;
    if (ps3_lua_busy && !(++calls & 1023)) ps3_lua_busy();
    if (!p) was = 0;
    if (!n) {
        if (p) { if (was <= SMALL) small_give(p); else __wrap_free(p); }
        return NULL;
    }
    if (was > SMALL && n > SMALL) return resize(p, n);
    if (was && n <= SMALL && was <= SMALL && (was - 1) / 16 == (n - 1) / 16) return p;
    void *q = n <= SMALL ? small_get(n) : get(n);
    if (!q || !p) return q;
    memcpy(q, p, was < n ? was : n);
    if (was <= SMALL) small_give(p); else __wrap_free(p);
    return q;
}

// Told that there is no memory, Lua clears up and asks once more. Only then is what was put aside used.
void *ps3_lua_alloc(void *unused, void *p, size_t was, size_t n) {
    (void) unused;
    static int refused;
    if (!p) was = 0;
    void *q = lua_get(p, was, n);
    if (q || !n) { if (n > was) refused = 0; return q; } // clearing up may make things smaller
    if (!refused) { refused = 1; return NULL; }
    refused = 0;
    return use_spare() ? lua_get(p, was, n) : NULL;
}

// In bytes: big blocks and Lua's pages
void ps3_memory_blocks(size_t *big, size_t *pages) { *big = sBigBytes; *pages = sPageBytes; }

// The sizes that take the most in Lua's pages, for the log
void ps3_memory_sizes(char *out, size_t n) {
    unsigned char seen[SMALL / 16] = { 0 };
    *out = 0;
    for (int r = 0; r < 5; r++) {
        int best = -1;
        for (int k = 0; k < SMALL / 16; k++) {
            if (!seen[k] && sMany[k] && (best < 0 || sMany[k] * (k + 1) > sMany[best] * (best + 1))) best = k;
        }
        if (best < 0) return;
        seen[best] = 1;
        size_t at = strlen(out);
        snprintf(out + at, n - at, "%s%u of %d bytes", r ? ", " : "", sMany[best], (best + 1) * 16);
    }
}
