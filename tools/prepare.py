#!/usr/bin/env python3
"""Lay out libjuice and CoopNet for the PS3 build, with the few source edits they need.

ext/libjuice and ext/coopnet are pinned upstream checkouts; nothing in them is edited. The
build reads copies in gen/: libjuice's files renamed juice_*.c (CoopNet has a server.cpp too,
and libjuice's server.c would collide with it), CoopNet's with the edits below."""
import pathlib, re, shutil, sys

root = pathlib.Path(__file__).resolve().parent.parent
gen = root / "gen"
shutil.rmtree(gen, ignore_errors=True)
(gen / "src").mkdir(parents=True)
(gen / "include").mkdir()

def edit(text, old, new, count=1, name=""):
    n = text.count(old)
    if n != count:
        sys.exit(f"prepare: {name}: expected {count} of {old[:60]!r}, found {n}")
    return text.replace(old, new)

# libjuice: every source but the TURN server, which a client does not need (NO_SERVER).
juice = root / "ext/libjuice"
for c in sorted((juice / "src").glob("*.c")):
    if c.name == "server.c":
        continue
    text = c.read_text()
    if c.name == "random.c":
        # Real random bytes on PS3: these make the ICE passwords and transaction ids.
        text = edit(text, "#elif defined(_WIN32)\n\n#ifndef _WIN32_WINNT",
                    "#elif defined(__powerpc64__)\n\nstatic int random_bytes(void *buf, size_t size) { return ps3_random(buf, size); }\n\n#elif defined(_WIN32)\n\n#ifndef _WIN32_WINNT", name=c.name)
    if c.name == "udp.c":
        # The PS3 allows 512 KB at most. It refuses more, and then the socket stays at 9 KB.
        text = edit(text, "buffer_size = 1 * 1024 * 1024;", "buffer_size = 512 * 1024;", name=c.name)
    (gen / "src" / f"juice_{c.name}").write_text(text)
for h in (juice / "src").glob("*.h"):
    shutil.copy(h, gen / "include" / h.name)
shutil.copytree(juice / "include/juice", gen / "include/juice")

