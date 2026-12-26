#!/usr/bin/env python3
# PS3 edits to a coopdx checkout. Each must match exactly once, so an upstream change stops the build.
import os, sys, pathlib
root = pathlib.Path(sys.argv[1])

def edit(name, *pairs):
    p = root / name
    s = p.read_bytes().decode("utf-8")
    for old, new in pairs:
        assert s.count(old) == 1, (name, old[:60], s.count(old))
        s = s.replace(old, new)
    p.write_bytes(s.encode("utf-8"))

done = root / ".ps3-patched"
if done.exists(): sys.exit("already patched")

# The PS3 toolkit already defines the same short type names.
edit("include/PR/ultratypes.h",
     ("typedef signed char            s8;", "#ifdef TARGET_PS3\n#include <ppu-types.h>\n#else\ntypedef signed char            s8;"),
     ("typedef unsigned long long int u64;\n", "typedef unsigned long long int u64;\n#endif\n"),
     ("typedef volatile u8   vu8;", "#ifndef TARGET_PS3\ntypedef volatile u8   vu8;"),
     ("typedef double f64;\n", "typedef double f64;\n#endif\n"))

# Materials: the four command words and the flags are read both as numbers and piece by piece.
edit("src/pc/gfx/gfx_cc.h",
     ("            uint8_t use_alpha      : 1;\n", """#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            uint32_t               : 25;
            uint32_t world_geometry : 1;
            uint32_t light_map      : 1;
            uint32_t use_2cycle     : 1;
            uint32_t use_dither     : 1;
            uint32_t texture_edge   : 1;
            uint32_t use_fog        : 1;
            uint32_t use_alpha      : 1;
#else
            uint8_t use_alpha      : 1;
"""),
     ("            uint8_t world_geometry : 1;\n", "            uint8_t world_geometry : 1;\n#endif\n"),
     ("#pragma pack()\n", """#pragma pack()

// byte i of the command words, counted from the low end of each
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define CM_VALUE(i) ((i) ^ 3)
#else
#define CM_VALUE(i) (i)
#endif
"""))
edit("src/pc/gfx/gfx_cc.c", ("cm->all_values[i]", "cm->all_values[CM_VALUE(i)]"))
edit("src/pc/gfx/gfx_pc.c", ("cc->cm.all_values[i]", "cc->cm.all_values[CM_VALUE(i)]"))

# The ROM is big-endian, like the PS3.
p = root / "src/pc/rom_assets.c"
s = p.read_text()
assert s.count("BSWAP") == 7
p.write_text(s.replace("BSWAP", "BE_TO_HOST"))

# Two display list buffers of 64 MB each (a command is 16 bytes here) are half the console's
# memory. 8 MB each holds eight times the commands the original game had room for.
edit("src/game/memory.h", ("#define GFX_POOL_SIZE      0x400000", "#ifdef TARGET_PS3\n#define GFX_POOL_SIZE      0x40000\n#else\n#define GFX_POOL_SIZE      0x400000"),
     ("#define DEFAULT_POOL_SIZE ", "#endif\n#define DEFAULT_POOL_SIZE "))

# Folders and errors come from platform_ps3.c.
edit("src/pc/platform.c",
     ("#else\n\n#include <SDL2/SDL.h>\n", """#elif defined(TARGET_PS3)

void ps3_fatal(const char *msg);
static void sys_fatal_impl(const char *msg) { ps3_fatal(msg); }

#else

#include <SDL2/SDL.h>
"""))
edit("src/pc/loading.c", ("No rom detected, drag & drop Super Mario 64 (U) [!].z64 on to this screen",
     "No rom detected. Copy your own Super Mario 64 (U) [!].z64 to a USB drive, plug it in and start the game again"))

# The window, sound and controller of this port. SDL's are not built.
edit("src/pc/pc_main.c",
     ("#include <SDL2/SDL.h>\n", """#include <SDL2/SDL.h>
#ifdef TARGET_PS3
extern struct GfxWindowManagerAPI gfx_ps3;
extern struct GfxRenderingAPI gfx_rsx_api;
extern struct AudioAPI audio_ps3;
#endif
"""),
     ("    switch (backend) {\n        case GAPI_GL:\n", """#ifdef TARGET_PS3
    gWindowApi = &gfx_ps3;
    gRenderApi = &gfx_rsx_api;
    gAudioApi  = &audio_ps3;
    if (!gAudioApi->init()) { gAudioApi = &audio_null; }
    return;
#endif

    switch (backend) {
        case GAPI_GL:
"""))
edit("src/pc/controller/controller_entry_point.c",
     ("    &controller_sdl,\n    &controller_keyboard,\n", "#ifdef TARGET_PS3\n    &controller_ps3,\n#else\n    &controller_sdl,\n#endif\n    &controller_keyboard,\n"),
     ('#include "controller_sdl.h"\n', '#include "controller_sdl.h"\n#ifdef TARGET_PS3\nextern struct ControllerAPI controller_ps3;\n#endif\n'))

# Use the player's ROM where they put it, without a second copy. This toolchain has no
# std::filesystem, so the folder is walked with the game's own function.
edit("src/pc/rom_checker.cpp",
     ("#include <filesystem>\n", "#ifndef TARGET_PS3\n#include <filesystem>\n#endif\n#include <iomanip>\n"),
     ("namespace fs = std::filesystem;\n", "#ifndef TARGET_PS3\nnamespace fs = std::filesystem;\n#endif\n"),
     ("inline static void rename_tmp_folder() {\n", "inline static void rename_tmp_folder() {\n#ifndef TARGET_PS3\n"),
     ("        fs::rename(oldPath, newPath);\n    }\n", "        fs::rename(oldPath, newPath);\n    }\n#endif\n"),
     ("            // Copy the rom to the user path\n", "#ifdef TARGET_PS3\n            destPath = romPath;\n#else\n            // Copy the rom to the user path\n"),
     ("                );\n            }\n", "                );\n            }\n#endif\n"),
     ("inline static bool scan_path_for_rom(const char *dir) {\n", """#ifdef TARGET_PS3
static bool check_rom_file(void *found, const char *path) {
    if (path_ends_with(path, ".z64") && is_rom_valid(path)) { *(bool *) found = true; return false; }
    return true;
}
#endif

inline static bool scan_path_for_rom(const char *dir) {
#ifdef TARGET_PS3
    bool found = false;
    fs_sys_walk(dir, check_rom_file, &found, false);
    return found;
#else
"""),
     ("            if (is_rom_valid(path)) { return true; }\n        }\n    }\n    return false;\n", "            if (is_rom_valid(path)) { return true; }\n        }\n    }\n    return false;\n#endif\n"))

# DynOS files (mod models, levels, textures) are little-endian. Everything they hold is a plain
# number or a struct of bytes, so swapping numbers here covers every reader.
edit("data/dynos.cpp.h",
     ("class BinFile {\nprivate:\n", """#if IS_BIG_ENDIAN
template <typename T>
static inline void DynOS_SwapLE(T *aItems, s32 aCount) {
    if constexpr (std::is_arithmetic_v<T> && sizeof(T) > 1) {
        for (s32 i = 0; i != aCount; ++i) {
            u8 *b = (u8 *) &aItems[i];
            for (size_t j = 0; j != sizeof(T) / 2; ++j) { u8 t = b[j]; b[j] = b[sizeof(T) - 1 - j]; b[sizeof(T) - 1 - j] = t; }
        }
    } else {
        static_assert(alignof(T) == 1 || std::is_class_v<T> || std::is_union_v<T>);
    }
}
#else
template <typename T>
static inline void DynOS_SwapLE(T *, s32) {}
#endif

class BinFile {
private:
"""),
     ("            memcpy(&_Item, mData + mOffset, sizeof(T));\n", "            memcpy(&_Item, mData + mOffset, sizeof(T));\n            DynOS_SwapLE(&_Item, 1);\n"),
     ("            memcpy(aBuffer, mData + mOffset, aCount * sizeof(T));\n", "            memcpy(aBuffer, mData + mOffset, aCount * sizeof(T));\n            DynOS_SwapLE(aBuffer, aCount);\n"),
     ("            memcpy(mData + mOffset, &aItem, sizeof(T));\n", "            T _Item = aItem;\n            DynOS_SwapLE(&_Item, 1);\n            memcpy(mData + mOffset, &_Item, sizeof(T));\n"),
     ("            memcpy(mData + mOffset, aBuffer, aCount * sizeof(T));\n            mOffset += aCount * sizeof(T);\n",
      "            for (s32 i = 0; i != aCount; ++i) {\n                T _Item = aBuffer[i];\n                DynOS_SwapLE(&_Item, 1);\n                memcpy(mData + mOffset + i * sizeof(T), &_Item, sizeof(T));\n            }\n            mOffset += aCount * sizeof(T);\n"))
p = root / "data/dynos_bin_compress.cpp"
s = p.read_text()
for old, new, n in [
    ("DYNOS_BIN_COMPRESS_MAGIC = 0x4E4942534F4E5944llu;", "DYNOS_BIN_COMPRESS_MAGIC = DYNOS_LE64(0x4E4942534F4E5944llu);", 1),
    ("((u64 *) _Buffer)[1]", "DYNOS_LE64(((u64 *) _Buffer)[1])", 1),
    ("        fwrite(&sLengthUncompressed, sizeof(u64), 1, sFile) == 1,", "        [] { u64 _Length = DYNOS_LE64(sLengthUncompressed); return fwrite(&_Length, sizeof(u64), 1, sFile) == 1; }(),", 1),
    ("        f_read(&sLengthUncompressed, sizeof(u64), 1, sFile) == 1,", "        [] { u64 _Length = 0; bool _Ok = f_read(&_Length, sizeof(u64), 1, sFile) == 1; sLengthUncompressed = DYNOS_LE64(_Length); return _Ok; }(),", 1),
    ("#include <zlib.h>\n", "#include <zlib.h>\n\n#if IS_BIG_ENDIAN\n#define DYNOS_LE64(x) __builtin_bswap64(x)\n#else\n#define DYNOS_LE64(x) (x)\n#endif\n", 1)]:
    assert s.count(old) == n, (old, s.count(old))
    s = s.replace(old, new)
p.write_text(s)

# Network packets are PC memory, copied. On this machine every number has to be turned, which needs
# its size: the macros take it from the pointer's type. A length shorter than the type means the
# low bytes, as it does on a PC. Strings, byte arrays and structs go through as they are.
edit("src/pc/network/packets/packet.h",
     ("void packet_write(struct Packet* packet, void* data, u16 length);\n", """#if IS_BIG_ENDIAN
void packet_write_items(struct Packet* packet, const void* data, u32 itemSize, u16 length);
void packet_read_items(struct Packet* packet, void* data, u32 itemSize, u16 length);
void packet_swap_items(void* data, u32 itemSize, u32 length);
#define PACKET_CLASS(d) __builtin_classify_type(*(d))
#define PACKET_ITEM(d) (((PACKET_CLASS(d) >= 1 && PACKET_CLASS(d) <= 4) || PACKET_CLASS(d) == 8) ? sizeof(*(d)) : 1)
#define packet_write(p, d, length) packet_write_items((p), (d), PACKET_ITEM(d), (length))
#define packet_read(p, d, length) packet_read_items((p), (d), PACKET_ITEM(d), (length))
#else
void packet_write(struct Packet* packet, void* data, u16 length);
#endif
"""),
     ("void packet_read(struct Packet* packet, void* data, u16 length);\n", "#if !IS_BIG_ENDIAN\nvoid packet_read(struct Packet* packet, void* data, u16 length);\n#endif\n"))
edit("src/pc/network/packets/packet_read_write.c",
     ("void packet_write(struct Packet* packet, void* data, u16 length) {\n", """#if IS_BIG_ENDIAN
void packet_swap_items(void* data, u32 itemSize, u32 length) {
    for (u8* b = data; itemSize > 1 && length >= itemSize; b += itemSize, length -= itemSize) {
        for (u32 i = 0; i < itemSize / 2; i++) { u8 t = b[i]; b[i] = b[itemSize - 1 - i]; b[itemSize - 1 - i] = t; }
    }
}
void packet_write_items(struct Packet* packet, const void* data, u32 itemSize, u16 length) {
#else
void packet_write(struct Packet* packet, void* data, u16 length) {
#endif
"""),
     ("    memcpy(&packet->buffer[packet->cursor], data, length);\n", """#if IS_BIG_ENDIAN
    if (packet->cursor + length > PACKET_LENGTH) { return; }
    if (itemSize > 1 && length < itemSize) {
        for (u32 i = 0; i < length; i++) { packet->buffer[packet->cursor + i] = ((const u8*)data)[itemSize - 1 - i]; }
    } else {
        memcpy(&packet->buffer[packet->cursor], data, length);
        packet_swap_items(&packet->buffer[packet->cursor], itemSize, length);
    }
#else
    memcpy(&packet->buffer[packet->cursor], data, length);
#endif
"""),
     ("void packet_read(struct Packet* packet, void* data, u16 length) {\n", "#if IS_BIG_ENDIAN\nvoid packet_read_items(struct Packet* packet, void* data, u32 itemSize, u16 length) {\n#else\nvoid packet_read(struct Packet* packet, void* data, u16 length) {\n#endif\n"),
     ("    memcpy(data, &packet->buffer[cursor], length);\n", """#if IS_BIG_ENDIAN
    if (itemSize > 1 && length < itemSize) {
        for (u32 i = 0; i < length; i++) { ((u8*)data)[itemSize - 1 - i] = packet->buffer[cursor + i]; }
    } else {
        memcpy(data, &packet->buffer[cursor], length);
        packet_swap_items(data, itemSize, length);
    }
#else
    memcpy(data, &packet->buffer[cursor], length);
#endif
"""),
     ("    memcpy(&dstPacket->buffer[1], &dstPacket->seqId, 2);\n", "    u16 wireSeqId = LE_TO_HOST16(dstPacket->seqId);\n    memcpy(&dstPacket->buffer[1], &wireSeqId, 2);\n"),
     ("    return localHash == packetHash;\n", "    return localHash == LE_TO_HOST32(packetHash);\n"),
     ("    *seqId = packet->orderedSeqId;\n", "    *seqId = LE_TO_HOST16(packet->orderedSeqId);\n"))
edit("src/pc/network/network.c",
     ("    memcpy(&p->buffer[p->dataLength], &hash, sizeof(u32));\n", "    hash = LE_TO_HOST32(hash);\n    memcpy(&p->buffer[p->dataLength], &hash, sizeof(u32));\n"))
edit("src/pc/network/packets/packet_reliable.c",
     ("    memcpy(&seqId, &p->buffer[1], 2);\n", "    memcpy(&seqId, &p->buffer[1], 2);\n    seqId = LE_TO_HOST16(seqId);\n"))
edit("src/pc/network/packets/packet_mod_list.c", ("        packet_read(p, 0, 0);\n", "        packet_read(p, (u8*)NULL, 0);\n"))
for f in ("coin", "star", "item"):
    edit("src/pc/network/packets/packet_collect_%s.c" % f, ("packet_read(p, &pos, sizeof(f32) * 3);", "packet_read(p, &pos[0], sizeof(f32) * 3);"))
edit("src/pc/network/packets/packet_spawn_objects.c",
     ("packet_read(p, &data.rawData, sizeof(u32) * OBJECT_NUM_FIELDS);", "packet_read(p, &data.rawData[0], sizeof(u32) * OBJECT_NUM_FIELDS);"))
edit("src/pc/network/packets/packet_object.c",
     ("        packet_write(p, so->extraFields[i], so->extraFieldsSizeBytes[i]);\n", """#if IS_BIG_ENDIAN
        packet_write_items(p, so->extraFields[i], so->extraFieldsSizeBytes[i], so->extraFieldsSizeBytes[i]);
#else
        packet_write(p, so->extraFields[i], so->extraFieldsSizeBytes[i]);
#endif
"""),
     ("        packet_read(p, so->extraFields[i], so->extraFieldsSizeBytes[i]);\n", """#if IS_BIG_ENDIAN
        packet_read_items(p, so->extraFields[i], so->extraFieldsSizeBytes[i], so->extraFieldsSizeBytes[i]);
#else
        packet_read(p, so->extraFields[i], so->extraFieldsSizeBytes[i]);
#endif
"""))

# The player packet is one packed struct: list its fields from the definition itself.
import re
p = root / "src/pc/network/packets/packet_player.c"
s = p.read_text()
body = s[s.index("struct PacketPlayerData {"):s.index("#pragma pack()")]
swap = []
for t, n, a in re.findall(r"^\s+(\w+)\s+(\w+)(\[\w+\])?;$", body, re.M):
    assert t in ("u8", "u16", "s16", "u32", "s32", "f32", "Vec3s", "Vec3f"), t
    if t == "u8": continue
    size = {"6": 2, "s": 2, "f": 4, "2": 4}[t[-1]]
    swap.append("    packet_swap_items(&data->%s, %d, sizeof(data->%s));" % (n, size, n))
assert len(swap) == body.count(";") - 1 - len(re.findall(r"^\s+u8 ", body, re.M)), len(swap)
# A PS3 stops the program when a float is read or written at an address that is not a multiple of 4, and this
# struct is packed. The compiler gets that wrong for one of its floats, so they all go through bytes.
floats = re.findall(r"^\s+f32\s+(\w+);$", body, re.M)
for n in floats:
    s, k = re.subn(r"^(    data->%s\s*= )(.+);$" % n, r"    wire_put(&data->%s, \2);" % n, s, flags=re.M); assert k == 1, n
    s, k = re.subn(r"^(    .+= )data->%s;$" % n, r"\1wire_get(&data->%s);" % n, s, flags=re.M); assert k == 1, n
