#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "tex_jobs.h"
#include "tex_packs.h"

uint32_t ps3_free_memory(void);
uint64_t ps3_free_disk(const char *path);

#define PATH 1024
#define OPEN_FILES 6
#define SPARE_MEMORY (24 * 1024 * 1024)
#define SPARE_DISK (16 * 1024 * 1024)

static uint32_t be32(const uint8_t *p) { return (uint32_t) p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put16(uint8_t *p, uint32_t v) { p[0] = v >> 8; p[1] = v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v); }

// ---------------------------------------------------------------- converted pictures

bool tex_ps3_is(const uint8_t *d, uint32_t size) {
    return size > TEX_PS3_HEAD && !memcmp(d, "PS3T\1", 5) && be32(d + 16) == size - TEX_PS3_HEAD && d[6];
}

void tex_ps3_size(const uint8_t *d, int *w, int *h) { *w = d[12] << 8 | d[13]; *h = d[14] << 8 | d[15]; }

uint8_t *tex_ps3_pixels(const uint8_t *d, int *width, int *height) {
    int w = d[8] << 8 | d[9], h = d[10] << 8 | d[11], step = d[5] ? 16 : 8;
    if ((uint32_t) (w / 4 * (h / 4) * step) > be32(d + 16)) return NULL;
    uint8_t *px = malloc(w * h * 4);
    if (!px) return NULL;
    *width = w; *height = h;
    d += TEX_PS3_HEAD;
    for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4, d += step) {
        int c[4][3], a[8] = { 255 };
        const uint8_t *b = d + step - 8;
        uint64_t alpha = 0;
        tc_unpack_565(b[0] | b[1] << 8, c[0]); tc_unpack_565(b[2] | b[3] << 8, c[1]);
        for (int k = 0; k < 3; k++) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
        if (step == 16) {
            a[0] = d[0]; a[1] = d[1];
            if (a[0] > a[1]) for (int j = 1; j < 7; j++) a[j + 1] = ((7 - j) * a[0] + j * a[1]) / 7;
            else { for (int j = 1; j < 5; j++) a[j + 1] = ((5 - j) * a[0] + j * a[1]) / 5; a[6] = 0; a[7] = 255; }
            for (int j = 0; j < 6; j++) alpha |= (uint64_t) d[2 + j] << (j * 8);
        }
        for (int i = 0; i < 16; i++) {
            uint8_t *to = px + ((y + i / 4) * w + x + i % 4) * 4;
            const int *from = c[b[4 + i / 4] >> (i % 4 * 2) & 3];
            to[0] = from[0]; to[1] = from[1]; to[2] = from[2]; to[3] = a[alpha >> (i * 3) & 7];
        }
    }
    return px;
}

// ---------------------------------------------------------------- files

static bool is_pack_file(const char *name) {
    int n = strlen(name);
    return n > 4 && name[0] != '.' && (!strcmp(name + n - 4, ".bin") || !strcmp(name + n - 4, ".tex"));
}

static bool file_size(const char *path, uint64_t *size) {
    struct stat st;
    if (stat(path, &st) || S_ISDIR(st.st_mode)) return false;
    *size = st.st_size;
    return true;
}

static void copy_name(char *to, const char *folder, const char *name, uint32_t size) {
    snprintf(to, PATH, "%s/ps3/%u-%s", folder, (unsigned) size, name);
}

// Which files a pack has, in short: how many and their size together
static bool pack_mark(const char *folder, char *mark, int room) {
    DIR *d = opendir(folder);
    struct dirent *e;
    char path[PATH];
    unsigned count = 0;
    uint64_t total = 0, size;
    while (d && (e = readdir(d))) {
        if (!is_pack_file(e->d_name)) continue;
        snprintf(path, PATH, "%s/%s", folder, e->d_name);
        if (file_size(path, &size)) { count++; total += size; }
    }
    if (d) closedir(d);
    snprintf(mark, room, "%u %llu", count, (unsigned long long) total);
    return count > 0;
}

static bool note_is(const char *folder, const char *note, const char *mark) {
    char path[PATH], line[64] = "";
    snprintf(path, PATH, "%s/ps3/%s", folder, note);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    int n = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    line[n > 0 ? n : 0] = 0;
    return !strcmp(line, mark);
}

static bool write_note(const char *folder, const char *note, const char *mark) {
    char path[PATH];
    snprintf(path, PATH, "%s/ps3", folder);
    mkdir(path, 0777);
    snprintf(path, PATH, "%s/ps3/%s", folder, note);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(mark, 1, strlen(mark), f) == strlen(mark);
    return !fclose(f) && ok;
}

static void remove_note(const char *folder, const char *note) {
    char path[PATH];
    snprintf(path, PATH, "%s/ps3/%s", folder, note);
    unlink(path);
}

