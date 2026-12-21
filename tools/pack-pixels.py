#!/usr/bin/env python3
"""Compresses coopdx's fonts and logo inside the generated .inc.c files (33 MB of pixels become
about 2 MB). packed_pixels.c reads them. Usage: pack-pixels.py <build/us_pc/textures>"""
import pathlib, re, struct, sys, zlib
root = pathlib.Path(sys.argv[1])
files = sorted(root.glob("custom_font/*.rgba32.inc.c")) + [root / "segment2/custom_coopdx_logo.rgba32.inc.c"]
assert len(files) == 9, files
before = after = 0
for f in files:
    raw = bytes(int(x, 0) for x in re.findall(r"0[xX][0-9a-fA-F]+|\d+", f.read_text()))
    if raw.startswith(b"PS3ZPIX1"): continue
    assert len(raw) >= 131072 and len(raw) % 131072 == 0, (f, len(raw))
    z = zlib.compress(raw, 9)
    assert zlib.decompress(z) == raw
    out = b"PS3ZPIX1" + struct.pack(">I", len(z)) + z
    f.write_text("\n".join(",".join("%d" % b for b in out[i:i + 32]) + "," for i in range(0, len(out), 32)) + "\n")
    before += len(raw); after += len(out)
print("pack-pixels: %d files, %d -> %d bytes" % (len(files), before, after))
