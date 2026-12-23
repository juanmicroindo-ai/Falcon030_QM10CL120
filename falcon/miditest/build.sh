#!/bin/sh
# Builds MIDITEST.TOS and MIDITEST.ST (m68k-linux-gnu-gcc)
set -e
m68k-linux-gnu-gcc -O2 -m68030 -msoft-float -mpcrel -fno-builtin -ffreestanding -nostdlib -Wall -c midi.c -o /tmp/midi.o
m68k-linux-gnu-gcc -m68030 -c start.S -o /tmp/start.o
m68k-linux-gnu-ld -T link.ld /tmp/start.o /tmp/midi.o -o /tmp/d.elf --no-warn-rwx-segments
m68k-linux-gnu-objcopy -O binary -j .text -j .data /tmp/d.elf /tmp/td.bin
python3 - <<'P'
import struct,subprocess
t=open('/tmp/td.bin','rb').read(); t+=b'\0'*(-len(t)%4)
o=subprocess.run(['m68k-linux-gnu-objdump','-h','/tmp/d.elf'],capture_output=True,text=True).stdout
print([l.split()[1:4] for l in o.splitlines() if ' .' in l])
b=[l.split() for l in o.splitlines() if ' .bss ' in l][0]; end=int(b[3],16)+int(b[2],16)
open('../MIDITEST.TOS','wb').write(struct.pack('>HIIIIIIH',0x601A,len(t),0,end-len(t)+64,0,0,0,0)+t+b'\0\0\0\0')
print('text+data',len(t),'end of bss',end)
P
python3 st.py ../MIDITEST.TOS ../MIDITEST.ST
