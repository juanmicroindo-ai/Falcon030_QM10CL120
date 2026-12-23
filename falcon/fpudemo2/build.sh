#!/bin/sh
# Builds FPUDEMO2.TOS (m68k-linux-gnu-gcc)
set -e
C="m68k-linux-gnu-gcc -O2 -m68030 -mpcrel -fno-builtin -ffreestanding -nostdlib"
$C -msoft-float -c demo.c -o demo.o
$C -msoft-float -c softmath.c -o softmath.o
$C -msoft-float -DSOFT -c row.c -o row_soft.o
$C -m68881 -c row.c -o row_fpu.o
m68k-linux-gnu-gcc -m68030 -c start.S -o start.o
m68k-linux-gnu-ld -T link.ld start.o demo.o row_soft.o row_fpu.o softmath.o -o d.elf --no-warn-rwx-segments
m68k-linux-gnu-objcopy -O binary -j .text -j .data d.elf td.bin
python3 - <<'P'
import struct,subprocess
t=open('td.bin','rb').read(); t+=b'\0'*(-len(t)%4)
sy={l.split()[2]:int(l.split()[0],16) for l in subprocess.run(['m68k-linux-gnu-nm','d.elf'],capture_output=True,text=True).stdout.splitlines() if len(l.split())==3}
o=subprocess.run(['m68k-linux-gnu-objdump','-h','d.elf'],capture_output=True,text=True).stdout
b=[l.split() for l in o.splitlines() if ' .bss ' in l][0]; end=int(b[3],16)+int(b[2],16)
open('../FPUDEMO2.TOS','wb').write(struct.pack('>HIIIIIIH',0x601A,len(t),0,end-len(t)+64,0,0,0,0)+t+b'\0\0\0\0')
print('text+data',len(t),'end of bss',end)
P
