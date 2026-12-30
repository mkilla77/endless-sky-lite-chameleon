// Block RAM with one write and one read port, two clocks. Read data one clock after the address.
module ram2 #(parameter W = 32, A = 8) (
	input  logic wclk, we, input logic [A-1:0] wa, input logic [W-1:0] wd,
	input  logic rclk, re, input logic [A-1:0] ra, output logic [W-1:0] q);
	(* ramstyle = "M9K, no_rw_check" *) logic [W-1:0] m [0:(1<<A)-1];
	always_ff @(posedge wclk) if(we) m[wa] <= wd;
	always_ff @(posedge rclk) if(re) q <= m[ra];
endmodule