// The next PNG that is a whole array of its file: its length, as DynOS keeps it, right in front
static bool next_picture(const uint8_t *all, uint32_t size, uint32_t *at, uint32_t *length) {
    for (uint32_t i = *at < 4 ? 4 : *at; i + 33 < size; i++) {
        const uint8_t *p = all + i;
        if (*p != 0x89 || memcmp(p, "\x89PNG\r\n\x1a\n", 8)) continue;
        uint32_t n = p[-4] | p[-3] << 8 | p[-2] << 16 | (uint32_t) p[-1] << 24;
        if (n < 45 || n > size - i || memcmp(p + n - 8, "IEND", 4)) continue;
        *at = i; *length = n;
        return true;
    }
    return false;
}

// What it will take at most, or 0 for one that stays a PNG
static uint32_t converted_size(const uint8_t *png) {
    uint32_t w = be32(png + 16), h = be32(png + 20), tw = 4, th = 4;
    if (!w || !h || w > TC_MAX_SIDE || h > TC_MAX_SIDE || w * h <= TC_TINY || png[28] || png[24] < 8) return 0;
    while (tw < w) tw *= 2;
    while (th < h) th *= 2;
    while (tw > TC_KEEP_SIDE || th > TC_KEEP_SIDE) { tw /= 2; th /= 2; }
    return tw * th / (png[25] == 0 || png[25] == 2 ? 2 : 1) * 4 / 3 + TEX_PS3_HEAD;
}

static uint8_t *read_all(const char *path, uint32_t *size) {
    uint64_t n;
    if (!file_size(path, &n) || !n || n > 0x7FFFFFFF || ps3_free_memory() < SPARE_MEMORY + n) return NULL;
    FILE *f = fopen(path, "rb");
    uint8_t *all = f ? malloc(n) : NULL;
    if (all && fread(all, 1, n, f) != n) { free(all); all = NULL; }
    if (f) fclose(f);
    *size = n;
    return all;
}

enum TexPackState tex_pack_state(const char *folder) {
    char mark[64];
    if (!pack_mark(folder, mark, sizeof(mark)) || note_is(folder, "nothing", mark)) return TEX_PACK_NOTHING;
    if (note_is(folder, "ready", mark)) return TEX_PACK_READY;
    if (note_is(folder, "later", mark)) return TEX_PACK_LATER;
    return TEX_PACK_NEW;
}

void tex_pack_later(const char *folder) {
    char mark[64];
    if (pack_mark(folder, mark, sizeof(mark))) write_note(folder, "later", mark);
}

void tex_pack_measure(const char *folder, struct TexPackSize *out) {
    DIR *d = opendir(folder);
    struct dirent *e;
    char path[PATH], copy[PATH], mark[64];
    memset(out, 0, sizeof(*out));
    while (d && (e = readdir(d))) {
        if (!is_pack_file(e->d_name)) continue;
        snprintf(path, PATH, "%s/%s", folder, e->d_name);
        uint32_t size, at = 0, n, was = 0, will = 0;
        uint64_t there;
        uint8_t *all = read_all(path, &size);
        if (!all) continue;
        out->original += size;
        while (next_picture(all, size, &at, &n)) {
            uint32_t c = converted_size(all + at);
            if (c) { out->pictures++; was += n; will += c; }
            at += n;
        }
        free(all);
        copy_name(copy, folder, e->d_name, size);
        if (will && !file_size(copy, &there)) out->copy += size - was + will;
    }
    if (d) closedir(d);
    out->room = ps3_free_disk(folder);
    if (!out->pictures && pack_mark(folder, mark, sizeof(mark))) write_note(folder, "nothing", mark);
}

// ---------------------------------------------------------------- the conversion

struct Source {
    uint8_t *all;
    uint32_t size, copied; // how much of it has gone into the copy
    FILE *to;
    bool ok;
    char name[256];
};

struct Picture { struct Source *source; uint32_t at, length; bool sent; };

static struct {
    bool running, failed, replace;
    char folder[PATH];
    char (*names)[256];
    int num_names, next_name;
    struct Source sources[OPEN_FILES], *current; // the one whose pictures are being handed out
    uint32_t at;
    struct Picture ring[TEX_JOBS];
    unsigned first, last;                        // collected and handed out, in the order of the files
    int slots;
    uint64_t total, done;
} sC;

static void put(struct Source *s, const void *from, uint32_t n) {
    if (s->ok && fwrite(from, 1, n, s->to) != n) s->ok = false;
}

