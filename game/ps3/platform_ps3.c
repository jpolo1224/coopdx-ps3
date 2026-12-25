// The PS3 side of coopdx's platform layer: window, sound, controller, clock and folders.
// tools/patch-game.py makes the game use the structs below in place of its SDL ones.
#include "tex_packs.h"
#include "tex_packs_menu.h"
#include "add_files.h"
#include "kept_mods.h"
#include "presence.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <malloc.h>
#include <ppu-lv2.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sys/mutex.h>
#include <io/pad.h>
#include <audio/audio.h>
#include <net/net.h>
#include <net/netctl.h>
#include <sysmodule/sysmodule.h>
#include <sysutil/osk.h>
#include <sysutil/sysutil.h>
#include <sys/memory.h>
#include "rsx_video.h"
#include <ultra64.h>
#include "pc/configfile.h"
#include "pc/pc_main.h"
#include "pc/gfx/gfx_window_manager_api.h"
#include "pc/audio/audio_api.h"
#include "pc/controller/controller_api.h"
#include "pc/controller/controller_keyboard.h"
#include "pc/controller/controller_mouse.h"
#include "pc/djui/djui.h"
#include "pc/mods/mods.h"
#include "pc/network/network.h"
#include "pc/djui/djui_interactable.h"
#include "pc/djui/djui_inputbox.h"
#include "pc/djui/djui_unicode.h"
#include "osk_text.h"
#include "pc/djui/djui_panel_pause.h"

SYS_PROCESS_PARAM(1001, 0x200000);

#define GAME_DIR "/dev_hdd0/game/COOPDX001/USRDIR"

// ---------------------------------------------------------------- folders and errors

// Settings, saves and added mods live apart from what the package installs.
const char *sys_user_path(void) { mkdir(GAME_DIR "/user", 0777); return GAME_DIR "/user"; }
const char *sys_resource_path(void) { return GAME_DIR; }
const char *sys_exe_path_dir(void) { return GAME_DIR; }
const char *sys_exe_path_file(void) { return GAME_DIR "/EBOOT.BIN"; }

// The player's ROM was found on a USB drive: keep a copy, so the drive is only needed once
bool add_files_keep(const char *from, const char *to);
void ps3_keep_rom(char *name, int room) {
    char to[256];
    snprintf(to, sizeof(to), "%s/baserom.us.z64", sys_user_path());
    if (add_files_keep(name, to)) snprintf(name, room, "%s", to);
    printf("rom: from a USB drive\n");
}

// For the console and for user/log.txt, which players can send. Only what is written here goes into the file: the game's
// own lines can hold other players' addresses.
void ps3_log(const char *format, ...) {
    static bool started;
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    printf("%s", line);
    char path[256];
    snprintf(path, sizeof(path), "%s/log.txt", sys_user_path());
    FILE *f = fopen(path, started ? "a" : "w");
    if (f) { fputs(line, f); fclose(f); }
    started = true;
}

void ps3_fatal(const char *msg) {
    printf("FATAL ERROR: %s\n", msg);
    fflush(stdout);
    FILE *f = fopen(GAME_DIR "/error.txt", "w");
    if (f) { fprintf(f, "%s\n", msg); fclose(f); }
    exit(1);
}

int execl(const char *path, const char *arg, ...) { (void) path; (void) arg; return -1; } // the PC updater

// ---------------------------------------------------------------- clock

uint64_t ps3_ticks(void) {
    uint64_t t;
    do __asm__ volatile("mftb %0" : "=r"(t)); while (!(uint32_t) t); // the Cell can read a zero low half
    return t;
}
uint64_t ps3_tick_rate(void) { return sysGetTimebaseFrequency(); }

const char *ps3_key_name(int code) {
    static char name[16];
    if (code >= 4 && code < 30) snprintf(name, sizeof(name), "%c", 'A' + code - 4);
    else if (code >= 30 && code < 40) snprintf(name, sizeof(name), "%d", (code - 29) % 10);
    else if (code) snprintf(name, sizeof(name), "Key %d", code);
    else name[0] = 0;
    return name;
}

