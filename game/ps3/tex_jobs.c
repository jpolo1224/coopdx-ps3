#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/spu.h>
#include <sys/systime.h>
#include "tex_jobs.h"
#include "tex_spu_bin.h" // made from spu/tex_spu.c by tools/build-spu.sh

static struct TexJob sJobs[TEX_JOBS];
static uint8_t *sIn[TEX_JOBS], *sOut[TEX_JOBS];
static uint32_t sInSize[TEX_JOBS];
static sys_spu_thread_t sThreads[TEX_JOBS];
static sys_spu_group_t sGroup;
static sysSpuImage sImage;
static int sCount;
static bool sSpus;

struct PpuJob { const uint8_t *from; uint32_t left; uint8_t *to; };
static int ppu_read(void *user, uint8_t *to, int n) {
    struct PpuJob *j = user;
    if ((uint32_t) n > j->left) n = j->left;
    memcpy(to, j->from, n);
    j->from += n; j->left -= n;
    return n;
}
static void ppu_write(void *user, uint32_t at, const void *from, uint32_t n) { memcpy(((struct PpuJob *) user)->to + at, from, n); }

int tex_convert_ppu(const uint8_t *png, uint32_t size, uint8_t *to, struct TexCodecInfo *info) {
    struct TexCodec *c = memalign(128, sizeof(*c));
    if (!c) return TC_UNSUPPORTED;
    struct PpuJob j = { png, size, to };
    c->read = ppu_read; c->write = ppu_write; c->user = &j;
    int rc = tc_convert(c);
    *info = c->info;
    free(c);
    return rc;
}

static bool start_spus(int n) {
    static bool started;
    if (!started && sysSpuInitialize(6, 0)) return false;
    started = true;
    if (sysSpuImageImport(&sImage, tex_spu_bin, 0)) return false;
    sysSpuThreadGroupAttribute group = { 8, "texture", 0, { 0 } };
    if (sysSpuThreadGroupCreate(&sGroup, n, 200, &group)) { sysSpuImageClose(&sImage); return false; }
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        sysSpuThreadAttribute attr = { "texture", 8, SPU_THREAD_ATTR_NONE };
        sysSpuThreadArgument arg = { (u64) (uintptr_t) &sJobs[i], 0, 0, 0 };
        ok = sysSpuThreadInitialize(&sThreads[i], sGroup, i, &sImage, &attr, &arg) == 0;
    }
    if (ok && sysSpuThreadGroupStart(sGroup) == 0) return true;
    sysSpuThreadGroupDestroy(sGroup);
    sysSpuImageClose(&sImage);
    return false;
}

int tex_jobs_start(void) {
    if (sCount) return sCount;
    for (sCount = 0; sCount < TEX_JOBS; sCount++) {
        if (!(sOut[sCount] = memalign(128, TEX_OUT_BYTES))) break;
        sJobs[sCount].done = 1;
    }
    if (!sCount) return 0;
    sSpus = start_spus(sCount);
    if (!sSpus) {
        printf("textures: no SPUs, using the PPU\n");
        while (sCount > 1) { free(sOut[--sCount]); sOut[sCount] = NULL; }
    }
    return sCount;
}

uint8_t *tex_jobs_room(int i, uint32_t size) {
    if (size > sInSize[i]) {
        uint32_t room = (size + 128 + 0xFFFF) & ~0xFFFFu;
        free(sIn[i]);
        sIn[i] = memalign(128, room);
        sInSize[i] = sIn[i] ? room - 128 : 0;
    }
    return sIn[i];
}

void tex_jobs_run(int i, uint32_t size) {
    struct TexJob *j = &sJobs[i];
    j->from = (uintptr_t) sIn[i];
    j->to = (uintptr_t) sOut[i];
    j->size = size;
    j->done = 0;
    __asm__ volatile("sync");
    if (sSpus && sysSpuThreadWriteSignal(sThreads[i], 0, 1) == 0) return;
    j->result = tex_convert_ppu(sIn[i], size, sOut[i], &j->info);
    j->ticks = 0;
    j->done = 1;
}

bool tex_jobs_done(int i) {
    if (!sJobs[i].done) return false;
    __asm__ volatile("lwsync");
    return true;
}

const struct TexJob *tex_jobs_result(int i) { return &sJobs[i]; }
const uint8_t *tex_jobs_blocks(int i) { return sOut[i]; }

void tex_jobs_stop(void) {
    if (sSpus) {
        u32 cause, status;
        for (int i = 0; i < sCount; i++) while (!tex_jobs_done(i)) sysUsleep(500);
        for (int i = 0; i < sCount; i++) sysSpuThreadWriteSignal(sThreads[i], 0, 2);
        sysSpuThreadGroupJoin(sGroup, &cause, &status);
        sysSpuThreadGroupDestroy(sGroup);
        sysSpuImageClose(&sImage);
        sSpus = false;
    }
    for (int i = 0; i < TEX_JOBS; i++) {
        free(sIn[i]); free(sOut[i]);
        sIn[i] = sOut[i] = NULL;
        sInSize[i] = 0;
    }
    sCount = 0;
}