assert len(floats) == 8, floats
wire = """static f32 wire_get(const void* at) {
    const u8* b = at;
    union { u32 i; f32 f; } v = { .i = ((u32)b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3] };
    return v.f;
}
static void wire_put(void* at, f32 value) {
    u8* b = at;
    union { f32 f; u32 i; } v = { .f = value };
    b[0] = v.i >> 24; b[1] = v.i >> 16; b[2] = v.i >> 8; b[3] = v.i;
}
"""
func = "#pragma pack()\n\n#if IS_BIG_ENDIAN\nstatic void swap_packet_data(struct PacketPlayerData* data) {\n" + "\n".join(swap) + "\n}\n" + wire + "#else\n#define swap_packet_data(data)\n#define wire_get(at) (*(at))\n#define wire_put(at, value) (*(at) = (value))\n#endif\n"
for old, new in [("#pragma pack()\n", func),
                 ("    packet_write(&p, &data, sizeof(struct PacketPlayerData));\n", "    swap_packet_data(&data);\n    packet_write(&p, &data, sizeof(struct PacketPlayerData));\n"),
                 ("    packet_read(p, &data, sizeof(struct PacketPlayerData));\n", "    packet_read(p, &data, sizeof(struct PacketPlayerData));\n    swap_packet_data(&data);\n"),
                 ("*((u32*)(p->buffer + p->cursor + offsetof(struct PacketPlayerData, action))) == ACT_DEBUG_FREE_MOVE", "LE_TO_HOST32(*((u32*)(p->buffer + p->cursor + offsetof(struct PacketPlayerData, action)))) == ACT_DEBUG_FREE_MOVE")]:
    assert s.count(old) == 1, (old, s.count(old))
    s = s.replace(old, new)
p.write_text(s)

# Two 16-bit fields that share a 32-bit one sit the other way round here. Use the PC's order, so
# the shared number means the same on both ends of a connection.
edit("include/object_fields.h",
     ("rawData.asU16[index][subIndex]", "rawData.asU16[index][(subIndex) ^ IS_BIG_ENDIAN]"),
     ("rawData.asS16[index][subIndex]", "rawData.asS16[index][(subIndex) ^ IS_BIG_ENDIAN]"))

# The one other reader of those pictures (mods copying a texture), and a note of how full the draw
# buffer gets, since its size here is a guess to be checked.
edit("data/dynos_mgr_tex.cpp",
     ("u8 *DynOS_Tex_ConvertToRGBA32(const u8 *aData, u64 aLength, s32 aFormat, s32 aSize, const u8 *aPalette) {\n", """#ifdef TARGET_PS3
#include "packed_pixels.h"
#endif

u8 *DynOS_Tex_ConvertToRGBA32(const u8 *aData, u64 aLength, s32 aFormat, s32 aSize, const u8 *aPalette) {
#ifdef TARGET_PS3
    if (aData && aFormat == G_IM_FMT_RGBA && aSize == G_IM_SIZ_32b && aLength >= 131072) {
        u8 *_Buffer = New<u8>(aLength);
        if (unpack_pixels(_Buffer, aData, aLength)) { return _Buffer; }
        Delete(_Buffer);
    }
#endif
"""))
edit("src/game/game_init.c",
     ("void config_gfx_pool(void) {\n", """void config_gfx_pool(void) {
#ifdef TARGET_PS3
    if (gGfxPool && gDisplayListHead) {
        extern int printf(const char *, ...);
        static s32 sPeak = 0;
        s32 used = gDisplayListHead - gGfxPool->buffer;
        if (used > sPeak + sPeak / 4) { sPeak = used; printf("draw buffer: %d of %d\\n", used, GFX_POOL_SIZE); }
    }
#endif
"""))

# Menus are laid out for a 1080p window; at 720p the tallest (the rules screen) loses its buttons
# off the bottom. 0.75 is one of coopdx's own sizes. The Options menu can still pick another.
edit("src/pc/djui/djui_gfx.c",
     ("        gfx_get_dimensions(&windowWidth, &windowHeight);\n        return clamp(", """        gfx_get_dimensions(&windowWidth, &windowHeight);
#ifdef TARGET_PS3
        if (windowHeight <= 720) { return 0.75f; }
#endif
        return clamp("""))

# Lobbies, the way the coopdx team asks ports to do it (sm64coopdx issue 1513): public lobbies under
# the name the Android, iOS and VR ports share, private ones under the normal name.
edit("src/pc/network/coopnet/coopnet.c",
     ("bool ns_coopnet_query(QueryCallbackPtr callback, QueryFinishCallbackPtr finishCallback, const char* password) {\n", """static const char* lobby_game_name(const char* password) {
#ifdef TARGET_PS3
    if (!password || !password[0]) { return "sm64coop-android"; }
#endif
    return GAME_NAME;
}

bool ns_coopnet_query(QueryCallbackPtr callback, QueryFinishCallbackPtr finishCallback, const char* password) {
"""),
     ("coopnet_lobby_list_get(GAME_NAME, password)", "coopnet_lobby_list_get(lobby_game_name(password), password)"),
     ("coopnet_lobby_update(sLocalLobbyId, GAME_NAME,", "coopnet_lobby_update(sLocalLobbyId, lobby_game_name(gCoopNetPassword),"),
     ("coopnet_lobby_create(GAME_NAME,", "coopnet_lobby_create(lobby_game_name(gCoopNetPassword),"))

# Direct connections: IPv4 underneath, see ps3/compat/socket_v4.h.
edit("src/pc/network/socket/socket_linux.h",
     ("#include <netdb.h>\n", "#include <netdb.h>\n#ifdef TARGET_PS3\n#include <stdio.h>\n#include \"socket_v4.h\"\n#endif\n"))
edit("src/pc/network/socket/socket_linux.c",
     ("socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);", """
#ifdef TARGET_PS3
        socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#else
        socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
#endif"""),
     ("    // Set socket to dual-stack\n", """#ifdef TARGET_PS3
    // A PS3 socket holds 9 KB unless asked for more, and drops what comes on top. A player joining
    // with a big mod answers hundreds of packets at once. 512 KB is the most it allows.
    int received = 512 * 1024;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &received, sizeof(received)) < 0) {
        LOG_ERROR("setsockopt(SO_RCVBUF) failed with error %d", SOCKET_LAST_ERROR);
    }
#else
    // Set socket to dual-stack
"""),
     ("        return INVALID_SOCKET;\n    };\n", "        return INVALID_SOCKET;\n    };\n#endif\n"))
edit("src/pc/network/socket/socket.c",
     ("    int rc = bind(socket, (SOCKADDR *)&rxAddr, sizeof(rxAddr));\n", """#ifdef TARGET_PS3
    int rc = v4_bind(socket, &rxAddr);
#else
    int rc = bind(socket, (SOCKADDR *)&rxAddr, sizeof(rxAddr));
#endif
"""),
     ("    int rc = sendto(socket, (char*)buffer, bufferLength, 0, (struct sockaddr*)addr, addrSize);\n", """#ifdef TARGET_PS3
    (void) addrSize;
    int rc = v4_sendto(socket, buffer, bufferLength, addr);
#else
    int rc = sendto(socket, (char*)buffer, bufferLength, 0, (struct sockaddr*)addr, addrSize);
#endif
"""),
     ("    int rc = recvfrom(socket, (char*)buffer, bufferLength, 0, (struct sockaddr*)rxAddr, &rxAddrSize);\n", """#ifdef TARGET_PS3
    (void) rxAddrSize;
    int rc = v4_recvfrom(socket, buffer, bufferLength, rxAddr);
#else
    int rc = recvfrom(socket, (char*)buffer, bufferLength, 0, (struct sockaddr*)rxAddr, &rxAddrSize);
#endif
"""),
     ("static struct sockaddr_in6 sAddr[MAX_PLAYERS]", """#ifdef TARGET_PS3
#define inet_ntop(af, addr, out, size) v4_ntop(addr, out, size)
#endif
static struct sockaddr_in6 sAddr[MAX_PLAYERS]"""))
# Errors always reach the log.
edit("src/pc/debuglog.h",
     ("#define LOG_ERROR(...) (configDebugError ?", "#ifdef TARGET_PS3\n#define LOG_ERRORS true\n#else\n#define LOG_ERRORS configDebugError\n#endif\n#define LOG_ERROR(...) (LOG_ERRORS ?"))

# A console is always full screen and in step with the display.
edit("src/pc/djui/djui_panel_display.c",
     ("        djui_checkbox_create(body, DLANG(DISPLAY, FULLSCREEN),", "#ifndef TARGET_PS3\n        djui_checkbox_create(body, DLANG(DISPLAY, FULLSCREEN),"),
     ("        djui_checkbox_create(body, DLANG(DISPLAY, FORCE_4BY3),", "#endif\n        djui_checkbox_create(body, DLANG(DISPLAY, FORCE_4BY3),"),
     ("        djui_checkbox_create(body, DLANG(DISPLAY, VSYNC), &configWindow.vsync, djui_panel_display_apply);\n", "#ifndef TARGET_PS3\n        djui_checkbox_create(body, DLANG(DISPLAY, VSYNC), &configWindow.vsync, djui_panel_display_apply);\n#endif\n"))

# Frame rate: 30 or 60, picked with the pad. The PC's modes and its typed limit reach no further here.
edit("src/pc/djui/djui_panel_display.c",
     ("void djui_panel_display_create(struct DjuiBase* caller) {\n", """#ifdef TARGET_PS3
static u32 sFrameRateChoice = 1;

static void djui_panel_display_frame_rate_change(UNUSED struct DjuiBase* caller) {
    configFramerateMode = RRM_MANUAL;
    configFrameLimit = sFrameRateChoice ? 60 : 30;
    djui_base_set_enabled(&sInterpolationSelectionBox->base, configFrameLimit > 30);
}
#endif

void djui_panel_display_create(struct DjuiBase* caller) {
"""),
     ("        char* framerateModeChoices[3] = {", """#ifdef TARGET_PS3
        sFrameRateChoice = !(configFramerateMode == RRM_MANUAL && configFrameLimit < 60);
        char* frameRateChoices[2] = { "30", "60" };
        djui_selectionbox_create(body, DLANG(DISPLAY, FRAME_LIMIT), frameRateChoices, 2, &sFrameRateChoice, djui_panel_display_frame_rate_change);
#else
        char* framerateModeChoices[3] = {"""),
     ("            sFrameLimitInput = inputbox1;\n        }\n", "            sFrameLimitInput = inputbox1;\n        }\n#endif\n"))
# The display is always waited for, whatever an old settings file says.
edit("src/pc/pc_main.c",
     ("if (configWindow.vsync && displayRefreshRate <= refreshRate) {", """
#ifdef TARGET_PS3
        displayRefreshRate <= refreshRate
#else
        configWindow.vsync && displayRefreshRate <= refreshRate
#endif
    ) {""".replace("\n#ifdef", "if (\n#ifdef", 1)))

# Chat opens from the pad too: pressing the right stick, which nothing else uses.
edit("src/pc/configfile.c",
     ("defaultConfigKeyChat[MAX_BINDS]       = { 0x001C,     VK_INVALID, VK_INVALID }", "defaultConfigKeyChat[MAX_BINDS]       = { 0x001C,     0x1008,     VK_INVALID }"),
     ("configKeyChat[MAX_BINDS]             = { 0x001C,     VK_INVALID, VK_INVALID }", "configKeyChat[MAX_BINDS]             = { 0x001C,     0x1008,     VK_INVALID }"))

# Models and levels are scripts of words, and pack files hold them the way a PC keeps them in memory.
# The PS3 keeps its own scripts in that order too, and every reader picks its bytes from the low end
# of the word. So packs, mods and the built-in scripts are all read the same way.
edit("include/platform_info.h",
     ("#define DOUBLE_SIZE_ON_64_BIT", """// a value inside a model or level script, by the address it has on a PC
#if IS_64_BIT && IS_BIG_ENDIAN
#define CMD_FIELD(type, ptr) (*(type *) ((uintptr_t) (ptr) ^ (8 - sizeof(type))))
#else
#define CMD_FIELD(type, ptr) (*(type *) (ptr))
#endif

#define DOUBLE_SIZE_ON_64_BIT"""))
edit("include/command_macros_base.h", ("#if IS_BIG_ENDIAN\n#if IS_64_BIT\n", "#if IS_BIG_ENDIAN && !IS_64_BIT\n#if IS_64_BIT\n"))
edit("src/engine/geo_layout.h",
     ('#include "macros.h"\n', '#include "macros.h"\n#include "platform_info.h"\n'),
     ("    (gGeoLayoutCommand[CMD_PROCESS_OFFSET(offset)])\n", "    CMD_FIELD(u8, &gGeoLayoutCommand[CMD_PROCESS_OFFSET(offset)])\n"),
     *[("    (*(%s *) &gGeoLayoutCommand[CMD_PROCESS_OFFSET(offset)])\n" % t, "    CMD_FIELD(%s, &gGeoLayoutCommand[CMD_PROCESS_OFFSET(offset)])\n" % t) for t in ("s16", "s32", "u32")])
edit("src/engine/geo_layout.c",
     ("(cmdPos[1] << 15) / 180", "(CMD_FIELD(s16, &cmdPos[1]) << 15) / 180"),
     ("GeoLayoutJumpTable[gGeoLayoutCommand[0x00]]", "GeoLayoutJumpTable[cur_geo_cmd_u8(0x00)]"))
edit("src/engine/graph_node_manager.c",
     ('#include "graph_node.h"\n', '#include "graph_node.h"\n#include "platform_info.h"\n'),
     ("    ret = *(*src)++;\n", "    ret = CMD_FIELD(s16, *src);\n    (*src)++;\n"))

p = root / "src/engine/level_script.c"
s = p.read_text()
for old, new, n in [
    ("(*(type *) (CMD_PROCESS_OFFSET(offset) + (u8 *) sCurrentCmd))", "CMD_FIELD(type, CMD_PROCESS_OFFSET(offset) + (u8 *) sCurrentCmd)", 1),
    ("sCurrentCmd->size", "CMD_FIELD(u8, &sCurrentCmd->size)", 2),
    ("sCurrentCmd->type", "CMD_FIELD(u8, &sCurrentCmd->type)", 6),
    # Objects that a mod's level places with a behavior of the mod: each value is read as a whole word from where it
    # starts, which on a PC has it in the low end. Without this they are asked for in other stars and places, or never.
    ("    *param = CMD_GET(uintptr_t, offset);\n", """#if IS_64_BIT && IS_BIG_ENDIAN
    uintptr_t at = (uintptr_t) sCurrentCmd + CMD_PROCESS_OFFSET(offset);
    *param = *(uintptr_t *) (at & ~(uintptr_t) 7) >> (8 * (at & 7));
#else
    *param = CMD_GET(uintptr_t, offset);
#endif
""", 1),
    ('#include "level_script.h"\n', '#include "level_script.h"\n#include "platform_info.h"\n', 1)]:
    assert s.count(old) == n, (old, s.count(old))
    s = s.replace(old, new)
p.write_text(s)

edit("data/dynos_level.cpp",
     ("    memcpy(&value, (void *) ((uintptr_t) aCmd + _Offset), sizeof(value));\n", """#if IS_BIG_ENDIAN
    value = *(u64 *) (((uintptr_t) aCmd + _Offset) & ~7llu) >> (8 * (_Offset & 7));
#else
    memcpy(&value, (void *) ((uintptr_t) aCmd + _Offset), sizeof(value));
#endif
"""),
     ("u64 aCmdSize = aCmd->mSize;", "u64 aCmdSize = CMD_FIELD(u8, &aCmd->mSize);"),
     ("(_Cmd->mType & 0xFF)", "CMD_FIELD(u8, &_Cmd->mType)"))

# Building a pack from its source files: take each word by value, not by its first four bytes.
for name in ("geo", "lvl", "behavior"):
    edit("data/dynos_bin_%s.cpp" % name,
         ("DynOS_Pointer_Lua_Write(aFile, *(u32 *)_Head, aGfxData);", "DynOS_Pointer_Lua_Write(aFile, (u32) *_Head, aGfxData);"),
         ("aFile->Write<u32>(*((u32 *) _Head));", "aFile->Write<u32>((u32) *_Head);"))
edit("data/dynos_bin_pointer.cpp", ("u32 index = *((u32*)aPtr);", "u32 index = (u32) *((uintptr_t*)aPtr);"))

# Sounds and music from mods: the engine runs without a device of its own, and the PS3 audio thread mixes it in.
edit("src/pc/lua/utils/smlua_audio_utils.c",
     ("static bool sModAudioShuttingDown = false;\n", """static bool sModAudioShuttingDown = false;

#include <pthread.h>
static pthread_mutex_t sModMixMutex = PTHREAD_MUTEX_INITIALIZER;
static bool sModMixReady = false;

// Called from the audio thread: adds what mods are playing to a block of 48 kHz stereo.
void smlua_audio_custom_mix(float *out, u32 frames) {
    static float mix[512 * 2];
    if (!sModMixReady || frames > 512) { return; }
    pthread_mutex_lock(&sModMixMutex);
    ma_uint64 got = 0;
    if (sModMixReady && ma_engine_read_pcm_frames(&sModAudioEngine, mix, frames, &got) == MA_SUCCESS) {
        for (u32 i = 0; i < got * 2; i++) { out[i] += mix[i]; }
    }
    pthread_mutex_unlock(&sModMixMutex);
}
"""),
     ("    ma_result result = ma_engine_init(NULL, &sModAudioEngine);\n", """    ma_engine_config config = ma_engine_config_init();
    config.channels = 2;
    config.sampleRate = 48000;
    ma_result result = ma_engine_init(&config, &sModAudioEngine);
    pthread_mutex_lock(&sModMixMutex);
    sModMixReady = (result == MA_SUCCESS);
    pthread_mutex_unlock(&sModMixMutex);
"""),
     ("        ma_engine_uninit(&sModAudioEngine);\n", """        pthread_mutex_lock(&sModMixMutex);
        sModMixReady = false;
        pthread_mutex_unlock(&sModMixMutex);
        ma_engine_uninit(&sModAudioEngine);
"""))
# A thread waiting on a spin lock has to let the other one run.
edit("src/pc/utils/miniaudio.c", ("static MA_INLINE void ma_yield(void)\n{\n", "static MA_INLINE void ma_yield(void)\n{\n    usleep(20);\n"))

