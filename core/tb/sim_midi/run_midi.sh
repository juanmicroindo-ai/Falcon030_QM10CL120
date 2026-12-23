#!/bin/sh
# MIDI bench (Verilator). From tb/sim_midi: ./run_midi.sh
cd "$(dirname "$0")"; U=${UIO:-../../common/mist-modules/user_io.v}
sed "s/1'bZ/1'b1/Ig" "$U" > obj_user_io.v   # Verilator does not accept the high impedance of SPI_MISO
verilator --cc --exe --build -O3 --Mdir obj_midi -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN --top-module tb_midi_top tb_midi_top.sv ../../rtl/falcon_midi.sv ../../Falcon_MiSTer/rtl/falcon/falcon_acia.sv ../../Falcon_MiSTer/rtl/falcon/falcon_ikbd.sv ../../Falcon_MiSTer/rtl/falcon/falcon_ikbd_keymap.sv obj_user_io.v tb_midi.cpp -o sim > obj_midi.log 2>&1 || { grep -E "rror" obj_midi.log | head; exit 1; }
./obj_midi/sim
