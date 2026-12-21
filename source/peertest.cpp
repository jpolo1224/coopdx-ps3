// Two-player CoopNet test, the same program on PS3 (or ARMSX3) and on a PC or Mac.
// Under a game name of its own: joins the open test lobby if there is one, else hosts it. Once
// connected, the joiner sends numbered packets that the host echoes, both check every byte, and
// the joiner reports how many came back and how fast.
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cinttypes>
#include <ctime>
#include <string>
#include <unistd.h>
#include "libcoopnet.h"
extern "C" {
#include "hmac.h"
}
#ifdef __powerpc64__
#include <net/net.h>
#include <net/netctl.h>
#include <sysmodule/sysmodule.h>
#define PLATFORM "PS3"
#define LOG_PATH "/dev_hdd0/game/CNTS00001/USRDIR/coopnet_test.txt"
#else
#define PLATFORM "PC"
#define LOG_PATH "coopnet_test.txt"
#endif

#define COOPNET_HOST "net.coop64.us"
#define COOPNET_PORT 34197
#define TEST_GAME "coopdx-ps3-test"
#define TEST_VERSION "1"
#define TEST_PASSWORD "ps3-peer-test"
#define PINGS 200
#define PING_SIZE 1000

extern bool gForceRelay;       // peer.cpp: only offer addresses that go through the relay
extern std::string gPeerRoute; // peer.cpp: the pair of addresses in use, "local|remote"

static FILE* sLog;
static bool sWantRelay, sFoundRelay;
static bool sFailed, sHosting, sJoining, sListDone, sPeerUp, sFinished, sStay;
static uint64_t sFound, sPeer, sEchoed;
static uint32_t sSent, sBack, sBad;
static double sRttSum, sRttMax, sNextSend, sLastSend;

static void say(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    printf("\n"); fflush(stdout);
    if (sLog) {
        va_start(ap, fmt); vfprintf(sLog, fmt, ap); va_end(ap);
        fprintf(sLog, "\n"); fflush(sLog);
    }
}

static double now_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

// Packet: 'P' or 'E', then the sequence number big-endian by hand, then a pattern from it.
static void fill(uint8_t* p, uint8_t kind, uint32_t seq) {
    p[0] = kind;
    for (int i = 0; i < 4; i++) p[1 + i] = seq >> (24 - 8 * i);
    for (int i = 5; i < PING_SIZE; i++) p[i] = (uint8_t)(seq * 31 + i * 7);
}

static double sSentAt[PINGS];
static bool sSeen[PINGS];

static void on_receive(uint64_t from, const uint8_t* data, uint64_t size) {
    uint8_t want[PING_SIZE];
    if (size != PING_SIZE) { sBad++; return; }
    uint32_t seq = (uint32_t)data[1] << 24 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 8 | data[4];
    fill(want, data[0], seq);
    if (seq >= PINGS || memcmp(want, data, PING_SIZE)) { sBad++; return; }
    if (data[0] == 'P') {
        fill(want, 'E', seq);
        coopnet_send_to(from, want, PING_SIZE);
        sEchoed++;
    } else if (data[0] == 'E' && !sSeen[seq]) {
        sSeen[seq] = true;
        double rtt = now_ms() - sSentAt[seq];
        sRttSum += rtt;
        if (rtt > sRttMax) sRttMax = rtt;
        sBack++;
    }
}

static void on_connected(uint64_t) {
    say("connected to CoopNet, looking for the test lobby");
    coopnet_lobby_list_get(TEST_GAME, TEST_PASSWORD);
}
static void on_disconnected(bool intentional) {
    if (!intentional) { say("disconnected by the server or network"); sFailed = true; }
}
static void on_lobby(uint64_t lobbyId, uint64_t, uint16_t connections, uint16_t maxConnections,
                     const char* game, const char* version, const char*, const char* mode, const char*) {
    if (!strcmp(game, TEST_GAME) && !strcmp(version, TEST_VERSION) && connections < maxConnections) {
        sFound = lobbyId;
        sFoundRelay = !strcmp(mode, "relay");
    }
}
static void on_list_finish(void) { sListDone = true; }
static void on_lobby_joined(uint64_t, uint64_t, uint64_t, uint64_t) { say("a player is in the lobby"); }
static void on_lobby_left(uint64_t, uint64_t) { say("a player left the lobby"); }
static void on_error(enum MPacketErrorNumber err, uint64_t) {
    say("CoopNet error %d", (int)err);
    if (!sHosting) sFailed = true;
}
// "host" and "prflx" are direct on the local network or through it, "srflx" is direct over the
// internet, "relay" goes through the TURN server. Kinds only: no addresses in the result file.
static std::string route() {
    std::string out;
    size_t at = 0;
    while ((at = gPeerRoute.find(" typ ", at)) != std::string::npos) {
        at += 5;
        size_t end = gPeerRoute.find_first_of(" |", at);
        out += (out.empty() ? "" : " to ") + gPeerRoute.substr(at, end == std::string::npos ? end : end - at);
    }
    return out.empty() ? "unknown" : out;
}
static void on_peer_connected(uint64_t peer) {
    if (sPeerUp && sPeer == peer) return; // CoopNet reports both "connected" and "completed"
    say("PEER CONNECTED, route: %s", route().c_str());
    sPeer = peer; sPeerUp = true; sEchoed = 0; sBad = 0;
    sNextSend = now_ms() + 1000; // the other side may not have marked us connected yet
}
static void on_peer_disconnected(uint64_t) {
    say("peer disconnected, %" PRIu64 " packets echoed to it, %u bad", sEchoed, sBad);
    sPeerUp = false;
}

