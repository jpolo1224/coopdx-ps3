#include <stdio.h>
#include <sys/spu.h>
#include <sys/systime.h>
#include "geo_jobs.h"
#include "geo_spu_bin.h" // made from spu/geo_spu.c by tools/build-spu.sh

// between two signals, as each is a system call
#define KICK_POINTS 6000
#define KICK_JOBS 128

static struct GeoJob sRing[GEO_JOBS] __attribute__((aligned(128)));
static struct GeoDone sDone __attribute__((aligned(128)));
static uint32_t sAdded, sKicked, sUnheard, sSeen; // sUnheard: points since the last signal
static sys_spu_thread_t sThread;
static sys_spu_group_t sGroup;
static sysSpuImage sImage;
static bool sRunning, sResting, sCompare;
static uint32_t sPoints, sWaited;

#ifndef GEO_TEST
static uint32_t ticks(void) { uint64_t t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }
#define barrier(name) __asm__ volatile(name)
#define at(address) ((GeoEight *) (uintptr_t) (address))
#endif

bool geo_jobs_init(void) {
    if (sRunning) return true;
    sysSpuInitialize(6, 0); // says no if the textures were first, which is fine
    if (sysSpuImageImport(&sImage, geo_spu_bin, 0)) return false;
    sysSpuThreadGroupAttribute group = { 9, "geometry", 0, { 0 } };
    if (sysSpuThreadGroupCreate(&sGroup, 1, 100, &group)) { sysSpuImageClose(&sImage); return false; }
    sysSpuThreadAttribute attr = { "geometry", 9, SPU_THREAD_ATTR_NONE };
    sysSpuThreadArgument arg = { (u64) (uintptr_t) sRing, (u64) (uintptr_t) &sDone, 0, 0 };
    sRunning = !sysSpuThreadInitialize(&sThread, sGroup, 0, &sImage, &attr, &arg) && !sysSpuThreadGroupStart(sGroup);
    if (!sRunning) { sysSpuThreadGroupDestroy(sGroup); sysSpuImageClose(&sImage); }
    // for measuring: takes turns with the PPU, 300 pictures each
    FILE *f = fopen("/dev_hdd0/game/COOPDX001/USRDIR/user/geometry_compare.txt", "r");
    if (f) { fclose(f); sCompare = true; }
    printf("geometry: %s\n", sRunning ? "on an SPU" : "no SPU, using the PPU");
    return sRunning;
}

uint32_t geo_jobs_added(void) { return sAdded; }
bool geo_jobs_finished(uint32_t added) { return (int32_t) (sDone.jobs - added) >= 0; }

void geo_jobs_kick(void) {
    if (sKicked == sAdded) return;
    barrier("sync");
    // the newest number replaces one that was not read yet
    if (sysSpuThreadWriteSignal(sThread, 0, sAdded)) {
        printf("geometry: the SPU is gone\n");
        sRunning = false;
        for (uint32_t i = sDone.jobs; i != sAdded; i++) {
            const struct GeoJob *j = &sRing[i % GEO_JOBS];
            geo_convert(at(j->to), at(j->from), j->count, j->number);
        }
        sDone.jobs = sAdded;
    }
    sKicked = sAdded;
    sUnheard = 0;
}

void geo_jobs_wait(void) {
    if (geo_jobs_finished(sAdded)) return;
    geo_jobs_kick();
    const uint32_t start = ticks();
    // nearly always a matter of microseconds
    for (int i = 0; !geo_jobs_finished(sAdded); i++) {
        if (i < 2000) barrier("or 27,27,27"); // lets the other hardware thread go first
        else sysUsleep(30);
    }
    sWaited += ticks() - start;
    barrier("lwsync");
}

void geo_jobs_copy(void *to, const void *from, uint32_t count, uint32_t number) {
    sPoints += count;
    if (!sRunning || sResting || ((uintptr_t) from & 7)) {
        geo_convert(to, from, count, number);
        return;
    }
    if (sAdded != sKicked) { // the SPU has not heard of the last piece yet: most go on where that one ends
        struct GeoJob *last = &sRing[(sAdded - 1) % GEO_JOBS];
        const uint32_t bytes = last->count * GEO_POINT;
        if (last->to + bytes == (uint32_t) (uintptr_t) to && last->from + bytes == (uint32_t) (uintptr_t) from && last->number == number && last->count + count <= GEO_MOST) {
            last->count += count;
            sUnheard += count;
            return;
        }
        if (sUnheard >= KICK_POINTS || sAdded - sKicked >= KICK_JOBS) geo_jobs_kick();
    }
    if (!sRunning) { // it went away just now
        geo_convert(to, from, count, number);
        return;
    }
    // looking at what the SPU writes is slow, so only when the ring could be full
    if (sAdded - sSeen >= GEO_JOBS - 1) {
        sSeen = sDone.jobs;
        if (sAdded - sSeen >= GEO_JOBS - 1) { geo_jobs_wait(); sSeen = sAdded; }
    }
    struct GeoJob *j = &sRing[sAdded % GEO_JOBS];
    j->from = (uintptr_t) from;
    j->to = (uintptr_t) to;
    j->count = count;
    j->number = number;
    sAdded++;
    sUnheard += count;
}

void geo_jobs_frame(bool ended) {
    static uint32_t start, frames, jobs, busy, drawing;
    if (!ended) { start = ticks(); return; }
    drawing += ticks() - start;
    if (++frames < 300) return;
    const uint32_t now = sDone.busy;
    printf("geometry: %s, drawing %u us a picture; %u points in %u pieces, SPU %u us, waited %u us\n", sRunning && !sResting ? "SPU" : "PPU",
           (uint32_t) ((uint64_t) drawing * 10 / 798 / frames), sPoints / frames, (sAdded - jobs) / frames,
           (uint32_t) ((uint64_t) (now - busy) * 10 / 798 / frames), (uint32_t) ((uint64_t) sWaited * 10 / 798 / frames));
    frames = drawing = sPoints = sWaited = 0;
    jobs = sAdded;
    busy = now;
    if (sCompare) sResting = !sResting;
}

void geo_jobs_stop(void) {
    if (!sRunning) return;
    u32 cause, status;
    geo_jobs_wait();
    sRing[sAdded % GEO_JOBS].count = 0; // the end
    sAdded++;
    geo_jobs_kick();
    sysSpuThreadGroupJoin(sGroup, &cause, &status);
    sysSpuThreadGroupDestroy(sGroup);
    sysSpuImageClose(&sImage);
    sRunning = false;
    sDone.jobs = sAdded;
}
