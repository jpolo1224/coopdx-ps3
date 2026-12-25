// The menu that deletes mods: chosen ones of the player's own, or all that came from lobbies.
#include <ppu-types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/thread.h>
#include "pc/djui/djui.h"
#include "pc/djui/djui_panel.h"
#include "pc/djui/djui_panel_confirm.h"
#include "pc/djui/djui_panel_host.h"
#include "pc/djui/djui_panel_host_mods.h"
#include "pc/djui/djui_panel_main.h"
#include "pc/djui/djui_panel_menu.h"
#include "pc/mods/mods.h"
#include "pc/network/network.h"
#include "kept_mods.h"
#include "tex_packs_menu.h"

extern bool gDjuiInMainMenu, gDjuiPanelDisableBack;

#define MOST 256
struct Own { char path[512], name[128]; bool wanted; };

static bool sBusy, sGone;
static volatile bool sFinished;
static volatile int sNow;
static int sAll, sCount;
static uint64_t sBytes;
static float sProgress;
static char sFolder[512];   // the folder of the downloads, or empty: the chosen ones of sOwn
static struct Own *sOwn;

static int megabytes(uint64_t bytes) { return (int) ((bytes + 1048575) >> 20); }

static bool go_over(bool delete_it, volatile int *files, uint64_t *bytes) {
    if (sFolder[0]) return kept_mods_folder(sFolder, delete_it, files, bytes);
    bool ok = true;
    for (int i = 0; i < sCount; i++) if (sOwn[i].wanted && !kept_mods_item(sOwn[i].path, delete_it, files, bytes)) ok = false;
    return ok;
}

static void delete_all(void *arg) {
    (void) arg;
    sGone = go_over(true, &sNow, &sBytes);
    printf("mods: %d files deleted%s\n", sNow, sGone ? "" : ", some are left");
    sFinished = true;
    sysThreadExit(0);
}

static void on_yes(struct DjuiBase *caller) {
    sys_ppu_thread_t id;
    if (sBusy || gNetworkType != NT_NONE) return;
    sFinished = false;
    sNow = 0;
    sBytes = 0;
    sProgress = 0;
    if (sysThreadCreate(&id, delete_all, NULL, 1500, 0x20000, 0, (char *) "deleting mods")) { printf("mods: no thread\n"); return; }
    sBusy = true;
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, DELETING), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    tex_packs_menu_text(body, DLANG(PS3, DELETING_TEXT));
    djui_progress_bar_create(body, &sProgress, 0.0f, 1.0f, false);
    djui_panel_add(caller, panel, NULL);
    gDjuiPanelDisableBack = true; // nobody joins a lobby meanwhile
}

void kept_mods_update(void) {
    if (!sBusy) return;
    sProgress = sAll ? (float) sNow / sAll : 1;
    if (!sFinished) return;
    sBusy = false;
    gDjuiPanelDisableBack = false;
    char message[256];
    int n = snprintf(message, sizeof(message), sGone ? "\\#a0ffa0\\" : "\\#ffa0a0\\");
    snprintf(message + n, sizeof(message) - n, sGone ? DLANG(PS3, DELETED) : DLANG(PS3, DELETE_FAILED), megabytes(sBytes));
    if (!sFolder[0]) mods_refresh_local();
    // the lists behind this menu are out of date: open them anew
    djui_panel_shutdown();
    gDjuiInMainMenu = true;
    djui_panel_main_create(NULL);
    djui_panel_host_create(NULL);
    djui_panel_host_mods_create(NULL);
    djui_popup_create(message, 2);
}

static void on_downloads(struct DjuiBase *caller) {
    volatile int files = 0;
    uint64_t bytes = 0;
    char message[512];
    if (sBusy || gNetworkType != NT_NONE) return; // a lobby is using them
    snprintf(sFolder, sizeof(sFolder), "%s", fs_get_write_path(TMP_DIRECTORY));
    size_t n = strlen(sFolder), t = strlen("/" TMP_DIRECTORY);
    if (n <= t || strcmp(sFolder + n - t, "/" TMP_DIRECTORY)) { printf("mods: not the folder\n"); return; }
    go_over(false, &files, &bytes);
    if (!files) { djui_popup_create(DLANG(PS3, DELETE_NONE), 1); return; }
    sAll = files;
    snprintf(message, sizeof(message), DLANG(PS3, DELETE_TEXT), megabytes(bytes));
    djui_panel_confirm_create(caller, DLANG(PS3, DELETE_TITLE), message, on_yes);
}

static void on_chosen(struct DjuiBase *caller) {
    volatile int files = 0;
    uint64_t bytes = 0;
    char message[512];
    int wanted = 0;
    if (sBusy || gNetworkType != NT_NONE) return;
    for (int i = 0; i < sCount; i++) wanted += sOwn[i].wanted;
    if (!wanted) { djui_popup_create(DLANG(PS3, REMOVE_FIRST), 1); return; }
    sFolder[0] = 0;
    go_over(false, &files, &bytes);
    sAll = files;
    snprintf(message, sizeof(message), DLANG(PS3, REMOVE_SURE), wanted, megabytes(bytes));
    djui_panel_confirm_create(caller, DLANG(PS3, REMOVE_TITLE), message, on_yes);
}

void kept_mods_menu(struct DjuiBase *caller) {
    char own[512];
    if (sBusy || gNetworkType != NT_NONE) return;
    if (!sOwn && !(sOwn = malloc(MOST * sizeof(*sOwn)))) return;
    snprintf(own, sizeof(own), "%s", fs_get_write_path(MOD_DIRECTORY));
    sCount = 0;
    for (int i = 0; i < gLocalMods.entryCount && sCount < MOST; i++) {
        struct Mod *mod = gLocalMods.entries[i];
        struct Own *o = &sOwn[sCount];
        int n = mod->isDirectory ? snprintf(o->path, sizeof(o->path), "%s", mod->basePath)
                                 : snprintf(o->path, sizeof(o->path), "%s/%s", mod->basePath, mod->relativePath);
        // The ones that come with the game are in another folder, and stay
        if (n >= (int) sizeof(o->path) || !kept_mods_is_own(o->path, own, mod->relativePath)) continue;
        snprintf(o->name, sizeof(o->name), "%s", mod->name[0] ? mod->name : mod->relativePath);
        o->wanted = false;
        sCount++;
    }
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, REMOVE_TITLE), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    tex_packs_menu_text(body, sCount ? DLANG(PS3, REMOVE_TEXT) : DLANG(PS3, REMOVE_NONE));
    if (sCount) {
        struct DjuiPaginated *pages = djui_paginated_create(body, 8);
        for (int i = 0; i < sCount; i++) djui_checkbox_create(&pages->layout->base, sOwn[i].name, &sOwn[i].wanted, NULL);
        djui_paginated_calculate_height(pages);
        djui_button_create(body, DLANG(PS3, REMOVE), DJUI_BUTTON_STYLE_NORMAL, on_chosen);
    }
    djui_button_create(body, DLANG(PS3, DELETE_DOWNLOADS), DJUI_BUTTON_STYLE_NORMAL, on_downloads);
    djui_button_create(body, DLANG(MENU, BACK), DJUI_BUTTON_STYLE_BACK, djui_panel_menu_back);
    djui_panel_add(caller, panel, NULL);
}
