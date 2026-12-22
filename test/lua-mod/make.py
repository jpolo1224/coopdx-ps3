#!/usr/bin/env python3
# make.py <coopdx folder> <where to put the mod>: writes ps3-check, a mod that runs through what mods can do
# and prints each result as "LT name = value". Run it on a PC and on the PS3 and compare with compare.py.
import re, sys, shutil, os, struct, math
G, OUT = sys.argv[1:]
here = os.path.dirname(os.path.abspath(__file__))
d = os.path.join(OUT, 'ps3-check')
os.makedirs(d + '/sound', exist_ok=True)
shutil.copy(here + '/ps3-check/main.lua', d + '/main.lua')
structs, cur = {}, None
for l in open(G + '/autogen/lua_definitions/structs.lua'):
    m = re.match(r'--- @class (\w+)', l)
    if m: cur = structs.setdefault(m[1], []); continue
    m = re.match(r'--- @field public (\w+) (integer|number|boolean)\b(?!\[)', l)
    if m and cur is not None: cur.append((m[1], m[2][0]))
want = 'MarioState Object GraphNodeObject Camera Controller MarioBodyState Surface AnimInfo Area NetworkPlayer LakituState ServerSettings GameServerSettings DisplaySettings PlayerPalette Character GraphNode CameraFOVStatus FirstPersonCamera'.split()
with open(d + '/b-fields.lua', 'w') as f:
    f.write('gCheckFields = {\n')
    for s in want:
        if s in structs: f.write('  %s = {%s},\n' % (s, ','.join('{"%s","%s"}' % x for x in structs[s])))
    f.write('}\n')
n = 11025
data = b''.join(struct.pack('>h', int(9000 * math.sin(i / 8) * math.exp(-i / 4000))) for i in range(n))
chunk = lambda k, b: k + struct.pack('>I', len(b)) + b + b'\0' * (len(b) & 1)
rate = bytes.fromhex('400dac44000000000000') # 22050 as an 80 bit number
body = b'AIFF' + chunk(b'COMM', struct.pack('>hIh', 1, n, 16) + rate) + chunk(b'SSND', bytes(8) + data)
for name in ('beep', 'tune'): open(d + '/sound/%s.aiff' % name, 'wb').write(chunk(b'FORM', body))
