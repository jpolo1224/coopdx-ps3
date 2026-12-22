#include <stdio.h>
#include <sys/spu.h>
#include <sys/systime.h>
#include "geo_jobs.h"
#include "geo_spu_bin.h" // made from spu/geo_spu.c by tools/build-spu.sh

#define KICK 128 // jobs between two signals: each is a system call

static struct GeoJob sRing[GEO_JOBS] __attribute__((aligned(128)));
static struct GeoDone sDone __attribute__((aligned(128)));
static uint32_t sAdded, sKicked;
static sys_spu_thread_t sThread;
static sys_spu_group_t sGroup;
static sysSpuImage sImage;
static bool sRunning;
static uint32_t sPoints, sWaited;

static uint32_t ticks(void) { uint64_t t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }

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
    printf("geometry: %s\n", sRunning ? "on an SPU" : "no SPU, using the PPU");
    return sRunning;
}

uint32_t geo_jobs_added(void) { return sAdded; }
bool geo_jobs_finished(uint32_t added) { return (int32_t) (sDone.jobs - added) >= 0; }

void geo_jobs_kick(void) {
    if (sKicked == sAdded) return;
    __asm__ volatile("sync");
    // the newest number replaces one that was not read yet
    if (sysSpuThreadWriteSignal(sThread, 0, sAdded)) {
        printf("geometry: the SPU is gone\n");
        sRunning = false;
        for (uint32_t i = sDone.jobs; i != sAdded; i++) {
            const struct GeoJob *j = &sRing[i % GEO_JOBS];
            geo_convert((GeoEight *) (uintptr_t) j->to, (const GeoEight *) (uintptr_t) j->from, j->count, j->number);
        }
        sDone.jobs = sAdded;
    }
    sKicked = sAdded;
}

void geo_jobs_wait(void) {
    if (geo_jobs_finished(sAdded)) return;
    geo_jobs_kick();
    const uint32_t start = ticks();
    // nearly always a matter of microseconds
    for (int i = 0; !geo_jobs_finished(sAdded); i++) {
        if (i < 2000) __asm__ volatile("or 27,27,27"); // lets the other hardware thread go first
        else sysUsleep(30);
    }
    sWaited += ticks() - start;
    __asm__ volatile("lwsync");
}

void geo_jobs_copy(void *to, const void *from, uint32_t count, uint32_t number) {
    if (!sRunning || ((uintptr_t) from & 7)) {
        geo_convert(to, from, count, number);
        return;
    }
    if (sAdded - sDone.jobs >= GEO_JOBS - 1) geo_jobs_wait();
    struct GeoJob *j = &sRing[sAdded % GEO_JOBS];
    j->from = (uintptr_t) from;
    j->to = (uintptr_t) to;
    j->count = count;
    j->number = number;
    sAdded++;
    sPoints += count;
    if (sAdded - sKicked >= KICK) geo_jobs_kick();
}

void geo_jobs_report(void) { // every 900 pictures
    static uint32_t frames, jobs, busy;
    if (++frames < 900 || !sRunning) return;
    const uint32_t now = sDone.busy;
    printf("geometry: %u points in %u pieces a picture, SPU %u us, waited %u us\n", sPoints / frames, (sAdded - jobs) / frames,
           (uint32_t) ((uint64_t) (now - busy) * 10 / 798 / frames), (uint32_t) ((uint64_t) sWaited * 10 / 798 / frames));
    frames = sPoints = sWaited = 0;
    jobs = sAdded;
    busy = now;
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
