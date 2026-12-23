# Hardware notes

The core targets my own expansion board, **mist-juanmicrov120 v7.F**, with a QMTech 10CL120 core board. The schematics are
not published. This page has what you need to understand the design or to move it to another board: change the pins in
`core/qm10cl120/falcon_qm10cl120.qsf`, which is the reference.

## Clocks

`pll_falcon` (ALTPLL, 50 MHz input, VCO 1057.14 MHz):

| Output | Frequency | Use |
|---|---|---|
| c0 | 32.035 MHz | System: CPU, chipset, DSP |
| c1 | 96.10 MHz | SDRAM controller. `SDRAM_CLK` is this clock inverted |
| c2 | 96.10 MHz, delayed 6.6 ns | Captures the SDRAM read data |
| c3 | 25.170 MHz | VGA pixel, exactly 33/42 of c0 |

## Clock and LED

| Signal | FPGA pin |
|---|---|
| `CLOCK_50` | AA12 |
| `LED` | Y1 |

## MiST SPI (RP2040)

| Signal | FPGA pin |
|---|---|
| `SPI_SCK` | B13 |
| `SPI_DI` | A18 |
| `SPI_DO` | A17 |
| `SPI_SS2` | E15 |
| `SPI_SS3` | D13 |
| `CONF_DATA0` | A16 |

## VGA (RGB888)

| Signal | FPGA pin |
|---|---|
| `VGA_HS` | V13 |
| `VGA_VS` | AB13 |
| `VGA_R[0..7]` | V10 W10 AA13 W13 Y13 AA14 AB14 W14 |
| `VGA_G[0..7]` | V12 AB10 Y14 AB15 Y15 AB16 Y17 AB18 |
| `VGA_B[0..7]` | Y10 V11 AA15 W15 AA16 W17 AA18 AA19 |

## Audio

| Signal | FPGA pin |
|---|---|
| `AUDIO_L` | AB3 |
| `AUDIO_R` | Y4 |
| `I2S_BCK` | AB9 |
| `I2S_LRCK` | V9 |
| `I2S_DATA` | AA9 |

## MIDI and synthesizer

| Signal | FPGA pin |
|---|---|
| `MIDI_TX` | B16 |
| `MIDI_RX` | B18 |
| `SYN_BCK` | E14 |
| `SYN_LRCK` | A15 |
| `SYN_DATA` | W8 |

## SDRAM (on the core board, 32 MB; the Falcon uses 16)

| Signal | FPGA pin |
|---|---|
| `SDRAM_DQML` | T19 |
| `SDRAM_DQMH` | R19 |
| `SDRAM_nCS` | AA22 |
| `SDRAM_nRAS` | AA21 |
| `SDRAM_nCAS` | AA20 |
| `SDRAM_nWE` | AB20 |
| `SDRAM_CKE` | R22 |
| `SDRAM_CLK` | T16 |
| `SDRAM_A[0..12]` | V21 V22 U21 U22 M22 N21 N22 P21 P22 R21 W22 T20 R20 |
| `SDRAM_BA[0..1]` | Y22 W21 |
| `SDRAM_DQ[0..15]` | W19 W20 T15 T17 U20 T18 R16 R17 K19 K18 M19 M20 N19 P20 N20 N18 |

## Luckfox Lyra bus (rev21)

| Signal | FPGA pin | Lyra |
|---|---|---|
| `ARM_ACK` | B3 | Lyra 25 GPIO1_C3 |
| `ARM_IRQ` | B2 | Lyra 22 GPIO1_D2 |
| `ARM_READY` | D2 | Lyra 21 GPIO1_D3 |
| `ARM_REQ` | B4 | Lyra 26 GPIO1_C2 |
| `ARM_WR` | C4 | Lyra 24 GPIO1_D1 |
| `ARM_D[0]` | F11 | Lyra 34 GPIO1_B1 (no 22R) |
| `ARM_D[1]` | C10 | Lyra 29 GPIO1_B2 |
| `ARM_D[2]` | C8 | Lyra 4  GPIO0_B4 |
| `ARM_D[3]` | C7 | Lyra 5  GPIO0_B5 |
| `ARM_D[4]` | C6 | Lyra 6  GPIO0_A0 |
| `ARM_D[5]` | A10 | Lyra 7  GPIO0_A1 |
| `ARM_D[6]` | A9 | Lyra 9  GPIO0_B3 |
| `ARM_D[7]` | A8 | Lyra 10 GPIO0_B2 |
| `ARM_D[8]` | A7 | Lyra 11 GPIO0_B1 |
| `ARM_D[9]` | A6 | Lyra 12 GPIO0_B0 |
| `ARM_D[10]` | A5 | Lyra 14 GPIO0_A7 |
| `ARM_D[11]` | A4 | Lyra 15 GPIO0_A6 |
| `ARM_D[12]` | A3 | Lyra 16 GPIO0_A5 |
| `ARM_D[13]` | C3 | Lyra 17 GPIO0_A4 |
| `ARM_D[14]` | B1 | Lyra 19 GPIO0_A3 |
| `ARM_D[15]` | E1 | Lyra 20 GPIO0_A2 |

`REQ`, `WR` and the data on writes are driven by the Lyra; `ACK`, `IRQ`, `READY` and the data on reads by the FPGA. Every
**change** of `REQ` transfers one word and the FPGA answers by copying it to `ACK`. The commands are described at the top
of `core/rtl/falcon_fpu_link.sv`.

## Jumpers on the v7.F

- **H1** (synthesizer sound, OSD MIDI = Internal): 1-2, 3-4 and 5-6. A misplaced jumper here gives coloured stripes on
  the VGA and no sound.
- **midi_SELEC1** (jacks J19 OUT and J20 IN): 1-2 and 5-6. This part has only been simulated.

## Warnings

- **Never connect the USB-C of the Lyra or the RP2040 while the Lyra is in U1.** Pin 40 of U1 is tied to +5 V, so the USB
  port feeds the whole board.
- **U1 (Lyra) and U9 (extra SDRAM module) share pins.** Use one or the other, never both.
