// A host that sends its list of mods over a bad line and gives up on a packet after 15 tries, against the
// real packet_mod_list.c. test/run-mod-list.sh builds it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "src/pc/network/network.h"
#include "src/pc/mods/mods.h"
#undef printf
enum NetworkType gNetworkType = NT_CLIENT; struct NetworkPlayer gNetworkPlayers[MAX_PLAYERS], *gNetworkPlayerLocal, *gNetworkPlayerServer; void *gNetworkServerAddr;
struct Mods gActiveMods, gRemoteMods; char gRemoteModsBasePath[SYS_MAX_PATH] = "base"; u8 gAllowOrderedPacketClear;
struct CLIOptions gCLIOpts; bool configDebugError, configDebugInfo; s16 gCurrCourseNum, gCurrActStarNum, gCurrLevelNum, gCurrAreaIndex;
static f32 sNow; f32 clock_elapsed(void) { return sNow; }
char *djui_language_get(const char *a, const char *b) { return "x"; } void djui_panel_join_message_error(char *m) { abort(); } void djui_popup_create(const char *m, int n) { abort(); }
const char *get_version(void) { return "v1"; } void *mod_cache_get_from_hash(u8 *h) { return NULL; } bool mods_generate_remote_base_path(void) { return true; }
void *network_duplicate_address(u8 i) { return malloc(8); } void network_shutdown(bool a, bool b, bool c, bool d) { abort(); } void normalize_path(char *p) {}
void mods_clear(struct Mods *m) { for (int i = 0; i < m->entryCount; i++) { struct Mod *d = m->entries[i]; if (!d) continue; for (int j = 0; j < d->fileCount; j++) free(d->files[j].relativePath); free(d->files); free(d); } free(m->entries); memset(m, 0, sizeof(*m)); }
void packet_init(struct Packet *p, enum PacketType t, bool r, enum PacketLevelMatchType l) { memset(p, 0, sizeof(*p)); p->packetType = t; p->buffer[0] = t; p->cursor = p->dataLength = 3; }
void packet_write(struct Packet *p, void *d, u16 n) { memcpy(p->buffer + p->cursor, d, n); p->cursor += n; p->dataLength = p->cursor; }
void packet_read(struct Packet *p, void *d, u16 n) { if (!d) return; if (p->cursor + n > p->dataLength) abort(); memcpy(d, p->buffer + p->cursor, n); p->cursor += n; }
void packet_ordered_begin(void) {} void packet_ordered_end(void) {}
void packet_process(struct Packet *p) { switch (p->buffer[0]) { case PACKET_MOD_LIST: network_receive_mod_list(p); break; case PACKET_MOD_LIST_ENTRY: network_receive_mod_list_entry(p); break; case PACKET_MOD_LIST_FILE: network_receive_mod_list_file(p); break; default: abort(); } }
// the host's side
#define MOST 60000
static struct { struct Packet p; f32 last; int tries; bool done; } *out; static int outs, wants, starts;
void network_send_to(u8 to, struct Packet *p) { if (p->buffer[0] == PACKET_MOD_LIST_REQUEST) { wants++; return; } out[outs].p = *p; out[outs].last = -99; out[outs].tries = 0; out[outs++].done = false; }
void network_start_download_requests(void) { starts++; }
int main(void) {
    out = malloc(sizeof(*out) * MOST); struct Mods want = { 0 }; int bad = 0;
    for (int run = 0; run < 24; run++) {
        int loss = (int[]) { 0, 20, 50, 70, 85, 93 }[run % 6], nmods = run == 6 ? 0 : 1 + run % 5 * 5; srand(run + 1);
        want.entryCount = nmods; want.entries = calloc(nmods + 1, sizeof(void *)); int files = 0;
        for (int i = 0; i < nmods; i++) { struct Mod *m = want.entries[i] = calloc(1, sizeof(*m)); snprintf(m->name, 20, "mod %d", i); snprintf(m->relativePath, 20, "m%d", i); m->isDirectory = true; m->fileCount = i == 2 ? 0 : 1 + rand() % 120; m->files = calloc(m->fileCount + 1, sizeof(struct ModFile)); files += m->fileCount;
            for (int j = 0; j < m->fileCount; j++) { char b[40]; snprintf(b, 40, "f%d_%d", i, j); m->files[j].relativePath = strdup(b); m->files[j].size = rand() % 9999; m->size += m->files[j].size; memset(m->files[j].dataHash, i * 7 + j, 16); } }
        outs = wants = starts = 0; gNetworkType = NT_CLIENT; sNow += 100; f32 from = sNow, end = 0;
        network_send_mod_list_request();
        for (int frame = 0; frame < 30 * 200; frame++) {
            sNow += 1 / 30.f;
            if (wants && frame % 60 == 0 && rand() % 100 >= loss) { wants--; // the request reaches the host; packet_reliable.c repeats it until then
                struct Mods mine = gActiveMods; gActiveMods = want; gNetworkType = NT_SERVER; network_send_mod_list(); gNetworkType = NT_CLIENT; gActiveMods = mine; }
            for (int i = 0; i < outs; i++) { if (out[i].done || out[i].tries >= 15) continue;
                f32 wait = 0.5f + 0.14f * out[i].tries; if (wait > 4) wait = 4; if (out[i].tries && sNow - out[i].last < wait) continue;
                out[i].last = sNow; out[i].tries++; if (rand() % 100 < loss) continue;
                struct Packet p = out[i].p; p.cursor = 3; p.localIndex = UNKNOWN_LOCAL_INDEX; p.addr = &p; if (rand() % 100 >= loss) out[i].done = true;
                if (!network_mod_list_arrived(&p)) abort(); }
            network_mod_list_update(); if (starts && !end) end = sNow - from;
        }
        bool same = starts == 1 && gRemoteMods.entryCount == nmods && gRemoteMods.size == ({ size_t n = 0; for (int i = 0; i < nmods; i++) n += want.entries[i]->size; n; });
        for (int i = 0; same && i < nmods; i++) { struct Mod *a = want.entries[i], *b = gRemoteMods.entries[i]; same = b && a->fileCount == b->fileCount && !strcmp(a->relativePath, b->relativePath); for (int j = 0; same && j < a->fileCount; j++) same = !strcmp(a->files[j].relativePath, b->files[j].relativePath) && a->files[j].size == b->files[j].size && !memcmp(a->files[j].dataHash, b->files[j].dataHash, 16); }
        printf("%s: %2d%% lost, %2d mods, %4d files: %.1f s\n", same ? "ok" : "FAIL", loss, nmods, files, end); bad += !same;
    }
    puts(bad ? "FAIL" : "PASS"); return bad != 0;
}
