// Converts pictures on the SPUs, one picture per SPU (spu/tex_spu.c), with the PPU as a stand-in.
#ifndef TEX_JOBS_H
#define TEX_JOBS_H
#include <stdbool.h>
#include "tex_codec.h"

#define TEX_JOBS 5
#define TEX_OUT_BYTES (1400 * 1024) // the largest result: 1024x1024 and its copies, 16 bytes a block

// Read by the SPU program too: keep it in step, and in whole 128-byte lines
struct TexJob {
    uint64_t from, to;            // addresses, both on a 128-byte line
    uint32_t size, result;        // of the PNG; what tc_convert() said
    struct TexCodecInfo info;
    uint32_t ticks, rows, blocks; // time it took the SPU, in 1/79800000 s; of that in rows, of that in blocks
    volatile uint32_t done __attribute__((aligned(128))); // on its own line: the SPU writes it last
} __attribute__((aligned(128)));

#ifdef __PPU__
#ifdef __cplusplus
extern "C" {
#endif
int tex_jobs_start(void);         // how many can run at once; without SPUs 1, on the PPU
uint8_t *tex_jobs_room(int i, uint32_t size); // where job i's PNG goes; NULL: no memory
void tex_jobs_run(int i, uint32_t size);
bool tex_jobs_done(int i);
const struct TexJob *tex_jobs_result(int i);
const uint8_t *tex_jobs_blocks(int i);
void tex_jobs_stop(void);         // waits for running jobs, then gives everything back
int tex_convert_ppu(const uint8_t *png, uint32_t size, uint8_t *to, struct TexCodecInfo *info);
#ifdef __cplusplus
}
#endif
#endif
#endif
