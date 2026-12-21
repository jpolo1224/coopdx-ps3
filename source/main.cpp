// CoopNet lobby-list test for PS3 (and ARMSX3).
// Connects to the public sm64coopdx CoopNet server, asks for the lobby list, and writes what it
// gets to the TTY and to coopnet_test.txt next to the EBOOT. Lists only: never creates or joins.
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cinttypes>
#include <net/net.h>
#include <net/netctl.h>
#include <sys/systime.h>
#include <sysmodule/sysmodule.h>
#include "libcoopnet.h"

#define COOPNET_HOST "net.coop64.us"
#define COOPNET_PORT 34197
#define GAME_NAME "sm64coopdx"
#define LOG_PATH "/dev_hdd0/game/CNTS00001/USRDIR/coopnet_test.txt"

static FILE* sLog = nullptr;
static bool sConnected = false;
static bool sListDone = false;
static bool sFailed = false;
static int sLobbies = 0;

static void say(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    if (sLog) {
        va_start(ap, fmt);
        vfprintf(sLog, fmt, ap);
        va_end(ap);
        fprintf(sLog, "\n");
        fflush(sLog);
    }
}

static uint64_t now_ms() {
    u64 sec = 0, nsec = 0;
    sysGetCurrentTime(&sec, &nsec);
    return sec * 1000 + nsec / 1000000;
}

static void on_connected(uint64_t userId) {
    say("CONNECTED to CoopNet, user id %" PRIu64, userId);
    sConnected = true;
    if (coopnet_lobby_list_get(GAME_NAME, "") != COOPNET_OK) {
        say("lobby list request FAILED");
        sFailed = true;
    }
}

static void on_disconnected(bool intentional) {
    say("disconnected (%s)", intentional ? "by us" : "by the server or network");
    if (!intentional) sFailed = true;
}

static void on_lobby(uint64_t lobbyId, uint64_t ownerId, uint16_t connections, uint16_t maxConnections,
                     const char* game, const char* version, const char* hostName, const char* mode,
                     const char* description) {
    (void)ownerId; (void)description;
    sLobbies++;
    say("LOBBY %" PRIu64 ": host '%s' %u/%u players, %s %s, mode '%s'",
        lobbyId, hostName, connections, maxConnections, game, version, mode);
}

static void on_list_finish(void) {
    say("LOBBY LIST DONE: %d lobbies", sLobbies);
    sListDone = true;
}

static void on_error(enum MPacketErrorNumber err, uint64_t tag) {
    say("CoopNet error %d (tag %" PRIu64 ")", (int)err, tag);
    if (err == MERR_COOPNET_VERSION) sFailed = true;
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    sLog = fopen(LOG_PATH, "w");
    say("coopnet-ps3 lobby test");

    sysModuleLoad(SYSMODULE_NET);
    int rc = netInitialize();
    say("netInitialize: %d", rc);
    netCtlInit();
    s32 state = 0;
    netCtlGetState(&state);
    say("network state: %d (3 = connected)", (int)state);

    gCoopNetCallbacks.OnConnected = on_connected;
    gCoopNetCallbacks.OnDisconnected = on_disconnected;
    gCoopNetCallbacks.OnLobbyListGot = on_lobby;
    gCoopNetCallbacks.OnLobbyListFinish = on_list_finish;
    gCoopNetCallbacks.OnError = on_error;

    say("connecting to %s:%d ...", COOPNET_HOST, COOPNET_PORT);
    CoopNetRc begin = coopnet_begin(COOPNET_HOST, COOPNET_PORT, "PS3 lobby test", 0);
    say("coopnet_begin: %d (0 = ok)", (int)begin);

    uint64_t start = now_ms();
    while (begin == COOPNET_OK && !sListDone && !sFailed && now_ms() - start < 20000) {
        coopnet_update();
        sysUsleep(16000);
    }
    if (!sConnected) say("RESULT: could not connect to CoopNet");
    else if (sListDone) say("RESULT: OK, %d public lobbies listed", sLobbies);
    else say("RESULT: connected, but the lobby list did not finish");

    coopnet_shutdown();
    netCtlTerm();
    netDeinitialize();
    sysModuleUnload(SYSMODULE_NET);
    if (sLog) fclose(sLog);
    return 0;
}
