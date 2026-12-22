// What gfx_rsx.c does when the graphics memory is full, with a pretend memory of 16 MB that does not
// allow holes to be ignored. room.inc is cut out of gfx_rsx.c by run-texture-room.sh.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define OLD_TEXTURES 1024
#define PAGE 4096
#define PAGES 4096
struct Texture { void *data; bool gone; uint32_t bytes, used; };
static struct Texture *sTextures; static uint32_t sNumTextures; static int sBound[2] = { -1, -1 };
static uint32_t sFrame = 1, sOldHead, sOldTail; static struct { void *data; uint32_t frame; } sOld[OLD_TEXTURES];
static uint8_t mem[PAGES * PAGE], owner[PAGES]; static int sizes[PAGES], finished = 1;
static void *rsxMemalign(int a, uint32_t n) { int need = (n + PAGE - 1) / PAGE, run = 0; for (int i = 0; i < PAGES; i++) { run = owner[i] ? 0 : run + 1; if (run == need) { int at = i - need + 1; memset(owner + at, 1, need); sizes[at] = need; return mem + at * PAGE; } } return NULL; }
static void rsxFree(void *p) { int at = ((uint8_t *) p - mem) / PAGE; assert(sizes[at] && finished); memset(owner + at, 0, sizes[at]); sizes[at] = 0; }
static void rsx_video_finish(void) { finished = 1; }
#define printf(...) ((void) 0)
#include "room.inc"
#undef printf
static uint32_t used(void) { uint32_t n = 0; for (int i = 0; i < PAGES; i++) n += owner[i]; return n * PAGE; }
int main(void) {
    static struct Texture t[600]; static uint32_t want[600]; sTextures = t; sNumTextures = 600; srand(3);
    for (int i = 0; i < 600; i++) want[i] = (1 << (rand() % 5)) * 21845 + 100; // about 22 to 350 KB: 70 MB in all
    int loads = 0, reloads = 0, first = 1;
    for (int pass = 0; pass < 2; pass++) for (int level = 0; level < 6; level++) for (int f = 0; f < 200; f++) {
        sFrame++; finished = 0; free_old_textures(false);
        for (int k = 0; k < 40; k++) { // a level uses 80 of its own 100
            int i = level * 100 + (f * 7 + k * 13) % 80; sBound[k & 1] = i;
            if (!t[i].data || gfx_rsx_texture_gone(i)) { loads++; if (f > 150) reloads++; finished = 0; assert(texture_room(&t[i], want[i])); }
            assert(t[i].data && !t[i].gone && t[i].bytes == want[i]); t[i].used = sFrame; memset(t[i].data, i, 64);
            if (sBound[!(k & 1)] >= 0) assert(t[sBound[!(k & 1)]].data); // the other one drawn with stays
        }
        uint32_t sum = 0; for (int i = 0; i < 600; i++) if (t[i].data) sum += t[i].bytes; assert(sum == sTextureBytes);
    }
    assert(reloads == 0); // a level that fits is loaded once
    printf("levels: %d loads, none while standing in one; %u KB in use of 16384\n", loads, used() >> 10);
    // one that can never fit: refused, tried again only after a while, and the rest goes on
    sBound[0] = sBound[1] = -1; assert(!texture_room(&t[0], 17 << 20)); assert(!gfx_rsx_texture_gone(0)); sFrame += 121; assert(gfx_rsx_texture_gone(0)); assert(texture_room(&t[0], 1000));
    // with a limit it stays under it
    sTextureLimit = 4 << 20; for (int i = 0; i < 300; i++) { sFrame++; assert(texture_room(&t[i], want[i])); assert(sTextureBytes <= sTextureLimit); }
    printf("PASS\n"); return 0;
}
