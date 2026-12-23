module altpll #(parameter bandwidth_type="", clk0_divide_by=1, clk0_duty_cycle=50, clk0_multiply_by=1, clk0_phase_shift="0",
 clk1_divide_by=1, clk1_duty_cycle=50, clk1_multiply_by=1, clk1_phase_shift="0", clk2_divide_by=1, clk2_duty_cycle=50, clk2_multiply_by=1, clk2_phase_shift="0",
 clk3_divide_by=1, clk3_duty_cycle=50, clk3_multiply_by=1, clk3_phase_shift="0", compensate_clock="", inclk0_input_frequency=0, intended_device_family="",
 lpm_hint="", lpm_type="", operation_mode="", pll_type="", port_activeclock="", port_areset="", port_clkbad0="", port_clkbad1="", port_clkloss="", port_clkswitch="",
 port_configupdate="", port_fbin="", port_inclk0="", port_inclk1="", port_locked="", port_pfdena="", port_phasecounterselect="", port_phasedone="", port_phasestep="",
 port_phaseupdown="", port_pllena="", port_scanaclr="", port_scanclk="", port_scanclkena="", port_scandata="", port_scandataout="", port_scandone="", port_scanread="",
 port_scanwrite="", port_clk0="", port_clk1="", port_clk2="", port_clk3="", port_clk4="", port_clk5="", port_clkena0="", port_clkena1="", port_clkena2="", port_clkena3="",
 port_clkena4="", port_clkena5="", port_extclk0="", port_extclk1="", port_extclk2="", port_extclk3="", self_reset_on_loss_lock="", width_clock=5)
 (input [1:0] inclk, output [4:0] clk, output locked, output activeclock, input areset, output [1:0] clkbad, input [5:0] clkena, output clkloss, input clkswitch,
  input configupdate, output enable0, output enable1, output [3:0] extclk, input [3:0] extclkena, input fbin, inout fbmimicbidir, output fbout, output fref, output icdrclk,
  input pfdena, input [3:0] phasecounterselect, output phasedone, input phasestep, input phaseupdown, input pllena, input scanaclr, input scanclk, input scanclkena,
  input scandata, output scandataout, output scandone, input scanread, input scanwrite, output sclkout0, output sclkout1, output vcooverrange, output vcounderrange);
 assign clk = {5{inclk[0]}}; assign locked = 1'b1;
endmodule
module altddio_out #(parameter extend_oe_disable="", intended_device_family="", invert_output="", lpm_hint="", lpm_type="", oe_reg="", power_up_high="", width=1)
 (input [width-1:0] datain_h, input [width-1:0] datain_l, input outclock, output [width-1:0] dataout, input aclr, input aset, input oe, input outclocken, input sclr, input sset);
 assign dataout = outclock ? datain_h : datain_l;
endmodule
