// Registers of the ES-lite chip at F00xxxxx, and the small devices behind them (SPI, PS/2, timer, interrupts). Word access only.
//   00 R   magic "ESL1"                                    04 W start the blitter with the list at this address, R bit 0 busy
//   08 W   frame buffer the blitter draws to               0C W frame buffer to show from the next picture on, R bit 0: not yet taken over
//   10 R   pictures shown so far                           14 R microseconds      18 R CPU clocks
//   1C W   interrupt enable, R waiting (1 picture, 2 sound, 4 PS/2, 8 timer). Reading 1C clears picture and timer
//   20 W   bit 0 boot ROM off, 1 green LED, 2 red LED, 3 drive LED; bit 8: start flash slot in bits 12-15 (reconfigures the FPGA). R the same, bits 16-20: slot this core came from
//   24 R   joysticks 1 and 2 (bits 0-6, 8-14), 3 and 4 (16-22, 24-30)            28, 2C R C64 keys    30 R buttons, restore, dock, card
//   34 R   keyboard byte, bit 8 new, bit 9 parity error    38 R the same for the mouse         3C W PS/2 lines: 0 kbd clk, 1 kbd dat, 2 mouse clk, 3 mouse dat (0 = pull low), R line state
//   40, 44, 48, 54   SD card and its copy unit, clock chip (reading only): spi.sv. The flash chip is on the same lines but cannot be selected
//   4C W   timer interrupt every n microseconds (0 = off)
//   50 W   move the SDRAM chip's clock by one step of the PLL (312.5 ps): bit 1 = 1 later, 0 earlier. R bits 0-7 steps moved so far (signed), bit 8 busy (ramphase.sv)
//   58 R   build number of this core
//   80-BF  sound (audio.sv): 80 W channel and field, 84 W value, R playing channels     80000-FFFFF simulation only (sim_*)
module io #(parameter CLKS = 100, BOOT = 1, BUILD = 0) (                 // clocks per microsecond; start in the boot ROM
	input  logic clk, rst,
	input  logic io_v, io_wr, input logic [19:0] io_a, input logic [31:0] io_d, output logic io_rv, output logic [31:0] io_q,
	output logic boot, irq,
	output logic bstart, output logic [22:0] bcmds, output logic [18:0] bfb, show, output logic showt, input logic bbusy, showb, vsync, // vsync: one clock per picture; showt: toggles with a new "show"; showb: not taken over yet
	output logic [2:0] led, output logic reconf, output logic [3:0] rslot, input logic [4:0] slot,
	input  logic [27:0] joy, input logic [63:0] keys, input logic [7:0] btn,
	input  logic [3:0] ps2i, output logic [3:0] ps2o,
	output logic spi_clk, spi_mosi, input logic spi_miso, output logic spi_cs, spi_rtc, output logic sd_v, output logic [22:0] sd_a, output logic [31:0] sd_d, input logic sd_ack,
	output logic pht, phd, input logic [8:0] phs, output logic [31:0] usec,
	output logic aw, output logic [5:0] aa, output logic [31:0] ad, input logic [31:0] aq, input logic airq,
	output logic sim_v, input logic sim_rv, input logic [31:0] sim_q);

	logic [6:0] us; logic tick; logic [31:0] cyc, pics; logic [3:0] ien, iw; logic [23:0] tper, tcnt; logic [7:0] ctl; logic simsel, rd1, rd2; logic [31:0] q1a, q1b, q1c; logic [3:0] sel;
	// ---- PS/2 receivers
	logic [8:0] pk [0:1]; logic [1:0] pn, perr, prd;
	genvar k;
	generate for(k = 0; k < 2; k = k + 1) begin : ps
		logic [2:0] c, d; logic [3:0] n; logic [9:0] sh; logic [13:0] to; logic [3:0] fil; logic cf;
		always_ff @(posedge clk) begin
			c <= {c[1:0], ps2i[2*k]}; d <= {d[1:0], ps2i[2*k+1]};
			fil <= c[2] == cf ? '0 : fil + 1'b1; if(&fil) cf <= c[2];
			if(prd[k]) pn[k] <= 1'b0;
			to <= cf ? to + 1'b1 : '0;                       // a long pause ends a broken byte
			if(&to) n <= '0;
			if(&fil && !c[2]) begin                          // falling clock
				if(n == 0) begin if(!d[2]) n <= 4'd1; end
				else if(n == 4'd10) begin n <= '0; pk[k] <= {1'b0, sh[8:1]}; perr[k] <= !(^sh[9:1]); pn[k] <= 1'b1; end
				else n <= n + 1'b1;
				sh <= {d[2], sh[9:1]};
			end
			if(rst) begin n <= '0; pn[k] <= 1'b0; perr[k] <= 1'b0; cf <= 1'b1; end
		end
	end endgenerate
	// ---- SD card
	logic [31:0] ssh; logic sbusy; logic [9:0] sstat; logic wr; assign wr = io_v && io_wr && !io_a[19];
	spi sd (.clk, .rst, .w40(wr && io_a[7:2] == 6'h10), .w44(wr && io_a[7:2] == 6'h11), .w48(wr && io_a[7:2] == 6'h12), .w54(wr && io_a[7:2] == 6'h15), .d(io_d), .sh(ssh), .busy(sbusy), .stat(sstat),
		.spi_clk, .spi_mosi, .spi_miso, .spi_cs, .spi_rtc, .m_v(sd_v), .m_a(sd_a), .m_d(sd_d), .m_ack(sd_ack));
	initial pht = 1'b0;                                      // not reset: a change is a step of the PLL
	// ---- registers
	assign irq = |(iw & ien);
	always_ff @(posedge clk) begin
		us <= us == 7'(CLKS - 1) ? '0 : us + 1'b1; tick <= us == 0; if(tick) usec <= usec + 1'b1; cyc <= cyc + 1'b1;
		if(rd1 && !simsel && aa == 6'h07) begin iw[0] <= 1'b0; iw[3] <= 1'b0; end // one clock after the request, when q1a takes the value; a new event wins
		if(vsync) begin pics <= pics + 1'b1; iw[0] <= 1'b1; end
		iw[1] <= airq; iw[2] <= |pn;
		if(tick && tper != 0) begin if(tcnt == 0) begin tcnt <= tper - 1'b1; iw[3] <= 1'b1; end else tcnt <= tcnt - 1'b1; end
		bstart <= 1'b0; reconf <= 1'b0; prd <= '0; aw <= 1'b0; sim_v <= 1'b0;
		if(wr) case(io_a[7:2])
			6'h01: begin bstart <= 1'b1; bcmds <= io_d[24:2]; end
			6'h02: bfb <= io_d[24:6];
			6'h03: begin show <= io_d[24:6]; showt <= !showt; end
			6'h07: ien <= io_d[3:0];
			6'h08: begin ctl <= io_d[7:0]; reconf <= io_d[8]; rslot <= io_d[15:12]; end
			6'h0F: ps2o <= io_d[3:0];
			6'h14: begin pht <= !pht; phd <= io_d[1]; end
			6'h13: begin tper <= io_d[23:0]; tcnt <= io_d[23:0]; end
			default: if(io_a[7:6] == 2'b10) aw <= 1'b1;
		endcase
		aa <= io_a[7:2]; ad <= io_d;
		// reading takes three clocks: four groups of eight registers first, then one of them
		rd1 <= io_v && !io_wr; simsel <= io_a[19]; sel <= io_a[7:4];
		if(io_v && io_a[19]) sim_v <= 1'b1;
		case(io_a[4:2])
			3'd0: q1a <= 32'h45534C31; 3'd1: q1a <= {31'd0, bbusy || bstart}; 3'd2: q1a <= {7'd0, bfb, 6'd0}; 3'd3: q1a <= {31'd0, showb};
			3'd4: q1a <= pics; 3'd5: q1a <= usec; 3'd6: q1a <= cyc; default: q1a <= {28'd0, iw};
		endcase
		case(io_a[4:2])
			3'd0: q1b <= {11'd0, slot, 8'd0, ctl}; 3'd1: q1b <= {1'b0, joy[27:21], 1'b0, joy[20:14], 1'b0, joy[13:7], 1'b0, joy[6:0]}; 3'd2: q1b <= keys[31:0]; 3'd3: q1b <= keys[63:32];
			3'd4: q1b <= {24'd0, btn}; 3'd5: q1b <= {22'd0, perr[0], pn[0], pk[0][7:0]}; 3'd6: q1b <= {22'd0, perr[1], pn[1], pk[1][7:0]}; default: q1b <= {28'd0, ps2i};
		endcase
		case(io_a[4:2]) 3'd0, 3'd1: q1c <= ssh; 3'd2, 3'd3: q1c <= {31'd0, sbusy}; 3'd4: q1c <= {23'd0, phs}; 3'd5: q1c <= {22'd0, sstat}; default: q1c <= BUILD; endcase
		if(io_v && !io_wr && !io_a[19]) begin
			if(io_a[7:2] == 6'h0D) prd[0] <= 1'b1;
			if(io_a[7:2] == 6'h0E) prd[1] <= 1'b1;
		end
		rd2 <= rd1 && !simsel;
		io_rv <= rd2 || sim_rv;
		io_q <= simsel ? sim_q : sel[3] ? aq : sel[2] ? q1c : sel[1] ? q1b : q1a;
		if(rst) begin
			usec <= '0; cyc <= '0; pics <= '0; ien <= '0; iw <= '0; tper <= '0; us <= '0; ctl <= BOOT != 0 ? 8'd0 : 8'd1; ps2o <= '1; show <= '0; showt <= 1'b0; bfb <= '0; rd1 <= 1'b0; rd2 <= 1'b0; io_rv <= 1'b0;
		end
	end
	assign boot = !ctl[0]; assign led = ctl[3:1];
endmodule
