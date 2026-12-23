# 68882 FPU on a Luckfox Lyra

`falcon_fpu_lyra` 1.3 computes the Falcon's 68882 on the Lyra (RK3506G2, Cortex-A7). It is a port of the
`tools/falcon_fpu` program of Falcon_MiSTer: the engine is Hatari's 68882 emulation (`fpp.c` + softfloat),
the same one MiSTer uses. What is new is the way in: instead of shared DDR3, a 16-bit bus between the Lyra's
GPIO and a dual-port mailbox inside the FPGA (`core/rtl/falcon_fpu_link.sv`).

## Safety

- **Never connect the Lyra's USB-C while it is plugged in U1.** It feeds 5 V back into the board.
- **U1 and U9 share pins:** with the Lyra in U1, leave U9 empty (no SDRAM module).

## Install

1. Take the Lyra out of the board and connect it to the PC by USB-C.
2. Run `Install_FPU_Lyra.cmd` (needs `adb`). It must report version 1.3 and the md5 shown at the end.
3. Unplug the USB-C and put the Lyra back in U1.
4. Power on with the Falcon core, wait about 30 seconds and do a **Cold Reset** in the OSD: TOS only looks for
   the FPU when it boots. Without the Lyra the Falcon simply runs without an FPU.

`Remove_FPU_Lyra.cmd` undoes it.

## Check

`FPUTEST.TOS` compares 3850 results per pass, 20 passes, and must end with ALL PASS. `FPUBENCH.TOS` measures the
speed. On the Lyra's console:

    /etc/init.d/S99lyra status
    /etc/init.d/S99lyra stop
    /root/falcon_fpu_lyra --id           # ID of the loaded core (Falcon: 4650)
    /root/falcon_fpu_lyra --ping 1000    # mailbox test over the bus
    /etc/init.d/S99lyra start

The log is `/var/log/lyra.log`. The program's messages are in Spanish.

## Build

    pip install ziglang==0.17.1
    cd src
    python build.py         # falcon_fpu_lyra for the Lyra
    python build.py host    # golden self-test of the engine on the PC (24546 checks)

With that compiler version the result is byte-identical to the binary in this folder
(md5 `c43dd8d7d1bb32e91250172148b4dd21`).
`src/fputest` holds the sources of FPUTEST and FPUBENCH, from Falcon_MiSTer.

## Licence

Hatari, the shim and this port: GPL v2 or later. Softfloat keeps the notices in its files.
