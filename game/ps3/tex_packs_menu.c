// The question before a pack's pictures are converted, and its progress.
#include <stdio.h>
#include <string.h>
#include "pc/djui/djui.h"
#include "pc/djui/djui_panel.h"
#include "pc/djui/djui_panel_menu.h"
#include "pc/lua/smlua_hooks.h"
#include "data/dynos.c.h"
#include "tex_packs.h"
#include "tex_packs_menu.h"

void djui_panel_dynos_show_packs(void);

static int sPack;            // the one asked about
static bool sTurnOn;         // turn it on when it is done
static bool sRunning;
static float sProgress;
static char sName[128];
static struct TexPackSize sSize;

static void megabytes(char *to, int room, uint64_t bytes) {
    if (bytes >= 10ull << 30) snprintf(to, room, "%u GB", (unsigned) (bytes >> 30));
    else if (bytes >= 1ull << 30) snprintf(to, room, "%.1f GB", (double) bytes / (1 << 30));
    else snprintf(to, room, "%u MB", (unsigned) ((bytes + (1 << 20) - 1) >> 20));
}

static void turn_on(void) {
    if (!sTurnOn) return;
    dynos_pack_set_enabled(sPack, true);
    smlua_call_event_hooks(HOOK_ON_DYNOS_PACK_TOGGLED, dynos_pack_get_name(sPack), true);
    djui_panel_dynos_show_packs();
}

void tex_packs_menu_text(struct DjuiBase *body, const char *message) {
    struct DjuiText *text = djui_text_create(body, message);
    djui_base_set_size_type(&text->base, DJUI_SVT_RELATIVE, DJUI_SVT_ABSOLUTE);
    djui_base_set_size(&text->base, 1.0f, 64);
    djui_base_compute_tree(&text->base);
    djui_base_set_size(&text->base, 1.0f, 32 * 0.8125f * djui_text_count_lines(text, 12) + 8);
    djui_base_set_color(&text->base, 220, 220, 220, 255);
    djui_text_set_alignment(text, DJUI_HALIGN_CENTER, DJUI_VALIGN_TOP);
}

static void show_progress(struct DjuiBase *caller) {
    char message[512];
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, PREPARING), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    snprintf(message, sizeof(message), DLANG(PS3, PREPARING_TEXT), sName);
    tex_packs_menu_text(body, message);
    djui_progress_bar_create(body, &sProgress, 0.0f, 1.0f, false);
    djui_button_create(body, DLANG(MENU, BACK), DJUI_BUTTON_STYLE_BACK, djui_panel_menu_back);
    djui_panel_add(caller, panel, NULL);
}

static void start(struct DjuiBase *caller, bool replace) {
    if (sRunning) return;
    sProgress = 0;
    if (!tex_pack_convert(dynos_pack_get_path(sPack), replace)) {
        djui_popup_create(DLANG(PS3, NOT_PREPARED), 2);
        turn_on();
        djui_panel_menu_back(caller);
        return;
    }
    sRunning = true;
    show_progress(caller);
}

static void on_keep(struct DjuiBase *caller) { start(caller, false); }
static void on_replace_sure(struct DjuiBase *caller) { start(caller, true); }

static void on_replace(struct DjuiBase *caller) {
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, SURE), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    panel->temporary = true;
    tex_packs_menu_text(body, DLANG(PS3, SURE_TEXT));
    djui_button_create(body, DLANG(MENU, NO), DJUI_BUTTON_STYLE_BACK, djui_panel_menu_back);
    djui_button_create(body, DLANG(MENU, YES), DJUI_BUTTON_STYLE_NORMAL, on_replace_sure);
    djui_panel_add(caller, panel, NULL);
}

static void on_later(struct DjuiBase *caller) {
    tex_pack_later(dynos_pack_get_path(sPack));
    turn_on();
    djui_panel_menu_back(caller);
}

static bool ask(struct DjuiBase *caller, int pack, bool on) {
    char need[32], room[32], extra[256], message[1024];
    sPack = pack;
    sTurnOn = on;
    snprintf(sName, sizeof(sName), "%s", dynos_pack_get_name(pack));
    tex_pack_measure(dynos_pack_get_path(pack), &sSize);
    if (!sSize.pictures) return false;
    bool fits = sSize.room > sSize.copy + (32 << 20);
    megabytes(need, sizeof(need), sSize.copy);
    if (sSize.room == PS3_DISK_UNKNOWN) snprintf(extra, sizeof(extra), DLANG(PS3, SPACE), need);
    else { megabytes(room, sizeof(room), sSize.room); snprintf(extra, sizeof(extra), DLANG(PS3, SPACE_FREE), need, room); }
    struct DjuiThreePanel *panel = djui_panel_menu_create(DLANG(PS3, PREPARE), false);
    struct DjuiBase *body = djui_three_panel_get_body(panel);
    int n = snprintf(message, sizeof(message), DLANG(PS3, PREPARE_TEXT), sName);
    if (n < (int) sizeof(message)) snprintf(message + n, sizeof(message) - n, "\n\n%s%s%s", extra, fits ? "" : "\n\n\\#ffa0a0\\", fits ? "" : DLANG(PS3, NO_SPACE));
    panel->temporary = true; // going back from the progress leads to the packs, not here
    tex_packs_menu_text(body, message);
    if (fits) {
        djui_button_create(body, DLANG(PS3, KEEP), DJUI_BUTTON_STYLE_NORMAL, on_keep);
        djui_button_create(body, DLANG(PS3, REPLACE), DJUI_BUTTON_STYLE_NORMAL, on_replace);
    }
    djui_button_create(body, DLANG(PS3, LATER), DJUI_BUTTON_STYLE_BACK, on_later);
    djui_panel_add(caller, panel, NULL);
    return true;
}

bool tex_packs_ask(struct DjuiBase *caller, int pack) {
    if (sRunning || tex_pack_state(dynos_pack_get_path(pack)) != TEX_PACK_NEW) return false;
    return ask(caller, pack, true);
}

void tex_packs_menu_prepare(struct DjuiBase *caller) {
    if (sRunning) { show_progress(caller); return; }
    int off = 0;
    for (int i = 0; i < dynos_pack_get_count(); i++) {
        if (!dynos_pack_get_exists(i)) continue;
        enum TexPackState state = tex_pack_state(dynos_pack_get_path(i));
        if (state != TEX_PACK_NEW && state != TEX_PACK_LATER) continue;
        if (!dynos_pack_get_enabled(i)) { off++; continue; }
        if (ask(caller, i, false)) return;
    }
    djui_popup_create(off ? DLANG(PS3, TURN_ON_FIRST) : DLANG(PS3, ALL_READY), 1);
}

void tex_packs_update(void) {
    if (!sRunning) return;
    bool more = tex_pack_step();
    sProgress = tex_pack_progress();
    if (more) return;
    sRunning = false;
    char message[512];
    if (tex_pack_failed()) snprintf(message, sizeof(message), DLANG(PS3, SOME_FAILED), sName);
    else snprintf(message, sizeof(message), sTurnOn ? DLANG(PS3, READY) : DLANG(PS3, READY_NEXT), sName);
    turn_on();
    if (gDjuiRoot) djui_popup_create(message, 2);
}

bool tex_packs_menu_busy(void) { return sRunning; }
