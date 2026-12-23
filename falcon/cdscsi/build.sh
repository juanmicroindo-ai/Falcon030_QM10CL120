#!/bin/sh
# Builds CDSCSI.BOS (m68k-linux-gnu-gcc)
set -e
m68k-linux-gnu-gcc -O2 -m68030 -msoft-float -mpcrel -fno-builtin -ffreestanding -fno-toplevel-reorder -fno-tree-loop-distribute-patterns -nostdlib -Wall -c cdscsi.c -o /tmp/cdscsi.o
m68k-linux-gnu-gcc -m68030 -c boot.S -o /tmp/cdboot.o
m68k-linux-gnu-ld -T ../cdtest/link.ld /tmp/cdboot.o /tmp/cdscsi.o -o /tmp/cdscsi.elf --no-warn-rwx-segments 2>/dev/null
m68k-linux-gnu-objcopy -O binary -j .text -j .data /tmp/cdscsi.elf /tmp/cdscsi.bin
python3 - <<'P'
import struct,subprocess
t=open('/tmp/cdscsi.bin','rb').read(); t+=b'\0'*(-len(t)%4)
o=subprocess.run(['m68k-linux-gnu-objdump','-h','/tmp/cdscsi.elf'],capture_output=True,text=True).stdout
b=[l.split() for l in o.splitlines() if ' .bss ' in l][0]; end=int(b[3],16)+int(b[2],16)
open('CDSCSI.BOS','wb').write(struct.pack('>HIIIIIIH',0x601A,len(t),0,end-len(t)+16,0,0,0,0)+t+b'\0\0\0\0'); print('text',len(t),'end of bss',end)
P
