# Atari Falcon030 QM10CL120 v7.F - timing constraints
#
# pll_falcon (50 MHz, VCO 50*148/7 = 1057.14 MHz):
#   clk[0]  32.035 MHz clk_sys: CPU, chipset, DSP, user_io, video
#   clk[1]  96.10 MHz  clk_mem: SDRAM controller
#   clk[2]  96.10 MHz  clk_rd: delayed 6.6 ns, captures the read data at the pin
#   clk[3]  25.170 MHz clk_pix: VGA pixel, 33/42 of clk_sys
# SDRAM_CLK is clk_mem inverted (DDR register of the pin).
# clk_sys and clk_mem come from the same PLL with an integer ratio (96 = 3 x 32):
# the crossings are analysed as synchronous.

create_clock -name CLOCK_50 -period 20.000 [get_ports {CLOCK_50}]
create_clock -name SPI_SCK  -period 41.666 [get_ports {SPI_SCK}]

derive_pll_clocks -create_base_clocks

set clk_sys {pll|altpll_component|auto_generated|pll1|clk[0]}
set clk_mem {pll|altpll_component|auto_generated|pll1|clk[1]}
set clk_rd  {pll|altpll_component|auto_generated|pll1|clk[2]}
set clk_pix {pll|altpll_component|auto_generated|pll1|clk[3]}

create_generated_clock -name sdram_clk -source [get_pins "$clk_mem"] -invert [get_ports {SDRAM_CLK}]

derive_clock_uncertainty

set_clock_groups -asynchronous \
	-group [get_clocks {SPI_SCK}] \
	-group [get_clocks [list $clk_sys $clk_mem $clk_rd sdram_clk]] \
	-group [get_clocks $clk_pix]

# SDRAM (W9825G6KH, CAS 3; -7 values: tAC 5.4, tOH 2.5, tIS 1.5,
# tIH 0.8, plus ~0.5 ns of traces)
set_input_delay  -clock sdram_clk -max 6.0  [get_ports {SDRAM_DQ[*]}]
set_input_delay  -clock sdram_clk -min 2.5  [get_ports {SDRAM_DQ[*]}]
set_output_delay -clock sdram_clk -max 2.0  [get_ports {SDRAM_DQ[*] SDRAM_A[*] SDRAM_BA[*] SDRAM_DQM* SDRAM_n* SDRAM_CKE}]
set_output_delay -clock sdram_clk -min -0.8 [get_ports {SDRAM_DQ[*] SDRAM_A[*] SDRAM_BA[*] SDRAM_DQM* SDRAM_n* SDRAM_CKE}]

# The read data is captured by clk_rd two edges later and by clk_mem 3.8 ns
# after that (RD_LAT = 5 in falcon_sdram)
set_multicycle_path -from [get_clocks sdram_clk] -to [get_clocks $clk_rd] -setup -end 2

# Slow pins
set_false_path -to   [get_ports {LED VGA_* I2S_* AUDIO_* MIDI_TX}]
set_false_path -from [get_ports {CONF_DATA0 SPI_DI SPI_SS2 SPI_SS3 MIDI_RX SYN_*}]
set_false_path -to   [get_ports {SPI_DO}]