// ---------------------------------------------------------------- window

static void net_start(void) {
    int mod = sysModuleLoad(SYSMODULE_NET), net = netInitialize(), ctl = netCtlInit();
    printf("network: module %x, sockets %x, info %x\n", mod, net, ctl);
}

// ---------------------------------------------------------------- typing: the console's own keyboard

#define OSK_CHARS 511
enum { KB_IDLE, KB_OPEN, KB_CLOSING };
static int sKbState;
static bool sKbWanted, sKbDropped, sKbDone, sKbUnloaded, sPadHeld;
static struct DjuiBase *sKbBox; // only compared, never followed: the menu may be gone by the time the keyboard closes
static sys_mem_container_t sKbMemory;
static u32 sKbSize; // of its memory, in MB
void ps3_notice(const char *message);
static u16 sKbTitle[1], sKbStart[OSK_CHARS + 1], sKbResult[OSK_CHARS + 1];
static oskCallbackReturnParam sKbReturn;

static void kb_event(u64 status) {
    if (status == SYSUTIL_OSK_DONE) sKbDone = true;
    else if (status == SYSUTIL_OSK_UNLOADED) sKbUnloaded = true;
}

// the box's own keys, as a real keyboard would press them
static void kb_key(int scancode) {
    if (gInteractableFocus && gInteractableFocus->interactable && gInteractableFocus->interactable->on_key_down)
        gInteractableFocus->interactable->on_key_down(gInteractableFocus, scancode);
}

static void kb_open(void) {
    struct DjuiInputbox *box = (struct DjuiInputbox *) gInteractableFocus;
    sKbWanted = false;
    if (!box) return;
    oskParam param;
    oskInputFieldInfo field;
    memset(&param, 0, sizeof(param));
    memset(&field, 0, sizeof(field));
    param.allowedPanels = OSK_PANEL_TYPE_DEFAULT;
    param.firstViewPanel = OSK_PANEL_TYPE_DEFAULT;
    param.prohibitFlags = OSK_PROHIBIT_RETURN;
    osk_from_utf8(sKbStart, OSK_CHARS + 1, box->buffer);
    field.message = sKbTitle;
    field.startText = sKbStart;
    field.maxLength = box->bufferSize - 1 < OSK_CHARS ? box->bufferSize - 1 : OSK_CHARS;
    sKbBox = gInteractableFocus;
    sKbDone = sKbUnloaded = sKbDropped = false;
    // A console's keyboard likes to have 8 MB. With less, only its full layout is asked for. The game goes on while it
    // is open, so 4 MB are left alone: a lobby with many mods ran out of memory with the keyboard in front of it.
    extern int smlua_memory(bool clear);
    volatile struct { u32 total, available; } info = { 0, 0 };
    lv2syscall1(352, (u64) &info);
    if (info.available < 20 * 1024 * 1024) {
        extern void smlua_audio_trim(u32 most);
        smlua_memory(true);
        smlua_audio_trim(0);
        lv2syscall1(352, (u64) &info);
    }
    int rc = -1;
    for (sKbSize = 8; sKbSize >= 4; sKbSize--) {
        if (info.available < (sKbSize + 4) * 1024 * 1024) continue;
        if (!(rc = sysMemContainerCreate(&sKbMemory, sKbSize * 1024 * 1024))) break;
    }
    ps3_log("keyboard: %.1f MB free, %u MB for it\n", info.available / 1048576.f, rc ? 0 : sKbSize);
    if (!rc) {
        oskSetInitialInputDevice(OSK_DEVICE_PAD);
        oskSetKeyLayoutOption(sKbSize == 8 ? OSK_10KEY_PANEL | OSK_FULLKEY_PANEL : OSK_FULLKEY_PANEL);
        oskSetInitialKeyLayout(OSK_INITIAL_FULLKEY_PANEL);
        oskSetLayoutMode(OSK_LAYOUTMODE_HORIZONTAL_ALIGN_CENTER | OSK_LAYOUTMODE_VERTICAL_ALIGN_CENTER);
        rc = oskLoadAsync(sKbMemory, &param, &field);
        if (rc) sysMemContainerDestroy(sKbMemory);
    }
    if (rc) {
        ps3_log("keyboard: did not open, %x\n", rc);
        ps3_notice(DLANG(PS3, KEYBOARD));
        kb_key(SCANCODE_ESCAPE);
        return;
    }
    sKbState = KB_OPEN;
}

