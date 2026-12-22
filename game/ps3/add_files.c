// Finds and copies what can be added from a USB drive. The menu is in add_files_menu.c.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "add_files.h"
#include "pc/utils/miniz/miniz.h"

#define PATH 1024
#define PIECE 32768
static const char *TO[] = { "mods", "dynos/packs", "palettes" };

static bool ends(const char *name, const char *with) {
    size_t n = strlen(name), w = strlen(with);
    return n > w && !strcasecmp(name + n - w, with);
}
static bool is_mod(const char *n) { return ends(n, ".lua") || ends(n, ".luac"); }
static bool is_pack(const char *n) { return ends(n, ".png") || ends(n, ".tex") || ends(n, ".bin"); }
static bool is_folder(const char *path) { struct stat s; return !stat(path, &s) && S_ISDIR(s.st_mode); }

// Whether a folder has a file like that, "deep" folders down
static bool has(const char *folder, bool (*like)(const char *), int deep) {
    char path[PATH];
    struct dirent *e;
    bool found = false;
    DIR *d = opendir(folder);
    while (d && !found && (e = readdir(d))) {
        if (e->d_name[0] == '.' || snprintf(path, sizeof(path), "%s/%s", folder, e->d_name) >= (int) sizeof(path)) continue;
        found = is_folder(path) ? deep && has(path, like, deep - 1) : like(e->d_name);
    }
    if (d) closedir(d);
    return found;
}

static const char *last(const char *path) { return strrchr(path, '/') + 1; }
static int by_name(const void *a, const void *b) { return strcasecmp(last(((const struct AddItem *) a)->path), last(((const struct AddItem *) b)->path)); }

int add_files_find(const char *drives, struct AddItem *items, int most) {
    int n = 0;
    for (int drive = 0; drive < 8; drive++) {
        char folder[PATH];
        struct dirent *e;
        snprintf(folder, sizeof(folder), "%s%d/coopdx", drives, drive);
        DIR *d = opendir(folder);
        while (d && n < most && (e = readdir(d))) {
            struct AddItem *i = &items[n];
            if (e->d_name[0] == '.' || snprintf(i->path, sizeof(i->path), "%s/%s", folder, e->d_name) >= (int) sizeof(i->path)) continue;
            i->folder = is_folder(i->path);
            if (i->folder) {
                if (has(i->path, is_mod, 0)) i->kind = ADD_MOD;
                else if (has(i->path, is_pack, 4)) i->kind = ADD_PACK;
                else continue;
            }
            else if (is_mod(e->d_name)) i->kind = ADD_MOD;
            else if (ends(e->d_name, ".ini")) i->kind = ADD_PALETTE;
            else if (ends(e->d_name, ".zip")) i->kind = ADD_ZIP;
            else continue;
            i->wanted = true;
            n++;
        }
        if (d) closedir(d);
    }
    qsort(items, n, sizeof(*items), by_name);
    for (int i = 0; i < n; i++) items[i].name = last(items[i].path);
    return n;
}

// Makes the folders a file goes into
static void make_way(char *file) {
    for (char *p = file + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        mkdir(file, 0777);
        *p = '/';
    }
}

struct Work { uint64_t all, done; volatile float *progress; };
static void count(struct Work *w, uint64_t bytes) {
    w->done += bytes;
    if (w->all) *w->progress = (float) ((double) w->done / w->all);
}

static bool copy_file(const char *from, char *to, struct Work *w) {
    make_way(to);
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    char *piece = out ? malloc(PIECE) : NULL;
    bool ok = piece != NULL;
    for (size_t n; ok && (n = fread(piece, 1, PIECE, in));) {
        ok = fwrite(piece, 1, n, out) == n;
        count(w, n);
    }
    if (in && ferror(in)) ok = false;
    if (out && fclose(out)) ok = false;
    if (in) fclose(in);
    free(piece);
    if (!ok) unlink(to);
    return ok;
}

