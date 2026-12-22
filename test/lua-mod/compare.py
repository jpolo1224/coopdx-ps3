#!/usr/bin/env python3
# compare.py <pc log> <ps3 log>: the last run in each; numbers may differ by rounding only
import re, sys
def load(p):
    r, order = {}, []
    for l in open(p, errors='replace'):
        m = re.search(r'LT (\S+) = (.*?)\s*$', l)
        if not m: continue
        if m[1] == 'start': r, order = {}, []
        if m[1] not in r: order.append(m[1])
        r[m[1]] = m[2]
    return r, order
def near(a, b):
    if a == b: return True
    x, y = re.findall(r'-?\d+\.\d+|-?\d+|[^\d]+', a), re.findall(r'-?\d+\.\d+|-?\d+|[^\d]+', b)
    if len(x) != len(y): return False
    for p, q in zip(x, y):
        if p == q: continue
        if '.' not in p or '.' not in q: return False
        p, q = float(p), float(q)
        if abs(p - q) > 0.02 + 1e-5 * max(abs(p), abs(q)): return False
    return True
a, order = load(sys.argv[1]); b, other = load(sys.argv[2])
bad = [k for k in order if k in b and not near(a[k], b[k])]
for k in bad: print('DIFFERS %s\n   pc:  %s\n   ps3: %s' % (k, a[k][:300], b[k][:300]))
print('only pc: ', [k for k in order if k not in b][:40]); print('only ps3:', [k for k in other if k not in a][:40])
print('%d on the pc, %d on the ps3, %d differ, errors: pc %d, ps3 %d' % (len(a), len(b), len(bad), sum('ERROR' in v for v in a.values()), sum('ERROR' in v for v in b.values())))
print('finished: pc %s, ps3 %s' % ('end' in a, 'end' in b))