static void close_source(struct Source *s, bool keep) {
    char part[PATH], copy[PATH];
    if (!s->all) return;
    if (keep) put(s, s->all + s->copied, s->size - s->copied);
    if (s->to) {
        if (fclose(s->to)) s->ok = false;
        snprintf(part, PATH, "%s/ps3/part-%s", sC.folder, s->name);
        copy_name(copy, sC.folder, s->name, s->size);
        if (!keep || !s->ok || rename(part, copy)) {
            unlink(part);
            if (keep) sC.failed = true;
        }
    }
    free(s->all);
    memset(s, 0, sizeof(*s));
}

// Swaps a finished picture in; the bytes between two of them are copied along
static void collect(struct Picture *p, int slot) {
    struct Source *s = p->source;
    const struct TexJob *j = tex_jobs_result(slot);
    sC.done += p->length;
    if (!p->sent || j->result != TC_OK) return; // stays the PNG it is, copied with what follows
    const uint8_t *blocks = tex_jobs_blocks(slot), *png = s->all + p->at;
    uint32_t bytes = j->info.alpha ? j->info.bytes : j->info.bytes / 2, n = bytes + TEX_PS3_HEAD;
    uint8_t head[4 + TEX_PS3_HEAD] = { n, n >> 8, n >> 16, n >> 24, 'P', 'S', '3', 'T', 1, j->info.alpha, j->info.levels };
    put16(head + 12, j->info.width); put16(head + 14, j->info.height);
    put16(head + 16, be32(png + 16)); put16(head + 18, be32(png + 20));
    put32(head + 20, bytes);
    put(s, s->all + s->copied, p->at - 4 - s->copied);
    put(s, head, sizeof(head));
    if (!j->info.alpha) { // without the alpha half of each block it is the smaller format
        uint8_t *b = (uint8_t *) blocks;
        for (uint32_t i = 0; i < bytes; i += 8) memmove(b + i, b + i * 2 + 8, 8);
    }
    put(s, blocks, bytes);
    s->copied = p->at + p->length;
}

static struct Source *open_source(void) {
    char path[PATH];
    uint64_t there;
    struct Source *s = NULL;
    for (int i = 0; i < OPEN_FILES; i++) if (!sC.sources[i].all) { s = &sC.sources[i]; break; }
    if (!s) return NULL;
    while (sC.next_name < sC.num_names) {
        const char *name = sC.names[sC.next_name];
        snprintf(path, PATH, "%s/%s", sC.folder, name);
        uint8_t *all = read_all(path, &s->size);
        if (!all) {
            // Too much at once? It fits when the others are done. Otherwise it stays as it is.
            if (sC.first != sC.last) return NULL;
            printf("textures: left out %s\n", name);
            sC.failed = true;
            sC.next_name++;
            continue;
        }
        sC.next_name++;
        copy_name(path, sC.folder, name, s->size);
        uint32_t at = 0, n;
        bool any = false;
        while (!any && next_picture(all, s->size, &at, &n)) { any = converted_size(all + at) > 0; at += n; }
        if (!any || file_size(path, &there)) { // nothing to do, or done before
            at = 0;
            while (next_picture(all, s->size, &at, &n)) { sC.done += n; at += n; }
            free(all);
            continue;
        }
        snprintf(path, PATH, "%s/ps3/part-%s", sC.folder, name);
        s->all = all;
        s->copied = 0;
        s->to = fopen(path, "wb");
        s->ok = s->to != NULL;
        snprintf(s->name, sizeof(s->name), "%s", name);
        if (!s->ok) sC.failed = true;
        sC.at = 0;
        return s;
    }
    return NULL;
}

static void stop(void) {
    tex_jobs_stop();
    for (int i = 0; i < OPEN_FILES; i++) close_source(&sC.sources[i], false);
    free(sC.names);
    sC.names = NULL;
    sC.current = NULL;
    sC.running = false;
}

void tex_pack_cancel(void) { if (sC.running) stop(); }
bool tex_pack_failed(void) { return sC.failed; }
float tex_pack_progress(void) { return !sC.total ? 0 : sC.done >= sC.total ? 1 : (float) ((double) sC.done / sC.total); }

bool tex_pack_convert(const char *folder, bool replace) {
    DIR *d;
    struct dirent *e;
    char path[PATH];
    if (sC.running) return false;
    memset(&sC, 0, sizeof(sC));
    snprintf(sC.folder, PATH, "%s", folder);
    sC.replace = replace;
    snprintf(path, PATH, "%s/ps3", folder);
    mkdir(path, 0777);
    remove_note(folder, "later");
    int room = 0;
    for (d = opendir(folder); d && (e = readdir(d));) {
        if (!is_pack_file(e->d_name) || strlen(e->d_name) > 200) continue;
        if (sC.num_names == room) {
            void *more = realloc(sC.names, (room += 256) * sizeof(*sC.names));
            if (!more) break;
            sC.names = more;
        }
        strcpy(sC.names[sC.num_names++], e->d_name);
        snprintf(path, PATH, "%s/%s", folder, e->d_name);
        uint32_t size, at = 0, n;
        uint8_t *all = read_all(path, &size);
        while (all && next_picture(all, size, &at, &n)) { sC.total += n; at += n; }
        free(all);
    }
    if (d) closedir(d);
    sC.running = sC.num_names > 0;
    sC.slots = sC.running ? tex_jobs_start() : 0;
    if (!sC.slots) { stop(); sC.failed = true; return false; }
    return true;
}