static void kb_deliver(void) {
    if (sKbDropped || gInteractableFocus != sKbBox) return;
    if (sKbReturn.res == OSK_ABORT) ps3_notice(DLANG(PS3, KEYBOARD)); // not by us, or it would have been dropped
    if (sKbReturn.res != OSK_OK && sKbReturn.res != OSK_NO_TEXT) { kb_key(SCANCODE_ESCAPE); return; }
    static char text[OSK_CHARS * 3 + 1];
    if (sKbReturn.res == OSK_NO_TEXT) sKbResult[0] = 0;
    osk_to_utf8(text, sizeof(text), sKbResult, OSK_CHARS);
    struct DjuiInputbox *box = (struct DjuiInputbox *) gInteractableFocus;
    djui_inputbox_select_all(box);
    if (text[0]) djui_interactable_on_text_input(text);
    else if (box->buffer[0]) kb_key(SCANCODE_BACKSPACE);
    kb_key(SCANCODE_ENTER);
}

static void kb_update(void) {
    if (sKbState == KB_OPEN && sKbDone) {
        memset(&sKbReturn, 0, sizeof(sKbReturn));
        memset(sKbResult, 0, sizeof(sKbResult));
        sKbReturn.len = OSK_CHARS;
        sKbReturn.str = sKbResult;
        sKbState = KB_CLOSING;
        int rc = oskUnloadAsync(&sKbReturn);
        if (rc) { ps3_log("keyboard: did not close, %x\n", rc); sKbReturn.res = OSK_ABORT; sKbUnloaded = true; }
    } else if (sKbState == KB_CLOSING && sKbUnloaded) {
        sysMemContainerDestroy(sKbMemory);
        sKbState = KB_IDLE;
        sPadHeld = true;
        ps3_log("keyboard: closed, result %d%s\n", (int) sKbReturn.res, sKbDropped ? ", by the game" : "");
        kb_deliver();
    }
    if (sKbState == KB_IDLE && sKbWanted) kb_open();
}

static void window_text_start(void) { sKbWanted = true; }
static void window_text_stop(void) {
    sKbWanted = false;
    if (sKbState == KB_OPEN && !sKbDone && !sKbDropped) oskAbort();
    if (sKbState != KB_IDLE) sKbDropped = true;
}

// ---------------------------------------------------------------- window

static void window_init(const char *title) {
    (void) title;
    if (!rsx_video_init()) ps3_fatal("Could not start the display.");
    net_start();
    gRsxSystemEvent = kb_event;
}
static void window_callbacks(kb_callback_t a, kb_callback_t b, void (*c)(void), void (*d)(char *), void (*e)(char *, int)) { (void) a; (void) b; (void) c; (void) d; (void) e; }
static void window_scroll(void (*cb)(float, float)) { (void) cb; }
// Main memory still to be had, in bytes: what the system has left plus what malloc holds unused
u32 ps3_free_memory(void) {
    volatile struct { u32 total, available; } info = { 0, 0 };
    lv2syscall1(352, (u64) &info);
    return info.available + (u32) mallinfo().fordblks;
}

// The first of the two: what the system has left
u32 ps3_system_memory(void) {
    volatile struct { u32 total, available; } info = { 0, 0 };
    lv2syscall1(352, (u64) &info);
    return info.available;
}

// Free disk space is asked for on a thread of its own: an emulator may add up every installed game to
// answer, which takes seconds. Everything of ours is on the one disk.
static volatile u64 sDiskFree = PS3_DISK_UNKNOWN;
static volatile bool sDiskAsking;

