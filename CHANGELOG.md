# Changelog

## v0.6 - 2026-12-22
- **MIDI** (`falcon_midi.sv`): RP2040 synthesizer over I2S, jacks, both, or an internal loop test, selected in the OSD.
- `user_io.v`: the serial queue grows from 64 to 256 bytes in M9K, with Gray pointers and overflow protection. The
  original lost bytes when the firmware read late.
- **CD-ROM checked on the board**: CDTEST, and CDSCSI.BOS + BetaDOS to see the CD as drive R. No core changes needed.
- MIDITEST, CDTEST and GEMBench results.

## v0.5 - 2026-12-22
- The FPU mailbox gets its own path from the bridge. It used to share the SDRAM arbiter and wait for the video.
- Compact request and response (link version 3, needs falcon_fpu_lyra 1.3). FADD: 11.75 -> 4.95 us.
- The mailbox and the link reset only when the core is loaded, not with the machine.

## v0.4 - 2026-12-22
- Read and write bursts in the Lyra link (link version 2). SDRAM capture phase adjusted.

## v0.3 - 2026-12-20
- NVRAM saved to `FALCON.RAM` and restored when the core starts.
- The disk bridge only forwards requests for slots with a mounted image. Writing to slot 0 without an image made the
  firmware write raw sectors to the SD card. **Don't use a bridge without this protection.**

## v0.2 - 2026-12-20
- **68882 FPU on the Luckfox Lyra**: dual-port mailbox, 16-bit bus link and `falcon_fpu_lyra`.
- SCSI: slots without an image are answered with an empty block instead of hanging the bus.
- CPU speed change done inside a cold reset. OSD-aware keyboard: no more repeated key clicks.
- DSP host port reads registered, to meet timing.
- AP68030: byte operand size for `FScc (An)+` and `-(An)`.

## v0.1 - 2026-12-14
- First port of Falcon_MiSTer (`ap030`) and Falcon_Poseidon to the 10CL120: PLL, pins, 8-bit VGA, sigma-delta audio.
  No FPU.
