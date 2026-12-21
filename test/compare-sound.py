# Same sound from both builds? Allows a rounding step or two, and refuses silence.
import array, glob, sys
bad = 0; files = sorted(glob.glob("pc-*.pcm")); assert files
for f in files:
    a, b = (array.array("h", open(n, "rb").read()) for n in (f, "ppc" + f[2:]))
    loud = max(map(abs, a)); off = max(abs(x - y) for x, y in zip(a, b))
    ok = len(a) == len(b) and loud > 500 and off <= 4
    print("%-22s loudest %5d  largest difference %5d  %s" % (f[3:], loud, off, "same" if ok else "DIFFERENT")); bad |= not ok
sys.exit(bad)
