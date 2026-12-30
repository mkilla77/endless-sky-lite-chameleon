// FIFO in one block RAM, one clock. The oldest entry is at the output while !empty. "used" may be a clock late.
module sfifo #(parameter W = 36, A = 8) (
	input logic clk, rst, push, input logic [W-1:0] d, input logic pop, output logic [W-1:0] q, output logic empty, output logic [A:0] used);
	logic [A:0] wp, rp, rp1, rpn; logic take;               // rp1: always rp + 1
	assign take = pop && !empty; assign rpn = take ? rp1 : rp;
	always_ff @(posedge clk) if(rst) begin wp <= '0; rp <= '0; rp1 <= (A+1)'(1); empty <= 1'b1; used <= '0; end
	else begin wp <= wp + push; if(take) begin rp <= rp1; rp1 <= rp1 + 1'b1; end empty <= take ? rp1 == wp : rp == wp; used <= wp - rpn; end
	ram2 #(.W(W), .A(A)) r (.wclk(clk), .we(push), .wa(wp[A-1:0]), .wd(d), .rclk(clk), .re(1'b1), .ra(rpn[A-1:0]), .q);
endmodule