bool tex_pack_step(void) {
    if (!sC.running) return false;
    // take in what is ready, in order
    while (sC.first != sC.last) {
        int slot = sC.first % sC.slots;
        struct Picture *p = &sC.ring[slot];
        if (p->sent && !tex_jobs_done(slot)) break;
        struct Source *s = p->source;
        if (p->length) collect(p, slot);
        else close_source(s, true); // the mark behind a file's last picture
        sC.first++;
        if (sC.failed && ps3_free_disk(sC.folder) < SPARE_DISK) { stop(); return false; }
    }
    // hand out more
    while (sC.last - sC.first < (unsigned) sC.slots) {
        if (!sC.current && !(sC.current = open_source())) break;
        struct Picture *p = &sC.ring[sC.last % sC.slots];
        struct Source *s = sC.current;
        p->source = s; p->length = 0; p->sent = false;
        if (next_picture(s->all, s->size, &sC.at, &p->length)) {
            p->at = sC.at;
            sC.at += p->length;
            uint8_t *to = converted_size(s->all + p->at) ? tex_jobs_room(sC.last % sC.slots, p->length) : NULL;
            if (to) {
                memcpy(to, s->all + p->at, p->length);
                tex_jobs_run(sC.last % sC.slots, p->length);
                p->sent = true;
            }
        } else {
            p->length = 0;
            sC.current = NULL;
        }
        sC.last++;
    }
    if (sC.first != sC.last || sC.current || sC.next_name < sC.num_names) return true;
    char mark[64];
    bool ok = !sC.failed && pack_mark(sC.folder, mark, sizeof(mark));
    stop();
    if (ok && sC.replace) ok = write_note(sC.folder, "replace", mark);
    if (ok) ok = write_note(sC.folder, "ready", mark);
    if (!ok) sC.failed = true;
    return false;
}

// ---------------------------------------------------------------- loading

const char *tex_pack_file(const char *folder, const char *name, uint32_t size) {
    static char path[PATH];
    uint64_t there;
    copy_name(path, folder, name, size);
    if (file_size(path, &there)) return path;
    snprintf(path, PATH, "%s/%s", folder, name);
    return path;
}

void tex_pack_settle(const char *folder) {
    char mark[64], path[PATH], copy[PATH], old[PATH];
    DIR *d;
    struct dirent *e;
    uint64_t size;
    // a swap that was cut short: the original is still there under its other name
    for (d = opendir(folder); d && (e = readdir(d));) {
        int n = strlen(e->d_name);
        if (n < 9 || strcmp(e->d_name + n - 4, ".old")) continue;
        snprintf(old, PATH, "%s/%s", folder, e->d_name);
        snprintf(path, PATH, "%.*s", (int) strlen(old) - 4, old);
        if (!is_pack_file(strrchr(path, '/') + 1)) continue;
        if (!file_size(path, &size)) rename(old, path);
    }
    if (d) closedir(d);
    if (!pack_mark(folder, mark, sizeof(mark)) || !note_is(folder, "replace", mark)) return;

    // collect the names first: the folder changes under the swap
    char (*names)[256] = NULL;
    int count = 0, room = 0;
    for (d = opendir(folder); d && (e = readdir(d));) {
        if (!is_pack_file(e->d_name) || strlen(e->d_name) > 200) continue;
        if (count == room) {
            void *more = realloc(names, (room += 256) * sizeof(*names));
            if (!more) break;
            names = more;
        }
        strcpy(names[count++], e->d_name);
    }
    if (d) closedir(d);
    bool ok = true;
    for (int i = 0; i < count; i++) {
        snprintf(path, PATH, "%s/%s", folder, names[i]);
        snprintf(old, PATH, "%s/%s.old", folder, names[i]);
        uint64_t there;
        if (!file_size(path, &size)) continue;
        copy_name(copy, folder, names[i], size);
        if (!file_size(copy, &there)) continue; // had nothing to convert
        unlink(old);
        if (rename(path, old)) { ok = false; continue; }
        if (rename(copy, path)) { rename(old, path); ok = false; continue; }
        unlink(old);
    }
    free(names);
    remove_note(folder, "replace");
    // the files have other sizes now: still ready, unless something went wrong and part is unconverted
    if (pack_mark(folder, mark, sizeof(mark))) write_note(folder, "ready", mark);
    if (!ok) printf("textures: some originals could not be replaced\n");
}
