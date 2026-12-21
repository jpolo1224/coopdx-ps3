#!/usr/bin/env python3
# PS3 edits to a coopdx checkout. Each must match exactly once, so an upstream change stops the build.
import sys, pathlib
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
edit("src/game/memory.h", ("#define GFX_POOL_SIZE      0x400000", "#ifdef TARGET_PS3\n#define GFX_POOL_SIZE      0x80000\n#else\n#define GFX_POOL_SIZE      0x400000"),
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
     "No rom detected. Copy your own Super Mario 64 (U) [!].z64 to dev_hdd0/game/COOPDX001/USRDIR and start the game again"))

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

# Use the player's ROM where they put it, without a second copy.
edit("src/pc/rom_checker.cpp",
     ("            // Copy the rom to the user path\n", "#ifdef TARGET_PS3\n            destPath = romPath;\n#endif\n            // Copy the rom to the user path\n"))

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

done.touch()
print("patch-game: ok")