# Pictures in packs: a PC unpacks them all when the pack is turned on, which can take more memory than a
# PS3 has. Here they stay in the file and are unpacked when first drawn.
edit("data/dynos.cpp.h",
     # The file's size and its first bytes, enough for a name, five numbers and the start of a picture
     ("    static BinFile *OpenW(const char *aFilename) {\n", """    static BinFile *OpenHead(const char *aFilename) {
        FILE *f = f_open_r(aFilename);
        if (!f) { return NULL; }
        BinFile *_BinFile = (BinFile *) calloc(1, sizeof(BinFile));
        _BinFile->mFilename = strdup(aFilename);
        _BinFile->mReadOnly = true;
        _BinFile->mCapacity = 512;
        _BinFile->mData = (u8 *) calloc(512, 1);
        setvbuf(f, NULL, _IONBF, 0);
        f_read(_BinFile->mData, 1, 512, f);
        f_seek(f, 0, SEEK_END);
        _BinFile->mSize = f_tell(f);
        f_close(f);
        return _BinFile;
    }

    static BinFile *OpenW(const char *aFilename) {
"""),
     ("    bool mUploaded = false;\n};", """    bool mUploaded = false;
    const char *mFile = NULL; // where the picture is, when it was left in its file
    s32 mFileOffset = 0;
    s32 mFileSize = 0;
    bool mFileRaw = false;    // plain pixels, four bytes each
    bool Packed() const { return mRawData.Empty() && (mFile || !mPngData.Empty()); }
};"""))
edit("data/dynos_bin_tex.cpp",
     ("DataNode<TexData>* DynOS_Tex_Load(BinFile *aFile, GfxData *aGfxData) {\n", """static const char *DynOS_Tex_FileName(const char *aName) {
    static std::set<std::string> sFiles;
    return sFiles.insert(aName).first->c_str();
}

// Notes where a pack's picture is and how big it is, without reading it
static bool DynOS_Tex_LeaveInFile(BinFile *aFile, bool aPack, TexData *aData) {
    if (!aPack || !aFile->GetFilename()) { return false; }
    s32 _Start = aFile->Offset();
    s32 _Size = aFile->Read<s32>();
    s32 _Offset = aFile->Offset();
    u8 _Head[24] = { 0 };
    if (_Size < 32 || _Offset + _Size > aFile->Size()) { aFile->SetOffset(_Start); return false; }
    aFile->Read<u8>(_Head, sizeof(_Head));
    bool _Ps3 = !memcmp(_Head, "PS3T", 4);
    if (!_Ps3 && memcmp(_Head, "\\x89PNG\\r\\n\\x1a\\n", 8)) { aFile->SetOffset(_Start); return false; }
    aData->mFile = DynOS_Tex_FileName(aFile->GetFilename());
    aData->mFileOffset = _Offset;
    aData->mFileSize = _Size;
    aData->mRawWidth  = _Head[16] << 24 | _Head[17] << 16 | _Head[18] << 8 | _Head[19];
    aData->mRawHeight = _Head[20] << 24 | _Head[21] << 16 | _Head[22] << 8 | _Head[23];
    if (_Ps3) { tex_ps3_size(_Head, &aData->mRawWidth, &aData->mRawHeight); }
    aFile->SetOffset(_Offset + _Size);
    return true;
}

// The same for plain pixels, which a big pack made on a PC has: hundreds of MB of them
static bool DynOS_Tex_LeavePixelsInFile(BinFile *aFile, bool aPack, TexData *aData) {
    if (!aPack || !aFile->GetFilename() || aData->mRawFormat != G_IM_FMT_RGBA || aData->mRawSize != G_IM_SIZ_32b) { return false; }
    s32 _Width = aData->mRawWidth, _Height = aData->mRawHeight, _Start = aFile->Offset();
    s32 _Size = aFile->Read<s32>();
    s32 _Offset = aFile->Offset();
    if (_Width < 1 || _Height < 1 || _Width > 4096 || _Height > 4096 || _Size != _Width * _Height * 4 || _Size > aFile->Size() - _Offset) {
        aFile->SetOffset(_Start);
        return false;
    }
    aData->mFile = DynOS_Tex_FileName(aFile->GetFilename());
    aData->mFileOffset = _Offset;
    aData->mFileSize = _Size;
    aData->mFileRaw = true;
    aFile->SetOffset(_Offset + _Size);
    return true;
}

DataNode<TexData>* DynOS_Tex_Load(BinFile *aFile, GfxData *aGfxData) {
"""),
     # Loading a pack only notes where its pictures are, so the first bytes of each file will do: a big pack has 1 GB of them.
     ("DataNode<TexData>* DynOS_Tex_LoadFromBinary(const SysPath &aPackFolder,", """static DataNode<TexData>* DynOS_Tex_LoadHead(const SysPath &aFilename) {
    BinFile *_File = BinFile::OpenHead(aFilename.c_str());
    if (!_File) { return NULL; }
    DataNode<TexData>* _TexNode = New<DataNode<TexData>>();
    _TexNode->mData = New<TexData>();
    TexData *_Data = _TexNode->mData;
    u8 _Type = _File->Read<u8>();
    bool _Ok = false;
    if (_Type == DATA_TYPE_TEXTURE || _Type == DATA_TYPE_TEXTURE_RAW) { _TexNode->mName.Read(_File); }
    if (_Type == DATA_TYPE_TEXTURE) {
        _Ok = DynOS_Tex_LeaveInFile(_File, true, _Data);
    } else if (_Type == DATA_TYPE_TEXTURE_RAW) {
        _Data->mRawFormat = _File->Read<s32>();
        _Data->mRawSize   = _File->Read<s32>();
        _Data->mRawWidth  = _File->Read<s32>();
        _Data->mRawHeight = _File->Read<s32>();
        _Ok = DynOS_Tex_LeavePixelsInFile(_File, true, _Data);
    }
    BinFile::Close(_File);
    if (_Ok) { return _TexNode; }
    Delete<TexData>(_TexNode->mData);
    Delete<DataNode<TexData>>(_TexNode);
    return NULL;
}

DataNode<TexData>* DynOS_Tex_LoadFromBinary(const SysPath &aPackFolder,"""),
     ("    // Load data from binary file\n    DataNode<TexData>* _TexNode = NULL;\n    BinFile *_File = NULL;\n    if (is_mod_fs_file(aFilename.c_str())) {\n",
      """    if (aAddToPack && !is_mod_fs_file(aFilename.c_str())) {
        DataNode<TexData>* _Head = DynOS_Tex_LoadHead(aFilename);
        if (_Head) {
            if (!_Pack) { _Pack = DynOS_Pack_Add(aPackFolder); }
            DynOS_Pack_AddTex(_Pack, _Head);
            return _Head;
        }
    }

    // Load data from binary file
    DataNode<TexData>* _TexNode = NULL;
    BinFile *_File = NULL;
    if (is_mod_fs_file(aFilename.c_str())) {
"""),
     # A folder of PNGs: DynOS would write every picture as plain pixels, five times the size. A pack keeps its PNGs.
     ("_TexData, (_OverrideName != NULL));", "_TexData, _OverrideName != NULL && aAllowCustomTextures);"),
     ("        _TexNode->mData->mRawHeight = _File->Read<s32>();\n        _TexNode->mData->mRawData.Read(_File);\n",
      "        _TexNode->mData->mRawHeight = _File->Read<s32>();\n        if (!DynOS_Tex_LeavePixelsInFile(_File, true, _TexNode->mData)) { _TexNode->mData->mRawData.Read(_File); }\n"),
     ("            _Node->mData->mRawData   = _LoadedNode->mData->mRawData;\n", """            _Node->mData->mRawData   = _LoadedNode->mData->mRawData;
            _Node->mData->mFile       = _LoadedNode->mData->mFile;
            _Node->mData->mFileOffset = _LoadedNode->mData->mFileOffset;
            _Node->mData->mFileSize   = _LoadedNode->mData->mFileSize;
            _Node->mData->mFileRaw    = _LoadedNode->mData->mFileRaw;
"""),
     ("""        _Node->mData->mPngData.Read(aFile);
        if (!_Node->mData->mPngData.Empty()) {
            u8 *_RawData = stbi_load_from_memory(_Node->mData->mPngData.begin(), _Node->mData->mPngData.Count(), &_Node->mData->mRawWidth, &_Node->mData->mRawHeight, NULL, 4);
            _Node->mData->mRawFormat = G_IM_FMT_RGBA;
            _Node->mData->mRawSize   = G_IM_SIZ_32b;
            _Node->mData->mRawData   = Array<u8>(_RawData, _RawData + (_Node->mData->mRawWidth * _Node->mData->mRawHeight * 4));
            free(_RawData);
""", """        bool _InFile = DynOS_Tex_LeaveInFile(aFile, aGfxData->mModIndex == PACK_MOD_INDEX, _Node->mData);
        if (!_InFile) { _Node->mData->mPngData.Read(aFile); }
        if (_InFile || !_Node->mData->mPngData.Empty()) {
            _Node->mData->mRawFormat = G_IM_FMT_RGBA;
            _Node->mData->mRawSize   = G_IM_SIZ_32b;
            if (!_InFile) { stbi_info_from_memory(_Node->mData->mPngData.begin(), _Node->mData->mPngData.Count(), &_Node->mData->mRawWidth, &_Node->mData->mRawHeight, NULL); }
"""),
     ("        _TexNode->mData = New<TexData>();\n        _TexNode->mData->mPngData.Read(_File);\n", "        _TexNode->mData = New<TexData>();\n        if (!DynOS_Tex_LeaveInFile(_File, true, _TexNode->mData)) { _TexNode->mData->mPngData.Read(_File); }\n"),
     ('#include "dynos.cpp.h"\n', '#include "dynos.cpp.h"\n#include <set>\n#include <string>\n#include "tex_packs.h"\n'))
edit("data/dynos_mgr_tex.cpp",
     ("typedef struct GfxRenderingAPI GRAPI;\n", """#include "tex_packs.h"
extern "C" bool gfx_rsx_upload_ps3(const uint8_t *data, uint32_t size);
extern "C" bool gfx_rsx_texture_gone(uint32_t id);

// The pixels of a picture that is still packed; free() them after use. One that is in the PS3's own
// format goes straight to the graphics memory if aUpload is given, and then there are no pixels.
static u8 *DynOS_Tex_Unpack(TexData *aData, s32 *aWidth, s32 *aHeight, bool *aUpload = NULL) {
    const u8 *_Png = aData->mPngData.begin();
    s32 _Size = aData->mPngData.Count();
    u8 *_Read = NULL;
    if (aData->mFile) {
        FILE *_File = f_open_r(aData->mFile);
        _Size = aData->mFileSize;
        _Read = _File ? (u8 *) malloc(_Size) : NULL;
        bool _Ok = _Read && f_seek(_File, aData->mFileOffset, SEEK_SET) == 0 && f_read(_Read, 1, _Size, _File) == (size_t) _Size;
        if (_File) { f_close(_File); }
        if (!_Ok) { free(_Read); return NULL; }
        if (aData->mFileRaw) { *aWidth = aData->mRawWidth; *aHeight = aData->mRawHeight; return _Read; }
        _Png = _Read;
    }
    u8 *_Pixels = NULL;
    if (!tex_ps3_is(_Png, _Size)) { _Pixels = stbi_load_from_memory(_Png, _Size, aWidth, aHeight, NULL, 4); }
    else if (!aUpload) { _Pixels = tex_ps3_pixels(_Png, aWidth, aHeight); }
    else { gfx_rsx_upload_ps3(_Png, _Size); *aUpload = true; }
    free(_Read);
    return _Pixels;
}

// For callers that need the pixels themselves
static void DynOS_Tex_KeepPixels(TexData *aData) {
    if (!aData->Packed()) { return; }
    s32 _Width = 0, _Height = 0;
    u8 *_Pixels = DynOS_Tex_Unpack(aData, &_Width, &_Height);
    if (!_Pixels) { return; }
    aData->mRawWidth  = _Width;
    aData->mRawHeight = _Height;
    aData->mRawFormat = G_IM_FMT_RGBA;
    aData->mRawSize   = G_IM_SIZ_32b;
    aData->mRawData   = Array<u8>(_Pixels, _Pixels + (_Width * _Height * 4));
    free(_Pixels);
}

typedef struct GfxRenderingAPI GRAPI;
"""),
     ("    aGfxRApi->upload_texture(aNode->mData->mRawData.begin(), aNode->mData->mRawWidth, aNode->mData->mRawHeight);\n", """    if (aNode->mData->Packed()) {
        s32 _Width = 0, _Height = 0;
        bool _Uploaded = false;
        u8 *_Pixels = DynOS_Tex_Unpack(aNode->mData, &_Width, &_Height, &_Uploaded);
        if (_Uploaded) {
            // the graphics chip reads it as it is
        } else if (_Pixels) {
            while (_Width > 1024 || _Height > 1024) { halve_pixels(_Pixels, &_Width, &_Height); }
            aGfxRApi->upload_texture(_Pixels, _Width, _Height);
            free(_Pixels);
        } else {
            PrintError("Could not unpack texture %s", aNode->mName.begin());
        }
        aNode->mData->mUploaded = true;
        return;
    }
    aGfxRApi->upload_texture(aNode->mData->mRawData.begin(), aNode->mData->mRawWidth, aNode->mData->mRawHeight);
"""),
     ("            if (!aNode->mData->mUploaded) {\n", "            if (!aNode->mData->mUploaded || gfx_rsx_texture_gone((*_Node)->texture_id)) {\n"),
     ("                auto& _Data = _Node->mData;\n                CONVERT_TEXINFO(aTexName);\n                return true;\n            }\n        }\n        return false;\n",
      "                auto& _Data = _Node->mData;\n                DynOS_Tex_KeepPixels(_Data);\n                CONVERT_TEXINFO(aTexName);\n                return true;\n            }\n        }\n        return false;\n"),
     ("        auto& _Data = node->mData;\n", "        auto& _Data = node->mData;\n        DynOS_Tex_KeepPixels(_Data);\n"))

# A pack that does not fit loads as far as it can, and says so.
edit("data/dynos_mgr_pack.cpp",
     ("        s32 length = strlen(_PackEnt->d_name);\n", """        s32 length = strlen(_PackEnt->d_name);

        struct stat _Stat;
        u32 _FileSize = stat(_FileName.c_str(), &_Stat) == 0 ? (u32) _Stat.st_size : 0;
        if (_FileSize > 0) { _FileName = tex_pack_file(aPack->mPath.c_str(), _PackEnt->d_name, _FileSize); }
        if (stat(_FileName.c_str(), &_Stat) == 0) { _FileSize = (u32) _Stat.st_size; }
        if (ps3_free_memory() < 24 * 1024 * 1024 + _FileSize * 2) {
            printf("pack: stopped at %s, %u MB free\\n", _PackEnt->d_name, ps3_free_memory() >> 20);
            ps3_notice("This pack is too big for the PS3's memory.\\nPart of it was left out.");
            break;
        }
"""),
     ("static void ScanPackBins(struct PackData* aPack) {\n", """#include <sys/stat.h>
extern "C" {
u32 ps3_free_memory(void);
void ps3_notice(const char *message);
}
#include "tex_packs.h"

static void ScanPackBins(struct PackData* aPack) {
    tex_pack_settle(aPack->mPath.c_str());
"""))

# Packs with pictures ask to be prepared for the PS3: see game/ps3/tex_packs_menu.c
edit("data/dynos_c.cpp",
     ("void dynos_pack_set_enabled(s32 index, bool value) {\n", """const char* dynos_pack_get_path(s32 index) {
    PackData* _Pack = DynOS_Pack_GetFromIndex(index);
    return _Pack ? _Pack->mPath.c_str() : "";
}

void dynos_pack_set_enabled(s32 index, bool value) {
"""))
edit("data/dynos.c.h",
     ("void dynos_pack_set_enabled(s32 index, bool value);\n", "void dynos_pack_set_enabled(s32 index, bool value);\nconst char* dynos_pack_get_path(s32 index);\n"))
edit("src/pc/djui/djui_panel_dynos.c",
     ('#include "djui.h"\n', '#include "djui.h"\n#include "tex_packs_menu.h"\n#include "add_files.h"\n'),
     ("static void djui_panel_dynos_apply(struct DjuiBase* caller) {\n", """static void djui_panel_dynos_apply(struct DjuiBase* caller) {
    s32 pack = caller->tag;
    if (caller->bTag && tex_packs_ask(caller, pack)) {
        // not on yet: that is up to the answer
        struct DjuiCheckbox* checkbox = (struct DjuiCheckbox*) caller;
        caller->bTag = false;
        djui_base_set_visible(&checkbox->rectValue->base, false);
        return;
    }
"""),
     ("void djui_panel_dynos_create(struct DjuiBase* caller) {\n    gDjuiInPlayerMenu = true;\n", """// Shows which packs are on, if the menu is there
void djui_panel_dynos_show_packs(void) {
    if (sDynosLayout == NULL) { return; }
    for (struct DjuiBaseChild* child = sDynosLayout->base.child; child != NULL; child = child->next) {
        struct DjuiCheckbox* checkbox = (struct DjuiCheckbox*) child->base;
        if (checkbox->value != &checkbox->base.bTag) { continue; }
        checkbox->base.bTag = dynos_pack_get_enabled(checkbox->base.tag);
        djui_base_set_visible(&checkbox->rectValue->base, checkbox->base.bTag);
    }
}

void djui_panel_dynos_create(struct DjuiBase* caller) {
    ps3_ask_free_disk();
    gDjuiInPlayerMenu = true;
"""),
     ("    gDjuiInPlayerMenu = false;\n", "    gDjuiInPlayerMenu = false;\n    sDynosLayout = NULL;\n"),
     ("            struct DjuiRect* rect1 = djui_rect_container_create(body, 45);\n", """            struct DjuiButton* prepare = djui_button_create(body, DLANG(PS3, PREPARE_PACKS), DJUI_BUTTON_STYLE_NORMAL, tex_packs_menu_prepare);
            djui_base_set_size(&prepare->base, 1.0f, 45);
            struct DjuiRect* rect1 = djui_rect_container_create(body, 45);
"""),
     ("djui_button_create(body, DLANG(DYNOS, OPEN_DYNOS_FOLDER), DJUI_BUTTON_STYLE_NORMAL, djui_panel_dynos_open_folder);", "djui_button_create(body, DLANG(PS3, ADD_PACKS), DJUI_BUTTON_STYLE_NORMAL, add_files_menu_packs);"),
     ("static void djui_panel_dynos_open_folder(UNUSED struct DjuiBase* caller) {\n    open_folder(fs_get_write_path(\"/dynos\"));\n}\n", ""))