// Copies a folder, or only adds up its size when "to" is NULL
static bool copy_folder(const char *from, const char *to, struct Work *w, int deep) {
    char *a = malloc(PATH * 2), *b = a + PATH;
    bool ok = a != NULL;
    struct dirent *e;
    DIR *d = ok ? opendir(from) : NULL;
    if (!d) ok = false;
    while (ok && (e = readdir(d))) {
        struct stat s;
        if (e->d_name[0] == '.') continue;
        if (snprintf(a, PATH, "%s/%s", from, e->d_name) >= PATH || snprintf(b, PATH, "%s/%s", to ? to : "", e->d_name) >= PATH) { ok = false; break; }
        if (stat(a, &s)) ok = false;
        else if (S_ISDIR(s.st_mode)) ok = !deep || copy_folder(a, to ? b : NULL, w, deep - 1);
        else if (to) ok = copy_file(a, b, w);
        else w->all += s.st_size;
    }
    if (d) closedir(d);
    free(a);
    return ok;
}

static size_t to_file(void *file, mz_uint64 at, const void *data, size_t n) { (void) at; return fwrite(data, 1, n, file); }

// A name in a zip that would lead out of the folder it belongs in
static bool astray(const char *name) {
    if (name[0] == '/' || strchr(name, ':')) return true;
    for (const char *p = name; (p = strstr(p, "..")); p += 2) {
        if ((p == name || p[-1] == '/' || p[-1] == '\\') && (!p[2] || p[2] == '/' || p[2] == '\\')) return true;
    }
    return false;
}

static bool copy_zip(const struct AddItem *item, const char *user, struct Work *w) {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, item->path, 0)) return false;
    mz_zip_archive_file_stat *s = malloc(sizeof(*s));
    char *to = malloc(PATH), base[128] = "";
    const int files = mz_zip_reader_get_num_files(&zip);
    bool ok = s && to, mod = false, pack = false, loose = false;
    for (int i = 0; ok && i < files; i++) {
        if (!mz_zip_reader_file_stat(&zip, i, s) || astray(s->m_filename)) { ok = false; break; }
        if (!strncmp(s->m_filename, "__MACOSX", 8)) continue;
        w->all += s->m_uncomp_size;
        const char *folder = strpbrk(s->m_filename, "/\\");
        if (is_mod(s->m_filename)) mod = true;
        else if (is_pack(s->m_filename)) pack = true;
        if (!folder && (!is_mod(s->m_filename) || !strcasecmp(s->m_filename, "main.lua"))) loose = true;
    }
    if (!mod && !pack) ok = false;
    // files that are in no folder get one with the name of the zip, or they would end up between the others
    if (loose) {
        snprintf(base, sizeof(base) - 1, "%s", item->name);
        base[strlen(base) - 4] = 0;
        strcat(base, "/");
    }
    for (int i = 0; ok && i < files; i++) {
        if (!mz_zip_reader_file_stat(&zip, i, s)) { ok = false; break; }
        if (!strncmp(s->m_filename, "__MACOSX", 8) || mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        if (snprintf(to, PATH, "%s/%s/%s%s", user, TO[mod ? ADD_MOD : ADD_PACK], base, s->m_filename) >= PATH) { ok = false; break; }
        for (char *p = to; *p; p++) if (*p == '\\') *p = '/';
        make_way(to);
        FILE *out = fopen(to, "wb");
        ok = out && mz_zip_reader_extract_to_callback(&zip, i, to_file, out, 0);
        if (out && fclose(out)) ok = false;
        if (!ok) unlink(to);
        count(w, s->m_uncomp_size);
    }
    mz_zip_reader_end(&zip);
    free(s);
    free(to);
    return ok;
}

bool add_files_copy(const struct AddItem *item, const char *user, volatile float *progress) {
    struct Work w = { 0, 0, progress };
    *progress = 0;
    if (item->kind == ADD_ZIP) return copy_zip(item, user, &w);
    char to[PATH];
    if (snprintf(to, sizeof(to), "%s/%s/%s", user, TO[item->kind], item->name) >= (int) sizeof(to)) return false;
    if (!item->folder) {
        struct stat s;
        if (!stat(item->path, &s)) w.all = s.st_size;
        return copy_file(item->path, to, &w);
    }
    return copy_folder(item->path, NULL, &w, 12) && copy_folder(item->path, to, &w, 12);
}

bool add_files_keep(const char *from, const char *to) {
    char name[PATH];
    float unused;
    struct Work w = { 0, 0, &unused };
    return snprintf(name, sizeof(name), "%s", to) < (int) sizeof(name) && copy_file(from, name, &w);
}