# CoopNet client and common code.
cn = root / "ext/coopnet/common"
for f in sorted(cn.iterdir()):
    if f.suffix not in (".cpp", ".hpp", ".h"):
        continue
    if f.name == "server.cpp":
        # client only: ps3/server_stub.cpp stands in (see there)
        shutil.copy(root / "ps3/server_stub.cpp", gen / "src/server_stub.cpp")
        continue
    text = f.read_text()
    if f.name == "mpacket.cpp":
        text = edit(text, '#include "mpacket.hpp"\n', '#include "mpacket.hpp"\n#include "cn_wire.hpp"\n', name=f.name)
        text = edit(text, "    // send data buffer\n", "    cn_wire_out(data);\n\n    // send data buffer\n", name=f.name)
        # Process() converts the packet in place first; Read() only peeks at the header to frame it.
        text = edit(text, "void MPacket::Process(Connection* connection, uint8_t* aData) {\n    // extract variables from data\n    MPacketHeader header = *(MPacketHeader*)aData;",
                    "void MPacket::Process(Connection* connection, uint8_t* aData) {\n    cn_wire_in(aData);\n\n    // extract variables from data\n    MPacketHeader header = *(MPacketHeader*)aData;", name=f.name)
        text = edit(text, "    while (true) {\n        MPacketHeader header = *(MPacketHeader*)aData;",
                    "    while (true) {\n        if (*aDataSize < (int64_t)sizeof(MPacketHeader)) { return; }\n        MPacketHeader header = cn_wire_header(aData);", name=f.name)
    if f.name == "utils.cpp":
        text = edit(text, "#include <filesystem>\n", "", name=f.name)
        # The program's own file, for the hash CoopNet sends when it connects.
        text = edit(text, "#endif\n    return \"\";\n",
                    "#elif defined(__powerpc64__)\n    (void)path;\n    return PS3_EXECUTABLE;\n#endif\n    return \"\";\n", name=f.name)
    if f.name == "peer.cpp":
        # Relay-only runs are chosen at run time, and the test reports the route really used.
        text = edit(text, "static bool sForceRelay = false;", "bool gForceRelay = false;\nstd::string gPeerRoute;", name=f.name)
        text = edit(text, "    if (sForceRelay) {", "    if (gForceRelay) {", name=f.name)
        text = edit(text, "            LOG_INFO(\"Local candidate : %s\\n\", local);\n",
                    "            gPeerRoute = std::string(local) + \"|\" + remote;\n            LOG_INFO(\"Local candidate : %s\\n\", local);\n", name=f.name)
        # Say in the log how each link to a player went: kinds of address only, never an address.
        # Out of memory: lose the packet, not the game
        text = edit(text, "    memcpy((void*)recv.data, data, size);\n", "    if (!recv.data) { return; }\n    memcpy((void*)recv.data, data, size);\n", name=f.name)
        text = edit(text, "void Peer::Update() {\n", """static void sCount(int* seen, const char* sdp) {
    seen[strstr(sdp, " host") ? 0 : strstr(sdp, " srflx") ? 1 : strstr(sdp, " relay") ? 2 : 3]++;
}

void Peer::Report(const char* what) {
    printf("link %d: %s after %.1f s, state %s, %s first, ours: %d local %d public %d relay%s, theirs: %d local %d public %d relay%s%s\\n",
           (int)(mId % 1000), what, clock_elapsed() - mStarted, juice_state_to_string(mCurrentState), mControlling ? "us" : "them",
           mOurs[0], mOurs[1], mOurs[2], mOursDone ? "" : " (not done)",
           mTheirs[0], mTheirs[1], mTheirs[2], mTheirsDone ? "" : " (not done)", mAnswered ? "" : ", no answer from them");
}

void Peer::Update() {
""", name=f.name)
        text = edit(text, "    mTimeout = clock_elapsed() + PEER_TIMEOUT;\n", "    mTimeout = clock_elapsed() + PEER_TIMEOUT;\n    mStarted = clock_elapsed();\n", name=f.name)
        text = edit(text, "            mTimeout = now + PEER_TIMEOUT;\n", "            mTimeout = now + PEER_TIMEOUT;\n            Report(\"FAILED, reporting it\");\n", name=f.name)
        text = edit(text, "    juice_set_remote_description(mAgent, aSdp);\n", "    mAnswered = true;\n    juice_set_remote_description(mAgent, aSdp);\n", name=f.name)
        text = edit(text, "    juice_add_remote_candidate(mAgent, aSdp);\n", "    sCount(mTheirs, aSdp);\n    juice_add_remote_candidate(mAgent, aSdp);\n", name=f.name)
        text = edit(text, "    juice_set_remote_gathering_done(mAgent);\n", "    mTheirsDone = true;\n    juice_set_remote_gathering_done(mAgent);\n", name=f.name)
        text = edit(text, "void Peer::OnCandidate(const char* aSdp) {\n", "void Peer::OnCandidate(const char* aSdp) {\n    sCount(mOurs, aSdp);\n", name=f.name)
        text = edit(text, "void Peer::OnGatheringDone() {\n", "void Peer::OnGatheringDone() {\n    mOursDone = true;\n", name=f.name)
        text = edit(text, "    if (mAgent) {\n        LOG_INFO(\"Peer disconnect", "    if (mAgent) {\n        Report(mConnected ? \"closed\" : \"closed, never up\");\n        LOG_INFO(\"Peer disconnect", name=f.name)
        text = edit(text, "    mCurrentState = aState;\n}\n", "    mCurrentState = aState;\n    if (!wasConnected && mConnected) { Report(\"up\"); }\n    if (aState == JUICE_STATE_FAILED) { Report(\"no way through\"); }\n}\n", name=f.name)
    if f.name == "peer.hpp":
        text = edit(text, "        float mTimeout = 0;\n", """        float mTimeout = 0;
        float mStarted = 0;
        int mOurs[4] = {}, mTheirs[4] = {};
        bool mOursDone = false, mTheirsDone = false, mAnswered = false;
        void Report(const char* what);
""", name=f.name)
    if f.name == "socket.cpp":
        # getifaddrs here returns the console's one interface; its address comes from netCtl.
        text = edit(text, "            const unsigned char* hw = (unsigned char*)LLADDR(sdl);\n#endif\n",
                    "            const unsigned char* hw = (unsigned char*)LLADDR(sdl);\n#else\n            unsigned char hw[6];\n            if (ps3_ether_addr(hw) != 0) { continue; }\n#endif\n", name=f.name)
        # The checksum covers the low six bytes, lowest first: say so instead of reading memory.
        text = edit(text, "    uint8_t* chunks = (uint8_t*)&info;\n", "", name=f.name)
        text = edit(text, "~(chunks[i] * 37)", "~((uint8_t)(info >> (8 * i)) * 37)", name=f.name)
    out = gen / ("src" if f.suffix == ".cpp" else "include") / f.name
    out.write_text(text)

print("prepare: ok,", len(list((gen / "src").iterdir())), "sources")