edit("src/pc/djui/djui_panel_host_mods.c",
     ('#include "djui.h"\n', '#include "djui.h"\n#include "add_files.h"\n#include "kept_mods.h"\n'),
     ("""                struct DjuiButton* button1 = djui_button_left_create(&rect2->base, DLANG(HOST_MODS, BROWSE_MODS), DJUI_BUTTON_STYLE_NORMAL, djui_mod_website_open);
                struct DjuiButton* button2 = djui_button_right_create(&rect2->base, DLANG(HOST_MODS, OPEN_MOD_FOLDER), DJUI_BUTTON_STYLE_NORMAL, djui_mod_folder_open);
                djui_base_set_size(&button1->base, 0.485f, 45);
                djui_base_set_size(&button2->base, 0.485f, 45);
""", """                struct DjuiButton* button1 = djui_button_left_create(&rect2->base, DLANG(PS3, ADD_MODS), DJUI_BUTTON_STYLE_NORMAL, add_files_menu_mods);
                struct DjuiButton* button2 = djui_button_right_create(&rect2->base, DLANG(PS3, REMOVE_MODS), DJUI_BUTTON_STYLE_NORMAL, kept_mods_menu);
                djui_base_set_size(&button1->base, 0.485f, 45);
                djui_base_set_size(&button2->base, 0.485f, 45);
"""),
     ('static void djui_mod_website_open(UNUSED struct DjuiBase* caller) {\n    open_url("https://mods.sm64coopdx.com/mods/");\n}\n\nstatic void djui_mod_folder_open(UNUSED struct DjuiBase* caller) {\n    open_folder(fs_get_write_path("/mods"));\n}\n\n', ""))

# A texture may have lost its memory to another one since it was loaded
edit("src/pc/gfx/gfx_pc.c",
     ("static bool gfx_texture_cache_lookup(int tile,", "bool gfx_rsx_texture_gone(uint32_t id);\nstatic bool gfx_texture_cache_lookup(int tile,"),
     ("            *n = *node;\n            return true;\n", "            *n = *node;\n            return !gfx_rsx_texture_gone((*node)->texture_id);\n"))

# A menu that reopens itself forgets which button was selected, and the hand stays where the old one was.
# A mouse gets out of that, a controller cannot, so fall back to the menu's first button.
edit("src/pc/djui/djui_panel.c",
     ("    if (sPanelList->temporary) { sPanelList = sPanelList->parent; }\n", "    while (sPanelList->temporary && sPanelList->parent) { sPanelList = sPanelList->parent; }\n"),
     ("        activeBase->y.value = 0;\n        djui_cursor_input_controlled_center(sPanelList->defaultElementBase);\n", """        activeBase->y.value = 0;
        if (sPanelList->defaultElementBase == NULL) {
            sPanelList->defaultElementBase = djui_panel_first_interactable();
        }
        djui_cursor_input_controlled_center(sPanelList->defaultElementBase);
"""),
     ("struct DjuiPanel* djui_panel_add(struct DjuiBase* caller,", """struct DjuiBase* djui_panel_first_interactable(void) {
    return sPanelList ? djui_panel_find_first_interactable(sPanelList->base->child) : NULL;
}

struct DjuiPanel* djui_panel_add(struct DjuiBase* caller,"""))
edit("src/pc/djui/djui_panel.h",
     ("bool djui_panel_is_active(void);\n", "bool djui_panel_is_active(void);\nstruct DjuiBase* djui_panel_first_interactable(void);\n"))
edit("src/pc/djui/djui_cursor.c",
     ("    djui_cursor_move_check(xDir, yDir, &pick, &gDjuiRoot->base);\n", """    djui_cursor_move_check(xDir, yDir, &pick, &gDjuiRoot->base);
    if (pick == NULL && sMouseCursor && !sMouseCursor->base.visible) { pick = djui_panel_first_interactable(); }
"""),
     ("static f32 djui_cursor_base_distance(", """// The button under the hand is going away
void djui_cursor_forget(struct DjuiBase* base) {
    if (sInputControlledBase == base) { sInputControlledBase = NULL; }
}

static f32 djui_cursor_base_distance("""))
edit("src/pc/djui/djui_cursor.h",
     ("void djui_cursor_set_visible(bool visible);\n", "void djui_cursor_set_visible(bool visible);\nvoid djui_cursor_forget(struct DjuiBase* base);\n"))
edit("src/pc/djui/djui_base.c",
     ("void djui_base_destroy(struct DjuiBase* base) {\n", "void djui_base_destroy(struct DjuiBase* base) {\n    djui_cursor_forget(base);\n"))

# Ordinary points and triangles take a shorter path: see game/ps3/gfx_quick.h
edit("src/pc/gfx/gfx_pc.c",
     ("static void OPTIMIZE_O3 gfx_sp_vertex(size_t n_vertices, size_t dest_index, const Vtx *vertices, bool luaVertexColor) {\n    if (!vertices) { return; }\n",
      '#include "gfx_quick.h"\n#include "gfx_gpu.h"\n\nstatic void OPTIMIZE_O3 gfx_sp_vertex(size_t n_vertices, size_t dest_index, const Vtx *vertices, bool luaVertexColor) {\n    if (!vertices) { return; }\n    if (gfx_gpu_vertex(n_vertices, dest_index, vertices, luaVertexColor)) { return; }\n    if (gfx_quick_vertex(n_vertices, dest_index, vertices, luaVertexColor)) { return; }\n'),
     ("    bool z_is_from_0_to_1 = gfx_rapi->z_is_from_0_to_1();\n", "    gfx_quick_remember(comb, num_inputs, used_textures);\n    if (sGpu.setup_only) { return; }\n    if (gfx_gpu_pending()) { gfx_flush(); }\n\n    bool z_is_from_0_to_1 = gfx_rapi->z_is_from_0_to_1();\n"),
     ("    rsp.geometry_mode = geometry_mode_saved;\n    rdp.viewport = viewport_saved;\n", "    gfx_quick_forget();\n    rsp.geometry_mode = geometry_mode_saved;\n    rdp.viewport = viewport_saved;\n"),
     ("        uint32_t opcode = cmd->words.w0 >> 24;\n\n        switch (opcode) {\n            // RSP commands:\n", "        if (sGpuFast) { cmd = gfx_gpu_triangles(cmd); }\n        uint32_t opcode = cmd->words.w0 >> 24;\n        if (!gfx_quick_keeps(opcode)) { gfx_quick_forget(); }\n        if (!gfx_gpu_keeps(opcode)) { sGpu.dirty = true; }\n\n        switch (opcode) {\n            // RSP commands:\n"),
     ("            case (uint8_t)G_TRI1:\n#ifdef F3DEX_GBI_2\n                gfx_sp_tri1(", "            case (uint8_t)G_TRI1:\n#ifdef F3DEX_GBI_2\n                gfx_any_tri1("),
     ("            case (uint8_t)G_TRI2:\n                gfx_sp_tri1(C0(16, 8) / 2, C0(8, 8) / 2, C0(0, 8) / 2);\n                gfx_sp_tri1(",
      "            case (uint8_t)G_TRI2:\n                gfx_any_tri1(C0(16, 8) / 2, C0(8, 8) / 2, C0(0, 8) / 2);\n                gfx_any_tri1("),
     ("    sHasInverseCameraMatrix = false;\n\n    //puts", "    sHasInverseCameraMatrix = false;\n    gfx_gpu_begin();\n\n    //puts"),
     ("static void gfx_flush(void) {\n", "static void gfx_gpu_flush(void);\nstatic void gfx_flush(void) {\n    gfx_gpu_flush();\n"),
     ("    gfx_sp_tri1(vtx1_idx, vtx2_idx, vtx3_idx);\n    return;\n", "    gfx_any_tri1(vtx1_idx, vtx2_idx, vtx3_idx);\n    return;\n"),
     ("    if (v1->clip_rej & v2->clip_rej & v3->clip_rej) {\n        // The whole", "    if (!sGpu.setup_only && (v1->clip_rej & v2->clip_rej & v3->clip_rej)) {\n        // The whole"),
     ("    if ((rsp.geometry_mode & G_CULL_BOTH) != 0) {\n        float dx1", "    if (!sGpu.setup_only && (rsp.geometry_mode & G_CULL_BOTH) != 0) {\n        float dx1"))

# Numbers in files that mods write have the byte order of a PC, so a mod reads the same bytes everywhere.
edit("src/pc/mods/mod_fs.cpp",
     ("template <typename T>\nstatic T mod_fs_file_read_data(", "template <typename T>\nstatic T mod_fs_pc_order(T value) {\n    unsigned char *b = (unsigned char *) &value;\n    for (size_t i = 0; i < sizeof(T) / 2; i++) { unsigned char t = b[i]; b[i] = b[sizeof(T) - 1 - i]; b[sizeof(T) - 1 - i] = t; }\n    return value;\n}\n\ntemplate <typename T>\nstatic T mod_fs_file_read_data("),
     ("    memcpy(&value, file->data.bin + file->offset, sizeof(T));\n    file->offset += sizeof(T);\n    return value;\n", "    memcpy(&value, file->data.bin + file->offset, sizeof(T));\n    file->offset += sizeof(T);\n    return mod_fs_pc_order(value);\n"),
     ("        memcpy(file->data.bin + file->offset, &value, sizeof(T));\n", "        value = mod_fs_pc_order(value);\n        memcpy(file->data.bin + file->offset, &value, sizeof(T));\n"))

# The ROM can come from a USB drive the first time
edit("src/pc/rom_checker.cpp",
     ("    scan_path_for_rom(sys_exe_path_dir());\n", """    if (scan_path_for_rom(sys_exe_path_dir())) { return true; }
    for (int i = 0; i < 16 && !gRomIsValid; i++) {
        std::string dir = "/dev_usb00" + std::to_string(i / 2) + (i % 2 ? "" : "/coopdx");
        if (fs_sys_dir_exists(dir.c_str()) && scan_path_for_rom(dir.c_str())) { ps3_keep_rom(gRomFilename, SYS_MAX_PATH); }
    }
"""),
     ("inline static void rename_tmp_folder() {\n", 'extern "C" void ps3_keep_rom(char *name, int room);\n\ninline static void rename_tmp_folder() {\n'))

# Mods open every sound they might ever play, and an open ogg takes about 185 KB: a pack with 460 voice
# clips needs 86 MB. Here only the latest few stay open. The rest keep their file and settings, and are
# opened again when played. When memory gets short, their files are not kept either: the lobbies with a
# dozen characters have 40 MB of them.
edit("src/pc/lua/utils/smlua_audio_utils.h",
     ("    bool loaded;\n    bool alive;\n", """    bool loaded;
    bool alive;

    // while it is closed: how to go on once it is opened again
    bool open;
    bool onDisk; // its file can be read again, so it does not have to stay in memory
    bool looping_;
    bool seeking;
    bool ended;
    f32 volume_;
    f32 pitch;
    u32 lastUse;
    u64 cursor;
    u64 seekTo;
    u64 loopBegin;
    u64 loopEnd;
"""))
edit("src/pc/lua/utils/smlua_audio_utils.c",
     ("static struct ModAudio* find_mod_audio(const char *filepath) {\n", """#define MOD_AUDIO_MOST_OPEN 16
#define MOD_AUDIO_KEEP (4 * 1024 * 1024)
void smlua_audio_trim(u32 most);
static u32 sModAudioOpen = 0;
static u32 sModAudioUse = 0;

static bool audio_read(struct ModAudio *audio) {
    FILE *f = f_open_r(audio->filepath);
    if (!f) { return false; }
    audio->buffer = malloc(audio->bufferSize);
    if (audio->buffer && f_read(audio->buffer, 1, audio->bufferSize, f) < audio->bufferSize) {
        free(audio->buffer);
        audio->buffer = NULL;
    }
    f_close(f);
    f_delete(f);
    return audio->buffer != NULL;
}

static void audio_close(struct ModAudio *audio) {
    pthread_mutex_lock(&sModMixMutex);
    ma_uint64 cursor = 0, begin = 0, end = 0;
    ma_data_source_get_cursor_in_pcm_frames(&audio->decoder, &cursor);
    ma_data_source_get_loop_point_in_pcm_frames(&audio->decoder, &begin, &end);
    ma_uint64 seek = audio->sound.seekTarget; // all bits set: none
    audio->cursor = cursor;
    audio->loopBegin = begin;
    audio->loopEnd = end;
    audio->seeking = (seek != ~(ma_uint64) 0);
    audio->seekTo = audio->seeking ? seek : 0;
    audio->ended = ma_sound_at_end(&audio->sound);
    audio->looping_ = ma_sound_is_looping(&audio->sound);
    audio->volume_ = ma_sound_get_volume(&audio->sound);
    audio->pitch = ma_sound_get_pitch(&audio->sound);
    ma_sound_uninit(&audio->sound);
    ma_decoder_uninit(&audio->decoder);
    audio->open = false;
    sModAudioOpen--;
    if (audio->onDisk && audio->isStream && audio->bufferSize > 96 * 1024) {
        free(audio->buffer);
        audio->buffer = NULL;
    }
    pthread_mutex_unlock(&sModMixMutex);
}

// Closes what was not used for longest, apart from what is playing
static void audio_close_unused(struct ModAudio *keep) {
    while (sModAudioOpen > MOD_AUDIO_MOST_OPEN) {
        struct ModAudio *oldest = NULL;
        for (struct DynamicPoolNode *node = sModAudioPool->tail; node; node = node->prev) {
            struct ModAudio *audio = node->ptr;
            if (audio == keep || !audio->loaded || !audio->open || ma_sound_is_playing(&audio->sound)) { continue; }
            if (!oldest || (s32) (audio->lastUse - oldest->lastUse) < 0) { oldest = audio; }
        }
        if (!oldest) { return; }
        audio_close(oldest);
    }
}

static bool audio_open(struct ModAudio *audio) {
    audio->lastUse = ++sModAudioUse;
    if (audio->open) { return true; }
    if (!audio->buffer && !audio_read(audio)) { return false; }
    if (ma_decoder_init_memory(audio->buffer, audio->bufferSize, NULL, &audio->decoder) != MA_SUCCESS) { return false; }
    if (audio->isStream) {
        ma_decoder_seek_to_pcm_frame(&audio->decoder, audio->cursor);
        ma_data_source_set_loop_point_in_pcm_frames(&audio->decoder, audio->loopBegin, audio->loopEnd);
    }
    if (ma_sound_init_from_data_source(&sModAudioEngine, &audio->decoder, audio->isStream ? MA_SOUND_STREAM_FLAGS : MA_SOUND_SAMPLE_FLAGS, NULL, &audio->sound) != MA_SUCCESS) {
        ma_decoder_uninit(&audio->decoder);
        return false;
    }
    if (audio->isStream) {
        ma_sound_set_looping(&audio->sound, audio->looping_);
        ma_sound_set_pitch(&audio->sound, audio->pitch);
        if (audio->seeking) { ma_sound_seek_to_pcm_frame(&audio->sound, audio->seekTo); }
        audio->sound.atEnd = audio->ended; // started again, it begins at 0
    }
    ma_sound_set_volume(&audio->sound, audio->volume_);
    audio->open = true;
    sModAudioOpen++;
    audio_close_unused(audio);
    return true;
}

void smlua_audio_memory(u32 *files, u32 *open) {
    *files = 0;
    *open = sModAudioOpen;
    if (!sModAudioPool) { return; }
    for (struct DynamicPoolNode *node = sModAudioPool->tail; node; node = node->prev) {
        struct ModAudio *audio = node->ptr;
        if (audio->buffer) { *files += audio->bufferSize; }
    }
}

static void audio_set_volume(struct ModAudio *audio, f32 volume) {
    if (audio->open) { ma_sound_set_volume(&audio->sound, volume); } else { audio->volume_ = volume; }
}

// What is left of a sound that is destroyed
static void audio_uninit(struct ModAudio *audio) {
    if (!audio->open) { return; }
    ma_sound_uninit(&audio->sound);
    ma_decoder_uninit(&audio->decoder);
    audio->open = false;
    sModAudioOpen--;
}

static struct ModAudio* find_mod_audio(const char *filepath) {
"""),
     ("    audio->loaded = true;\n    audio->alive = true;\n    return audio;\n", """    audio->loaded = true;
    audio->alive = true;
    audio->open = true;
    audio->lastUse = ++sModAudioUse;
    sModAudioOpen++;
    audio->onDisk = !is_mod_fs_file(filepath);
    if (audio->onDisk && isStream && size > 96 * 1024) { audio_close(audio); }
    audio_close_unused(audio);
    extern u32 ps3_system_memory(void);
    static u32 loads = 0;
    if (!(++loads % 16) && ps3_system_memory() < 64 * 1024 * 1024) { smlua_audio_trim(MOD_AUDIO_KEEP); }
    return audio;
"""),
     ("struct ModAudio* audio_sample_load(const char* filename) {\n", """// Gives back the files of closed sounds, those not used for longest first, until no more than this many bytes
// are left. A copy of a sound that is still playing reads the same file.
void smlua_audio_trim(u32 most) {
    if (!sModAudioPool) { return; }
    audio_sample_destroy_pending_copies();
    pthread_mutex_lock(&sSampleCopyMutex);
    while (true) {
        u32 kept = 0;
        struct ModAudio *oldest = NULL;
        for (struct DynamicPoolNode *node = sModAudioPool->tail; node; node = node->prev) {
            struct ModAudio *audio = node->ptr;
            if (!audio->loaded || audio->open || !audio->onDisk || !audio->buffer || audio->sampleCopiesTail) { continue; }
            kept += audio->bufferSize;
            if (!oldest || (s32) (audio->lastUse - oldest->lastUse) < 0) { oldest = audio; }
        }
        if (kept <= most || !oldest) { break; }
        free(oldest->buffer);
        oldest->buffer = NULL;
    }
    pthread_mutex_unlock(&sSampleCopyMutex);
}

struct ModAudio* audio_sample_load(const char* filename) {
"""),
     ("""    audio->alive = false;
    ma_sound_uninit(&audio->sound);
    ma_decoder_uninit(&audio->decoder);
""", "    audio->alive = false;\n    audio_uninit(audio);\n"),
     ("""    if (!audio_sanity_check(audio, true, "play")) { return; }
""", """    if (!audio_sanity_check(audio, true, "play") || !audio_open(audio)) { return; }
"""),
     ("""    if (!audio_sanity_check(audio, true, "pause")) { return; }
""", """    if (!audio_sanity_check(audio, true, "pause") || !audio->open) { return; }
"""),
     ("""    if (!audio_sanity_check(audio, true, "stop")) { return; }
""", """    if (!audio_sanity_check(audio, true, "stop")) { return; }
    if (!audio->open) { audio->seeking = true; audio->seekTo = 0; return; }
"""),
     ("    u64 cursor; ma_data_source_get_cursor_in_pcm_frames(&audio->decoder, &cursor);\n",
      "    u64 cursor = audio->cursor;\n    if (audio->open) { ma_data_source_get_cursor_in_pcm_frames(&audio->decoder, &cursor); }\n"),
     ("""    if (!audio_sanity_check(audio, true, "set stream position for")) { return; }
""", """    if (!audio_sanity_check(audio, true, "set stream position for") || !audio_open(audio)) { return; }
"""),
     ("    return ma_sound_is_looping(&audio->sound);\n", "    return audio->open ? ma_sound_is_looping(&audio->sound) : audio->looping_;\n"),
     ("    ma_sound_set_looping(&audio->sound, looping);\n", "    if (audio->open) { ma_sound_set_looping(&audio->sound, looping); } else { audio->looping_ = looping; }\n"),
     ("""    if (!audio_sanity_check(audio, true, "set stream loop points for")) { return; }
""", """    if (!audio_sanity_check(audio, true, "set stream loop points for") || !audio_open(audio)) { return; }
"""),
     ("    return ma_sound_get_pitch(&audio->sound);\n", "    return audio->open ? ma_sound_get_pitch(&audio->sound) : audio->pitch;\n"),
     ("    ma_sound_set_pitch(&audio->sound, freq);\n", "    if (audio->open) { ma_sound_set_pitch(&audio->sound, freq); } else if (freq > 0) { audio->pitch = freq; }\n"),
     ("    audio->baseVolume = volume;\n    ma_sound_set_volume(&audio->sound, get_audio_volume(audio));\n}\n", "    audio->baseVolume = volume;\n    audio_set_volume(audio, get_audio_volume(audio));\n}\n"),
     ("    audio->volChannel = channel;\n    ma_sound_set_volume(&audio->sound, get_audio_volume(audio));\n", "    audio->volChannel = channel;\n    audio_set_volume(audio, get_audio_volume(audio));\n"),
     ("""    ma_sound_stop(&audio->sound);
    ma_sound_uninit(&audio->sound);
    ma_decoder_uninit(&audio->decoder);
""", "    audio_uninit(audio);\n"),
     ("""    audio_sample_destroy_pending_copies();

    ma_sound_stop(&audio->sound);
    ma_sound_seek_to_pcm_frame(&audio->sound, 0);
""", """    audio_sample_destroy_pending_copies();
    if (!audio->open) { return; }

    ma_sound_stop(&audio->sound);
    ma_sound_seek_to_pcm_frame(&audio->sound, 0);
"""),
     ("""    if (!audio_sanity_check(audio, false, "play")) { return; }
""", """    if (!audio_sanity_check(audio, false, "play") || !audio_open(audio)) { return; }
"""),
     ("            ma_sound_set_volume(&audio->sound, 0);\n        } else if (audio->isStream) {\n            ma_sound_set_volume(&audio->sound, gMasterVolume * musicVolume * audio->baseVolume);\n",
      "            audio_set_volume(audio, 0);\n        } else if (audio->isStream) {\n            audio_set_volume(audio, gMasterVolume * musicVolume * audio->baseVolume);\n"),
     ("            ma_sound_stop(&audio->sound);\n\n            pthread_mutex_lock", "            if (audio->open) { ma_sound_stop(&audio->sound); }\n\n            pthread_mutex_lock"),
     ("            ma_sound_uninit(&audio->sound);\n            ma_decoder_uninit(&audio->decoder);\n            audio->loaded = false;\n", "            audio_uninit(audio);\n            audio->loaded = false;\n"))