static void ask_disk(void) {
    volatile u64 all = 0, ours = 0;
    lv2syscall3(840, (u64) "/dev_hdd0", (u64) &all, (u64) &ours);
    if (!(s32) p1) sDiskFree = ours;
}

static void disk_thread(void *arg) {
    (void) arg;
    ask_disk();
    sDiskAsking = false;
    sysThreadExit(0);
}

void ps3_ask_free_disk(void) {
    sys_ppu_thread_t id;
    if (sDiskAsking) return;
    sDiskAsking = true;
    if (sysThreadCreate(&id, disk_thread, NULL, 1500, 0x4000, 0, (char *) "disk space")) sDiskAsking = false;
}

// The last answer, or PS3_DISK_UNKNOWN
uint64_t ps3_free_disk(void) { return sDiskFree; }

// Two lines for the player, shown once the menus are up
static const char *sNotice;
void ps3_notice(const char *message) { sNotice = message; }

// Logs memory when it has dropped by 4 MB or more since the last line
// Everything in MB: free in the system, free inside our heap (in pieces), and who holds the rest
void ps3_log_memory(const char *when) {
    extern void ps3_memory_blocks(size_t *big, size_t *pages);
    extern int smlua_memory(bool clear);
    extern u32 smlua_anim_memory(void);
    extern void smlua_audio_memory(u32 *files, u32 *open);
    volatile struct { u32 total, available; } info = { 0, 0 };
    lv2syscall1(352, (u64) &info);
    struct mallinfo heap = mallinfo();
    u32 files, open;
    smlua_audio_memory(&files, &open);
    size_t big, pages;
    ps3_memory_blocks(&big, &pages);
    ps3_log("memory, %s: %.1f free + %.1f in pieces, heap uses %.1f, big blocks %.1f, Lua pages %.1f: Lua %.1f, animations %.1f, sounds %.1f and %u open\n", when,
           info.available / 1048576.f, (u32) heap.fordblks / 1048576.f, (u32) heap.uordblks / 1048576.f, big / 1048576.f, pages / 1048576.f,
           smlua_memory(false) / 1024.f, smlua_anim_memory() / 1048576.f, files / 1048576.f, open);
    extern void ps3_memory_sizes(char *out, size_t n);
    extern int smlua_touched(void);
    char sizes[160];
    ps3_memory_sizes(sizes, sizeof(sizes));
    ps3_log("memory, scripts: %s; %d things of the game touched\n", sizes, smlua_touched());
}

// Lua only clears up on its own when it has grown enough. When memory is short, that is too late.
static void spare_memory(u32 available) {
    extern int smlua_memory(bool clear);
    static u32 last;
    if (available > 12 * 1024 * 1024 || (last && ps3_ticks() / ps3_tick_rate() - last < 5)) return;
    last = ps3_ticks() / ps3_tick_rate();
    int was = smlua_memory(false), is = smlua_memory(true);
    printf("memory: only %u MB free, Lua cleared %d KB\n", available >> 20, was - is);
    extern struct lua_State *gLuaState;
    extern void smlua_census(int start);
    static struct lua_State *counted;
    if (gLuaState && counted != gLuaState) { counted = gLuaState; smlua_census(0); }
}

// True once there is so little left that nothing more should be loaded
bool ps3_out_of_memory(void) {
    extern int ps3_memory_short(void);
    return ps3_memory_short();
}

// Something did not get its memory, or only from what was put aside for that. If clearing up does not help,
// the lobby is too big for a PS3: leave it, and say why.
static void rescue_memory(void) {
    extern int ps3_memory_was_short(void);
    extern int smlua_memory(bool clear);
    extern void smlua_audio_trim(u32 most);
    extern void djui_panel_pause_quit_yes(struct DjuiBase *caller);
    if (!ps3_memory_was_short()) return;
    ps3_log_memory("ran out");
    smlua_audio_trim(0);
    smlua_memory(true);
    ps3_log_memory("cleared up");
    if (ps3_free_memory() > 10 * 1024 * 1024) return;
    if (gNetworkType == NT_NONE) { sNotice = DLANG(PS3, FULL); return; }
    djui_panel_pause_quit_yes(NULL);
    sNotice = DLANG(PS3, LEFT);
}

