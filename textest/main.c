// Converts every picture of the installed packs on the SPUs, checks a share of them against the PPU,
// and prints times. Writes nothing. Ends by itself.
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/systime.h>
#include "tex_jobs.h"
#include <sys/process.h>
SYS_PROCESS_PARAM(1001, 0x100000);

static double now(void) { u64 s, n; sysGetCurrentTime(&s, &n); return s + n / 1e9; }
static struct { char tag; int w, h; double began; } sJob[TEX_JOBS];
static int sJobsAtOnce, sConverted, sLeft, sBad, sChecked;
static double sReading, sWaiting, sSpu, sPpu, sPpuSame, sIn, sOut, sWorst, sRows, sBlocks;
static uint8_t *sCheck;

// Bytes may differ by rounding; how far the end colours are apart says whether the picture is the same
static double difference(const uint8_t *a, const uint8_t *b, uint32_t n) {
    double sum = 0;
    for (uint32_t i = 0; i < n; i += 16) {
        for (int e = 8; e < 12; e += 2) {
            int p[3], q[3];
            tc_unpack_565(a[i + e] | a[i + e + 1] << 8, p); tc_unpack_565(b[i + e] | b[i + e + 1] << 8, q);
            for (int k = 0; k < 3; k++) sum += abs(p[k] - q[k]);
        }
        sum += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]);
    }
    return n ? sum / (n / 16) / 8 : 0;
}

static void collect(int i) {
    if (!sJob[i].tag) return;
    double t = now();
    while (!tex_jobs_done(i)) sysUsleep(200);
    sWaiting += now() - t;
    sJob[i].tag = 0;
    const struct TexJob *j = tex_jobs_result(i);
    double took = j->ticks / 79800000.0;
    sSpu += took; sRows += j->rows / 79800000.0; sBlocks += j->blocks / 79800000.0;
    if (took > sWorst) sWorst = took;
    if (j->result == TC_UNSUPPORTED) { sLeft++; return; }
    if (j->result != TC_OK) { sBad++; printf("textest: FAIL a picture of %u bytes, result %u\n", j->size, j->result); return; }
    sConverted++;
    sOut += j->info.alpha ? j->info.bytes : j->info.bytes / 2;
    if (sConverted % 12 == 1) {
        struct TexCodecInfo info;
        t = now();
        int rc = tex_convert_ppu((const uint8_t *) (uintptr_t) j->from, j->size, sCheck, &info);
        sPpu += now() - t; sPpuSame += took; sChecked++;
        double d = difference(sCheck, tex_jobs_blocks(i), info.bytes);
        if (rc || memcmp(&info, &j->info, sizeof(info)) || d > 1.0) { sBad++; printf("textest: FAIL %ux%u differs by %.2f, ppu %d\n", info.width, info.height, d, rc); }
    }
}

static void picture(FILE *f, long at, uint32_t size) {
    static int next;
    int i = next;
    for (int k = 0; k < sJobsAtOnce; k++) if (tex_jobs_done((next + k) % sJobsAtOnce)) { i = (next + k) % sJobsAtOnce; break; }
    next = (i + 1) % sJobsAtOnce;
    collect(i);
    double t = now();
    uint8_t *to = tex_jobs_room(i, size);
    if (!to) { sBad++; printf("textest: no memory\n"); return; }
    fseek(f, at, SEEK_SET);
    if (fread(to, 1, size, f) != size) { sBad++; printf("textest: could not read\n"); return; }
    sReading += now() - t;
    sIn += size;
    sJob[i].tag = 1;
    tex_jobs_run(i, size);
}

static void file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f);
    uint8_t *all = malloc(size);
    if (all && fread(all, 1, size, f) == (size_t) size) {
        for (long i = 0; i + 33 < size; i++) {
            if (all[i] != 0x89 || memcmp(all + i, "\x89PNG\r\n\x1a\n", 8)) continue;
            long e = i + 8;
            while (e + 12 <= size) {
                uint32_t n = (uint32_t) all[e] << 24 | all[e + 1] << 16 | all[e + 2] << 8 | all[e + 3];
                bool end = !memcmp(all + e + 4, "IEND", 4);
                if (n > size) break;
                e += 12 + n;
                if (end) { picture(f, i, e - i); break; }
            }
            i = e - 1;
        }
    }
    free(all);
    fclose(f);
}

static void folder(const char *path) {
    DIR *d = opendir(path);
    struct dirent *e;
    char name[1024];
    while (d && (e = readdir(d))) {
        int n = strlen(e->d_name);
        if (e->d_name[0] == '.') continue;
        snprintf(name, sizeof(name), "%s/%s", path, e->d_name);
        if (n > 4 && (!strcmp(e->d_name + n - 4, ".bin") || !strcmp(e->d_name + n - 4, ".tex"))) file(name);
        else if (!strchr(e->d_name, '.') || e->d_type == DT_DIR) folder(name);
    }
    if (d) closedir(d);
}

int main(void) {
    sJobsAtOnce = tex_jobs_start();
    sCheck = memalign(128, TEX_OUT_BYTES);
    printf("textest: %d at once\n", sJobsAtOnce);
    double t = now();
    folder("/dev_hdd0/game/COOPDX001/USRDIR/dynos/packs");
    folder("/dev_hdd0/game/COOPDX001/USRDIR/user/dynos/packs");
    for (int i = 0; i < sJobsAtOnce; i++) collect(i);
    t = now() - t - sPpu;
    tex_jobs_stop();
    printf("textest: %d converted, %d left, %d bad, %.1f MB read, %.1f MB made\n", sConverted, sLeft, sBad, sIn / 1e6, sOut / 1e6);
    printf("textest: %.1f s in all; reading %.1f s, waiting %.1f s, SPU work %.1f s, slowest picture %.2f s\n", t, sReading, sWaiting, sSpu, sWorst);
    printf("textest: unpacking %.1f s, filters %.1f s, blocks and copies %.1f s\n", sSpu - sRows, sRows - sBlocks, sBlocks);
    printf("textest: %d checked against the PPU, which took %.1f s where the SPUs took %.1f s\n", sChecked, sPpu, sPpuSame);
    printf("textest: %s\n", sBad || !sConverted ? "FAIL" : "PASS");
    return 0;
}
