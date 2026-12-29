# Atari Falcon030 for QMTech 10CL120

An Atari **Falcon030** on a QMTech Cyclone 10 LP board (10CL120), in the MiST architecture, with something the FPGA
has no room for: a **68882 FPU computed by a small ARM board**, a Luckfox Lyra, over a 16-bit bus.

It also has MIDI with its own synthesizer, and a CD-ROM that shows up as a drive on the desktop.

![FPUDEMO2 on the real board: same surface without and with the 68882](docs/img/fpudemo2.jpg)

*FPUDEMO2 on the real board. Left, software floating point: 186.39 s. Right, the 68882 on the Lyra: 4.20 s. That is
44.3 times faster, with 0 different points. (The photos were taken with the Spanish version of the programs.)*

## Status

Version **0.6**, December 2026. Everything below was checked on real hardware unless it says otherwise.

| Part | State |
|------|-------|
| 68030 + PMMU + caches (AP68030) | Works. 32 MHz turbo (default) or 16 MHz |
| 68882 FPU | Works, on the Luckfox Lyra. Without the Lyra it is a Falcon without FPU |
| Videl | VGA, RGB, TV and mono. 25.170 MHz pixel clock, every line the same length |
| DSP56001, blitter, YM2149, DMA sound | From Falcon_MiSTer |
| MIDI | RP2040 synthesizer over I2S works. The DIN/TRS jacks are simulated only |
| Floppy, IDE, SCSI | 4 images: 2 floppies (or 1 + CD), 1 IDE, 1 SCSI |
| CD-ROM | `.ISO`, SCSI ID 2, 531 KB/s. No audio tracks, no BIN/CUE |
| NVRAM | Saved to the SD card from the OSD |
| ST-RAM | 14 or 4 MB |
| Resources | 104,743 LE (88 %), 397 M9K (92 %), timing met (setup +0.381 ns, hold +0.112 ns) |

## The FPU on an ARM board

A 68882 does not fit next to the rest of the machine: the Falcon with an FPU in logic needs about 124,600 logic
elements and this FPGA has 119,088. On MiSTer, Falcon_MiSTer solves it with the ARM inside the chip and shared DDR3.
A Cyclone 10 LP has neither, so here the ARM is outside:

```
68030 --> falcon_fpu_bridge --> dual-port mailbox (M9K) --> 16-bit bus --> Luckfox Lyra
          coprocessor            $E90000                    REQ/ACK        Hatari's 68882 (fpp.c + softfloat)
          interface
```

Microseconds per instruction, measured on the board with FPUBENCH:

| Instruction | v0.4 | v0.5 / v0.6 |
|---|---|---|
| FADD FP1,FP0 | 11.75 | **4.95** |
| FMUL FP1,FP0 | 11.70 | **4.85** |
| FDIV FP1,FP0 | 11.65 | **4.75** |
| FSQRT FP1,FP0 | 11.85 | **5.80** |
| FSIN FP1,FP0 | 17.60 | **9.90** |
| FETOX FP1,FP0 | 17.60 | **10.00** |
| FMOVE.L D7,FP0 | 17.50 | **8.50** |
| FMOVE.X FP0,(A4) | 18.25 | **17.50** |

The jump in v0.5 came from two things: the mailbox stopped sharing the SDRAM arbiter with the video, and a compact
request that crosses the bus in 4 words instead of 10.

## GEMBench

GEMBench 4.03 against its own "Falcon" reference (100 %), EmuTOS 1.4, 640x480, CPU at the default 32 MHz turbo:

| Test | 256 colours | 16 colours |
|---|---|---|
| Integer division | 769 % | 777 % |
| Float math, against a Falcon **with** 68882 | 69 % | 64 % |
| Float math, against a Falcon **without** FPU | **1300 %** | - |
| RAM access | 146 % | 141 % |
| ROM access | 101 % | 119 % |
| Blitting | 128 % | 122 % |
| VDI graphics | 104 % | 121 % |
| VDI text | 39 % | 48 % |
| VDI text effects | 24 % | 38 % |
| Average | 135 % | 139 % |

Don't read the average as "1.35 times a Falcon": the integer division inflates it. VDI text is the weak point. Part of
it is EmuTOS (Hatari with the same EmuTOS also stays below 100 %) and part is the core's memory access.

