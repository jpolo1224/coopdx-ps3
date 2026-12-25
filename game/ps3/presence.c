#include <stdio.h>
#include <string.h>
#include "presence.h"

#define SIZE 121 // what Discord shows of a line, and some room

void presence_text(char *text, int size, const char *state, const char *const *names, int count) {
    int at = snprintf(text, size, "%s", state), left = count;
    for (int i = 0; i < count; i++) {
        int n = strlen(names[i]), room = left > 1 ? 6 : 0; // ", +123" for the ones that do not fit
        if (!n) { left--; continue; }
        if (at + 2 + n + room >= size) continue;
        at += snprintf(text + at, size - at, "%s%s", at > (int) strlen(state) ? ", " : " ", names[i]);
        left--;
    }
    if (left > 0 && at + 6 < size) snprintf(text + at, size - at, "%s+%d", at > (int) strlen(state) ? ", " : " ", left);
}

#ifndef PRESENCE_TEST
#include "pc/configfile.h"
#include "pc/djui/djui.h"
#include "pc/djui/djui_text.h"
#include "pc/mods/mods.h"
#include "pc/network/network.h"
#include "pc/network/network_player.h"
#include "pc/network/version.h"
#include "pc/utils/misc.h"

#define FOLDER "/dev_hdd0/game/COOPDX001/USRDIR/"

void presence_update(void) {
    static char sWas[320];
    static f32 sNext;
    f32 now = clock_elapsed();
    if (now < sNext) return;
    sNext = now + 5;

    char text[SIZE], details[SIZE], file[320];
    int players = 0, max = 0;
    snprintf(details, sizeof(details), "%s", get_version());
    if (gDjuiInMainMenu || gNetworkType == NT_NONE) snprintf(text, sizeof(text), "In the menus.");
    else {
        static char sNames[64][128];
        const char *names[64];
        int count = gActiveMods.entryCount > 64 ? 64 : gActiveMods.entryCount;
        for (int i = 0; i < count; i++) {
            snprintf(sNames[i], sizeof(sNames[i]), "%s", gActiveMods.entries[i]->name ? gActiveMods.entries[i]->name : "");
            djui_text_remove_colors(sNames[i]);
            for (char *c = sNames[i]; *c; c++) if ((unsigned char) *c < ' ') *c = ' ';
            names[i] = sNames[i];
        }
        players = network_player_connected_count();
        max = gServerSettings.maxPlayers;
        snprintf(text, sizeof(text), "%s", players > 1 || max == 1 ? "Playing!" : "Waiting for players...");
        if (count) {
            char version[32];
            snprintf(version, sizeof(version), "%s -", get_version());
            presence_text(details, sizeof(details), version, names, count);
        }
    }
    int n = snprintf(file, sizeof(file), "text=%s\ndetails=%s\n", text, details);
    if (players > 0 && players <= max) snprintf(file + n, sizeof(file) - n, "players=%d\nmax=%d\n", players, max);
    if (!strcmp(file, sWas)) return;
    // in one go, so that nobody reads half of it
    FILE *f = fopen(FOLDER "presence.new", "wb");
    if (!f) return;
    bool ok = fputs(file, f) >= 0;
    if (fclose(f)) ok = false;
    if (!ok) return;
    remove(FOLDER "presence.txt");
    if (!rename(FOLDER "presence.new", FOLDER "presence.txt")) strcpy(sWas, file);
}
#endif
