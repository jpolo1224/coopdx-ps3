#!/usr/bin/env python3
# coopdx ships its sound tables ready-made for 64-bit PCs. The PS3's structures have the same layout
# with the bytes the other way round: turn every number in them, and leave samples, sequences and
# envelopes (already big-endian) alone. sound-be.py <build/us_pc/sound>
import struct, sys, pathlib
d = pathlib.Path(sys.argv[1])

class Table:
    def __init__(s, name):
        s.src = (d / name).read_bytes(); s.out = bytearray(s.src); s.done = {}
    def num(s, at, fmt):
        n = struct.calcsize("<" + fmt)
        if at in s.done: assert s.done[at] == fmt, (hex(at), fmt, s.done[at])
        s.done[at] = fmt
        v, = struct.unpack_from("<" + fmt, s.src, at)
        s.out[at:at + n] = s.src[at:at + n][::-1]
        return v
    def header(s):
        s.num(0, "H")
        return [(s.num(8 + i * 16, "Q"), s.num(16 + i * 16, "I")) for i in range(s.num(2, "H"))]

def bank(t, start, length):
    base, seen, end = start + 16, set(), start + length
    ninst, ndrum, shared, date = (t.num(start + 4 * i, "I") for i in range(4))
    assert ninst < 256 and ndrum < 256 and shared < 2, (hex(start), ninst, ndrum, shared)
    def sound(at):
        sample = t.num(at, "Q")
        tuning = t.num(at + 8, "f")
        if not sample: return
        assert 0 < tuning < 64, tuning
        p = base + sample
        assert p < end
        if p in seen: return
        seen.add(p)
        t.num(p + 8, "Q"); loop = base + t.num(p + 16, "Q"); book = base + t.num(p + 24, "Q"); t.num(p + 32, "I")
        assert loop < end and book < end
        order, npred = t.num(book, "i"), t.num(book + 4, "i")
        assert order == 2 and 1 <= npred <= 8, (order, npred)
        for i in range(8 * order * npred): t.num(book + 8 + 2 * i, "h")
        t.num(loop, "I"); t.num(loop + 4, "I"); t.num(loop + 12, "I")
        if t.num(loop + 8, "I"):
            for i in range(16): t.num(loop + 16 + 2 * i, "h")
    drums = t.num(base, "Q")
    for i in range(ninst):
        p = t.num(base + 8 + 8 * i, "Q")
        if not p or p in seen: continue
        seen.add(p)
        assert base + p < end and base + t.num(base + p + 8, "Q") < end
        for k in range(3): sound(base + p + 16 + 16 * k)
    for i in range(ndrum):
        p = t.num(base + drums + 8 * i, "Q")
        assert p and base + p < end
        if ("drum", p) in seen: continue
        seen.add(("drum", p))
        sound(base + p + 8)
        assert base + t.num(base + p + 24, "Q") < end
    return ninst, ndrum

def write(name, data):
    (d / (name + ".inc.c")).write_text(",\n".join(",".join("0x%02x" % b for b in data[i:i + 16]) for i in range(0, len(data), 16)) + "\n")

ctl = Table("sound_data.ctl")
counts = [bank(ctl, *e) for e in ctl.header()]
tbl, seq = Table("sound_data.tbl"), Table("sequences.bin")
tbl.header(); nseq = len(seq.header())
sets = Table("bank_sets")
for i in range(nseq): assert nseq * 2 <= sets.num(2 * i, "H") < len(sets.src)
for t, name in ((ctl, "sound_data.ctl"), (tbl, "sound_data.tbl"), (seq, "sequences.bin"), (sets, "bank_sets")): write(name, t.out)
print("sound-be: ok, %d banks, %d instruments, %d drums, %d sequences" % (len(counts), sum(c[0] for c in counts), sum(c[1] for c in counts), nseq))
