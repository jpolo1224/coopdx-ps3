// Level geometry on its way to graphics memory: an SPU copies it, so the main processor does not have to
// touch it. Shared by the PPU (geo_jobs.c), the SPU (spu/geo_spu.c) and the tests.
#ifndef GEO_JOBS_H
#define GEO_JOBS_H
#include <stdbool.h>
#include <stdint.h>

#define GEO_POINT 24   // bytes of a Vtx, and of a point
#define GEO_JOBS 4096  // in the ring, a power of two
#define GEO_BATCH 32   // jobs the SPU takes at a time
#define GEO_MOST 512   // points in a job, and in what the SPU takes at a time

struct GeoJob {
    uint32_t from, to;      // addresses, both multiples of 8
    uint16_t count, number; // points, at most GEO_MOST; the block of constants they use
    uint32_t pad;
};

struct GeoDone {
    volatile uint32_t jobs; // finished so far
    uint32_t busy;          // ticks of the SPU's clock (79.8 MHz) spent on them
    uint32_t pad[2];
};

typedef uint64_t __attribute__((may_alias)) GeoEight;

// A point is a Vtx with its flag replaced by the block's number, and its color two bytes further on
static inline void geo_convert(GeoEight *to, const GeoEight *from, uint32_t count, uint64_t number) {
    for (const GeoEight *end = from + count * 3; from < end; from += 3, to += 3) {
#ifdef __PPU__
        __builtin_prefetch(from + 48); // three lines ahead
#endif
        const uint64_t a = from[0], b = from[1], c = from[2];
        to[0] = a;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        to[1] = (b & ~0xFFFF0000ull) | number << 16;
        to[2] = (c & 0xFFFFull << 48) | (c >> 16 & 0xFFFFFFFFull);
#else
        to[1] = (b & ~(0xFFFFull << 32)) | number << 32;
        to[2] = (c & 0xFFFFull) | (c >> 16 & 0xFFFFFFFFull) << 32;
#endif
    }
}

#ifndef __SPU__
bool geo_jobs_init(void);   // without it, or if it fails, the PPU does the work
void geo_jobs_copy(void *to, const void *from, uint32_t count, uint32_t number);
uint32_t geo_jobs_added(void);          // how many there have been
bool geo_jobs_finished(uint32_t added); // whether that many are done
void geo_jobs_kick(void);
void geo_jobs_wait(void);   // until all are done
void geo_jobs_stop(void);
void geo_jobs_frame(bool ended); // around a picture: a line in the log now and then
#endif
#endif
