# Builds FALCON_FREE.VHD (64 MB, FAT16) from a formatted template image:
#   mkdisk.py template.vhd BETADOS_folder output.vhd
# The template only supplies the partition table and the boot sector. BETADOS_folder is the unpacked BetaDOS 2.90 (freeware).
import struct,os,sys; from fat16 import *
SRC,BD,OUT=sys.argv[1:4]; H=os.path.dirname(os.path.abspath(__file__))+'/../'
rb=lambda p:open(p,'rb').read(); up=lambda n:n.upper()
readme=rb(os.path.dirname(os.path.abspath(__file__))+'/README.TXT').replace(b'\r',b'').replace(b'\n',b'\r\n')
def folder(p): return {up(n):folder(p+'/'+n) if os.path.isdir(p+'/'+n) else rb(p+'/'+n) for n in sorted(os.listdir(p))}
cfg=b'; BetaDOS: SCSI CD-ROM as drive R\r\n*BOS, c:\\auto\\cdscsi.bos, A:2\r\n*DOS, c:\\auto\\bd_9660f.dos, R:A\r\n'
T={'AUTO':{'BETADOS.PRG':rb(BD+'/AUTO/BETADOS.PRG'),'BDCONFIG.SYS':cfg,'CDSCSI.BOS':rb(H+'cdscsi/CDSCSI.BOS'),'BD_9660F.DOS':rb(BD+'/AUTO/BD_9660F.DOS')},
   'README.TXT':readme,'CDTEST':{'CDTEST.TOS':rb(H+'CDTEST.TOS')},'FPU':{n:rb(H+n) for n in('FPUTEST.TOS','FPUBENCH.TOS','FPUDEMO2.TOS')},
   'MIDITEST':{'MIDITEST.TOS':rb(H+'MIDITEST.TOS')},'BETADOS':folder(BD)}
f,ST,hdr,bps,spc,res,nf,nr,spf,ts=openv(SRC); size_=os.path.getsize(SRC); CL=bps*spc; f.seek(ST); resv=f.read(res*bps); f0=f.read(4); root=ST+(res+nf*spf)*bps; data=root+nr*32
need=lambda t:sum((max(1,-(-(2+len(v))*32//CL))+need(v)) if isinstance(v,dict) else -(-len(v)//CL) for v in t.values())
ncl=(size_-data)//CL; print('clusters',need(T),'of',min(ncl,spf*bps//2-2),'CL',CL,'KB',size(T)//1024); assert need(T)<min(ncl,spf*bps//2-2)
img=bytearray(size_); img[:len(hdr)]=hdr; img[ST:ST+len(resv)]=resv; fat=bytearray(spf*bps); fat[:4]=f0; nxt=[2]; DT=struct.pack('<HH',0x9800,(46<<9)|(12<<5)|22)
def alloc(k):
    c=nxt[0]; nxt[0]+=k
    for i in range(k): struct.pack_into('<H',fat,(c+i)*2,0xffff if i==k-1 else c+i+1)
    return c
def wr(c,d): img[data+(c-2)*CL:data+(c-2)*CL+len(d)]=d
def ent(n,a,c,s):
    if n in('.','..'): nm=n.ljust(11)
    else: p=n.split('.'); assert len(p)<=2 and len(p[0])<=8 and (len(p)<2 or len(p[1])<=3),n; nm=p[0].ljust(8)+(p[1] if len(p)>1 else '').ljust(3)
    return nm.encode('latin1')+bytes([a])+b'\0'*10+DT+struct.pack('<HI',c,s)
def items(t,me):
    o=b''
    for q,v in t.items():
        if isinstance(v,dict):
            c=alloc(max(1,-(-(2+len(v))*32//CL))); wr(c,ent('.',16,c,0)+ent('..',16,me,0)+items(v,c)); o+=ent(q,16,c,0)
        else:
            c=0
            if v: c=alloc(-(-len(v)//CL)); wr(c,v)
            o+=ent(q,32,c,len(v))
    return o
r=b'FALCONFREE '+b'\x08'+b'\0'*10+DT+b'\0'*6+items(T,0); assert len(r)<=nr*32; img[root:root+len(r)]=r
for i in range(nf): img[ST+(res+i*spf)*bps:ST+(res+(i+1)*spf)*bps]=fat
out=OUT; open(out,'wb').write(img); print('read back OK:',tree(out)==T); show(tree(out))
