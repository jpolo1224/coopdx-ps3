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
done.touch()
print("patch-game: ok")