static void log_memory(void) {
    extern void ps3_memory_put_aside(void);
    extern void smlua_audio_trim(u32 most);
    static u32 frame, lowest = 0xffffffff;
    if (frame++ % 60) return;
    u32 now = ps3_free_memory();
    u32 system = ps3_system_memory();
    if (system < 40 * 1024 * 1024) smlua_audio_trim(system < 16 * 1024 * 1024 ? 1024 * 1024 : 4 * 1024 * 1024);
    if (system > 16 * 1024 * 1024) ps3_memory_put_aside();
    spare_memory(now);
    if (frame % 3600 == 61) ps3_log_memory("now");
    if (now + 4 * 1024 * 1024 > lowest) return;
    lowest = now;
    printf("memory: %u MB free\n", now >> 20);
}

// Hosting with mods starts a few pictures later, once the message about it has slid in
static struct { int wait; bool now, reconnecting, sound; } sHost;
bool ps3_host_later(bool reconnecting, bool sound) {
    if (sHost.now) return false;
    if (sHost.wait) return true;
    bool any = false;
    for (int i = 0; i < gLocalMods.entryCount; i++) any |= gLocalMods.entries[i]->enabled;
    if (!any || !gDjuiRoot) return false;
    djui_popup_create(DLANG(PS3, LOADING), 3);
    sHost.wait = 12; sHost.reconnecting = reconnecting; sHost.sound = sound;
    return true;
}

static void host_update(void) {
    extern void djui_panel_do_host(bool reconnecting, bool playSound);
    if (!sHost.wait || --sHost.wait || gNetworkType != NT_NONE) return;
    sHost.now = true;
    djui_panel_do_host(sHost.reconnecting, sHost.sound);
    sHost.now = false;
}

static void window_main_loop(void (*frame)(void)) { kb_update(); frame(); rescue_memory(); host_update(); log_memory(); tex_packs_update(); add_files_update(); kept_mods_update(); presence_update(); if (sNotice && gDjuiRoot) { djui_popup_create(sNotice, 0); sNotice = NULL; } if (rsx_video_quit_requested()) game_exit(); }
static void window_dimensions(uint32_t *w, uint32_t *h) { *w = gRsxWidth; *h = gRsxHeight; }
static void window_events(void) {}
static bool window_start_frame(void) { return true; }
static void window_swap_begin(void) { rsx_video_end_frame(); }
static void window_swap_end(void) {}
static double window_time(void) { return (double) ps3_ticks() / ps3_tick_rate(); }
static void window_shutdown(void) {}
static char *window_get_clipboard(void) { static char none[1]; return none; }
static void window_set_clipboard(const char *s) { (void) s; }
static void window_cursor(bool on) { (void) on; }
static void window_delay(unsigned int ms) { usleep(ms * 1000); }
static int window_msaa(void) { return 0; }
static void window_title(const char *s) { (void) s; }
static void window_reset_title(void) {}
static bool window_focus(void) { return true; }

struct GfxWindowManagerAPI gfx_ps3 = {
    window_init, window_callbacks, window_scroll, window_main_loop, window_dimensions, window_events,
    window_start_frame, window_swap_begin, window_swap_end, window_time, window_shutdown,
    window_text_start, window_text_stop, window_get_clipboard, window_set_clipboard, window_cursor,
    window_delay, window_msaa, window_title, window_reset_title, window_focus,
};

// ---------------------------------------------------------------- sound: 32 kHz stereo in, 48 kHz out

void smlua_audio_custom_mix(float *out, u32 frames); // sounds from mods

