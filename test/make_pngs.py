import struct,sys,zlib,random
random.seed(1); out=open(sys.argv[1],'wb'); n=0
def chunk(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
for (w,h) in ((128,128),(65,130),(300,17),(2048,8),(1100,90),(256,64)):
    for ct,ch in ((0,1),(2,3),(3,1),(4,2),(6,4)):
        for depth in (8,16):
            if ct==3 and depth==16: continue
            for level,strategy in ((0,0),(1,0),(9,0),(9,4),(6,2)):
                bpp=ch*depth//8; raw=bytearray(); prev=bytes(w*bpp)
                for y in range(h):
                    row=bytes(((x*(k+1)*200//(w*bpp)+y*(3 if k else 1)+(random.randrange(9) if n%3 else 0))&255) for x in range(w) for k in range(bpp))
                    f=random.randrange(5); e=bytearray([f])
                    for i in range(w*bpp):
                        a=row[i-bpp] if i>=bpp else 0; b=prev[i]; c=prev[i-bpp] if i>=bpp else 0
                        p=a+b-c; pa,pb,pc=abs(p-a),abs(p-b),abs(p-c)
                        e.append((row[i]-(0,a,b,(a+b)>>1,a if pa<=pb and pa<=pc else b if pb<=pc else c)[f])&255)
                    raw+=e; prev=row
                z=zlib.compressobj(level,8,15,8,strategy); d=z.compress(bytes(raw[:len(raw)//2]))
                d+=z.flush(zlib.Z_SYNC_FLUSH if n%2 else zlib.Z_NO_FLUSH)+z.compress(bytes(raw[len(raw)//2:]))+z.flush()
                out.write(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,depth,ct,0,0,0)))
                if ct==3: out.write(chunk(b'PLTE',bytes(range(256))*3)+chunk(b'tRNS',bytes(random.randrange(256) for _ in range(200))))
                step=len(d) if n%4 else random.randrange(1,900)
                for i in range(0,len(d),step): out.write(chunk(b'IDAT',d[i:i+step]))
                out.write(chunk(b'IEND',b'')); n+=1
print(n,'pictures')
