// FIFO between two clocks. The oldest entry is always at the output (q valid while !empty).
// REGS=1 builds it from flip-flops (for the short ones), otherwise one block RAM.
// The writer must watch "full" or count for itself.
module afifo #(parameter W = 32, A = 8, REGS = 0) (
	input  logic wclk, wrst, push, input logic [W-1:0] d, output logic full, wempty,
	input  logic rclk, rrst, pop, output logic [W-1:0] q, output logic empty);
	logic [A:0] wp, wg, rp, rg, rp1, rpn; logic take;        // wpn, rp1: always the next position, in registers, so that push and pop only have to choose
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [A:0] wg1, wg2, rg1, rg2;
	function automatic logic [A:0] gray(input logic [A:0] b); return b ^ (b >> 1); endfunction
	logic [A:0] wpn;
	// write side
	always_ff @(posedge wclk)
		if(wrst) begin wp <= '0; wpn <= (A+1)'(1); wg <= '0; rg1 <= '0; rg2 <= '0; full <= 1'b0; wempty <= 1'b1; end
		else begin
			rg1 <= rg; rg2 <= rg1;
			if(push) begin wp <= wpn; wpn <= wpn + 1'b1; wg <= gray(wpn); end
			full <= push ? gray(wpn) == {~rg2[A:A-1], rg2[A-2:0]} : wg == {~rg2[A:A-1], rg2[A-2:0]};
			wempty <= !push && wg == rg2;
		end
	// read side
	assign take = pop && !empty;
	assign rpn = take ? rp1 : rp;
	always_ff @(posedge rclk)
		if(rrst) begin rp <= '0; rp1 <= (A+1)'(1); rg <= '0; wg1 <= '0; wg2 <= '0; empty <= 1'b1; end
		else begin
			wg1 <= wg; wg2 <= wg1;
			if(take) begin rp <= rp1; rp1 <= rp1 + 1'b1; rg <= gray(rp1); end
			empty <= take ? gray(rp1) == wg2 : rg == wg2;
		end
	generate if(REGS) begin : g
		logic [W-1:0] m [0:(1<<A)-1];
		always_ff @(posedge wclk) if(push) m[wp[A-1:0]] <= d;
		always_ff @(posedge rclk) q <= m[rpn[A-1:0]];
	end else begin : g
		ram2 #(.W(W), .A(A)) r (.wclk, .we(push), .wa(wp[A-1:0]), .wd(d), .rclk, .re(1'b1), .ra(rpn[A-1:0]), .q);
	end endgenerate
endmodule
