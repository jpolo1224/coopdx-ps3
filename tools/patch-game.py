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
done.touch()
print("patch-game: ok")