#define RING 16384 // frames, power of two
static s16 sRing[RING][2];
static volatile u32 sRingWrite, sRingRead;
static u32 sAudioPort;
static audioPortConfig sAudioConfig;
static sys_ppu_thread_t sAudioThreadId;
static volatile bool sAudioRunning;

static void audio_loop(void *arg) {
    (void) arg;
    u32 block = 0, third = 0; // position between two input frames, in thirds
    float *data = (float *) (u64) sAudioConfig.audioDataStart;
    while (sAudioRunning) {
        u32 playing = (u32) *(volatile u64 *) (u64) sAudioConfig.readIndex;
        if ((block + sAudioConfig.numBlocks - playing) % sAudioConfig.numBlocks > 4) { usleep(1000); continue; }
        float *out = data + block * AUDIO_BLOCK_SAMPLES * 2;
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++) {
            if ((s32) (sRingWrite - sRingRead) < 3) { out[i * 2] = out[i * 2 + 1] = 0; continue; }
            const s16 *a = sRing[sRingRead % RING], *b = sRing[(sRingRead + 1) % RING];
            float t = third / 3.0f;
            out[i * 2] = (a[0] + (b[0] - a[0]) * t) / 32768.0f;
            out[i * 2 + 1] = (a[1] + (b[1] - a[1]) * t) / 32768.0f;
            third += 2;
            if (third >= 3) { third -= 3; sRingRead++; }
        }
        smlua_audio_custom_mix(out, AUDIO_BLOCK_SAMPLES);
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES * 2; i++) {
            if (out[i] > 1.0f) out[i] = 1.0f; else if (out[i] < -1.0f) out[i] = -1.0f;
        }
        block = (block + 1) % sAudioConfig.numBlocks;
    }
    sysThreadExit(0);
}

static bool audio_start(void) {
    audioPortParam param = { AUDIO_PORT_2CH, AUDIO_BLOCK_8, 0, 1.0f };
    if (audioInit() || audioPortOpen(&param, &sAudioPort) || audioGetPortConfig(sAudioPort, &sAudioConfig)) return false;
    if (audioPortStart(sAudioPort)) return false;
    sAudioRunning = true;
    return sysThreadCreate(&sAudioThreadId, audio_loop, NULL, 500, 256 * 1024, THREAD_JOINABLE, (char *) "coopdx audio") == 0;
}
static int audio_buffered(void) { return (int) (sRingWrite - sRingRead); }
static int audio_desired(void) { return 1100; }
static void audio_play(const uint8_t *buf, size_t len) {
    if (audio_buffered() >= 6000) return;
    const s16 *in = (const s16 *) buf;
    u32 w = sRingWrite;
    for (size_t i = 0; i < len / 4; i++, w++) { sRing[w % RING][0] = in[i * 2]; sRing[w % RING][1] = in[i * 2 + 1]; }
    __sync_synchronize();
    sRingWrite = w;
}
static void audio_stop(void) {
    if (!sAudioRunning) return;
    u64 rv;
    sAudioRunning = false;
    sysThreadJoin(sAudioThreadId, &rv);
    audioPortStop(sAudioPort);
    audioPortClose(sAudioPort);
    audioQuit();
}

struct AudioAPI audio_ps3 = { audio_start, audio_buffered, audio_desired, audio_play, audio_stop };

// ---------------------------------------------------------------- controller, numbered as SDL does

enum { B_A, B_B, B_X, B_Y, B_BACK, B_GUIDE, B_START, B_LSTICK, B_RSTICK, B_LSHOULDER, B_RSHOULDER, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_COUNT = 32 };
static u32 sBinds[64][2];
static int sNumBinds;
static bool sButtons[B_COUNT];
static u32 sLastButton = VK_INVALID;
static padData sPad;

static void pad_add(u32 mask, const u32 *keys) {
    for (int i = 0; i < MAX_BINDS; i++)
        if (keys[i] >= VK_BASE_SDL_GAMEPAD && keys[i] < VK_BASE_SDL_GAMEPAD + B_COUNT && sNumBinds < 64) {
            sBinds[sNumBinds][0] = keys[i] - VK_BASE_SDL_GAMEPAD;
            sBinds[sNumBinds++][1] = mask;
        }
}

