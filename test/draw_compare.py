# Compares two recordings from draw_compare.c
import sys, struct, array
def load(p):
    b = open(p, 'rb').read(); o = 0; r = []
    while o < len(b):
        t, n = struct.unpack_from('=II', b, o); r.append((t, b[o + 8:o + 8 + n])); o += 8 + n
    return r
a, b = load(sys.argv[1]), load(sys.argv[2])
if len(a) != len(b): sys.exit(f'FAIL: {len(a)} calls against {len(b)}')
floats = off = 0; worst = 0
for i, ((t, x), (u, y)) in enumerate(zip(a, b)):
    if t != u or len(x) != len(y): sys.exit(f'FAIL: call {i} is {t} ({len(x)}) against {u} ({len(y)})')
    if t < 100:
        if x != y: sys.exit(f'FAIL: call {i} (kind {t}) has other values')
        continue
    p, q = array.array('f', x), array.array('f', y); floats += len(p)
    if x == y: continue
    for f, g in zip(p, q):
        if f != g:
            d = abs(f - g) / max(1, abs(f)); worst = max(worst, d)
            if not d <= 1.01 / 255: sys.exit(f'FAIL: call {i}: {f} against {g}')
            off += d > 1e-5
print(f'same: {len(a)} calls, {floats} numbers, {off} a shade apart, largest difference {worst:.2g}')
if off > floats / 1000: sys.exit('FAIL: too many shades apart')
