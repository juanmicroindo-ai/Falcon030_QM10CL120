# 720 KB .ST floppy image with one file: st.py file output.ST
import sys,struct,os
d=open(sys.argv[1],'rb').read(); n,x=os.path.basename(sys.argv[1]).split('.')
b=bytearray(512*1440); struct.pack_into('<HBHBHHBHHH',b,11,512,2,1,2,112,1440,0xF9,3,9,2); b[0:3]=b'\xeb\x34\x90'; b[8:11]=b'\x12\x34\x56'
f=bytearray(1536)
def s(i,v):
    o=i*3//2; w=f[o]|f[o+1]<<8; w=(w&0x000f|v<<4) if i&1 else (w&0xf000|v); f[o]=w&255; f[o+1]=w>>8
s(0,0xff9); s(1,0xfff); k=-(-len(d)//1024)
for i in range(k): s(2+i,0xfff if i==k-1 else 3+i)
b[512:2048]=f; b[2048:3584]=f
b[3584:3616]=n.ljust(8).encode()+x.ljust(3).encode()+b'\0'*11+struct.pack('<HHHI',0x7800,((2026-1980)<<9)|(12<<5)|22,2,len(d))
o=(7+7)*512; b[o:o+len(d)]=d; open(sys.argv[2],'wb').write(b)
