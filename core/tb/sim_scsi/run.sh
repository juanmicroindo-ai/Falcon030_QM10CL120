#!/bin/sh
# falcon_fdc + falcon_scsi + falcon_sd_bridge against a model of MiST user_io
cd "$(dirname "$0")"; R=../../Falcon_MiSTer/rtl/falcon
verilator --cc --exe --build -j 2 -O2 -Wno-fatal -Wno-WIDTHEXPAND -Wno-WIDTHTRUNC -Wno-BLKSEQ --top-module tb_mist_top tb_mist_top.sv ../../rtl/falcon_sd_bridge.sv $R/falcon_fdc.sv $R/falcon_scsi.sv tb_mist.cpp -o tb_mist && ./obj_dir/tb_mist