# A script is read piece by piece: with a 10 MB one, holding all of its text while it is compiled is what
# no longer fits. What only the loading needed is cleared away after each mod.
edit("src/pc/lua/smlua.c",
     ("int smlua_load_script(struct Mod* mod, struct ModFile* file, u16 remoteIndex, bool isModInit) {\n", """extern u32 ps3_free_memory(void);
extern void network_still_loading(void);

struct ScriptText { FILE *file; char part[16 * 1024]; };

static const char *smlua_read_script(UNUSED lua_State *L, void *data, size_t *size) {
    struct ScriptText *text = data;
    network_still_loading();
    *size = f_read(text->part, 1, sizeof(text->part), text->file);
    return *size ? text->part : NULL;
}

static int smlua_load_script_now(struct Mod* mod, struct ModFile* file, u16 remoteIndex, bool isModInit) {
"""),
     ("""    f_seek(f, 0, SEEK_END);
    size_t length = f_tell(f);
    void *buffer = calloc(length + 1, 1);
""", "    struct ScriptText *buffer = malloc(sizeof(struct ScriptText));\n"),
     ("        LOG_LUA(\"Failed to load lua script '%s': Cannot allocate buffer.\", file->cachedPath);\n", "        LOG_LUA(\"Failed to load lua script '%s': Cannot allocate buffer.\", file->cachedPath);\n        f_close(f);\n        f_delete(f);\n"),
     ("""    f_rewind(f);
    if (f_read(buffer, 1, length, f) < length) {
        LOG_LUA("Failed to load lua script '%s': Unexpected early end of file.", file->cachedPath);
        gLuaInitializingScript = 0;
        lua_settop(L, prevTop);
        return LUA_ERRFILE;
    }
    f_close(f);
    f_delete(f);

    rc = luaL_loadbuffer(L, buffer, length, file->cachedPath);
""", """    buffer->file = f;
    extern f64 gLoadTime[4];
    extern f64 clock_elapsed_f64(void);
    f64 start = clock_elapsed_f64();
    rc = lua_load(L, smlua_read_script, buffer, file->cachedPath, NULL);
    f64 reading = clock_elapsed_f64() - start;
    gLoadTime[2] += reading;
    f_close(f);
    f_delete(f);
"""),
     ("            lua_settop(L, 0);\n        }\n        gLuaActiveMod = NULL;\n", "            lua_settop(L, 0);\n        }\n        lua_gc(L, LUA_GCCOLLECT, 0);\n        gLuaActiveMod = NULL;\n"),
     # While a script loads, Lua clears away what is no longer used much sooner: a character pack with 500
     # animations then needs 49 MB instead of 133 MB, in the same time.
     ("    rc = smlua_pcall(L, 0, 1, 0);\n    if (rc != LUA_OK) {\n        LOG_LUA(\"Failed to execute lua script '%s'.\", file->cachedPath);\n    }\n", "    start = clock_elapsed_f64();\n    rc = smlua_pcall(L, 0, 1, 0);\n    f64 running = clock_elapsed_f64() - start;\n    gLoadTime[3] += running;\n    if (reading + running > .3) { printf(\"load: %.1f s to read, %.1f s to run %s/%s\\n\", reading, running, mod->relativePath, file->relativePath); }\n    if (rc != LUA_OK) {\n        LOG_LUA(\"Failed to execute lua script '%s'.\", file->cachedPath);\n        if (rc == LUA_ERRMEM) { printf(\"mods: no memory left for this script, %u MB free\\n\", ps3_free_memory() >> 20); }\n    }\n"),
     ("void smlua_init(void) {\n", """static int smlua_panic(lua_State *L) {
    printf("PANIC: unprotected error in call to Lua API (%s)\\n", lua_tostring(L, -1));
    return 0;
}

int smlua_load_script(struct Mod* mod, struct ModFile* file, u16 remoteIndex, bool isModInit) {
    lua_State* L = gLuaState;
    // Lua goes on with these while playing: it clears up when it has grown by a fifth, not when it has doubled.
    lua_gc(L, LUA_GCSETPAUSE, 120);
    lua_gc(L, LUA_GCSETSTEPMUL, 1000);
    int pause = lua_gc(L, LUA_GCSETPAUSE, 110);
    int speed = lua_gc(L, LUA_GCSETSTEPMUL, 4000);
    static int depth = 0;
    extern void (*ps3_lua_busy)(void);
    if (!depth++) { ps3_lua_busy = network_still_loading; }
    int rc = smlua_load_script_now(mod, file, remoteIndex, isModInit);
    if (!--depth) { ps3_lua_busy = NULL; }
    lua_gc(L, LUA_GCSETPAUSE, pause);
    lua_gc(L, LUA_GCSETSTEPMUL, speed);
    return rc;
}

int smlua_memory(bool clear) {
    if (!gLuaState) { return 0; }
    if (clear) { lua_gc(gLuaState, LUA_GCCOLLECT, 0); }
    return lua_gc(gLuaState, LUA_GCCOUNT, 0);
}

void smlua_init(void) {
"""),
     ("    gLuaState = luaL_newstate();\n", "    extern void ps3_log_memory(const char *when);\n    ps3_log_memory(\"before mods\");\n    extern void *ps3_lua_alloc(void *unused, void *p, size_t was, size_t n);\n    gLuaState = lua_newstate(ps3_lua_alloc, NULL);\n    if (gLuaState) { lua_atpanic(gLuaState, smlua_panic); }\n"),
     ("    smlua_call_event_hooks(HOOK_ON_MODS_LOADED);\n", """    smlua_call_event_hooks(HOOK_ON_MODS_LOADED);
    extern void ps3_notice(const char *message);
    extern void ps3_log_memory(const char *when);
    ps3_log_memory("mods loaded");
    extern void smlua_census(int start);
    smlua_census(1);
    extern f64 gLoadTime[4];
    printf("load: %.1f s checking files, %.1f s models and pictures, %.1f s reading scripts, %.1f s running them\\n", gLoadTime[0], gLoadTime[1], gLoadTime[2], gLoadTime[3]);
    memset(gLoadTime, 0, sizeof(gLoadTime));
    printf("mods: loaded, %u MB free, Lua uses %d MB\\n", ps3_free_memory() >> 20, lua_gc(L, LUA_GCCOUNT, 0) >> 10);
    if (ps3_free_memory() < 12 * 1024 * 1024) { ps3_notice(DLANG(PS3, FULL)); }
"""))

edit("src/pc/lua/utils/smlua_anim_utils.c",
     ("void smlua_anim_util_set_animation(struct Object *obj, const char *name) {\n", """u32 smlua_anim_memory(void) {
    u32 size = 0;
    for (struct AnimNumbers *a = sAnimNumbers; a; a = a->next) { size += 2 * a->count; }
    return size;
}

void smlua_anim_util_set_animation(struct Object *obj, const char *name) {
"""),
     # Many animations of the big character packs have the same numbers: those share one copy.
     ("struct CustomAnimation* sCustomAnimationHead = NULL;\n", """struct CustomAnimation* sCustomAnimationHead = NULL;

struct AnimNumbers {
    u16 *numbers;
    u32 count, hash;
    struct AnimNumbers *next;
};
static struct AnimNumbers *sAnimNumbers = NULL;

// Takes the array over: returns it, or the same one from before
static u16 *anim_numbers_share(u16 *numbers, u32 count) {
    if (!numbers) { return NULL; }
    u32 hash = count;
    for (u32 i = 0; i < count; i++) { hash = (hash ^ numbers[i]) * 16777619u; }
    for (struct AnimNumbers *a = sAnimNumbers; a; a = a->next) {
        if (a->hash == hash && a->count == count && !memcmp(a->numbers, numbers, count * sizeof(u16))) {
            if (a->numbers != numbers) { free(numbers); }
            return a->numbers;
        }
    }
    struct AnimNumbers *a = malloc(sizeof(struct AnimNumbers));
    if (!a) { return numbers; }
    *a = (struct AnimNumbers) { numbers, count, hash, sAnimNumbers };
    sAnimNumbers = a;
    return numbers;
}
"""),
     ("""        if (node->anim) {
            if (node->anim->index) {
                free((void *) node->anim->index);
            }
            if (node->anim->values) {
                free((void *) node->anim->values);
            }
        }
        free(node->anim);
""", "        free(node->anim);\n"),
     ("""        node = next;
    }
    sCustomAnimationHead = NULL;
""", """        node = next;
    }
    sCustomAnimationHead = NULL;
    while (sAnimNumbers) {
        struct AnimNumbers *next = sAnimNumbers->next;
        free(sAnimNumbers->numbers);
        free(sAnimNumbers);
        sAnimNumbers = next;
    }
"""),
     ("    node->anim->values = values;\n    node->anim->index = index;\n",
      "    node->anim->values = anim_numbers_share(values, valuesLength);\n    node->anim->index = anim_numbers_share(index, indexLength);\n"))

# Leaving a lobby: coopdx forgets the custom characters of its mods without freeing them, and frees only the
# shell of custom levels. A big lobby left 32 MB behind. It is freed three pictures after the level behind
# the menu has been loaded again without the mods, when nothing can be using it any more.
edit("data/dynos.cpp.h", ("void DynOS_Gfx_Free(GfxData *aGfxData);\n", "void DynOS_Gfx_Free(GfxData *aGfxData);\nvoid DynOS_Gfx_FreeLater(GfxData *aGfxData);\n"))
edit("data/dynos_main.cpp",
     ("void DynOS_Mod_Update() {\n", """static std::vector<std::pair<GfxData *, int>> sDynosFreeLater;
extern "C" void gfx_texture_cache_forget(void);
extern "C" void ps3_log_memory(const char *when);

void DynOS_Gfx_FreeLater(GfxData *aGfxData) {
    if (aGfxData) { sDynosFreeLater.push_back({ aGfxData, 0 }); }
}

// A level is being loaded, and the one before it is gone
extern "C" void dynos_level_gone(void) {
    for (auto &_Later : sDynosFreeLater) { if (!_Later.second) { _Later.second = 3; } }
}

static void DynOS_Gfx_FreeNow() {
    size_t _Kept = 0, _Count = sDynosFreeLater.size();
    for (auto &_Later : sDynosFreeLater) {
        if (!_Later.second || --_Later.second > 0) { sDynosFreeLater[_Kept++] = _Later; } else { DynOS_Gfx_Free(_Later.first); }
    }
    if (_Kept == _Count) { return; }
    sDynosFreeLater.resize(_Kept);
    gfx_texture_cache_forget(); // new pictures may get the addresses of these
    ps3_log_memory("lobby cleared");
}

void DynOS_Mod_Update() {
    if (!sDynosFreeLater.empty()) { DynOS_Gfx_FreeNow(); }
"""),
     ("        DynOS_Gfx_ModShutdown();\n", """        DynOS_Gfx_ModShutdown();
        // the level behind the menu may have been loaded with the mods still there
        if (gNetworkType == NT_NONE && gChangeLevel == -1 && !sDynosFreeLater.empty()) {
            gChangeLevel = gCurrLevelNum > 0 && gCurrLevelNum < LEVEL_COUNT ? gCurrLevelNum : LEVEL_CASTLE_GROUNDS;
        }
"""),
     ('#include "level_commands.h"\n', '#include "level_commands.h"\n#include "game/area.h"\n#include "level_table.h"\n#include "pc/network/network.h"\n'))
edit("src/engine/level_script.c", ("    // free models stored in dynos\n    dynos_model_clear_pool(MODEL_POOL_LEVEL);\n", "    // free models stored in dynos\n    dynos_model_clear_pool(MODEL_POOL_LEVEL);\n    extern void dynos_level_gone(void);\n    dynos_level_gone();\n"))
# These belong to the level they came with, which frees them.
edit("data/dynos_mgr_movtexqc.cpp", ("    for (auto &registered : _DynosRegisteredMovtexQCs) {\n        Delete(registered.dataNode);\n    }\n", ""))
edit("data/dynos_mgr_actor.cpp",
     ("""        DynOS_Actor_Invalid(pair.second, MOD_PACK_INDEX);
    }
    _DynosCustomActors.clear();
""", """        auto it = DynosValidActors().find(pair.second);
        GfxData *_GfxData = (it != DynosValidActors().end() && it->second.mPackIndex == MOD_PACK_INDEX) ? it->second.mGfxData : NULL;
        DynOS_Actor_Invalid(pair.second, MOD_PACK_INDEX);
        DynOS_Gfx_FreeLater(_GfxData);
    }
    _DynosCustomActors.clear();
"""),
     ("            DynOS_Gfx_Free(actorGfx.mGfxData);\n            _ValidActors.erase(it++);\n", "            DynOS_Tex_Invalid(actorGfx.mGfxData);\n            DynOS_Gfx_FreeLater(actorGfx.mGfxData);\n            _ValidActors.erase(it++);\n"))
