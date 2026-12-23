#!/bin/sh
# Whole Falcon (68030, bridge, arbiter, video) + mailbox + pin-level model of the Lyra (Verilator).
# Measures us per instruction and checks resets in the middle of an operation. Needs verilator and gcc-m68k-linux-gnu.
#   ./run.sh                 timing with the compact request (Lyra 1.3)
#   XF=19 ENG=50 ./run.sh    32 MHz cycles per bus word / of computation on the Lyra
#   RSTAT=1003 RSTLEN=3000 ./run.sh   machine reset at that cycle
set -e
cd "$(dirname "$0")"; R=../..; A=$R/Falcon_MiSTer/rtl
mkdir -p rtl/falcon s; cp $A/falcon/*.mem rtl/falcon/
m68k-linux-gnu-gcc -m68030 -m68881 -c p.S -o s/p.o && m68k-linux-gnu-ld -Ttext 0xE00000 s/p.o -o s/p.elf 2>/dev/null
m68k-linux-gnu-objcopy -O binary -j .text s/p.elf s/p.bin
[ -x obj/sim ] || verilator --cc --exe --build -j 2 -O3 --Mdir obj --x-assign fast --x-initial fast -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-WIDTH \
  --top-module top -I$A/AP68030/rtl -I$A/AP68030/rtl/core -I$A/falcon -I$A/falcon/dsp $A/AP68030/rtl/*.v $A/falcon/*.sv $A/falcon/dsp/*.sv \
  $R/rtl/falcon_fpu_mailbox.sv $R/rtl/falcon_fpu_mbox_lyra.sv $R/rtl/falcon_fpu_link.sv top5.sv m.cpp -CFLAGS -DV5 -o sim > obj_build.log 2>&1
PK=${PK:-1} ./obj/sim
