// The SPU side of game/ps3/tex_jobs.c: sleeps until it is told to go, converts one picture, repeats.
#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#include <sys/spu_thread.h>
#define TC_CLOCK() (0 - spu_read_decrementer())
#include "../game/ps3/tex_jobs.h"

#define TAG 3
static struct TexCodec c;
static struct TexJob job;
static uint32_t at;

static void wait(void) { mfc_write_tag_mask(1 << TAG); mfc_read_tag_status_all(); }

static int rd(void *user, uint8_t *to, int n) {
    (void) user;
    if (at >= job.size) return 0;
    uint32_t left = job.size - at, take = left < (uint32_t) n ? left : (uint32_t) n;
    // whole lines: the buffer has room for them on both sides
    mfc_get(to, job.from + at, (take + 127) & ~127u, TAG, 0, 0);
    wait();
    at += take;
    return take;
}

static void wr(void *user, uint32_t offset, const void *from, uint32_t n) {
    (void) user;
    mfc_put((void *) from, job.to + offset, n, TAG, 0, 0);
    wait();
}

int main(uint64_t address, uint64_t b, uint64_t d, uint64_t e) {
    (void) b; (void) d; (void) e;
    c.read = rd; c.write = wr;
    for (;;) {
        if (spu_read_signal1() == 2) spu_thread_exit(0);
        mfc_get(&job, address, sizeof(job), TAG, 0, 0);
        wait();
        at = 0;
        spu_write_decrementer(0xFFFFFFFF);
        job.result = tc_convert(&c);
        job.ticks = 0xFFFFFFFF - spu_read_decrementer();
        job.info = c.info;
        job.rows = c.time_rows; job.blocks = c.time_blocks;
        mfc_put(&job, address, 128, TAG, 0, 0);
        job.done = 1;
        mfc_putb(&job.done, address + __builtin_offsetof(struct TexJob, done), 128, TAG, 0, 0); // after the rest
        wait();
    }
}