edit("data/dynos_mgr_lvl.cpp", ("            DynOS_Tex_Invalid(pair.second);\n            Delete(pair.second);\n", "            DynOS_Tex_Invalid(pair.second);\n            DynOS_Gfx_FreeLater(pair.second);\n"))
edit("src/pc/gfx/gfx_pc.c", ("void gfx_texture_cache_clear(void) {\n", """void gfx_texture_cache_forget(void) {
    memset(gfx_texture_cache.hashmap, 0, sizeof(gfx_texture_cache.hashmap));
    gfx_texture_cache.pool_pos = 0; // the textures themselves are used again
}

void gfx_texture_cache_clear(void) {
"""))

edit("data/dynos_mgr_tex.cpp",
     ("    _DynosOverrideLuaTextures.clear();\n\n", """    _DynosOverrideLuaTextures.clear();
    DynosOverrideLuaTexData().clear();
    GfxData *_Mine = New<GfxData>();

"""),
     ("        auto& pair = _DynosCustomTexs[0];\n        DynOS_Tex_Deactivate(pair.second);\n    }\n", """        DataNode<TexData> *_Node = _DynosCustomTexs[0].second;
        DynOS_Tex_Deactivate(_Node);
        _Mine->mTextures.Add(_Node);
    }
    DynOS_Gfx_FreeLater(_Mine);
"""))

# "Server closed" can mean three things. The log says which.
edit("src/pc/network/network_player.c",
     ('            LOG_INFO("dropping due to no server connectivity");\n', '            printf("closed: nothing from the host for %.0f s\\n", elapsed);\n'),
     ("        } else {\n            network_shutdown(true, false, true, false);\n", '        } else {\n            printf("closed: the host left\\n");\n            network_shutdown(true, false, true, false);\n'))
edit("src/pc/network/coopnet/coopnet.c",
     ("    if (lobbyId == sLocalLobbyId && userId == coopnet_get_local_user_id()) {\n        network_shutdown", '    if (lobbyId == sLocalLobbyId && userId == coopnet_get_local_user_id()) {\n        printf("closed: CoopNet took us out of the lobby\\n");\n        network_shutdown'))

# Loading the mods holds up the picture, so what is on the screen by then has to say so
edit("src/pc/djui/djui_panel_host_message.c",
     ("void djui_panel_do_host(bool reconnecting, bool playSound) {\n", "void djui_panel_do_host(bool reconnecting, bool playSound) {\n    extern bool ps3_host_later(bool reconnecting, bool playSound);\n    if (ps3_host_later(reconnecting, playSound)) { return; }\n"))
edit("src/pc/djui/djui_panel_join_message.c",
     ("void djui_panel_join_message_cancel(", """void djui_panel_join_message_loading(void) {
    if (!gDjuiPanelJoinMessageVisible || sDisplayingError) { return; }
    sDisplayingError = true; // the text stays
    djui_text_set_text(sPanelText, DLANG(PS3, LOADING));
}

void djui_panel_join_message_cancel("""))
edit("src/pc/network/packets/packet_join.c",
     ("    LOG_INFO(\"sending join request\");\n", "    LOG_INFO(\"sending join request\");\n    extern void djui_panel_join_message_loading(void);\n    if (gRemoteMods.entryCount > 0) { djui_panel_join_message_loading(); }\n"))

# Every piece of a model had 256 bytes set aside for its name: 5 MB with a few big mods
edit("data/dynos.cpp.h", ("template <typename T>\nstruct DataNode : NoCopy {\n    String mName;\n", """class NodeName : NoCopy {
    char *mText = NULL;
    void Set(const char *aText) { char *_Old = mText; mText = (aText && *aText) ? strdup(aText) : NULL; free(_Old); }
public:
    ~NodeName() { free(mText); }
    inline const char *begin() const { return mText ? mText : ""; }
    inline s32 Length() const { return (s32) strlen(begin()); }
    inline bool Empty() const { return !mText; }
    inline operator String() const { return String(begin()); }
    inline void operator=(const String &aOther) { Set(aOther.begin()); }
    inline void operator=(const char *aText) { Set(String(aText).begin()); }
    inline bool operator==(const String &aOther) const { return !strcmp(begin(), aOther.begin()); }
    inline bool operator==(const char *aText) const { return !strcmp(begin(), aText); }
    inline bool operator!=(const String &aOther) const { return strcmp(begin(), aOther.begin()); }
    inline s32 Find(const char *aText) const { const char *_At = strstr(begin(), aText); return _At ? (s32) (_At - begin()) : -1; }
    void Read(BinFile *aFile) { String _Name; _Name.Read(aFile); Set(_Name.begin()); }
    void Write(BinFile *aFile) const { String(begin()).Write(aFile); }
};

template <typename T>
struct DataNode : NoCopy {
    NodeName mName;
"""))
edit("data/dynos_bin_read.cpp", ("const String &aName, String *&aDataName,", "const String &aName, NodeName *&aDataName,"), ("    String* pDataName = NULL;", "    NodeName* pDataName = NULL;"))

# Every file of every mod has room for a path of 4096 letters: 10 MB with a dozen mods. A PS3 path ends at 1024.
edit("src/pc/platform.h", ("#define SYS_MAX_PATH 4096\n", "#define SYS_MAX_PATH 1024\n"))
# A file's path takes only the room it needs. The host sends how long a path is: that is never trusted.
edit("src/pc/mods/mod.h", ("struct ModFile {\n    char relativePath[SYS_MAX_PATH];\n", "struct ModFile {\n    char* relativePath;\n"),
     ("size_t mod_get_lua_size(", "void mod_free_files(struct Mod* mod);\nsize_t mod_get_lua_size("))
s = (root / "src/pc/mods/mod.c").read_text()
a = "    if (mod->files != NULL) {\n        free(mod->files);\n        mod->files = NULL;\n    }\n"
assert s.count(a) == 2
s = s.replace(a, "    mod_free_files(mod);\n")
for old, new in [
    ("static struct ModFile* mod_allocate_file(", """void mod_free_files(struct Mod* mod) {
    if (!mod->files) { return; }
    for (int i = 0; i < mod->fileCount; i++) { free(mod->files[i].relativePath); }
    free(mod->files);
    mod->files = NULL;
}

static struct ModFile* mod_allocate_file("""),
    ("""    if (snprintf(file->relativePath, SYS_MAX_PATH - 1, "%s", normPath) < 0) {\n""", "    file->relativePath = strdup(normPath);\n    if (!file->relativePath) {\n        mod->fileCount--;\n")]:
    assert s.count(old) == 1, old
    s = s.replace(old, new)
s = s.replace("void mod_clear(struct Mod* mod) {", "void mod_free_files(struct Mod* mod);\nvoid mod_clear(struct Mod* mod) {", 1)
(root / "src/pc/mods/mod.c").write_text(s)
edit("src/pc/network/packets/packet_mod_list.c",
     ("    packet_read(p, mod->relativePath, relativePathLength * sizeof(u8));\n", """    if (relativePathLength >= SYS_MAX_PATH) {
        LOG_ERROR("Received mod path with invalid length!");
        return;
    }
    packet_read(p, mod->relativePath, relativePathLength * sizeof(u8));
    mod->relativePath[relativePathLength] = 0;
"""),
     ("""        LOG_ERROR("Failed to allocate mod files!");
        return;
    }
""", """        LOG_ERROR("Failed to allocate mod files!");
        mod->fileCount = 0;
        return;
    }
    for (int i = 0; i < mod->fileCount; i++) { mod->files[i].relativePath = strdup(""); }
"""),
     ("    packet_read(p, file->relativePath, relativePathLength * sizeof(u8));\n", """    if (relativePathLength >= SYS_MAX_PATH) {
        LOG_ERROR("Received file path with invalid length!");
        return;
    }
    char relativePath[SYS_MAX_PATH] = { 0 };
    packet_read(p, relativePath, relativePathLength * sizeof(u8));
    char* path = strdup(relativePath);
    if (!path) { return; }
    free(file->relativePath);
    file->relativePath = path;
"""))
edit("src/pc/mods/mod_cache.c",
     ("""    normalize_path(modFilePath);
    file->cachedPath = strdup(modFilePath);

    // hash and cache
""", """    normalize_path(modFilePath);
    if (file->cachedPath) { free(file->cachedPath); }
    file->cachedPath = strdup(modFilePath);

    // hash and cache
"""),
     ("void mod_cache_md5(const char* inPath, u8* outDataPath) {\n", """// How long each part of loading the mods took: checking files, models and pictures, reading scripts, running them
f64 gLoadTime[4] = { 0 };
extern f64 clock_elapsed_f64(void);

void mod_cache_md5(const char* inPath, u8* outDataPath) {
    f64 start = clock_elapsed_f64();
"""),
     ("    MD5_Final(outDataPath, &ctx);\n", "    MD5_Final(outDataPath, &ctx);\n    gLoadTime[0] += clock_elapsed_f64() - start;\n"))
edit("src/pc/mods/mods.c",
     ("void mods_activate(struct Mods* mods) {\n", "void mods_activate(struct Mods* mods) {\n    extern f64 gLoadTime[4];\n    extern f64 clock_elapsed_f64(void);\n    f64 start = clock_elapsed_f64(), hashing = gLoadTime[0];\n"),
     ("    mod_cache_save();\n}\n\nstatic void mods_sort", "    mod_cache_save();\n    gLoadTime[1] += clock_elapsed_f64() - start - (gLoadTime[0] - hashing);\n}\n\nstatic void mods_sort"))

# Loading big mods can take longer than the 15 seconds after which a host drops a silent player.
edit("src/pc/network/packets/packet_join.c",
     ("void network_receive_join(struct Packet* p) {\n", """void network_still_loading(void) {
    static f32 last = 0;
    f32 now = clock_elapsed();
    if (gNetworkType != NT_CLIENT || !gNetworkPlayerServer || !gNetworkPlayerServer->connected) { return; }
    gNetworkPlayerServer->lastReceived = now; // nothing is read meanwhile
    if (now - last < 2) { return; }
    last = now;
    network_send_keep_alive(gNetworkPlayerServer->localIndex);
}

void network_receive_join(struct Packet* p) {
"""))
edit("data/dynos_bin_actor.cpp", ("""        PrintInfo("Loading actor '%s' from file: %s", aActorName, aFilename.c_str());\n""", """        PrintInfo("Loading actor '%s' from file: %s", aActorName, aFilename.c_str());\n        network_still_loading();\n"""),
     ('#include "dynos.cpp.h"\n', '#include "dynos.cpp.h"\nextern "C" void network_still_loading(void);\n'))

# A mod whose script did not load has no table of its own. A host's settings for it ended the game.
edit("src/pc/lua/smlua_sync_table.c", ("    lua_remove(L, -2); // remove global table\n    int fileGlobalIndex = lua_gettop(L);\n", "    lua_remove(L, -2); // remove global table\n    if (lua_type(L, -1) != LUA_TTABLE) { lua_pop(L, 1); return; }\n    int fileGlobalIndex = lua_gettop(L);\n"))

# Every text in a message between mods was copied and the copy never freed: 2 MB a minute in a busy lobby.
edit("src/pc/network/packets/packet_lua_custom.c",
     ("void network_receive_lua_custom(struct Packet* p) {\n", """static bool packet_push_lnt(struct Packet* p) {
    struct LSTNetworkType lnt = { 0 };
    if (!packet_read_lnt(p, &lnt)) { return false; }
    bool text = lnt.type == LST_NETWORK_TYPE_STRING;
    if (text && !lnt.value.string) { return false; }
    smlua_push_lnt(&lnt);
    if (text) { free(lnt.value.string); } // Lua has its own copy
    return true;
}

void network_receive_lua_custom(struct Packet* p) {
"""),
     ("""        struct LSTNetworkType lntKey = { 0 };
        if (!packet_read_lnt(p, &lntKey)) {
            LOG_LUA_LINE("Failed to convert key to LNT (rx)");
            return;
        }
        smlua_push_lnt(&lntKey);

        struct LSTNetworkType lntValue = { 0 };
        if (!packet_read_lnt(p, &lntValue)) {
            LOG_LUA_LINE("Failed to convert value to LNT (rx)");
            return;
        }
        smlua_push_lnt(&lntValue);

        lua_settable(L, -3);
""", """        if (!packet_push_lnt(p)) {
            LOG_LUA_LINE("Failed to convert key to LNT (rx)");
            lua_settop(L, tableIndex - 1);
            return;
        }
        if (!packet_push_lnt(p)) {
            LOG_LUA_LINE("Failed to convert value to LNT (rx)");
            lua_settop(L, tableIndex - 1);
            return;
        }
        if (lua_isnil(L, -2) || (lua_type(L, -2) == LUA_TNUMBER && !lua_rawequal(L, -2, -2))) { lua_pop(L, 2); continue; } // not possible as a key

        lua_settable(L, -3);
"""))
edit("src/pc/network/packets/packet_lua_sync_table.c",
     ('    if (p->error) { LOG_ERROR("Packet read error"); return; }\n    smlua_set', '    if (p->error) { LOG_ERROR("Packet read error"); goto cleanup; }\n    smlua_set'))

# A mod that asks about one of its pictures got it unpacked for good, 10 MB in a big lobby. It gets the
# size, and something that stands for the picture; the pixels are unpacked for whoever really reads them.
edit("data/dynos_mgr_tex.cpp",
     ("        if (aPtr == (void *) _Node->mData->mRawData.begin()) {\n", "        if (aPtr == (void *) _Node->mData->mRawData.begin() || aPtr == (void *) _Node->mData) {\n"),
     ("            if (_Data->mRawData.begin() == NULL) {\n                u8 *_RawData", """            if (_Data->Packed()) {
                if (!_Data->mFile && !stbi_info_from_memory(_Data->mPngData.begin(), _Data->mPngData.Count(), &_Data->mRawWidth, &_Data->mRawHeight, NULL)) {
                    PrintError("Attempted to load corrupted tex file: %s", aTexName);
                    return false;
                }
                _Data->mRawFormat = G_IM_FMT_RGBA;
                _Data->mRawSize   = G_IM_SIZ_32b;
                CONVERT_TEXINFO(aTexName);
                aOutTexInfo->texture = (const Texture *) _Data;
                return true;
            }
            if (_Data->mRawData.begin() == NULL) {
                u8 *_RawData"""),
     ("        auto& _Data = node->mData;\n        DynOS_Tex_KeepPixels(_Data);\n        CONVERT_TEXINFO(node->mName.begin());\n", """        auto& _Data = node->mData;
        bool _Stands = aTex == (const Texture *) _Data && _Data->Packed();
        if (!_Stands) { DynOS_Tex_KeepPixels(_Data); }
        CONVERT_TEXINFO(node->mName.begin());
        if (_Stands) { aOutTexInfo->texture = aTex; }
"""),
     ("bool DynOS_Tex_GetFromData(const Texture *aTex, struct TextureInfo* aOutTexInfo) {\n", """// The pixels, if aTex only stands for a picture
extern "C" u8 *DynOS_Tex_PixelsOf(const Texture *aTex) {
    for (auto &customTex : DynosCustomTexs()) {
        auto& _Data = customTex.second->mData;
        if (aTex != (const Texture *) _Data) { continue; }
        DynOS_Tex_KeepPixels(_Data);
        return DynOS_Tex_ConvertToRGBA32(_Data->mRawData.begin(), _Data->mRawData.Count(), _Data->mRawFormat, _Data->mRawSize, NULL);
    }
    return NULL;
}

bool DynOS_Tex_GetFromData(const Texture *aTex, struct TextureInfo* aOutTexInfo) {
"""))
edit("data/dynos_c.cpp", ("u8 *dynos_texture_convert_to_rgba32(const Texture *tex, u32 width, u32 height, u8 fmt, u8 siz) {\n", """u8 *DynOS_Tex_PixelsOf(const Texture *aTex);
u8 *dynos_texture_convert_to_rgba32(const Texture *tex, u32 width, u32 height, u8 fmt, u8 siz) {
    u8 *pixels = DynOS_Tex_PixelsOf(tex);
    if (pixels) { return pixels; }
"""))

# zlib asks for 260 KB per packet and gives it back. Keeping it is quicker, and packets still go out when
# memory is short.
edit("src/pc/network/packets/packet.c",
     ("void packet_compress(struct Packet* p, u8** compBuffer, u32* compSize) {\n", """int packet_pack(u8 *dest, uLongf *destLen, const u8 *source, uLong sourceLen) {
    static z_stream z;
    static bool ready = false;
    if (!ready && deflateInit(&z, Z_BEST_COMPRESSION) != Z_OK) { return Z_MEM_ERROR; }
    ready = true;
    deflateReset(&z);
    z.next_in = (Bytef *) source; z.avail_in = sourceLen;
    z.next_out = dest; z.avail_out = *destLen;
    int rc = deflate(&z, Z_FINISH);
    *destLen = z.total_out;
    return rc == Z_STREAM_END ? Z_OK : Z_BUF_ERROR;
}

int packet_unpack(u8 *dest, uLongf *destLen, const u8 *source, uLong sourceLen) {
    static z_stream z;
    static bool ready = false;
    if (!ready && inflateInit(&z) != Z_OK) { return Z_MEM_ERROR; }
    ready = true;
    inflateReset(&z);
    z.next_in = (Bytef *) source; z.avail_in = sourceLen;
    z.next_out = dest; z.avail_out = *destLen;
    int rc = inflate(&z, Z_FINISH);
    *destLen = z.total_out;
    return rc == Z_STREAM_END ? Z_OK : Z_DATA_ERROR;
}

void packet_compress(struct Packet* p, u8** compBuffer, u32* compSize) {
"""),
     ("compress2((Bytef*)sCompBuffer, &compressedLen, (Bytef*)p->buffer, sourceSize, Z_BEST_COMPRESSION) == Z_OK", "packet_pack((u8*)sCompBuffer, &compressedLen, (u8*)p->buffer, sourceSize) == Z_OK"),
     ("uncompress((Bytef*)p->buffer, &decompSize, (Bytef*)compBuffer, compSize) == Z_OK", "packet_unpack((u8*)p->buffer, &decompSize, compBuffer, compSize) == Z_OK"))

