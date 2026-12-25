// The menu that deletes the mods that came from lobbies.
#include <ppu-types.h>
#include <stdio.h>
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

static bool sBusy, sGone;
static volatile bool sFinished;
static volatile int sNow;
static int sAll;
static uint64_t sBytes;
static float sProgress;
static char sFolder[512];

static int megabytes(uint64_t bytes) { return (int) ((bytes + 1048575) >> 20); }

static void delete_all(void *arg) {
    (void) arg;
    sGone = kept_mods_folder(sFolder, true, &sNow, &sBytes);
    printf("kept mods: %d files deleted%s\n", sNow, sGone ? "" : ", some are left");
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
    if (sysThreadCreate(&id, delete_all, NULL, 1500, 0x20000, 0, (char *) "deleting mods")) { printf("kept mods: no thread\n"); return; }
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
    djui_panel_shutdown();
    gDjuiInMainMenu = true;
    djui_panel_main_create(NULL);
    djui_panel_host_create(NULL);
    djui_panel_host_mods_create(NULL);
    djui_popup_create(message, 2);
}

void kept_mods_menu(struct DjuiBase *caller) {
    volatile int files = 0;
    uint64_t bytes = 0;
    char message[512];
    if (sBusy || gNetworkType != NT_NONE) return; // a lobby is using them
    snprintf(sFolder, sizeof(sFolder), "%s", fs_get_write_path(TMP_DIRECTORY));
    size_t n = strlen(sFolder), t = strlen("/" TMP_DIRECTORY);
    if (n <= t || strcmp(sFolder + n - t, "/" TMP_DIRECTORY)) { printf("kept mods: not the folder\n"); return; }
    kept_mods_folder(sFolder, false, &files, &bytes);
    if (!files) { djui_popup_create(DLANG(PS3, DELETE_NONE), 1); return; }
    sAll = files;
    snprintf(message, sizeof(message), DLANG(PS3, DELETE_TEXT), megabytes(bytes));
    djui_panel_confirm_create(caller, DLANG(PS3, DELETE_TITLE), message, on_yes);
}
