#pragma once
/* CoopNet's packets are packed structs copied straight from memory, and every server and
 * client so far has been little-endian. On the PS3 each number is swapped on its way out and
 * on its way in, so the bytes on the wire are what a PC sends. Field sizes per packet type,
 * in order, from mpacket.hpp (MPACKET_PROTOCOL_VERSION 4). */
#include <cstdint>
#include <cstring>
#include "mpacket.hpp"

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define CN_WIRE_SWAP 1
#else
#define CN_WIRE_SWAP 0
#endif

static_assert(sizeof(MPacketHeader) == 6, "MPacketHeader must be 6 bytes on the wire");
static_assert(sizeof(MPacketInfoData) == 24, "MPacketInfoData must match the PC layout (size_t hash = 8)");

static inline const uint8_t* cn_wire_fields(uint16_t type) {
    // 0-terminated lists of field sizes
    static const uint8_t none[] = {0};
    static const uint8_t joined[] = {8, 4, 0};
    static const uint8_t lobbyCreate[] = {2, 0};
    static const uint8_t lobbyCreated[] = {8, 8, 0};
    static const uint8_t u64x1[] = {8, 0};
    static const uint8_t u64x2[] = {8, 8, 0};
    static const uint8_t lobbyJoined[] = {8, 8, 8, 8, 4, 0};
    static const uint8_t listGot[] = {8, 8, 2, 2, 0};
    static const uint8_t byte1[] = {1, 0};
    static const uint8_t stunTurn[] = {1, 2, 0};
    static const uint8_t error[] = {2, 8, 0};
    static const uint8_t info[] = {8, 8, 8, 0};
    static const uint8_t loadBalance[] = {4, 0};
    switch (type) {
        case MPACKET_JOINED: return joined;
        case MPACKET_LOBBY_CREATE: return lobbyCreate;
        case MPACKET_LOBBY_CREATED: return lobbyCreated;
        case MPACKET_LOBBY_UPDATE: return u64x1;
        case MPACKET_LOBBY_JOIN: return u64x1;
        case MPACKET_LOBBY_JOINED: return lobbyJoined;
        case MPACKET_LOBBY_LEAVE: return u64x1;
        case MPACKET_LOBBY_LEFT: return u64x2;
        case MPACKET_LOBBY_LIST_GET: return none;
        case MPACKET_LOBBY_LIST_GOT: return listGot;
        case MPACKET_LOBBY_LIST_FINISH: return byte1;
        case MPACKET_PEER_SDP: return u64x2;
        case MPACKET_PEER_CANDIDATE: return u64x2;
        case MPACKET_PEER_CANDIDATE_DONE: return u64x2;
        case MPACKET_PEER_FAILED: return u64x2;
        case MPACKET_STUN_TURN: return stunTurn;
        case MPACKET_ERROR: return error;
        case MPACKET_KEEP_ALIVE: return byte1;
        case MPACKET_INFO: return info;
        case MPACKET_LOAD_BALANCE: return loadBalance;
        default: return none;
    }
}

static inline void cn_wire_swap(uint8_t* p, uint8_t size) {
    for (uint8_t i = 0; i < size / 2; i++) {
        uint8_t t = p[i];
        p[i] = p[size - 1 - i];
        p[size - 1 - i] = t;
    }
}

// Swap one packet's numbers in place: the data fields, then each string's length prefix.
// header holds native values; dataSize limits the fields (an old MPACKET_INFO is shorter).
static inline void cn_wire_body(uint8_t* packet, const MPacketHeader& header, bool incoming) {
    uint8_t* d = packet + sizeof(MPacketHeader);
    uint16_t left = header.dataSize;
    for (const uint8_t* f = cn_wire_fields(header.packetType); *f && left >= *f; left -= *f, d += *f++) {
        cn_wire_swap(d, *f);
    }
    uint8_t* s = packet + sizeof(MPacketHeader) + header.dataSize;
    uint8_t* end = s + header.stringSize;
    while (s + 2 <= end) {
        uint16_t len;
        if (incoming) cn_wire_swap(s, 2);
        std::memcpy(&len, s, 2);
        if (!incoming) cn_wire_swap(s, 2);
        s += 2 + len;
    }
}

static inline MPacketHeader cn_wire_header(const uint8_t* packet) {
    MPacketHeader h;
    std::memcpy(&h, packet, sizeof(h));
#if CN_WIRE_SWAP
    cn_wire_swap((uint8_t*)&h.packetType, 2);
    cn_wire_swap((uint8_t*)&h.dataSize, 2);
    cn_wire_swap((uint8_t*)&h.stringSize, 2);
#endif
    return h;
}

// Outgoing: the packet in data is native; leave it as a PC would have sent it.
static inline void cn_wire_out(uint8_t* packet) {
#if CN_WIRE_SWAP
    MPacketHeader h;
    std::memcpy(&h, packet, sizeof(h));
    cn_wire_body(packet, h, false);
    cn_wire_swap(packet + 0, 2);
    cn_wire_swap(packet + 2, 2);
    cn_wire_swap(packet + 4, 2);
#else
    (void)packet;
#endif
}

// Incoming: one whole packet as it came off the wire; make it native.
static inline void cn_wire_in(uint8_t* packet) {
#if CN_WIRE_SWAP
    MPacketHeader h = cn_wire_header(packet);
    std::memcpy(packet, &h, sizeof(h));
    cn_wire_body(packet, h, true);
#else
    (void)packet;
#endif
}
