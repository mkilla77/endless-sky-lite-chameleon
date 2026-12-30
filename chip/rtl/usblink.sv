// The USB micro's link: 9-bit words over a synchronous serial line, bit 8 = command.
// Reads and writes memory for the PC (chaco), can stop the CPU (a write to an address with bit 31 set) and starts another flash slot.
// Reads with address bit 30 set answer from here, even when the CPU or the memory does not work: "ESL1", build number, microseconds (they
// run: a sign of life), state (0-7 position and 8 busy of the SDRAM clock, 9 blitter busy, 10 boot ROM on, 11 SDRAM ready, 12 scan-out ran dry). Writes there do nothing.
module usblink #(parameter BUILD = 0) (
	input  logic [31:0] usec, input logic [12:0] state,
	input  logic clk, rst, input logic sck, srx, scts_n, output logic stx,   // srx: from the micro
	input  logic reconf, input logic [3:0] rslot, output logic [4:0] slot, output logic cpurst,
	output logic x_v, x_wr, output logic [22:0] x_a, output logic [31:0] x_d, output logic [3:0] x_m, input logic x_ack, x_rv, input logic [31:0] x_q);
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [2:0] ck, rx, ct;
	logic up, dn; assign up = ck[1] && !ck[2]; assign dn = !ck[1] && ck[2];
	// ---- receive
	logic [3:0] rn; logic [8:0] rsh; logic rnew;
	always_ff @(posedge clk) begin
		ck <= {ck[1:0], sck}; rx <= {rx[1:0], srx}; ct <= {ct[1:0], scts_n}; rnew <= 1'b0;
		if(up) begin
			if(rn == 0) begin if(!rx[2]) rn <= 4'd1; end
			else if(rn == 4'd10) begin rn <= '0; rnew <= rx[2]; end
			else begin rsh <= {rx[2], rsh[8:1]}; rn <= rn + 1'b1; end
		end
		if(rst) rn <= '0;
	end
	// ---- send
	logic [3:0] tn; logic [8:0] tsh, td; logic tfull, tput;
	always_ff @(posedge clk) begin
		if(dn) begin
			if(tn == 0) begin if(tfull && !ct[2]) begin stx <= 1'b0; tsh <= td; tfull <= 1'b0; tn <= 4'd1; end else stx <= 1'b1; end
			else if(tn == 4'd10) begin stx <= 1'b1; tn <= '0; end
			else begin stx <= tsh[0]; tsh <= {1'b1, tsh[8:1]}; tn <= tn + 1'b1; end
		end
		if(tput) begin tfull <= 1'b1; td <= tdn; end
		if(rst) begin tn <= '0; tfull <= 1'b0; stx <= 1'b1; end
	end
	// ---- commands
	logic [2:0] n; logic wrc, rdc; logic [31:0] a; logic [23:0] len; logic [8:0] tdn; logic have; logic [31:0] w; logic hello, rcp; logic [15:0] wt;
	logic [7:0] wd; assign x_a = a[24:2]; assign x_d = {4{wd}}; // held: the memory can be busy (sound, SD card) until the next byte has begun to arrive
	always_ff @(posedge clk) begin
		tput <= 1'b0; wt <= wt + 1'b1;
		if(x_ack) begin x_v <= 1'b0; if(x_wr) a <= a + 1'b1; end
		if(rnew && rsh[8]) begin
			n <= '0; wrc <= rsh[7:0] == 8'h01; rdc <= rsh[7:0] == 8'h02; have <= 1'b0; if(!rsh[4]) cpurst <= 1'b0;
			if(rsh[7:4] == 4'h1) begin slot <= rsh[4:0]; hello <= 1'b0; end
		end else if(rnew) begin
			if((wrc || rdc) && n < 3'd4) begin a <= {a[23:0], rsh[7:0]}; n <= n + 1'b1; end
			else if(rdc && n < 3'd7) begin len <= {len[15:0], rsh[7:0]}; n <= n + 1'b1; end
			else if(wrc) begin if(a[31]) cpurst <= 1'b1; else if(!a[30]) begin x_v <= 1'b1; wd <= rsh[7:0]; x_wr <= 1'b1; x_m <= 4'd1 << a[1:0]; end end
		end
		if(rdc && n == 3'd7 && len != 0) begin
			if(!have && !x_v) begin x_v <= !a[30]; x_wr <= 1'b0; have <= 1'b1; rcp <= a[30]; if(a[30]) case(a[3:2]) 2'd0: w <= 32'h45534C31; 2'd1: w <= BUILD; 2'd2: w <= usec; default: w <= {19'd0, state}; endcase end
			if(have && rcp && !tfull && !tput) begin tput <= 1'b1; tdn <= {1'b0, w[a[1:0]*8 +: 8]}; a <= a + 1'b1; len <= len - 1'b1; if(a[1:0] == 2'd3) have <= 1'b0; end
		end
		if(x_rv) begin w <= x_q; rcp <= 1'b1; end
		if(hello && &wt && !tfull && !tput) begin tput <= 1'b1; tdn <= 9'h12A; end                  // "I am here", until the micro names the slot
		if(reconf) begin tput <= 1'b1; tdn <= {5'b11111, rslot}; end
		if(rst) begin n <= '0; wrc <= 1'b0; rdc <= 1'b0; x_v <= 1'b0; cpurst <= 1'b0; hello <= 1'b1; have <= 1'b0; slot <= '0; wt <= '0; len <= '0; rcp <= 1'b0; end
	end
endmodule
