// The ES-lite chip: CPU, memory unit, graphics, sound and devices. Everything except the PLL and the Chameleon's own pins
// (chip/board), so that the simulation (chip/sim) runs exactly what Quartus compiles.
// Clocks: clk CPU, blitter, devices; mclk SDRAM; pclk pixels. They are treated as unrelated; every crossing goes through a FIFO or a
// two-step synchroniser.
module chip #(parameter CLKS = 100, BOOT = 1, INIT = 27000, tREFI = 1030, tRCD = 3, tRP = 3, tRC = 9, tRAS = 6, tWR = 2, tRRD = 2, CL = 2, BUILD = 32'h26123001, ROM = "rom.hex") (
	input  logic clk, mclk, pclk, arst,                      // arst: may come at any time
	input  logic locked, pdone, output logic pstep, pup,     // the PLL: moves the clock of the SDRAM chip (ramphase.sv)
	output logic hs, vs, de, underrun, output logic [14:0] rgb,
	output logic [12:0] sa, output logic [1:0] sba, output logic scs_n, sras_n, scas_n, swe_n, output logic [1:0] sdqm, output logic [15:0] sdo, soe, input logic [15:0] sdi,
	output logic sl, sr,
	output logic [2:0] led, input logic [27:0] joy, input logic [63:0] keys, input logic [7:0] btn, input logic [3:0] ps2i, output logic [3:0] ps2o,
	output logic spi_clk, spi_mosi, input logic spi_miso, output logic spi_cs, spi_rtc,  // the select lines of SD card and clock chip; there is none for the flash chip
	input  logic usb_ck, usb_rx, usb_cts_n, output logic usb_tx,
	output logic sim_v, sim_wr, output logic [19:0] sim_a, output logic [31:0] sim_d, input logic sim_rv, input logic [31:0] sim_q);

	// ---- resets
	logic [2:0] r1, r2, r3; logic rst, mrst, prst, crst, irst, cpurst, ready; logic [1:0] rdy;
	always_ff @(posedge clk or posedge arst) if(arst) r1 <= '1; else r1 <= {r1[1:0], 1'b0};
	always_ff @(posedge mclk or posedge arst) if(arst) r2 <= '1; else r2 <= {r2[1:0], 1'b0};
	always_ff @(posedge pclk or posedge arst) if(arst) r3 <= '1; else r3 <= {r3[1:0], 1'b0};
	always_ff @(posedge clk) begin rst <= r1[2]; rdy <= {rdy[0], ready}; irst <= r1[2] || cpurst; crst <= r1[2] || cpurst || !rdy[1]; end
	always_ff @(posedge mclk) mrst <= r2[2];
	always_ff @(posedge pclk) prst <= r3[2];

	// ---- CPU
	logic dc_v, dc_ready, dc_wr, dr_v, dr_last, ic_v, ic_ready, ir_v, irq, dc_unc, dc_last; logic [31:0] dc_ax, dc_a, dc_d, dr_d, ic_ax, ic_a, ir_d; logic [3:0] dc_m; logic [2:0] dc_size, ic_size;
	VxP cpu (.clk, .reset(crst), .timerInterrupt(1'b0), .externalInterrupt(irq), .softwareInterrupt(1'b0),
		.dBus_cmd_valid(dc_v), .dBus_cmd_ready(dc_ready), .dBus_cmd_payload_wr(dc_wr), .dBus_cmd_payload_uncached(dc_unc), .dBus_cmd_payload_address(dc_ax), .dBus_cmd_payload_data(dc_d), .dBus_cmd_payload_mask(dc_m), .dBus_cmd_payload_size(dc_size), .dBus_cmd_payload_last(dc_last),
		.dBus_rsp_valid(dr_v), .dBus_rsp_payload_last(dr_last), .dBus_rsp_payload_data(dr_d), .dBus_rsp_payload_error(1'b0),
		.iBus_cmd_valid(ic_v), .iBus_cmd_ready(ic_ready), .iBus_cmd_payload_address(ic_ax), .iBus_cmd_payload_size(ic_size), .iBus_rsp_valid(ir_v), .iBus_rsp_payload_data(ir_d), .iBus_rsp_payload_error(1'b0));
`ifdef SIM  // the snapshots come from a PC program whose stack lies far above 32 MB: it is moved to the last 64 KB
	function automatic logic [31:0] place(input logic [31:0] a); return a[31:28] != 4'hF && a[31:25] != 0 ? {16'h01FF, a[15:0]} : a; endfunction
	assign dc_a = place(dc_ax); assign ic_a = place(ic_ax);
`else
	assign dc_a = dc_ax; assign ic_a = ic_ax;
`endif

	// ---- boot ROM, 2 KB
	logic boot; logic [8:0] rom_a; logic [31:0] rom_q; (* ramstyle = "M9K" *) logic [31:0] rom [0:511];
	initial $readmemh(ROM, rom);
	always_ff @(posedge clk) rom_q <= rom[rom_a];

	// ---- memory unit
	logic io_v, io_wr, io_rv, x_v, x_wr, x_line, x_ack, x_rv, x_rlast, idle; logic [19:0] io_a; logic [31:0] io_d, io_q, x_d, x_q; logic [22:0] x_a; logic [3:0] x_m;
	logic [2:0] cv, cw, cwrap, cack, dport, dtag; logic [68:0] ca; logic [11:0] cl; logic [8:0] crt; logic curgent, cwpop, dv, dlast; logic [31:0] cwd, dd; logic [3:0] cwm;
	cpumem mu (.clk, .rst, .mclk, .mrst, .crst(irst), .dc_v, .dc_ready, .dc_wr, .dc_line(dc_size == 3'd5), .dc_a, .dc_d, .dc_m, .dr_v, .dr_last, .dr_d, .ic_v, .ic_ready, .ic_a, .ir_v, .ir_d, .boot, .rom_a, .rom_q,
		.io_v, .io_wr, .io_a, .io_d, .io_rv, .io_q, .x_v, .x_wr, .x_line, .x_a, .x_d, .x_m, .x_ack, .x_rv, .x_rlast, .x_q, .idle,
		.cv, .cw, .cwrap, .ca, .cl, .crt, .curgent, .cack, .cwpop, .cwd, .cwm, .dv, .dlast, .dd, .dport, .dtag);

	// ---- devices
	logic bstart, showt, bbusy, showb, vsync, reconf, aw, airq; logic [22:0] bcmds; logic [18:0] bfb, show; logic [3:0] rslot; logic [4:0] slot; logic [5:0] aa; logic [31:0] ad, aq, usec; logic pht, phd; logic [8:0] phs; logic sd_v; logic [22:0] sd_a; logic [31:0] sd_d;
	io #(.CLKS(CLKS), .BOOT(BOOT), .BUILD(BUILD)) dev (.clk, .rst(irst), .io_v, .io_wr, .io_a, .io_d, .io_rv, .io_q, .boot, .irq, .bstart, .bcmds, .bfb, .show, .showt, .bbusy, .showb, .vsync, .led, .reconf, .rslot, .slot,
		.joy, .keys, .btn, .ps2i, .ps2o, .spi_clk, .spi_mosi, .spi_miso, .spi_cs, .spi_rtc, .sd_v, .sd_a, .sd_d, .sd_ack(x_ack && xs[1]), .pht, .phd, .phs, .usec, .aw, .aa, .ad, .aq, .airq, .sim_v, .sim_rv, .sim_q);
	ramphase rp (.clk, .pht, .phd, .phs, .pclk, .locked, .pdone, .pstep, .pup);
	always_ff @(posedge clk) begin sim_wr <= io_wr; sim_a <= io_a; sim_d <= io_d; end // together with sim_v
	logic a_v, a_ack, a_rv; logic [22:0] a_a;
	audio #(.DIV(CLKS * 1000 / 48)) snd (.clk, .rst(irst), .aw, .aa, .ad, .aq, .airq, .x_v(a_v), .x_a(a_a), .x_ack(a_ack), .x_rv(a_rv), .x_rlast, .x_q, .sl, .sr);
	logic u_v, u_wr, u_ack, u_rv; logic [22:0] u_a; logic [31:0] u_d; logic [3:0] u_m;
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [1:0] ur; always_ff @(posedge clk) ur <= {ur[0], underrun};
	usblink #(.BUILD(BUILD)) usb (.usec, .state({ur[1], rdy[1], boot, bbusy, phs}), .clk, .rst, .sck(usb_ck), .srx(usb_rx), .scts_n(usb_cts_n), .stx(usb_tx), .reconf, .rslot, .slot, .cpurst, .x_v(u_v), .x_wr(u_wr), .x_a(u_a), .x_d(u_d), .x_m(u_m), .x_ack(u_ack), .x_rv(u_rv), .x_q);
	// sound, SD card and USB take turns on the memory unit's extra port
	logic [1:0] xs; logic xb;                                // xs: 0 sound, 1 USB, 2 SD card; xb: busy until the write is taken or the last word is there
	assign a_ack = x_ack && xs == 0; assign u_ack = x_ack && xs[0]; assign a_rv = x_rv && xs == 0; assign u_rv = x_rv && xs[0];
	always_ff @(posedge clk) begin
		if(!xb) begin
			if(a_v || sd_v || u_v) begin xb <= 1'b1; x_v <= 1'b1; xs <= a_v ? 2'd0 : sd_v ? 2'd2 : 2'd1; x_wr <= !a_v && (sd_v || u_wr); x_line <= a_v; x_a <= a_v ? a_a : sd_v ? sd_a : u_a; x_d <= sd_v ? sd_d : u_d; x_m <= sd_v ? 4'hF : u_m; end
		end else begin
			if(x_ack) x_v <= 1'b0;
			if((x_ack && x_wr) || (x_rv && x_rlast)) xb <= 1'b0;
		end
		if(rst) begin xb <= 1'b0; x_v <= 1'b0; end
	end

	// ---- graphics
	logic flip; logic [18:0] base;
	gfx_top #(.tRCD(tRCD), .tRP(tRP), .tRC(tRC), .tRAS(tRAS), .tWR(tWR), .tRRD(tRRD), .CL(CL), .tREFI(tREFI), .INIT(INIT)) gfx (.clk, .rst, .mclk, .mrst, .pclk, .prst, .start(bstart), .cmds(bcmds), .fb(bfb), .show(base), .busy(bbusy), .flip,
		.cv, .cw, .cwrap, .ca, .cl, .crt, .curgent, .cack, .cwpop, .cwd, .cwm, .dv, .dlast, .dd, .dport, .dtag, .ready, .hs, .vs, .de, .underrun, .rgb, .sa, .sba, .scs_n, .sras_n, .scas_n, .swe_n, .sdqm, .sdo, .soe, .sdi);
	// a new address for the screen crosses to mclk with a toggle; the answer comes back when a picture has started with it
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [2:0] st, at, ft; logic pend, pendq, ackt, flipt;
	always_ff @(posedge mclk) begin
		st <= {st[1:0], showt}; pendq <= pend;
		if(flip) flipt <= !flipt;
		if(flip && pend && pendq) begin pend <= 1'b0; ackt <= st[2]; end
		if(st[2] != st[1]) begin base <= show; pend <= 1'b1; end
		if(mrst) begin st <= '0; pend <= 1'b0; pendq <= 1'b0; ackt <= 1'b0; flipt <= 1'b0; base <= '0; end
	end
	always_ff @(posedge clk) begin at <= {at[1:0], ackt}; ft <= {ft[1:0], flipt}; if(rst) begin at <= '0; ft <= '0; end end
	assign showb = showt != at[1]; assign vsync = ft[2] != ft[1];
endmodule