| | |
|---|---|
| ![GEMBench against a Falcon without FPU](docs/img/gembench_vs_falcon_without_fpu.jpg) | ![GEMBench in 16 colours](docs/img/gembench_all_16_colours.jpg) |
| ![POV-Ray with the 68882](docs/img/povray.jpg) | ![The CD-ROM as drive R](docs/img/cdrom_drive_r.jpg) |

## What you need

- QMTech Cyclone 10 LP core board with the **10CL120YF484I7G**.
- An expansion board with the MiST parts: RP2040 running MiST-compatible firmware (Calypso), SD card, VGA, audio. This
  project targets my own **mist-juanmicrov120 v7.F**. The pinout is in [docs/HARDWARE.md](docs/HARDWARE.md), if you
  want to adapt it to another board.
- Optional: a **Luckfox Lyra** (RK3506G2) for the FPU.
- A TOS image: **EmuTOS 1.4** (free, <https://emutos.sourceforge.io>) or your own TOS 4.0x. No Atari ROM is included.

## Quick start

1. Copy `releases/falcon_qm10cl120_v0.6.rbf` to the SD card.
2. Put a 512 KB TOS image in the root of the SD card as `FALCON.ROM`, or load it from the OSD with "Load TOS".
   EmuTOS: `etos512us.img`.
3. Unzip `releases/FALCON_FREE.zip` and mount `FALCON_FREE.VHD` as **IDE Master**. It has the test programs and the CD
   drivers.
4. For the FPU, prepare the Lyra once: [lyra/README.md](lyra/README.md).
   **Never connect the Lyra's or the RP2040's USB-C with the Lyra plugged in the board.**
5. Power on, wait about 30 seconds for the Lyra and do a **Cold Reset**. Run `FPU\FPUTEST.TOS`: it must say ALL PASS.

### OSD

| Entry | What it does |
|-------|--------------|
| Load TOS / Load Cartridge | `.IMG`, `.ROM` / `.STC`, `.IMG`, `.ROM` |
| Floppy A | `.ST` |
| Floppy B / CD | `.ST` up to 3 MB is floppy B; a larger `.ISO` is the CD-ROM (SCSI ID 2) |
| IDE Master, SCSI 0 | `.VHD`, `.IMG`, `.HDF` |
| Monitor | VGA, RGB, TV, Mono |
| ST-RAM | 14 or 4 MB |
| CPU | 32 MHz turbo or 16 MHz. Changing it does a cold reset |
| MIDI | Internal (synthesizer), Jacks, Both, Loop test |
| Save NVRAM | Stores resolution, language... in `FALCON.RAM` |

### CD-ROM

With EmuTOS 1.3 or later the CD can be **drive R** on the desktop. The pieces are in the `AUTO` folder of
`FALCON_FREE.VHD`: [BetaDOS](falcon/cdscsi) 2.90 by Ulf Ronald Andersson (freeware) and **CDSCSI.BOS**, a driver written
for this project on top of EmuTOS' SCSIDRV interface. Changing the `.ISO` in the OSD is detected. TOS 4.04 has no
SCSIDRV, so there you need a commercial or third-party driver.

`CDTEST.TOS` reads the CD without any driver: it identifies the drive, shows the speed, browses the folders and copies
files to the hard disk.

### MIDI

Bytes sent to the MIDI ACIA go to a wavetable synthesizer in the RP2040 firmware, which returns the sound over I2S; the
core mixes it with the Falcon's. It needs a firmware with that synthesizer (tested with 0.28) and, on the v7.F, jumpers
1-2, 3-4 and 5-6 on H1. `MIDITEST.TOS` plays a tune, lists the instruments and tests the loop.

## Building

Quartus Prime **17.0**, about 40 minutes. Open `core/qm10cl120/falcon_qm10cl120.qpf`, or run `core/Build_Falcon.cmd`,
or:

    cd core/qm10cl120
    quartus_sh --flow compile falcon_qm10cl120

`core/common/build_id.tcl` runs first by itself. If timing is not met, change `SEED` in the `.qsf`: the FPGA is 88 % full.

The Falcon programs build on Linux with `gcc-m68k-linux-gnu`: run `build.sh` in each folder of `falcon/`.

### Simulation

From `core/tb`, with Icarus Verilog and Verilator:

    iverilog -g2012 -o a.vvp tb_sdram.sv ../rtl/falcon_sdram.sv && vvp a.vvp
    iverilog -g2012 -o a.vvp tb_sd_bridge.sv ../rtl/falcon_sd_bridge.sv && vvp a.vvp
    iverilog -g2012 -o a.vvp tb_vga_resync.sv ../rtl/falcon_vga_resync.sv && vvp a.vvp
    sh sim_scsi/run.sh           # floppy + SCSI + disk bridge against a model of MiST
    sh sim_midi/run_midi.sh      # ACIA -> synthesizer and back
    sh sim_fpu/run.sh            # whole Falcon with a model of the Lyra, us per FPU instruction

## Folders

| Folder | Contents |
|--------|----------|
| `core/` | The FPGA core. `rtl/`: this port. `Falcon_MiSTer/`: upstream core. `common/mist-modules/`: MiST modules |
| `lyra/` | The 68882 program for the Lyra, installer and complete source |
| `falcon/` | CDTEST, MIDITEST, FPUDEMO2 and CDSCSI.BOS, with source, and the disk image builder |
| `docs/` | Hardware notes, photos and the original READMEs |
| `releases/` | Ready-to-use files |

## Known limits

- VDI text is slow (see GEMBench).
- FMOVE.X to memory gains little from the faster link.
- The CD-ROM has no audio and no BIN/CUE.
- SoundPool's *Dynamite* demo hangs with EmuTOS 1.4. It hangs at the same point in Hatari, so it is not the core.
- TOS looks for the FPU only when it boots, so a cold reset is needed once the Lyra is up.
- Not tested yet: the English versions of the test programs, CDSCSI.BOS and `FALCON_FREE.VHD` have only run in Hatari (the
  Spanish ones were tested on the board), and the `.cmd` installers and `Build_Falcon.cmd` have not been run on Windows.

## Credits

- **Falcon030 core and AP68030:** apolkosnik, [Falcon_MiSTer](https://github.com/apolkosnik/Falcon_MiSTer) (branch
  `ap030`, commit 9e2162a) and [AP68030](https://github.com/apolkosnik/AP68030) (4772ea4). This project would not exist
  without them. Two files are modified here: `falcon_system.sv` (its own path for the FPU mailbox, registered DSP host
  reads) and `ap030_exec_c.vh` (operand size of FScc after an interrupted FPU instruction).
- **MiST port for Poseidon:** Shaeon (Carlos Palmero),
  [Falcon_Poseidon](https://github.com/shaeon/Falcon_Poseidon) (91d936d): SDRAM, disk bridge and VGA resync.
- **68882 engine:** the [Hatari](https://hatari.tuxfamily.org) team, WinUAE and John R. Hauser's SoftFloat.
- **mist-modules:** Till Harbaum, Gyorgy Szombathelyi, teiram and the MiST contributors (249b1fd, with a larger serial
  queue in `user_io.v`).
- **Hybrid PWM/sigma-delta DAC:** Alastair M. Robinson.
- **BetaDOS:** Ulf Ronald Andersson. **EmuTOS:** the EmuTOS development team.
- **v7.F board, port to the 10CL120 and hardware tests:** Juan (juanmicro). Developed with the help of Claude (Anthropic).

## Licence

The whole work is distributed under the **GNU GPL version 3 or later** ([LICENSE](LICENSE)), because the MiST modules and
the DAC are GPL v3 or later. The other parts keep their own terms: AP68030, Falcon_Poseidon, Hatari's engine and the
code written for this project are GPL v2 or later ([LICENSES/GPL-2.0.txt](LICENSES/GPL-2.0.txt)), and so are the
Falcon_MiSTer modules that carry a licence notice. Falcon_MiSTer had no licence file at that commit; its author confirmed
on 28 December 2026 ([issue 23](https://github.com/apolkosnik/Falcon_MiSTer/issues/23)) that it is GPL v2 or later, and
that the 030 cores with the new CPU derived from the Mac core are GPL v3 or later. SoftFloat keeps the notices in its files. BetaDOS, inside the disk image, is
freeware by its author and is not covered by the GPL.

Atari and Falcon030 are trademarks of their respective owners. This is a hobby project with no relation to them.
