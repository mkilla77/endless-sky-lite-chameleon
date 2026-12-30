// Moves the SDRAM chip's clock in steps of the PLL (one eighth of a VCO period, 312.5 ps) while everything runs, so that the memory's real
// timing window can be measured on the board. One request (pht toggles, phd = 1: later) is one step. Handshake as in the Cyclone 10 LP
// handbook: phasestep high until phasedone has gone low, then low until phasedone is high again; scanclk = pclk.
// The position must outlive the reset button, because the button does not reset the PLL: only a lost lock clears both.
module ramphase (
	input  logic clk, pht, phd, output logic [8:0] phs,       // CPU clock; phs: bit 8 busy, bits 0-7 position (signed)
	input  logic pclk, locked, pdone, output logic pstep, pup);
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [2:0] rq; logic [1:0] dn, ak, lk;
	logic [1:0] st = '0; logic [4:0] n = '0; logic ack = 1'b0; logic signed [7:0] pos = '0, posq = '0; initial begin pstep = 1'b0; pup = 1'b0; end
	// The PLL answers with a low pulse that can be shorter than one clock here (on the board it always was missed, 2026-12-23): caught by the pulse itself.
	logic low = 1'b0; logic [1:0] lw = '0; always_ff @(posedge pclk or negedge pdone) if(!pdone) low <= 1'b1; else if(st == 2'd0) low <= 1'b0;
	always_ff @(posedge pclk) begin
		rq <= {rq[1:0], pht}; dn <= {dn[0], pdone}; lw <= {lw[0], low}; lk <= {lk[0], locked}; n <= n + 1'b1;
		case(st)
			2'd0: begin n <= '0; pup <= phd; if(rq[2] != ack) st <= 2'd1; end           // the direction stands one clock before the step
			2'd1: begin pstep <= 1'b1; if(n > 5'd3 && (lw[1] || n == 5'd31)) begin pstep <= 1'b0; n <= '0; st <= lw[1] ? 2'd2 : 2'd3; end end // no answer from the PLL: the position stays
			2'd2: if(n > 5'd3 && dn[1]) begin pos <= pup ? pos + 1'b1 : pos - 1'b1; st <= 2'd3; end
			default: begin ack <= !ack; st <= 2'd0; end                                 // the position is there before the answer
		endcase
		if(!lk[1]) pos <= '0;
	end
	always_ff @(posedge clk) begin ak <= {ak[0], ack}; posq <= pos; phs <= {pht != ak[1], posq}; end
endmodule
