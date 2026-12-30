// One PLL: 50 MHz in, all clocks of the chip out. The SDRAM chip gets its own output, moved by RAMPHASE picoseconds.
module clocks #(parameter MCPU = 2, DCPU = 1, MMEM = 8, DMEM = 3, MPIX = 4, DPIX = 5, RAMPHASE = "-3750") (input clk50m, output clk, mclk, pclk, rclk, locked, input pstep, pup, output pdone); // pstep: moves rclk (ramphase.sv)
	// Which output pstep moves: 0 all, 1 M, else the number of the output here + 2, so clk3 = 5. NOT the physical counter of the fit report: Quartus puts
	// cells in front of the PLL that translate the number (3'd2 moved the CPU clock on the board, 2026-12-23). syn/flashfile.py works it out from the netlist.
	localparam [2:0] PHASESEL = 3'd5;
	wire [4:0] c; assign clk = c[0]; assign mclk = c[1]; assign pclk = c[2]; assign rclk = c[3];
	altpll p (.inclk({1'b0, clk50m}), .clk(c), .locked(locked), .areset(1'b0), .clkena(6'h3F), .extclkena(4'hF), .fbin(1'b1), .pfdena(1'b1), .pllena(1'b1), .phasecounterselect(PHASESEL), .phasestep(pstep), .phaseupdown(pup), .configupdate(1'b0),
		.clkswitch(1'b0), .scanaclr(1'b0), .scanclk(c[2]), .scanclkena(1'b1), .scandata(1'b0), .scanread(1'b0), .scanwrite(1'b0), .activeclock(), .clkbad(), .clkloss(), .enable0(), .enable1(), .extclk(), .fbmimicbidir(), .fbout(), .fref(), .icdrclk(), .phasedone(pdone), .scandataout(), .scandone(), .sclkout0(), .sclkout1(), .vcooverrange(), .vcounderrange());
	defparam p.intended_device_family = "Cyclone 10 LP", p.lpm_type = "altpll", p.operation_mode = "NORMAL", p.pll_type = "AUTO", p.compensate_clock = "CLK1", p.inclk0_input_frequency = 20000, p.width_clock = 5, p.bandwidth_type = "AUTO",
		p.clk0_multiply_by = MCPU, p.clk0_divide_by = DCPU, p.clk0_duty_cycle = 50, p.clk0_phase_shift = "0", p.clk1_multiply_by = MMEM, p.clk1_divide_by = DMEM, p.clk1_duty_cycle = 50, p.clk1_phase_shift = "0",
		p.clk2_multiply_by = MPIX, p.clk2_divide_by = DPIX, p.clk2_duty_cycle = 50, p.clk2_phase_shift = "0", p.clk3_multiply_by = MMEM, p.clk3_divide_by = DMEM, p.clk3_duty_cycle = 50, p.clk3_phase_shift = RAMPHASE,
		p.port_clk0 = "PORT_USED", p.port_clk1 = "PORT_USED", p.port_clk2 = "PORT_USED", p.port_clk3 = "PORT_USED", p.port_clk4 = "PORT_UNUSED", p.port_locked = "PORT_USED", p.port_inclk0 = "PORT_USED", p.port_inclk1 = "PORT_UNUSED",
		p.port_areset = "PORT_UNUSED", p.port_phasestep = "PORT_USED", p.port_phaseupdown = "PORT_USED", p.port_phasecounterselect = "PORT_USED", p.port_phasedone = "PORT_USED", p.port_scanclk = "PORT_USED", p.width_phasecounterselect = 3, p.self_reset_on_loss_lock = "ON";
endmodule
