// Scan-out, blitter and SDRAM controller together. The three CPU ports (1 data refill, 2 code refill, 3 stores) come from outside.
module gfx_top #(parameter tRCD = 3, tRP = 3, tRC = 9, tRAS = 6, tWR = 2, tRRD = 2, CL = 3, tREFI = 930, INIT = 27000, CL2 = 6) (
	input  logic clk, rst, mclk, mrst, pclk, prst,
	input  logic start, input logic [22:0] cmds, input logic [18:0] fb, show, output logic busy, flip,
	input  logic [2:0] cv, cw, cwrap, input logic [68:0] ca, input logic [11:0] cl, input logic [8:0] crt, input logic curgent, output logic [2:0] cack, output logic cwpop, input logic [31:0] cwd, input logic [3:0] cwm,
	output logic dv, dlast, output logic [31:0] dd, output logic [2:0] dport, dtag, output logic ready,
	output logic hs, vs, de, underrun, output logic [14:0] rgb,
	output logic [12:0] sa, output logic [1:0] sba, output logic scs_n, sras_n, scas_n, swe_n, output logic [1:0] sdqm, output logic [15:0] sdo, soe, input logic [15:0] sdi);
	logic sv, surg, bv, bw; logic [22:0] sadr, badr; logic [3:0] bl, bm; logic [1:0] bt; logic [31:0] bd; logic [4:0] ack, wpop;
	assign cack = ack[3:1]; assign cwpop = wpop[3];
	scanout so (.mclk, .mrst, .base(show), .rv(sv), .ra(sadr), .urgent(surg), .ack(ack[0]), .dv(dv && dport == 3'd0), .dd, .flip, .pclk, .prst, .hs, .vs, .de, .rgb, .underrun);
	blitter #(.CL2(CL2)) bb (.clk, .rst, .start, .cmds, .fb, .busy, .mclk, .mrst, .rv(bv), .rw(bw), .ra(badr), .rl(bl), .rt(bt), .ack(ack[4]), .wd(bd), .wm(bm), .wpop(wpop[4]), .dv(dv && dport == 3'd4), .dd, .dtag(dtag[1:0]));
	sdram_ctl #(.tRCD(tRCD), .tRP(tRP), .tRC(tRC), .tRAS(tRAS), .tWR(tWR), .tRRD(tRRD), .CL(CL), .tREFI(tREFI), .INIT(INIT)) mem (.clk(mclk), .rst(mrst), .rv({bv, cv, sv}), .rw({bw, cw, 1'b0}), .rwrap({1'b0, cwrap, 1'b0}),
		.ra({badr, ca, sadr}), .rl({bl, cl, 4'd15}), .rt({1'b0, bt, crt, 3'd0}), .urgent({curgent, 2'b00, surg}), .ack, .wpop, .wd({bd, cwd, 96'd0}), .wm({bm, cwm, 12'd0}),
		.dv, .dlast, .dd, .dport, .dtag, .ready, .sa, .sba, .scs_n, .sras_n, .scas_n, .swe_n, .sdqm, .sdo, .soe, .sdi);
endmodule
