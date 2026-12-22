// Converts a copy of a pack folder with game/ps3/tex_packs.c the way the game does, and compares.
// tex_packs_test <folder> <keep|replace>: the folder is changed, so give it a copy.
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "tex_jobs.h"
#include "tex_packs.h"
#include "stb/stb_image.h"

uint32_t ps3_free_memory(void) { return 128 << 20; }
static uint64_t sDisk = 1ull << 40;
uint64_t ps3_free_disk(const char *p) { (void) p; return sDisk; }

// jobs that finish late and out of order, as on the SPUs
static struct TexJob J[TEX_JOBS]; static uint8_t *In[TEX_JOBS], *Out[TEX_JOBS]; static int Wait[TEX_JOBS];
struct P { const uint8_t *f; uint32_t l; uint8_t *t; };
static int rd(void *u, uint8_t *to, int n) { struct P *p = u; if ((uint32_t) n > p->l) n = p->l; memcpy(to, p->f, n); p->f += n; p->l -= n; return n; }
static void wr(void *u, uint32_t at, const void *f, uint32_t n) { assert(at + n <= TEX_OUT_BYTES); memcpy(((struct P *) u)->t + at, f, n); }
int tex_jobs_start(void) { for (int i = 0; i < TEX_JOBS; i++) Out[i] = malloc(TEX_OUT_BYTES); return TEX_JOBS; }
uint8_t *tex_jobs_room(int i, uint32_t n) { free(In[i]); return In[i] = malloc(n); }
void tex_jobs_run(int i, uint32_t n) { static struct TexCodec c; struct P p = { In[i], n, Out[i] }; c.read = rd; c.write = wr; c.user = &p; J[i].result = tc_convert(&c); J[i].info = c.info; Wait[i] = rand() % 4; }
bool tex_jobs_done(int i) { return Wait[i]-- <= 0; }
const struct TexJob *tex_jobs_result(int i) { return &J[i]; }
const uint8_t *tex_jobs_blocks(int i) { return Out[i]; }
void tex_jobs_stop(void) { for (int i = 0; i < TEX_JOBS; i++) { free(In[i]); free(Out[i]); In[i] = Out[i] = NULL; } }

static uint8_t *all(const char *p, uint32_t *n) { FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f); uint8_t *b = malloc(*n + 1); assert(fread(b, 1, *n, f) == *n); fclose(f); return b; }
static uint32_t le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

// walks both files: equal but for pictures, which must show the same thing
static int same(const uint8_t *a, uint32_t na, const uint8_t *b, uint32_t nb, double *worst) {
    uint32_t i = 0, j = 0; int swapped = 0;
    while (i < na) {
        if (i + 12 < na && j + 28 < nb && !memcmp(a + i + 4, "\x89PNG\r\n\x1a\n", 8) && !memcmp(b + j + 4, "PS3T", 4)) {
            uint32_t la = le(a + i), lb = le(b + j); int w, h, x, y, ow, oh;
            assert(tex_ps3_is(b + j + 4, lb)); tex_ps3_size(b + j + 4, &ow, &oh);
            uint8_t *p = stbi_load_from_memory(a + i + 4, la, &w, &h, NULL, 4), *q = tex_ps3_pixels(b + j + 4, &x, &y);
            assert(p && q && ow == w && oh == h);
            if (w == x && h == y) { double e = 0; for (int k = 0; k < w * h; k++) { int s = p[k * 4 + 3], t = q[k * 4 + 3]; e += (s - t) * (s - t); if (s) for (int c = 0; c < 3; c++) e += (p[k * 4 + c] - q[k * 4 + c]) * (p[k * 4 + c] - q[k * 4 + c]); } e /= w * h * 4.0; if (e > *worst) *worst = e; }
            stbi_image_free(p); free(q); i += 4 + la; j += 4 + lb; swapped++;
        } else { if (j >= nb || a[i] != b[j]) { printf("FAIL: differs at %u / %u\n", i, j); exit(1); } i++; j++; }
    }
    assert(j == nb); return swapped;
}

int main(int argc, char **argv) {
    const char *F = argv[1]; int replace = !strcmp(argv[2], "replace"); char path[1024];
    static struct { char name[256]; uint8_t *b; uint32_t n; } was[4096]; int count = 0;
    DIR *d = opendir(F); struct dirent *e;
    while ((e = readdir(d))) if (strstr(e->d_name, ".bin") || strstr(e->d_name, ".tex")) { snprintf(path, 1024, "%s/%s", F, e->d_name); strcpy(was[count].name, e->d_name); was[count].b = all(path, &was[count].n); count++; }
    closedir(d);
    assert(tex_pack_state(F) == TEX_PACK_NEW);
    struct TexPackSize size, again; tex_pack_measure(F, &size);
    if (!size.pictures) { assert(tex_pack_state(F) == TEX_PACK_NOTHING); printf("nothing to convert: ok\n"); return 0; }
    tex_pack_later(F); assert(tex_pack_state(F) == TEX_PACK_LATER);
    // quit partway, then pick up again
    assert(tex_pack_convert(F, replace));
    while (tex_pack_progress() < 0.4f && tex_pack_step()) {}
    tex_pack_cancel(); tex_pack_settle(F); assert(tex_pack_state(F) == TEX_PACK_NEW);
    tex_pack_measure(F, &again); assert(again.copy < size.copy || count < 12);
    assert(tex_pack_convert(F, replace)); float last = 0; int steps = 0;
    while (tex_pack_step()) { assert(tex_pack_progress() >= last); last = tex_pack_progress(); steps++; }
    assert(!tex_pack_failed() && tex_pack_progress() == 1.0f); assert(tex_pack_state(F) == TEX_PACK_READY);
    tex_pack_settle(F); assert(tex_pack_state(F) == TEX_PACK_READY);
    double worst = 0; int swapped = 0; uint64_t copies = 0;
    for (int i = 0; i < count; i++) {
        uint32_t n, m; snprintf(path, 1024, "%s/%s", F, was[i].name); uint8_t *now = all(path, &n), *use;
        assert(now); if (!replace) assert(n == was[i].n && !memcmp(now, was[i].b, n));
        use = all(tex_pack_file(F, was[i].name, n), &m); assert(use);
        int k = same(was[i].b, was[i].n, use, m, &worst); swapped += k; if (k) copies += m; free(now); free(use);
    }
    assert(copies <= size.copy);
    // a changed file is noticed
    snprintf(path, 1024, "%s/%s", F, was[0].name); FILE *f = fopen(path, "ab"); fputc(0, f); fclose(f); assert(tex_pack_state(F) == TEX_PACK_NEW);
    printf("PASS %s: %d files, %d pictures (%d expected), %.1f MB estimated, %.1f MB made, %d steps, worst error %.1f\n", argv[2], count, swapped, size.pictures, size.copy / 1e6, copies / 1e6, steps, worst);
    return swapped != size.pictures;
}
