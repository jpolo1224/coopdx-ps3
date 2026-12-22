// The menu that adds mods, DynOS packs and palettes from a USB drive.
#include <ppu-types.h>
#include <stdio.h>
#include <string.h>
#include <sys/thread.h>
#include "pc/djui/djui.h"
#include "pc/djui/djui_panel.h"
#include "pc/djui/djui_panel_menu.h"
#include "pc/djui/djui_panel_main.h"
#include "pc/djui/djui_panel_host.h"
#include "pc/djui/djui_panel_host_mods.h"
#include "pc/djui/djui_panel_options.h"
#include "pc/djui/djui_panel_dynos.h"
#include "pc/mods/mods.h"
#include "data/dynos.c.h"
#include "add_files.h"
#include "tex_packs_menu.h"

extern bool gDjuiInMainMenu, gDjuiPanelDisableBack;

static struct AddItem sItems[ADD_MOST];
static int sCount;
static bool sPacks; // opened from the menu of packs, not mods
static bool sBusy;
static volatile bool sFinished;
static volatile int sNow, sAdded, sFailed;
static volatile float sPart;
static float sProgress;
static char sFirstFailed[64], sUser[256];

static void show(struct DjuiBase *caller);

static void copy_all(void *arg) {
    (void) arg;
    int wanted = 0, done = 0;
    for (int i = 0; i < sCount; i++) wanted += sItems[i].wanted;
    for (int i = 0; i < sCount; i++) {
        if (!sItems[i].wanted) continue;
        sNow = done++;
        if (add_files_copy(&sItems[i], sUser, &sPart)) sAdded++;
        else if (!sFailed++) snprintf(sFirstFailed, sizeof(sFirstFailed), "%s", sItems[i].name);
        printf("add: %s\n", sItems[i].name);
    }
    sFinished = true;
    sysThreadExit(0);
}

static void on_add(struct DjuiBase *caller) {
    sys_ppu_thread_t id;
    int wanted = 0;
    for (int i = 0; i < sCount; i++) wanted += sItems[i].wanted;
    if (!wanted || sBusy) return;
    snprintf(sUser, sizeof(sUser), "%s", fs_get_write_path(""));
    if (sUser[0] && sUser[strlen(sUser) - 1] == '/') sUser[strlen(sUser) - 1] = 0;
    sFinished = false;
    sNow = sAdded = sFailed = 0;
    sPart = sProgress = 0;
    if (sysThreadCreate(&id, copy_all, NULL, 1500, 0x20000, 0, (char *) "adding files")) { printf("add: no thread\n"); return; }
    sBusy = true;
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, ADDING), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    tex_packs_menu_text(body, DLANG(PS3, ADDING_TEXT));
    djui_progress_bar_create(body, &sProgress, 0.0f, 1.0f, false);
    djui_panel_add(caller, panel, NULL);
    gDjuiPanelDisableBack = true;
}

void add_files_update(void) {
    if (!sBusy) return;
    int wanted = 0;
    for (int i = 0; i < sCount; i++) wanted += sItems[i].wanted;
    sProgress = (sNow + sPart) / wanted;
    if (!sFinished) return;
    sBusy = false;
    gDjuiPanelDisableBack = false;
    char message[512];
    int n = snprintf(message, sizeof(message), sFailed ? "\\#ffa0a0\\" : "\\#a0ffa0\\");
    if (sFailed) snprintf(message + n, sizeof(message) - n, DLANG(PS3, ADD_FAILED), sFirstFailed);
    else snprintf(message + n, sizeof(message) - n, DLANG(PS3, ADDED), sAdded);
    mods_refresh_local();
    dynos_gfx_init();
    // the lists behind this menu are out of date: open them anew
    djui_panel_shutdown();
    gDjuiInMainMenu = true;
    djui_panel_main_create(NULL);
    if (sPacks) {
        djui_panel_options_create(NULL);
        djui_panel_dynos_create(NULL);
    } else {
        djui_panel_host_create(NULL);
        djui_panel_host_mods_create(NULL);
    }
    djui_popup_create(message, 2);
}

static void on_again(struct DjuiBase *caller) {
    if (add_files_find("/dev_usb00", sItems, ADD_MOST)) show(caller);
    else djui_popup_create(DLANG(PS3, NOTHING), 1);
}

static void show(struct DjuiBase *caller) {
    const char *kind[] = { DLANG(PS3, MOD), DLANG(PS3, PACK), DLANG(PS3, PALETTE), "zip" };
    char message[1024];
    sCount = add_files_find("/dev_usb00", sItems, ADD_MOST);
    struct DjuiThreePanel *panel = djui_panel_menu_create(sPacks ? DLANG(PS3, TITLE_PACKS) : DLANG(PS3, TITLE_MODS), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    panel->temporary = true;
    if (sCount) {
        tex_packs_menu_text(body, DLANG(PS3, FOUND));
        struct DjuiPaginated *pages = djui_paginated_create(body, 8);
        for (int i = 0; i < sCount; i++) {
            snprintf(message, sizeof(message), "%s \\#a0a0a0\\(%s)", sItems[i].name, kind[sItems[i].kind]);
            djui_checkbox_create(&pages->layout->base, message, &sItems[i].wanted, NULL);
        }
        djui_paginated_calculate_height(pages);
        djui_button_create(body, DLANG(PS3, ADD), DJUI_BUTTON_STYLE_NORMAL, on_add);
    } else {
        int n = snprintf(message, sizeof(message), "%s\n\n%s\n\n", sPacks ? DLANG(PS3, HOW_PACKS) : DLANG(PS3, HOW_MODS), DLANG(PS3, HOW));
        if (n < (int) sizeof(message)) snprintf(message + n, sizeof(message) - n, DLANG(PS3, YOURSELF), sPacks ? "dev_hdd0/game/COOPDX001/USRDIR/user/dynos/packs" : "dev_hdd0/game/COOPDX001/USRDIR/user/mods");
        tex_packs_menu_text(body, message);
        djui_button_create(body, DLANG(PS3, LOOK), DJUI_BUTTON_STYLE_NORMAL, on_again);
    }
    djui_button_create(body, DLANG(MENU, BACK), DJUI_BUTTON_STYLE_BACK, djui_panel_menu_back);
    djui_panel_add(caller, panel, NULL);
}

void add_files_menu_mods(struct DjuiBase *caller) { sPacks = false; show(caller); }
void add_files_menu_packs(struct DjuiBase *caller) {
    if (tex_packs_menu_busy()) { djui_popup_create(DLANG(PS3, BUSY), 1); return; }
    sPacks = true;
    show(caller);
}
