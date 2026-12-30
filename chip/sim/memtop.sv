// For memtest.cpp: the memory unit with the real SDRAM controller, scan-out and blitter (gfx_top). No CPU.
module memtop #(parameter CL = 3) (input logic clk, rst, mclk, mrst, pclk, prst,
	input  logic dc_v, output logic dc_ready, input logic dc_wr, dc_line, input logic [31:0] dc_a, dc_d, input logic [3:0] dc_m, output logic dr_v, dr_last, output logic [31:0] dr_d,
	input  logic ic_v, output logic ic_ready, input logic [31:0] ic_a, output logic ir_v, output logic [31:0] ir_d, input logic boot,
	output logic io_v, io_wr, output logic [19:0] io_a, output logic [31:0] io_d, input logic io_rv, input logic [31:0] io_q,
	input  logic x_v, x_wr, x_line, input logic [22:0] x_a, input logic [31:0] x_d, input logic [3:0] x_m, output logic x_ack, x_rv, x_rlast, output logic [31:0] x_q, output logic idle, ready, underrun,
	output logic [12:0] sa, output logic [1:0] sba, output logic scs_n, sras_n, scas_n, swe_n, output logic [1:0] sdqm, output logic [15:0] sdo, soe, input logic [15:0] sdi);
	logic [2:0] cv, cw, cwrap, cack, dport, dtag; logic [68:0] ca; logic [11:0] cl; logic [8:0] crt; logic curgent, cwpop, dv, dlast; logic [31:0] cwd, dd; logic [3:0] cwm; logic [8:0] rom_a; logic [31:0] rom_q;
	always_ff @(posedge clk) rom_q <= {23'h5A5A5A, rom_a} * 32'd2654435761;
	logic crst; assign crst = 1'b0;
	cpumem mu (.*);
	gfx_top #(.INIT(100), .tREFI(1030), .CL(CL)) g (.*, .start(1'b0), .cmds('0), .fb('0), .show(19'h77000), .busy(), .flip(), .hs(), .vs(), .de(), .rgb());
endmodule
