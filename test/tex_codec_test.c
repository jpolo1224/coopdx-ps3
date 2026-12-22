// Converts every picture inside the given files with game/ps3/tex_codec.h and compares each with what
// stb_image reads: the pixels must be the picture's own, within what DXT keeps.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb/stb_image.h"
#include "tex_codec.h"

struct Job { const uint8_t *from; size_t left; uint8_t *to; uint32_t size, wrote; };
static int rd(void *u, uint8_t *to, int n) { struct Job *j = u; if ((size_t) n > j->left) n = j->left; memcpy(to, j->from, n); j->from += n; j->left -= n; return n; }
static void wr(void *u, uint32_t at, const void *from, uint32_t n) { struct Job *j = u; if (at + n > j->size) { puts("FAIL: wrote past the end"); exit(1); } memcpy(j->to + at, from, n); j->wrote += n; }

static void decode(const uint8_t *b, uint8_t out[16][4]) {
    int p[4][3], a[8];
    tc_unpack_565(b[8] | b[9] << 8, p[0]); tc_unpack_565(b[10] | b[11] << 8, p[1]);
    for (int k = 0; k < 3; k++) { p[2][k] = (2 * p[0][k] + p[1][k]) / 3; p[3][k] = (p[0][k] + 2 * p[1][k]) / 3; }
    a[0] = b[0]; a[1] = b[1];
    if (a[0] > a[1]) for (int j = 1; j < 7; j++) a[j + 1] = ((7 - j) * a[0] + j * a[1]) / 7;
    else { for (int j = 1; j < 5; j++) a[j + 1] = ((5 - j) * a[0] + j * a[1]) / 5; a[6] = 0; a[7] = 255; }
    uint32_t ci = b[12] | b[13] << 8 | b[14] << 16 | (uint32_t) b[15] << 24;
    uint64_t ai = 0;
    for (int j = 0; j < 6; j++) ai |= (uint64_t) b[2 + j] << (j * 8);
    for (int i = 0; i < 16; i++) { for (int k = 0; k < 3; k++) out[i][k] = p[ci >> (i * 2) & 3][k]; out[i][3] = a[ai >> (i * 3) & 7]; }
}