static void pad_bind(void) {
    sNumBinds = 0;
    pad_add(A_BUTTON, configKeyA); pad_add(B_BUTTON, configKeyB); pad_add(X_BUTTON, configKeyX); pad_add(Y_BUTTON, configKeyY);
    pad_add(Z_TRIG, configKeyZ); pad_add(L_TRIG, configKeyL); pad_add(R_TRIG, configKeyR); pad_add(START_BUTTON, configKeyStart);
    pad_add(STICK_UP, configKeyStickUp); pad_add(STICK_DOWN, configKeyStickDown); pad_add(STICK_LEFT, configKeyStickLeft); pad_add(STICK_RIGHT, configKeyStickRight);
    pad_add(U_CBUTTONS, configKeyCUp); pad_add(D_CBUTTONS, configKeyCDown); pad_add(L_CBUTTONS, configKeyCLeft); pad_add(R_CBUTTONS, configKeyCRight);
    pad_add(U_JPAD, configKeyDUp); pad_add(D_JPAD, configKeyDDown); pad_add(L_JPAD, configKeyDLeft); pad_add(R_JPAD, configKeyDRight);
}

static void pad_init(void) { ioPadInit(7); pad_bind(); }

static void pad_button(int i, bool now) {
    bool before = sButtons[i];
    sButtons[i] = now;
    if (now && !before) {
        sLastButton = i;
        djui_panel_pause_disconnect_key_update(VK_BASE_SDL_GAMEPAD + i);
        djui_interactable_on_key_down(VK_BASE_SDL_GAMEPAD + i);
    } else if (before && !now) djui_interactable_on_key_up(VK_BASE_SDL_GAMEPAD + i);
}

static s16 axis(u32 v) { int a = ((int) (v & 255) - 128) * 257; return a > 32767 ? 32767 : a < -32767 ? -32767 : a; }

// update_analog_stick() from controller_sdl.c
static void pad_stick(s8 *out_x, s8 *out_y, s16 x, s16 y) {
    float dead = configStickDeadzone * DEADZONE_STEP, m = sqrtf((float) x * x + (float) y * y);
    if (m <= dead || m == 0) return;
    float dx = x / m, dy = y / m, scale = 1.0f / fmaxf(fabsf(dx), fabsf(dy)), most = 0x8000 * scale;
    m = fminf((m - dead) * (most / (most - dead)) / 0x100, scale * 127.0f);
    *out_x = dx * m;
    *out_y = -dy * m;
}