# A mod can ask for every point of a model. Each became an object of its own, 150 bytes with its places in the
# tables: a character pack that draws its effects this way took 34 MB for 226,000 of them. A point is now
# just its address (Lua's light userdata), which needs nothing but the place it is kept in. They belong to
# models that stay for as long as the scripts do, so there is nothing to mark as gone.
edit("src/pc/lua/smlua_cobject.h",
     ("extern int gSmLuaCObjects;\n", """// The object at this place. A point has none, so it is put together in room.
const CObject *smlua_cobject_at(lua_State *L, int index, CObject *room);

extern int gSmLuaCObjects;
"""))
edit("src/pc/lua/smlua_cobject.c",
     ("static int smlua__get_field(lua_State* L) {\n    LUA_STACK_CHECK_BEGIN_NUM(L, 1);\n\n    const CObject *cobj = lua_touserdata(L, 1);\n",
      """const CObject *smlua_cobject_at(lua_State *L, int index, CObject *room) {
    if (lua_type(L, index) != LUA_TLIGHTUSERDATA) { return (const CObject *) lua_touserdata(L, index); }
    room->pointer = lua_touserdata(L, index);
    room->lot = LOT_VTX;
    room->freed = false;
    room->info = NULL;
    return room;
}

static int smlua__get_field(lua_State* L) {
    LUA_STACK_CHECK_BEGIN_NUM(L, 1);

    CObject room;
    const CObject *cobj = smlua_cobject_at(L, 1, &room);
"""),
     ("static int smlua__set_field(lua_State* L) {\n    LUA_STACK_CHECK_BEGIN(L);\n\n    const CObject *cobj = lua_touserdata(L, 1);\n",
      "static int smlua__set_field(lua_State* L) {\n    LUA_STACK_CHECK_BEGIN(L);\n\n    CObject room;\n    const CObject *cobj = smlua_cobject_at(L, 1, &room);\n"),
     ("    const CObject *cobj = lua_touserdata(L, -1);\n    lua_pop(L, 1);\n", "    CObject room;\n    const CObject *cobj = smlua_cobject_at(L, -1, &room);\n    lua_pop(L, 1);\n"),
     ("    const CObject *a = lua_touserdata(L, 1);\n    const CObject *b = lua_touserdata(L, 2);\n",
      "    CObject room[2];\n    const CObject *a = smlua_cobject_at(L, 1, &room[0]);\n    const CObject *b = smlua_cobject_at(L, 2, &room[1]);\n"),
     ("    const CObject *a = lua_touserdata(L, 1);\n    lua_pushboolean(L, !a || a->freed);\n",
      "    CObject room;\n    const CObject *a = smlua_cobject_at(L, 1, &room);\n    lua_pushboolean(L, !a || a->freed);\n"),
     ("    gSmLuaCObjectMetatable = luaL_ref(L, LUA_REGISTRYINDEX);\n", """    lua_pushlightuserdata(L, NULL); // all of them share it
    lua_pushvalue(L, -2);
    lua_setmetatable(L, -2);
    lua_pop(L, 1);
    gSmLuaCObjectMetatable = luaL_ref(L, LUA_REGISTRYINDEX);
"""))
edit("src/pc/lua/smlua_utils.c",
     ("    if (indexType != LUA_TUSERDATA) {\n        LOG_LUA_LINE(\"smlua_to_cobject received", "    if (indexType != LUA_TUSERDATA && indexType != LUA_TLIGHTUSERDATA) {\n        LOG_LUA_LINE(\"smlua_to_cobject received"),
     ("    CObject *cobject = luaL_checkudata(L, index, \"CObject\");\n", "    CObject room;\n    const CObject *cobject = indexType == LUA_TLIGHTUSERDATA ? smlua_cobject_at(L, index, &room) : luaL_checkudata(L, index, \"CObject\");\n"),
     ("""        lua_pushnil(L);
        return NULL;
    }
    LUA_STACK_CHECK_BEGIN_NUM(L, 1);

    uintptr_t key = smlua_get_pointer_key(p, lot);
""", """        lua_pushnil(L);
        return NULL;
    }
    if (lot == LOT_VTX) {
        lua_pushlightuserdata(L, p);
        return NULL;
    }
    LUA_STACK_CHECK_BEGIN_NUM(L, 1);

    uintptr_t key = smlua_get_pointer_key(p, lot);
"""),
     *[("    if (lua_type(gLuaState, index) != LUA_TTABLE && lua_type(gLuaState, index) != LUA_TUSERDATA) {\n        LOG_LUA_LINE(\"" + f,
        "    if (lua_type(gLuaState, index) != LUA_TTABLE && !lua_isuserdata(gLuaState, index)) {\n        LOG_LUA_LINE(\"" + f)
       for f in ("smlua_get_integer_field", "smlua_get_number_field", "smlua_get_string_field", "smlua_get_function_field")])

# Out of memory: game/ps3/memory_blocks.c has some put aside for that moment, and the lobby is left at the
# next picture. What takes the most stops asking for more by then.
edit("src/pc/network/sync_object.c",
     ("        so = calloc(1, sizeof(struct SyncObject));\n", "        so = calloc(1, sizeof(struct SyncObject));\n        if (!so) { o->oSyncID = 0; return false; }\n"))
edit("data/dynos_bin_actor.cpp",
     ("    // Load data from binary file\n    GfxData *_GfxData = NULL;\n    BinFile *_File = DynOS_Bin_Decompress(aFilename);\n", """    if (!aAddToPack && ps3_out_of_memory()) {
        PrintError("  No memory left for actor '%s'", aActorName);
        return NULL;
    }

    // Load data from binary file
    GfxData *_GfxData = NULL;
    BinFile *_File = DynOS_Bin_Decompress(aFilename);
"""),
     ('#include "dynos.cpp.h"\n', '#include "dynos.cpp.h"\nextern "C" bool ps3_out_of_memory(void);\n'))
edit("src/pc/lua/smlua.c",
     ("        struct Mod* mod = gActiveMods.entries[i];\n        LOG_INFO(\"    %s\", mod->relativePath);\n", "        extern bool ps3_out_of_memory(void);\n        if (ps3_out_of_memory()) { break; }\n        struct Mod* mod = gActiveMods.entries[i];\n        LOG_INFO(\"    %s\", mod->relativePath);\n"))

# Joining a lobby with many files: the host sends a packet for each of them and gives up on one after 15 tries,
# which is 22 seconds. They were only looked at in order, so with a few of them lost over and over the list
# was not through by then, and the dots went on for ever. Now each one counts whenever it comes, and what is
# still missing after a while is asked for again.
edit("src/pc/network/packets/packet_mod_list.c",
     ('#include "pc/mods/mod_cache.h"\n', '#include "pc/mods/mod_cache.h"\n#include "pc/utils/misc.h"\n'),
     ("void network_send_mod_list_request(void) {\n", """// What has come of the host's list
struct WaitingPacket { struct WaitingPacket* next; struct Packet p; };
static struct WaitingPacket* sWaitingPackets = NULL; // came before what they belong to
static bool sListWanted = false;
static bool sListBegun = false;
static u16 sListAsked = 0;
static f32 sListLastNew = 0;

void network_mod_list_stop(void) {
    while (sWaitingPackets) {
        struct WaitingPacket* next = sWaitingPackets->next;
        free(sWaitingPackets);
        sWaitingPackets = next;
    }
    sListWanted = false;
    sListBegun = false;
}

static void mod_list_ask(void) {
    struct Packet p = { 0 };
    packet_init(&p, PACKET_MOD_LIST_REQUEST, true, PLMT_NONE);
    char version[MAX_VERSION_LENGTH] = { 0 };
    snprintf(version, MAX_VERSION_LENGTH, "%s", get_version());
    packet_write(&p, &version, sizeof(u8) * MAX_VERSION_LENGTH);
    network_send_to(PACKET_DESTINATION_SERVER, &p);
}

static void mod_list_count(u32* have, u32* all) {
    *have = 0;
    *all = gRemoteMods.entryCount;
    for (u16 i = 0; i < gRemoteMods.entryCount; i++) {
        struct Mod* mod = gRemoteMods.entries ? gRemoteMods.entries[i] : NULL;
        if (!mod) { continue; }
        (*have)++;
        *all += mod->fileCount;
        for (u16 j = 0; j < mod->fileCount; j++) { *have += mod->files[j].relativePath && mod->files[j].relativePath[0]; }
    }
}

enum { MOD_LIST_OLD, MOD_LIST_NEW, MOD_LIST_EARLY };
static int mod_list_take(struct Packet* p) {
    u8 type = p->buffer[0];
    if (type == PACKET_MOD_LIST_DONE) { return MOD_LIST_OLD; } // told by counting
    if (type == PACKET_MOD_LIST) {
        if (sListBegun) { return MOD_LIST_OLD; }
        sListBegun = true;
        packet_process(p);
        return MOD_LIST_NEW;
    }
    if (!sListBegun) { return MOD_LIST_EARLY; }
    u16 cursor = p->cursor, modIndex = 0, fileIndex = 0;
    packet_read(p, &modIndex, sizeof(u16));
    if (type == PACKET_MOD_LIST_FILE) { packet_read(p, &fileIndex, sizeof(u16)); }
    p->cursor = cursor;
    if (!gRemoteMods.entries || modIndex >= gRemoteMods.entryCount) { return MOD_LIST_OLD; }
    struct Mod* mod = gRemoteMods.entries[modIndex];
    if (type == PACKET_MOD_LIST_ENTRY) {
        if (mod) { return MOD_LIST_OLD; }
    } else {
        if (!mod) { return MOD_LIST_EARLY; }
        if (fileIndex >= mod->fileCount || (mod->files[fileIndex].relativePath && mod->files[fileIndex].relativePath[0])) { return MOD_LIST_OLD; }
    }
    packet_process(p);
    return MOD_LIST_NEW;
}

// Whether this packet was one of the list. They do not have to go through packet_ordered.c.
bool network_mod_list_arrived(struct Packet* p) {
    u8 type = p->buffer[0];
    if (type != PACKET_MOD_LIST && type != PACKET_MOD_LIST_ENTRY && type != PACKET_MOD_LIST_FILE && type != PACKET_MOD_LIST_DONE) { return false; }
    if (gNetworkType != NT_CLIENT || !sListWanted) { return true; }
    int is = mod_list_take(p);
    if (is == MOD_LIST_EARLY) {
        for (struct WaitingPacket* w = sWaitingPackets; w; w = w->next) {
            if (w->p.dataLength == p->dataLength && w->p.buffer[0] == type && !memcmp(&w->p.buffer[p->cursor], &p->buffer[p->cursor], 4)) { return true; }
        }
        struct WaitingPacket* w = malloc(sizeof(struct WaitingPacket));
        if (!w) { return true; }
        w->p = *p;
        w->next = sWaitingPackets;
        sWaitingPackets = w;
        sListLastNew = clock_elapsed();
        return true;
    }
    if (is == MOD_LIST_OLD) { return true; }
    sListLastNew = clock_elapsed();
    if (type != PACKET_MOD_LIST_FILE) {
        for (bool again = true; again && gNetworkType == NT_CLIENT && sListWanted; ) {
            again = false;
            for (struct WaitingPacket** at = &sWaitingPackets; *at; ) {
                struct WaitingPacket* w = *at;
                w->p.addr = p->addr;
                is = mod_list_take(&w->p);
                if (!sListWanted) { return true; } // it was the end of it, and all of them are gone
                if (is == MOD_LIST_EARLY) { at = &w->next; continue; }
                again = again || (is == MOD_LIST_NEW && w->p.buffer[0] == PACKET_MOD_LIST_ENTRY);
                *at = w->next;
                free(w);
            }
        }
    }
    if (gNetworkType != NT_CLIENT || !sListWanted) { return true; }
    u32 have, all;
    mod_list_count(&have, &all);
    if (have < all) { return true; }
    printf("mod list: all %u, asked %u times\\n", all, sListAsked);
    network_mod_list_stop();
    network_receive_mod_list_done(p);
    return true;
}

// Once the host has given up, or nothing at all has come back, ask again
void network_mod_list_update(void) {
    if (gNetworkType != NT_CLIENT || !sListWanted || sListAsked >= 20) { return; }
    f32 now = clock_elapsed();
    if (now - sListLastNew < (sListBegun || sWaitingPackets ? 6 : 25)) { return; }
    u32 have, all;
    mod_list_count(&have, &all);
    printf("mod list: %u of %u, asking again\\n", have, all);
    sListAsked++;
    sListLastNew = now;
    mod_list_ask();
}

void network_send_mod_list_request(void) {
"""),
     ("""    struct Packet p = { 0 };
    packet_init(&p, PACKET_MOD_LIST_REQUEST, true, PLMT_NONE);
    char version[MAX_VERSION_LENGTH] = { 0 };
    snprintf(version, MAX_VERSION_LENGTH, "%s", get_version());
    packet_write(&p, &version, sizeof(u8) * MAX_VERSION_LENGTH);

    network_send_to(PACKET_DESTINATION_SERVER, &p);
    LOG_INFO("sending mod list request");
""", """    network_mod_list_stop();
    sListWanted = true;
    sListAsked = 1;
    sListLastNew = clock_elapsed();
    mod_list_ask();
    LOG_INFO("sending mod list request");
"""))
edit("src/pc/network/packets/packet.h",
     ("void network_start_download_requests(void);\n", "void network_start_download_requests(void);\nbool network_mod_list_arrived(struct Packet* p);\nvoid network_mod_list_update(void);\nvoid network_mod_list_stop(void);\n"))
edit("src/pc/network/packets/packet.c",
     ("        } else if (p->orderedGroupId != 0) {\n", "        } else if (network_mod_list_arrived(p)) {\n            // looked at already\n        } else if (p->orderedGroupId != 0) {\n"))
edit("src/pc/network/network.c",
     ("        network_update_reliable();\n        packet_ordered_update();\n", "        network_update_reliable();\n        packet_ordered_update();\n        network_mod_list_update();\n"),
     ("    mods_clear(&gRemoteMods);\n", "    mods_clear(&gRemoteMods);\n    network_mod_list_stop();\n"))

# The texts of the port's own menus, in every language
import re
texts, lang = {}, None
for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../game/ps3/lang.txt"), encoding="utf-8"):
    line = line.rstrip("\n")
    if line.startswith("== "): lang = texts.setdefault(line[3:], {})
    elif line and line[0] != "#":
        key, text = line.split(" = ", 1)
        assert key not in lang, key
        lang[key] = text
shown = set(re.findall(r'\{ *"([^"]+)"', "".join(open(os.path.join(root, "src/pc/djui", f), encoding="utf-8").read() for f in ("djui_unicode.c", "jp_glyphs.h"))))
for name in sorted(f[:-4] for f in os.listdir(os.path.join(root, "lang")) if f.endswith(".ini")):
    t = texts[name]
    assert list(t) == list(texts["English"]), name + ": not the same keys as English"
    for key, text in t.items():
        assert re.findall("%.", text) == re.findall("%.", texts["English"][key]), name + " " + key + ": other placeholders"
        lost = sorted({c for c in text if ord(c) > 126 and c not in shown})
        assert not lost, name + " " + key + ": the font lacks " + " ".join(lost)
    path = os.path.join(root, "lang", name + ".ini")
    was = open(path, encoding="utf-8", newline="").read().split("\n\n[PS3]\n")[0].rstrip()
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(was + "\n\n[PS3]\n" + "".join('%s = "%s"\n' % (k, v.replace('"', '\\"')) for k, v in t.items()))

done.touch()
print("patch-game: ok")

# This stands there while packs are checked and loaded too, at every start
edit("data/dynos_gfx_init.cpp", ('"Generating DynOS Pack:\\n', '"Preparing DynOS Pack:\\n'))

# A script that fails 30 times a second: each failure left one value on Lua's stack, and every call to a script
# moves the whole stack twice to put the error handler at its bottom. After two minutes that was half of the game's
# time. The handler now goes right below the function, so what lies deeper costs nothing, and the leftovers go.
edit("src/pc/lua/smlua.c",
     ("    int errorHandlerIndex = 1;\n", "    int errorHandlerIndex = lua_gettop(L) - nargs - 1; // right below the function and what it is given\n"),
     ("int smlua_error_handler(lua_State* L) {\n", """#include "pc/utils/misc.h"

// The same message comes once in ten seconds, with how often it was. Writing a failure out 30 times a second,
// to the log and to the console, takes longer than the script itself.
u32 gSmLuaLogged = 0;

bool smlua_log_this(const char* text) {
    static struct { u32 hash, more; f32 at; } sSaid[64];
    u32 hash = 2166136261u;
    for (const char* c = text; *c; c++) { hash = (hash ^ (u8) *c) * 16777619u; }
    if (!hash) { hash = 1; }
    f32 now = clock_elapsed();
    int oldest = 0;
    for (int i = 0; i < 64; i++) {
        if (sSaid[i].hash == hash) {
            if (now - sSaid[i].at < 10) { sSaid[i].more++; return false; }
            if (sSaid[i].more) { printf("[LUA] %u more times:\\n", sSaid[i].more); }
            sSaid[i].more = 0;
            sSaid[i].at = now;
            gSmLuaLogged++;
            return true;
        }
        if (!sSaid[i].hash) { oldest = i; break; }
        if (sSaid[i].at < sSaid[oldest].at) { oldest = i; }
    }
    sSaid[oldest].hash = hash;
    sSaid[oldest].more = 0;
    sSaid[oldest].at = now;
    gSmLuaLogged++;
    return true;
}

int smlua_error_handler(lua_State* L) {
    u32 logged = gSmLuaLogged;
"""),
     ('        LOG_LUA("%s", lua_tostring(L, -1));\n    }\n    smlua_logline();\n',
      '        LOG_LUA("%s", lua_tostring(L, -1));\n        if (logged == gSmLuaLogged) { return 0; } // the same as a moment ago\n    }\n    smlua_logline();\n'),
     ("    audio_sample_destroy_pending_copies();\n", """    // No script is running here, so nothing belongs on the stack
    lua_Debug running;
    int left = lua_gettop(L);
    if (left && !lua_getstack(L, 0, &running)) {
        static u32 sLeft = 0;
        static f32 sLeftAt = 0;
        sLeft += left;
        lua_settop(L, 0);
        if (clock_elapsed() - sLeftAt > 30) {
            printf("lua: %u values left on the stack\\n", sLeft);
            sLeft = 0;
            sLeftAt = clock_elapsed();
        }
    }

    audio_sample_destroy_pending_copies();
"""))

