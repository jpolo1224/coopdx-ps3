#!/bin/bash
# run-add-files.sh <coopdx folder> <scratch folder>
set -e; cd "$(dirname "$0")/.."; W=$(mktemp -d "$2/add.XXXXXX")
clang -g -w -O1 -fsanitize=address,undefined -fno-sanitize=alignment -I"$1/src" -Igame/ps3 test/add_files_test.c "$1/src/pc/utils/miniz/miniz.c" -o "$W/t"
python3 -I - "$W" <<'P'
import sys,os,zipfile,subprocess,random
W=sys.argv[1]; D=W+'/usb0/coopdx'; D1=W+'/usb1/coopdx'; U=W+'/user'; os.makedirs(D); os.makedirs(D1); os.makedirs(U)
R=random.Random(4); blob=lambda n: R.randbytes(n//2)+bytes(n-n//2)
want={}
def put(p,b): os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(b)
def z(name,files,to,dirs=False,base='',d=D):
    with zipfile.ZipFile(f'{d}/{name}','w',zipfile.ZIP_DEFLATED) as f:
        if dirs:
            for x in sorted({n.split('/')[0]+'/' for n in files}): f.writestr(x,b'')
        for n,b in files.items():
            i=zipfile.ZipInfo('x'); i.filename=n; i.compress_type=zipfile.ZIP_DEFLATED; f.writestr(i,b)
            if to: want[f'{to}/{base}'+n.replace('\\','/')]=b
z('with folders.zip',{'big/main.lua':b'a','big/actors/x.bin':blob(300000),'big/sound/a.ogg':blob(70001)},'mods',True)
z('no folders.ZIP',{'other/main.lua':b'b','other/levels/deep/er/y.lvl':blob(999)},'mods')
z('loose.zip',{'main.lua':b'c','textures/t.tex':blob(5000)},'mods',base='loose/')
z('one file.zip',{'single.lua':b'd'*70000},'mods')
z('pack.zip',{'HD Pack/actors/mario.png':blob(40000),'HD Pack/bin/z.bin':b''},'dynos/packs',d=D1)
z('loose pack.zip',{'actors/m.png':b'1','readme.txt':b'2'},'dynos/packs',base='loose pack/',d=D1)
z('windows.zip',{'win\\main.lua':b'e','win\\sub\\a.png':b'f'},'mods')
z('dots.zip',{'dots/main.lua':b'g','dots/what..png':b'h'},'mods')
z('evil.zip',{'evil/main.lua':b'x','../../escaped.lua':b'x'},None); z('evil2.zip',{'/abs/main.lua':b'x'},None); z('text.zip',{'a/readme.txt':b'x'},None)
z('mac.zip',{'m/main.lua':b'i'},'mods')
with zipfile.ZipFile(D+'/mac.zip','a') as f: f.writestr('__MACOSX/m/._main.lua',b'junk')
open(D+'/broken.zip','wb').write(open(D+'/with folders.zip','rb').read()[:-9000])
for p,b in {'Folder Mod/main.lua':b'j','Folder Mod/a/b/c.bin':blob(65536)}.items(): put(f'{D}/{p}',b); want['mods/'+p]=b
for p,b in {'Folder Pack/actors/q/w.png':blob(32768*3)}.items(): put(f'{D}/{p}',b); want['dynos/packs/'+p]=b
put(D+'/plain.lua',b'k'); want['mods/plain.lua']=b'k'; put(D1+'/red.ini',b'l'); want['palettes/red.ini']=b'l'
put(D+'/notes/readme.txt',b'x'); put(D+'/._junk.zip',b'x'); put(D+'/photo.jpg',b'x'); put(U+'/mods/plain.lua',b'old')
out=subprocess.run([W+'/t',W,U],capture_output=True,text=True); print(out.stdout,out.stderr[-1500:]); assert out.returncode==0
res={l.split('|')[0]:l.split('|')[1:] for l in out.stdout.splitlines()}
bad={'evil.zip','evil2.zip','text.zip','broken.zip'}
assert list(res)==sorted(res,key=str.lower); assert len(res)==17,len(res); assert all((r[1]=='0')==(n in bad) for n,r in res.items()); assert all(r[2]=='ok' for r in res.values())
got={}
for r,_,fs in os.walk(U):
    for f in fs: got[os.path.relpath(r+'/'+f,U)]=open(r+'/'+f,'rb').read()
assert got==want,(set(got)^set(want),[k for k in got if got[k]!=want.get(k)]); assert not os.path.exists(W+'/escaped.lua')
print('PASS:',len(got),'files')
P
