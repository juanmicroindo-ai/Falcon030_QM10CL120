Falcon030 for QM10CL120 (mist-juanmicrov120 v7.F) - free software disk
======================================================================
Boot EmuTOS 1.4 or later with this image as "IDE Master".

Drive R                  The CD-ROM. OSD: Floppy B / CD = an .ISO file.
                         Drivers in \AUTO: BetaDOS 2.90 + CDSCSI.BOS.
CDTEST\CDTEST.TOS        CD-ROM test and browser, works without a driver.
FPU\FPUTEST.TOS          68882 self-test, must end with ALL PASS.
FPU\FPUBENCH.TOS         68882 speed, microseconds per instruction.
FPU\FPUDEMO2.TOS         The same surface with and without the 68882.
MIDITEST\MIDITEST.TOS    MIDI: melody, loop test, instruments, monitor.
BETADOS                  The complete BetaDOS 2.90 package, unmodified.

The FPU needs the Luckfox Lyra. Wait about 30 seconds after power-on
and do a Cold Reset: TOS only looks for the FPU when it boots.

CDTEST, MIDITEST, FPUDEMO2 and CDSCSI.BOS: this project, GPL v2 or later.
FPUTEST and FPUBENCH: Falcon_MiSTer project (apolkosnik).
BetaDOS: Ulf Ronald Andersson, freeware.
