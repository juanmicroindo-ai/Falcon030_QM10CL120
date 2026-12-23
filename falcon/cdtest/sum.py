import sys,struct
f=open(sys.argv[1],'rb'); f.seek(16*2048); d=f.read(1024*2048); s=0
for (w,) in struct.iter_unpack('>I',d): s=(((s<<1)|(s>>31))+w)&0xffffffff
print(hex(s))