static void pad_read(OSContPad *pad) {
    padInfo info;
    int port = configGamepadNumber < 7 ? configGamepadNumber : 0;
    if (configDisableGamepads) return;
    ioPadGetInfo(&info);
    if (!info.status[port]) memset(&sPad, 0, sizeof(sPad));
    else {
        padData now;
        // a length of 0 means nothing changed since the last read
        if (ioPadGetData(port, &now) == 0 && now.len > 0) sPad = now;
    }
    bool here = info.status[port] && sPad.len > 0;
    // the keyboard has the pad while it is open, and the button that closed it must not reach the menu
    if (sPadHeld && sKbState == KB_IDLE && !(sPad.button[2] | sPad.button[3])) sPadHeld = false;
    if (sKbState != KB_IDLE || sPadHeld) {
        for (int i = 0; i < B_COUNT; i++) pad_button(i, false);
        return;
    }
    pad_button(B_A, sPad.BTN_CROSS); pad_button(B_B, sPad.BTN_CIRCLE); pad_button(B_X, sPad.BTN_SQUARE); pad_button(B_Y, sPad.BTN_TRIANGLE);
    pad_button(B_BACK, sPad.BTN_SELECT); pad_button(B_START, sPad.BTN_START); pad_button(B_LSTICK, sPad.BTN_L3); pad_button(B_RSTICK, sPad.BTN_R3);
    pad_button(B_LSHOULDER, sPad.BTN_L1); pad_button(B_RSHOULDER, sPad.BTN_R1);
    pad_button(B_UP, sPad.BTN_UP); pad_button(B_DOWN, sPad.BTN_DOWN); pad_button(B_LEFT, sPad.BTN_LEFT); pad_button(B_RIGHT, sPad.BTN_RIGHT);
    pad_button(VK_LTRIGGER - VK_BASE_SDL_GAMEPAD, sPad.BTN_L2); pad_button(VK_RTRIGGER - VK_BASE_SDL_GAMEPAD, sPad.BTN_R2);

    u32 down = 0;
    for (int i = 0; i < sNumBinds; i++) if (sButtons[sBinds[i][0]]) down |= sBinds[i][1];
    pad->button |= down;
    if ((down & STICK_XMASK) == STICK_LEFT) pad->stick_x = -128; else if ((down & STICK_XMASK) == STICK_RIGHT) pad->stick_x = 127;
    if ((down & STICK_YMASK) == STICK_DOWN) pad->stick_y = -128; else if ((down & STICK_YMASK) == STICK_UP) pad->stick_y = 127;
    if (!here) return;

    s16 lx = axis(sPad.ANA_L_H), ly = axis(sPad.ANA_L_V), rx = axis(sPad.ANA_R_H), ry = axis(sPad.ANA_R_V), t;
    if (configStick.rotateLeft) { t = lx; lx = -ly; ly = t; }
    if (configStick.rotateRight) { t = rx; rx = -ry; ry = t; }
    if (configStick.invertLeftX) lx = -lx;
    if (configStick.invertLeftY) ly = -ly;
    if (configStick.invertRightX) rx = -rx;
    if (configStick.invertRightY) ry = -ry;
    if (rx < -0x4000) pad->button |= L_CBUTTONS;
    if (rx > 0x4000) pad->button |= R_CBUTTONS;
    if (ry < -0x4000) pad->button |= U_CBUTTONS;
    if (ry > 0x4000) pad->button |= D_CBUTTONS;
    pad_stick(&pad->stick_x, &pad->stick_y, lx, ly);
    pad_stick(&pad->ext_stick_x, &pad->ext_stick_y, rx, ry);
}

static u32 pad_rawkey(void) { u32 k = sLastButton; sLastButton = VK_INVALID; return k; }

static void pad_rumble(float strength, float seconds) {
    (void) seconds;
    padActParam act;
    memset(&act, 0, sizeof(act));
    act.small_motor = strength > 0;
    act.large_motor = (u8) (fminf(strength, 1.0f) * 255);
    ioPadSetActDirect(configGamepadNumber < 7 ? configGamepadNumber : 0, &act);
}
static void pad_rumble_stop(void) { pad_rumble(0, 0); }
static void pad_shutdown(void) { pad_rumble_stop(); ioPadEnd(); }

struct ControllerAPI controller_ps3 = { VK_BASE_SDL_GAMEPAD, pad_init, pad_read, pad_rawkey, pad_rumble, pad_rumble_stop, pad_bind, pad_shutdown };

// ---------------------------------------------------------------- no mouse

bool mouse_init_ok, mouse_relative_enabled;
u32 mouse_buttons, mouse_window_buttons, mouse_window_buttons_pressed, mouse_window_buttons_released, mouse_scroll_timestamp;
s32 mouse_x, mouse_y, mouse_window_x, mouse_window_y;
f32 mouse_scroll_x, mouse_scroll_y;
void controller_mouse_read_window(void) {}
void controller_mouse_read_relative(void) {}
void controller_mouse_enter_relative(void) {}
void controller_mouse_leave_relative(void) {}
void mouse_on_scroll(float x, float y) { (void) x; (void) y; }

// ---------------------------------------------------------------- no update check (it would offer PC builds)

bool gUpdateMessage;
void show_update_popup(void) {}
void check_for_updates(void) {}

// ---------------------------------------------------------------- no Mumble link

void mumble_init(void) {}
void mumble_update(void) {}