int main(int argc, char **argv) {
    static struct TexCodec c;
    int stretched = 0, compared = 0, n = 0, skipped = 0, bad = 0, order = 0;
    double worst = 99, sum = 0, worst_alpha = 99, ours = 0, theirs = 0, dxt1 = 0, dxt5 = 0, raw = 0;
    char worst_name[256] = "";
    for (int f = 1; f < argc; f++) {
        FILE *fp = fopen(argv[f], "rb"); if (!fp) { perror(argv[f]); return 1; }
        fseek(fp, 0, SEEK_END); long size = ftell(fp); rewind(fp);
        uint8_t *all = malloc(size); fread(all, 1, size, fp); fclose(fp);
        for (long i = 0; i + 33 < size; i++) {
            if (memcmp(all + i, "\x89PNG\r\n\x1a\n", 8)) continue;
            int w, h; clock_t t = clock();
            uint8_t *px = stbi_load_from_memory(all + i, size - i, &w, &h, NULL, 4);
            theirs += clock() - t;
            struct Job j = { all + i, size - i, malloc(8 << 20), 8 << 20, 0 };
            c.read = rd; c.write = wr; c.user = &j;
            t = clock(); int rc = tc_convert(&c); ours += clock() - t;
            if (rc == TC_UNSUPPORTED) { skipped++; if (w * h > TC_TINY) printf("left to the PPU: %dx%d depth %d type %d\n", w, h, all[i + 24], all[i + 25]); goto next; }
            if (rc || !px) { bad++; printf("FAIL %s at %ld: %dx%d, status %d, stb %s\n", argv[f], i, w, h, rc, px ? "ok" : "no"); goto next; }
            if (j.wrote != c.info.bytes) { bad++; printf("FAIL %s: %u of %u bytes written\n", argv[f], j.wrote, c.info.bytes); }
            n++; raw += w * h * 4.0; *(c.info.alpha ? &dxt5 : &dxt1) += c.info.alpha ? c.info.bytes : c.info.bytes / 2;
            if (w & (w - 1) || h & (h - 1)) { stretched++; printf("stretched %dx%d to %dx%d, %d levels\n", w, h, c.info.width, c.info.height, c.info.levels);
                int bl = (c.info.height / 8) * (c.info.width / 4) + c.info.width / 8; uint8_t d[16][4]; decode(j.to + bl * 16, d); // the middle is still the middle
                const uint8_t *p = px + (h / 2 * w + w / 2) * 4; int far = 0; for (int k = 0; k < 4; k++) if (abs(p[k] - d[0][k]) > 40) far = 1; if (far) printf("  middle %d %d %d %d became %d %d %d %d\n", p[0], p[1], p[2], p[3], d[0][0], d[0][1], d[0][2], d[0][3]); goto next; }
            compared++;
            int step = w / c.info.width; double e = 0, ea = 0, count = 0; int any = 0;
            for (int by = 0; by < c.info.height / 4; by++) for (int bx = 0; bx < c.info.width / 4; bx++) {
                const uint8_t *blk = j.to + (by * (c.info.width / 4) + bx) * 16; uint8_t d[16][4]; decode(blk, d);
                if ((blk[8] | blk[9] << 8) < (blk[10] | blk[11] << 8)) order++;
                for (int q = 0; q < 16; q++) {
                    double s[4] = { 0 };
                    for (int yy = 0; yy < step; yy++) for (int xx = 0; xx < step; xx++) { const uint8_t *p = px + (((by * 4 + q / 4) * step + yy) * w + (bx * 4 + q % 4) * step + xx) * 4; for (int k = 0; k < 4; k++) s[k] += p[k]; }
                    for (int k = 0; k < 4; k++) s[k] /= step * step;
                    if (s[3] < 255) any = 1;
                    ea += (s[3] - d[q][3]) * (s[3] - d[q][3]);
                    if (s[3] > 0) { for (int k = 0; k < 3; k++) e += (s[k] - d[q][k]) * (s[k] - d[q][k]) / 3; count++; }
                }
            }
            if (any != c.info.alpha) { bad++; printf("FAIL %s: alpha %d, should be %d\n", argv[f], c.info.alpha, any); }
            double db = count && e ? 10 * log10(65025 * count / e) : 99, da = ea ? 10 * log10(65025.0 * c.info.width * c.info.height / ea) : 99;
            sum += db > 60 ? 60 : db; if (db < worst) { worst = db; snprintf(worst_name, 256, "%s @%ld %dx%d", argv[f], i, w, h); }
            if (da < worst_alpha) worst_alpha = da;
            // a damaged file must be noticed, not converted
            if (n % 20 == 0) { uint8_t *m = malloc(size - i); memcpy(m, all + i, size - i); long len = 0; while (memcmp(m + len, "IEND", 4)) len++;
                m[len / 2] ^= 0x10; j.from = m; j.left = size - i; if (tc_convert(&c) == TC_OK) { bad++; printf("FAIL: damage not noticed\n"); }
                memcpy(m, all + i, size - i); j.from = m; j.left = len / 2; if (tc_convert(&c) == TC_OK) { bad++; printf("FAIL: a cut-off file passed\n"); } free(m); }
next:       free(j.to); stbi_image_free(px);
        }
        free(all);
    }
    printf("%d converted, %d left to the PPU, %d bad, %d blocks in the wrong order\n", n, skipped, bad, order);
    printf("colour: mean %.1f dB, worst %.1f dB (%s); worst alpha %.1f dB\n", sum / compared, worst, worst_name, worst_alpha);
    printf("%.0f MB of pixels -> %.0f MB (%.0f without alpha, %.0f with)\n", raw / 1e6, (dxt1 + dxt5) / 1e6, dxt1 / 1e6, dxt5 / 1e6);
    printf("time: ours %.1f s, stb's unpacking alone %.1f s; needs %zu KB\n", ours / CLOCKS_PER_SEC, theirs / CLOCKS_PER_SEC, sizeof(struct TexCodec) / 1024);
    return bad || order || !n;
}
