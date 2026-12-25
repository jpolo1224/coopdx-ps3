// Adds up and deletes mods. The menu is in kept_mods_menu.c.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "kept_mods.h"

#define PATH 1024

bool kept_mods_folder(const char *folder, bool delete_it, volatile int *files, uint64_t *bytes) {
    bool ok = true;
    // A folder that changes while it is read may leave something out, so look again until it is empty
    for (int turn = 0; turn < (delete_it ? 8 : 1); turn++) {
        char *path = malloc(PATH);
        struct dirent *e;
        DIR *d = path ? opendir(folder) : NULL;
        if (!d) { free(path); return false; }
        ok = true;
        while ((e = readdir(d))) {
            struct stat s;
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (snprintf(path, PATH, "%s/%s", folder, e->d_name) >= PATH || stat(path, &s)) { ok = false; continue; }
            if (S_ISDIR(s.st_mode)) { if (!kept_mods_folder(path, delete_it, files, bytes)) ok = false; continue; }
            if (delete_it && unlink(path)) { ok = false; continue; }
            ++*files;
            *bytes += s.st_size;
        }
        closedir(d);
        free(path);
        if (delete_it && !rmdir(folder)) return true;
    }
    return ok && !delete_it;
}

bool kept_mods_item(const char *path, bool delete_it, volatile int *files, uint64_t *bytes) {
    struct stat s;
    if (stat(path, &s)) return false;
    if (S_ISDIR(s.st_mode)) return kept_mods_folder(path, delete_it, files, bytes);
    if (delete_it && unlink(path)) return false;
    ++*files;
    *bytes += s.st_size;
    return true;
}

bool kept_mods_is_own(const char *path, const char *own, const char *name) {
    size_t n = strlen(own);
    return n && name[0] && name[0] != '.' && !strchr(name, '/') && !strncmp(path, own, n) && path[n] == '/' && !strcmp(path + n + 1, name);
}
