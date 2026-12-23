# Pre-flow step (runs in qm10cl120/):
#  - build_id.v with the build date (OSD version)
#  - copies the tables the MiSTer core reads with $readmem, which looks for
#    them with paths relative to the project (rtl/falcon/...)
#  - Videl with its 25.175 MHz base in an exact 33/42 ratio with clk_sys
#    (pll_falcon: c0 = VCO/33, c3 = VCO/42; the Poseidon uses 48/61): the
#    falcon_vga_resync FIFO does not drift and every line has the same length
#    (25.170 MHz, 31.46 kHz / 59.94 Hz).
set buildDate [clock format [clock seconds] -format %y%m%d]
set outputFile [open "build_id.v" "w"]
puts $outputFile "`define BUILD_DATE \"$buildDate\""
close $outputFile

file mkdir rtl/falcon
foreach f {falcon_optbl.mem falcon_psg_vol.mem} {
	file copy -force ../Falcon_MiSTer/rtl/falcon/$f rtl/falcon/$f
}

set fi [open ../Falcon_MiSTer/rtl/falcon/falcon_videl.sv r]
set src [read $fi]
close $fi
set n 0
incr n [regsub {localparam \[31:0\] F25 = 32'd25175000;} $src {localparam [31:0] F25 = 32'd33;   // v7.F: clk_pix/clk_sys = 33/42} src]
incr n [regsub {localparam \[31:0\] F32 = 32'd32000000;} $src {localparam [31:0] F32 = 32'd42;} src]
incr n [regsub {localparam \[31:0\] FCLK = CLK_HZ;} $src {localparam [31:0] FCLK = 32'd42;} src]
if {$n != 3} { error "build_id.tcl: no se ha podido parchear falcon_videl.sv ($n de 3)" }
set fo [open rtl/falcon/falcon_videl.sv w]
puts -nonewline $fo $src
close $fo