// RFC 2202 test case 2. ICE signs every connection check with this.
static bool hmac_ok() {
    static const uint8_t want[20] = {0xef,0xfc,0xdf,0x6a,0xe5,0xeb,0x2f,0xa2,0xd2,0x74,
                                     0x16,0xd5,0xf1,0x84,0xdf,0x9c,0x25,0x9a,0x7c,0x79};
    uint8_t got[20];
    hmac_sha1("what do ya want for nothing?", 28, "Jefe", 4, got);
    return !memcmp(want, got, 20);
}

static void step() {
    if (sListDone && !sHosting && !sJoining) {
        if (sFound) {
            gForceRelay = sFoundRelay;
            say("joining the test lobby%s", gForceRelay ? ", relay only" : "");
            sJoining = true;
            coopnet_lobby_join(sFound, TEST_PASSWORD);
        } else {
            gForceRelay = sWantRelay;
            say("no test lobby yet: hosting one%s", gForceRelay ? ", relay only" : "");
            sHosting = true;
            coopnet_lobby_create(TEST_GAME, TEST_VERSION, PLATFORM, sWantRelay ? "relay" : "test", 2, TEST_PASSWORD, "");
        }
    }
    double now = now_ms();
    if (sPeerUp && sJoining && sSent < PINGS && now >= sNextSend) {
        uint8_t p[PING_SIZE];
        fill(p, 'P', sSent);
        sSentAt[sSent++] = now;
        coopnet_send_to(sPeer, p, PING_SIZE);
        sNextSend = now + 33;
        sLastSend = now;
    }
    if (sSent == PINGS && (sBack == PINGS || now - sLastSend > 3000)) sFinished = true;
}

int main(int argc, char** argv) {
    // --stay: keep hosting for others (the PC side) instead of stopping after two minutes
    // --relay: when hosting, make both sides go through the relay server
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--stay")) sStay = true;
        if (!strcmp(argv[i], "--relay")) sWantRelay = true;
    }
    sLog = fopen(LOG_PATH, "w");
    say("coopdx two-player test on " PLATFORM);
    say("HMAC-SHA1 self-test: %s", hmac_ok() ? "ok" : "WRONG");
#ifdef __powerpc64__
    sysModuleLoad(SYSMODULE_NET);
    netInitialize();
    netCtlInit();
#endif
    gCoopNetCallbacks.OnConnected = on_connected;
    gCoopNetCallbacks.OnDisconnected = on_disconnected;
    gCoopNetCallbacks.OnLobbyListGot = on_lobby;
    gCoopNetCallbacks.OnLobbyListFinish = on_list_finish;
    gCoopNetCallbacks.OnLobbyJoined = on_lobby_joined;
    gCoopNetCallbacks.OnLobbyLeft = on_lobby_left;
    gCoopNetCallbacks.OnError = on_error;
    gCoopNetCallbacks.OnReceive = on_receive;
    gCoopNetCallbacks.OnPeerConnected = on_peer_connected;
    gCoopNetCallbacks.OnPeerDisconnected = on_peer_disconnected;

    if (coopnet_begin(COOPNET_HOST, COOPNET_PORT, PLATFORM " test", 0) != COOPNET_OK) sFailed = true;
    double end = now_ms() + (sStay ? 3 * 3600e3 : 120e3);
    while (!sFailed && !sFinished && now_ms() < end) {
        coopnet_update();
        step();
        usleep(4000);
    }
    if (sJoining) {
        say("route at the end: %s", route().c_str());
        say("RESULT: %s, %u of %d packets came back intact, %u bad, average round trip %.1f ms, slowest %.1f ms",
            sBack ? "OK" : "FAILED", sBack, PINGS, sBad, sBack ? sRttSum / sBack : 0.0, sRttMax);
    } else {
        say("RESULT: %s", sFailed ? "FAILED" : "no other player joined");
    }
    coopnet_shutdown();
    coopnet_update();
#ifdef __powerpc64__
    netCtlTerm();
    netDeinitialize();
    sysModuleUnload(SYSMODULE_NET);
#endif
    if (sLog) fclose(sLog);
    return 0;
}
