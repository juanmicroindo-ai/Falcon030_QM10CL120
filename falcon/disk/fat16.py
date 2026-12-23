# Minimal FAT16 reader (disk images with a partition offset). Used by mkdisk.py
import struct,os,sys
def openv(p):
    f=open(p,'rb'); h=f.read(512*4096)
    for o in range(0,512*4096,512):
        b=h[o:o+512]
        if b[11:13]==b'\0\2' and b[13] in(1,2,4,8,16,32,64) and b[16]==2 and b[21]==0xf8: break
    else:
        for o in range(0,512*4096,512):
            b=h[o:o+512]
            if struct.unpack('<H',b[11:13])[0] in(512,1024,2048,4096) and b[13] in(1,2,4) and b[16]==2: break
        else: raise SystemExit('no BPB '+p)
    bps,spc,res,nf,nr,ts,md,spf=struct.unpack('<HBHBHHBH',b[11:24]); return f,o,h[:o+512],bps,spc,res,nf,nr,spf,ts
def tree(p):
    f,ST,h,bps,spc,res,nf,nr,spf,ts=openv(p); CL=bps*spc; f.seek(ST+res*bps); fat=f.read(spf*bps); root=ST+(res+nf*spf)*bps; data=root+nr*32
    def rd(c):
        o=b''
        while 2<=c<0xfff0: f.seek(data+(c-2)*CL); o+=f.read(CL); c=struct.unpack('<H',fat[c*2:c*2+2])[0]
        return o
    def t(d):
        r={}
        for i in range(0,len(d),32):
            e=d[i:i+32]
            if len(e)<32 or e[0]==0: break
            if e[0] in(0xe5,46) or e[11]&8: continue
            n=e[:8].decode('latin1').strip(); x=e[8:11].decode('latin1').strip(); n+='.'+x if x else ''
            c,s=struct.unpack('<HI',e[26:32]); r[n]=t(rd(c)) if e[11]&16 else rd(c)[:s]
        return r
    f.seek(root); return t(f.read(nr*32))
def size(t): return sum(size(v) if isinstance(v,dict) else len(v) for v in t.values())
def show(t,d=0,m=2):
    for k,v in t.items():
        print('  '*d+k,'%d KB'%((size(v) if isinstance(v,dict) else len(v))//1024),'/' if isinstance(v,dict) else '')
        if isinstance(v,dict) and d<m-1: show(v,d+1,m)
if __name__=='__main__':
    for p in sys.argv[1:]: t=tree(p); print('####',p,size(t)//1024,'KB'); show(t)
