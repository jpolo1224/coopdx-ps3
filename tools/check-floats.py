#!/usr/bin/env python3
"""objdump -d <program> | check-floats.py: fails if a float is read or written at an offset that is not a multiple of 4.
The PS3 stops the program there (an alignment exception)."""
import re, sys
name, bad, seen = "?", [], 0
for l in sys.stdin:
    m = re.match(r"^[0-9a-f]+ <(.+)>:$", l)
    if m: name = m.group(1); continue
    m = re.search(r"\t(l|st)f[sd]u?\s+f\d+,(-?\d+)\(r\d+\)", l)
    if m:
        seen += 1
        if int(m.group(2)) % 4: bad.append(name + " | " + " ".join(l.split()))
if seen < 1000: sys.exit("check-floats: only %d floats seen, the listing is not what it should be" % seen)
print("== %d reads and writes of floats, %d at a bad offset" % (seen, len(bad)))
if bad: sys.exit("\n".join(bad[:20]))