edit("src/pc/lua/smlua.h",
     ("#define LOG_LUA(...) { \\\n    if (!gSmLuaSuppressErrors) { \\\n        printf(\"[LUA] \"); \\\n        printf(__VA_ARGS__); \\\n        printf(\"\\n\"); \\\n        smlua_mod_error(); \\\n        snprintf(gDjuiConsoleTmpBuffer, CONSOLE_MAX_TMP_BUFFER, __VA_ARGS__); \\\n        sys_swap_backslashes(gDjuiConsoleTmpBuffer); \\\n        djui_console_message_create(gDjuiConsoleTmpBuffer, CONSOLE_MESSAGE_ERROR); \\\n    } \\\n}\n",
      "extern u32 gSmLuaLogged;\nbool smlua_log_this(const char* text);\n\n#define LOG_LUA(...) { \\\n    if (!gSmLuaSuppressErrors) { \\\n        snprintf(gDjuiConsoleTmpBuffer, CONSOLE_MAX_TMP_BUFFER, __VA_ARGS__); \\\n        if (smlua_log_this(gDjuiConsoleTmpBuffer)) { \\\n            printf(\"[LUA] \"); \\\n            printf(__VA_ARGS__); \\\n            printf(\"\\n\"); \\\n            smlua_mod_error(); \\\n            snprintf(gDjuiConsoleTmpBuffer, CONSOLE_MAX_TMP_BUFFER, __VA_ARGS__); \\\n            sys_swap_backslashes(gDjuiConsoleTmpBuffer); \\\n            djui_console_message_create(gDjuiConsoleTmpBuffer, CONSOLE_MESSAGE_ERROR); \\\n        } \\\n    } \\\n}\n"))

edit("src/pc/lua/smlua_hooks.c",
     ("        bool init = object->curBhvCommand == object->initBhvCommand;\n", "        bool init = object->curBhvCommand == object->initBhvCommand;\n        int top = lua_gettop(L);\n"),
     ('                    (init ? "init" : "loop"), hooked->behaviorId\n                );\n                return;\n', '                    (init ? "init" : "loop"), hooked->behaviorId\n                );\n                lua_settop(L, top); // the error is still on the stack\n                return;\n'))

# Everything of the game a script ever touched stayed in a table for good: after a quarter of an hour in a lobby
# with many mods that is a lot, and the PS3 has little to spare. The table no longer keeps
# them alive: what no script holds any more goes with the next clean-up, and is made again when it is needed.
WEAK = '    lua_newtable(L);\n    lua_newtable(L);\n    lua_pushstring(L, "v");\n    lua_setfield(L, -2, "__mode");\n    lua_setmetatable(L, -2);\n'
edit("src/pc/lua/smlua_cobject.c",
     ("    lua_newtable(L);\n    gSmLuaCObjects = ", WEAK + "    gSmLuaCObjects = "),
     ("    lua_newtable(L);\n    gSmLuaCPointers = ", WEAK + "    gSmLuaCPointers = "))
# It looked at the first value on the stack instead of the one it had just found, so pointers were made anew each time
edit("src/pc/lua/smlua_utils.c",
     ("        CPointer *cptr = lua_touserdata(L, 1);\n", "        CPointer *cptr = lua_touserdata(L, -1);\n"))
edit("src/pc/lua/smlua_cobject.c",
     ("void smlua_cobject_init_globals(void) {\n", """int smlua_touched(void) { // for the log
    lua_State* L = gLuaState;
    if (!L || !gSmLuaCObjects) { return 0; }
    int top = lua_gettop(L), n = 0;
    lua_rawgeti(L, LUA_REGISTRYINDEX, gSmLuaCObjects);
    if (lua_istable(L, -1)) { for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1)) { n++; } }
    lua_settop(L, top);
    return n;
}

void smlua_cobject_init_globals(void) {
"""))

# What the mods share is sent once, when somebody joins, a packet for each value, and what does not get through in
# 22 seconds is given up on. A mod that counts on such a value then fails for the rest of the evening. So it is asked
# for once more after that; what had come already is recognized by its number and left alone.
edit("src/pc/network/packets/packet_lua_sync_table.c",
     ('#include "pc/debuglog.h"\n', '#include "pc/debuglog.h"\n#include "pc/utils/misc.h"\n\nstatic f32 sAskAgain = 0;\n'),
     ('    LOG_INFO("sending lua sync table request");\n}\n', """    LOG_INFO("sending lua sync table request");
    sAskAgain = clock_elapsed() + 25;
}

void network_lua_sync_table_update(void) {
    if (!sAskAgain || clock_elapsed() < sAskAgain) { return; }
    sAskAgain = 0;
    if (gNetworkType != NT_CLIENT || gLuaState == NULL || gNetworkPlayerServer == NULL) { return; }
    printf("asking for the mods' shared values once more\\n");
    network_send_lua_sync_table_request();
    sAskAgain = 0;
}
"""))
edit("src/pc/network/packets/packet.h",
     ("void network_send_lua_sync_table_request(void);\n", "void network_send_lua_sync_table_request(void);\nvoid network_lua_sync_table_update(void);\n"))
edit("src/pc/network/network.c",
     ("        network_mod_list_update();\n", "        network_mod_list_update();\n        network_lua_sync_table_update();\n"))
edit("src/pc/lua/smlua_cobject.c", ("int smlua_touched(void) { // for the log\n", '#include "lua_census.h"\n\nint smlua_touched(void) { // for the log\n'))

# Our own notices are as tall as their text, whatever the language
edit("src/pc/djui/djui_popup.c",
     ("    popup->text = text;\n", """    popup->text = text;
    if (!lines) {
        text->base.comp.width = 400 - 8;
        height = djui_text_count_lines(text, 10) * 32 + 32;
        djui_base_set_location(base, 8, -height);
        djui_base_set_size(base, 400, height);
    }
"""))

# Joining: say what is happening and how far it is, not just dots
edit("src/pc/network/packets/packet_mod_list.c",
     ("// Once the host has given up, or nothing at all has come back, ask again\n", """// For the joining screen: false before anything has come and once the list is through
bool network_mod_list_progress(u32* have, u32* all, bool* again) {
    if (!sListWanted || !sListBegun) { return false; }
    mod_list_count(have, all);
    *again = sListAsked > 1;
    return *all > 0;
}

// Once the host has given up, or nothing at all has come back, ask again
"""))
edit("src/pc/djui/djui_panel_join_message.c",
     ('#include "pc/configfile.h"\n', '#include "pc/configfile.h"\n#include "pc/mods/mods.h"\n'),
     ('        char tmp[DOWNLOAD_ESTIMATE_LENGTH + 4] = "";\n        switch (base->tag / DJUI_JOIN_MESSAGE_ELAPSE) {\n', """        extern bool network_mod_list_progress(u32* have, u32* all, bool* again);
        char tmp[320] = "", what[256] = "";
        u32 have = 0, all = 0;
        bool again = false;
        if (gDownloadEstimate[0] && gDownloadEstimate[0] != ' ') {
            snprintf(what, sizeof(what), "%s\\n%s", DLANG(PS3, DOWNLOADING), gDownloadEstimate);
        } else if (network_mod_list_progress(&have, &all, &again)) {
            snprintf(what, sizeof(what), DLANG(PS3, MOD_LIST), have, all);
            if (again) { snprintf(what + strlen(what), sizeof(what) - strlen(what), "\\n%s", DLANG(PS3, MOD_LIST_AGAIN)); }
            gDownloadProgress = (float) have / all;
        } else {
            snprintf(what, sizeof(what), "%s", gRemoteMods.entryCount ? DLANG(PS3, DOWNLOADING) : DLANG(PS3, CONNECTING));
        }
        switch (base->tag / DJUI_JOIN_MESSAGE_ELAPSE) {
"""),
     ('snprintf(tmp, DOWNLOAD_ESTIMATE_LENGTH + 4, "%s\\n...", gDownloadEstimate)', 'snprintf(tmp, sizeof(tmp), "%s\\n...", what)'),
     ('snprintf(tmp, DOWNLOAD_ESTIMATE_LENGTH + 4, "%s\\n.",   gDownloadEstimate)', 'snprintf(tmp, sizeof(tmp), "%s\\n.", what)'),
     ('snprintf(tmp, DOWNLOAD_ESTIMATE_LENGTH + 4, "%s\\n..",  gDownloadEstimate)', 'snprintf(tmp, sizeof(tmp), "%s\\n..", what)'))

# Counting a model's points for each one that is asked for made a mod's first use of its effects stop the game
edit("src/pc/lua/utils/smlua_gfx_utils.c",
     ("    if (offset >= vtx_get_count(vtx)) { return NULL; }\n\n    return &vtx[offset];", """    static Vtx *last = NULL;
    static u32 count = 0;
    if (vtx != last || offset >= count || memcmp(&vtx[count], SENTINEL_VTX, sizeof(Vtx)) != 0) {
        count = vtx_get_count(vtx);
        last = vtx;
    }
    if (offset >= count) { return NULL; }

    return &vtx[offset];"""))

# A list of numbers a mod keeps after making an animation of it takes 16 bytes for each, 7 MB in one mod. The game has
# them in 2 bytes, so the list is emptied and reads them from there. Changing it brings its own numbers back.
edit("src/pc/lua/utils/smlua_anim_utils.c",
     ("void smlua_anim_util_register_animation(", """const u16 *smlua_anim_util_numbers(const char *name, bool index, u32 *count) {
    struct CustomAnimation *node = name ? get_custom_animation_node(name) : NULL;
    if (!node) { return NULL; }
    *count = index ? node->anim->indexLength : node->anim->valuesLength;
    return (const u16 *) (index ? node->anim->index : node->anim->values);
}

void smlua_anim_util_register_animation("""))
edit("src/pc/lua/smlua_functions.c",
     ("static u16 *smlua_to_u16_list(", '#include "lua_lists.h"\n\nstatic u16 *smlua_to_u16_list('),
     ("    u32 valuesLength = 0;\n    u16 *values = (u16 *) smlua_to_u16_list(L, 7, &valuesLength);", "    lua_list_restore(L, 7);\n    lua_list_restore(L, 8);\n    u32 valuesLength = 0;\n    u16 *values = (u16 *) smlua_to_u16_list(L, 7, &valuesLength);"),
     ("    smlua_anim_util_register_animation(name, flags, animYTransDivisor, startFrame, loopStart, loopEnd, values, valuesLength, index, indexLength);\n", """    smlua_anim_util_register_animation(name, flags, animYTransDivisor, startFrame, loopStart, loopEnd, values, valuesLength, index, indexLength);
    extern const u16 *smlua_anim_util_numbers(const char *name, bool index, u32 *count);
    for (int i = 0; i < 2; i++) {
        u32 count = 0;
        const u16 *numbers = smlua_anim_util_numbers(name, i, &count);
        if (numbers) { lua_list_replace(L, 7 + i, numbers, count); }
    }
"""))

# A function that a mod hands over, or that an object or a model of a mod calls, was kept forever, once more for each
# call: 75,358 in one evening, and with them the lists they use. It is let go once it is on the stack or done.
edit("src/engine/behavior_script.c",
     ("    lua_rawgeti(gLuaState, LUA_REGISTRYINDEX, funcRef);\n", "    lua_rawgeti(gLuaState, LUA_REGISTRYINDEX, funcRef);\n    luaL_unref(gLuaState, LUA_REGISTRYINDEX, funcRef);\n"))
edit("src/game/mario_misc.c",
     ("    lua_rawgeti(L, LUA_REGISTRYINDEX, funcRef);\n", "    lua_rawgeti(L, LUA_REGISTRYINDEX, funcRef);\n    luaL_unref(L, LUA_REGISTRYINDEX, funcRef);\n"))
edit("src/pc/lua/smlua_functions_autogen.c",
     ("    gfx_parse(cmd, func);\n", "    gfx_parse(cmd, func);\n    if (func) { luaL_unref(L, LUA_REGISTRYINDEX, func); }\n"),
     *[(f"    smlua_push_object(L, LOT_OBJECT, {f}(behaviorId, modelId, x, y, z, objSetupFunction), NULL);\n",
        f"    smlua_push_object(L, LOT_OBJECT, {f}(behaviorId, modelId, x, y, z, objSetupFunction), NULL);\n    if (objSetupFunction) {{ luaL_unref(L, LUA_REGISTRYINDEX, objSetupFunction); }}\n") for f in ("spawn_sync_object", "spawn_non_sync_object")])
# What the mod's function gives back for each command of a model stayed on the stack, thousands of them
edit("src/pc/lua/utils/smlua_gfx_utils.c",
     ("""                if (lua_type(L, -1) == LUA_TBOOLEAN && smlua_to_boolean(L, -1)) {
                    return;
                }
                break;
""", """                bool stop = lua_type(L, -1) == LUA_TBOOLEAN && smlua_to_boolean(L, -1);
                lua_pop(L, 1);
                if (stop) { return; }
                break;
"""))
edit("src/pc/lua/smlua_utils.c",
     ("        lua_rawgeti(L, LUA_REGISTRYINDEX, table);\n", "        lua_rawgeti(L, LUA_REGISTRYINDEX, table);\n        luaL_unref(L, LUA_REGISTRYINDEX, table);\n"))
# Why CoopNet took the player out of a lobby, for the log
edit("src/pc/network/coopnet/coopnet.c",
     ("static void coopnet_on_error(enum MPacketErrorNumber error, uint64_t tag) {\n", "static void coopnet_on_error(enum MPacketErrorNumber error, uint64_t tag) {\n    printf(\"coopnet: error %d, about player %d\\n\", (int) error, error == MERR_PEER_FAILED ? (int) coopnet_user_id_to_local_index(tag) : -1);\n"))

# Mods with scripts compiled on a PC: the bytes of their numbers are the other way round, tools/lua-fast.sh turns them.
# Such a mod brings each script for 32 and for 64 bits, the check of the pointer's size below these still takes one.
edit("src/pc/lua/smlua.c",
     ("        if (bom11 != LUA_BOM_11) {\n", "        if (bom11 != LUA_BOM_11 && __builtin_bswap64(bom11) != LUA_BOM_11) {\n"),
     ("        if (bom19 != LUA_BOM_19) {\n", "        if (bom19 != LUA_BOM_19 && __builtin_bswap64(bom19) != LUA_BOM_19) {\n"))

# Where the time goes (game/ps3/slow_log.c)
edit("src/pc/pc_main.c",
     ("void produce_interpolation_frames_and_delay(void) {\n", '#include "slow_log.h"\n\nvoid produce_interpolation_frames_and_delay(void) {\n'),
     ("                precise_delay_f64(delay);\n", "                SLOW(SLOW_PAUSE, precise_delay_f64(delay));\n"),
     ("        sFrameTimeStart += sFrameTime;\n    }\n", "        sFrameTimeStart += sFrameTime;\n    }\n    extern double rsx_video_keep_step(double start, double now, double step, int pictures);\n    sFrameTimeStart = rsx_video_keep_step(sFrameTimeStart, curTime, sFrameTime, shouldDelay ? get_num_frames_to_draw(sFrameTimeStart, refreshRate) : 0);\n"),
     ("    CTX_EXTENT(CTX_NETWORK, network_update);\n", "    slow_picture();\n    SLOW(SLOW_NET, CTX_EXTENT(CTX_NETWORK, network_update));\n"),
     ("    CTX_EXTENT(CTX_GAME_LOOP, game_loop_one_iteration);\n\n    CTX_EXTENT(CTX_SMLUA, smlua_update);\n", "    SLOW(SLOW_GAME, CTX_EXTENT(CTX_GAME_LOOP, game_loop_one_iteration); CTX_EXTENT(CTX_SMLUA, smlua_update));\n"),
     ("    CTX_EXTENT(CTX_RENDER, produce_interpolation_frames_and_delay);\n", "    SLOW(SLOW_DRAW, CTX_EXTENT(CTX_RENDER, produce_interpolation_frames_and_delay));\n"))
edit("src/pc/lua/smlua.c",
     ("int smlua_pcall(lua_State* L, int nargs, int nresults, UNUSED int errfunc) {\n", '#include "slow_log.h"\n\nint smlua_pcall(lua_State* L, int nargs, int nresults, UNUSED int errfunc) {\n    static int inside = 0;\n    const u32 since = slow_now();\n    inside++;\n'),
     ("    lua_remove(L, errorHandlerIndex);\n    return rc;\n", "    lua_remove(L, errorHandlerIndex);\n    if (!--inside) { gSlow[SLOW_SCRIPTS] += slow_now() - since; }\n    return rc;\n"))
edit("data/dynos_mgr_tex.cpp",
     ("    if (aData->mFile) {\n        FILE *_File = f_open_r(aData->mFile);\n", "    if (aData->mFile) {\n        u32 _Since = slow_now();\n        FILE *_File = f_open_r(aData->mFile);\n"),
     ("        if (_File) { f_close(_File); }\n        if (!_Ok) { free(_Read); return NULL; }\n", "        if (_File) { f_close(_File); }\n        gSlow[SLOW_READ] += slow_now() - _Since;\n        gSlowReads++;\n        if (!_Ok) { free(_Read); return NULL; }\n"),
     ('#include "tex_packs.h"\nextern "C" bool gfx_rsx_upload_ps3', '#include "tex_packs.h"\nextern "C" {\n#include "slow_log.h"\n}\nextern "C" bool gfx_rsx_upload_ps3'))
