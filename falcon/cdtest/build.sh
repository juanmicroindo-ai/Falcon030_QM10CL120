#!/bin/sh
# Builds CDTEST.TOS and CDTEST.ST (m68k-linux-gnu-gcc). REFSUM: sum.py "TOS Silver 2000.iso"
set -e
m68k-linux-gnu-gcc -O2 -m68030 -msoft-float -mpcrel -fno-builtin -ffreestanding -nostdlib -Wall -DREFSUM=0xa9e22c23UL -c cd.c -o /tmp/cd.o
m68k-linux-gnu-gcc -m68030 -c start.S -o /tmp/start.o
m68k-linux-gnu-ld -T link.ld /tmp/start.o /tmp/cd.o -o /tmp/cd.elf --no-warn-rwx-segments 2>/dev/null
m68k-linux-gnu-objcopy -O binary -j .text -j .data /tmp/cd.elf /tmp/cd.bin
python3 - <<'P'
import struct,subprocess
t=open('/tmp/cd.bin','rb').read(); t+=b'\0'*(-len(t)%4)
o=subprocess.run(['m68k-linux-gnu-objdump','-h','/tmp/cd.elf'],capture_output=True,text=True).stdout
b=[l.split() for l in o.splitlines() if ' .bss ' in l][0]; end=int(b[3],16)+int(b[2],16); assert end+256<0x20000,end
open('../CDTEST.TOS','wb').write(struct.pack('>HIIIIIIH',0x601A,len(t),0,end-len(t)+64,0,0,0,0)+t+b'\0\0\0\0'); print('text',len(t),'end of bss',end)
P
python3 st.py ../CDTEST.TOS ../CDTEST.ST
