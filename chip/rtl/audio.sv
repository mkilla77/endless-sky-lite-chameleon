// Sound: 16 channels of 16-bit mono samples from SDRAM, each with its own speed and volume left and right, mixed at CLK / DIV Hz.
// A channel's state and 16 samples read ahead live in one block RAM. No interpolation. Two sigma-delta outputs.
// Registers (word offsets 20-2F of io.sv): 20 W channel number (bits 0-3) and field (4-6), 21 W value for that field, R bit n: channel n plays, bit 16: the last value is still waiting (wait before the next)
//   fields: 0 address / 4 of the first sample (16 bytes aligned to 32), 1 end / 4, 2 loop / 4 (0 = stop at the end), 3 speed (4.12), 4 volume left | right << 16 (0-256), 5 start (1) or stop (0)
module audio #(parameter DIV = 2083) (
	input  logic clk, rst, input logic aw, input logic [5:0] aa, input logic [31:0] ad, output logic [31:0] aq, output logic airq,
	output logic x_v, output logic [22:0] x_a, input logic x_ack, x_rv, x_rlast, input logic [31:0] x_q,
	output logic sl, sr);
	// memory: 16 words per channel: 0-7 samples, 8 next line, 9 end, 10 loop, 11 speed, 12 volumes, 13 position (0-15 . 12 bits)
	logic we; logic [7:0] wa, ra; logic [31:0] wd, q;
	(* ramstyle = "M9K, no_rw_check" *) logic [31:0] m [0:255];
	always_ff @(posedge clk) begin if(we) m[wa] <= wd; q <= m[ra]; end
	logic [15:0] on; logic [6:0] sel; logic pw; logic [31:0] pd; logic [2:0] pf; logic [3:0] pc;
	typedef enum logic [4:0] {IDLE, POS, POS2, SPD, SPD2, SMP, SMP2, VOL, VOL2, MUL, MULR, NEXT, LINE, LINE2, END1, LOOP1, FETCH, WAITD, DONE} st_t;
	st_t st; logic [11:0] div; logic tick; logic [3:0] c; logic [16:0] pos; logic [15:0] spd; logic signed [15:0] s; logic [17:0] vol; logic signed [23:0] al, ar; logic [22:0] line; logic [2:0] wi; logic first; logic [15:0] fresh;
	logic signed [26:0] pr; logic signed [15:0] ol, orr; logic signed [9:0] vv;
	assign aq = {15'd0, pw, on}; assign x_a = line;
	function automatic logic signed [15:0] sat(input logic signed [23:0] v); return v > 24'sd32767 ? 16'sd32767 : v < -24'sd32768 ? 16'sh8000 : v[15:0]; endfunction
	always_ff @(posedge clk) begin
		if(div == 0) tick <= 1'b1; div <= div == 0 ? 12'(DIV - 1) : div - 1'b1; airq <= 1'b0; we <= 1'b0;
		pr <= s * vv;
		if(aw && aa == 6'h20) sel <= ad[6:0];
		if(aw && aa == 6'h21) begin pw <= 1'b1; pd <= ad; pf <= sel[6:4]; pc <= sel[3:0]; end
		if(pw && (st == IDLE || st == NEXT)) begin           // the CPU's writes go in between two channels
			pw <= 1'b0; we <= pf != 3'd5; wa <= {pc, 1'b1, pf}; wd <= pd;
			if(pf == 3'd5) begin on[pc] <= pd[0]; fresh[pc] <= pd[0]; end
		end else case(st)
			IDLE: if(tick) begin tick <= 1'b0; st <= POS; c <= '0; al <= '0; ar <= '0; ol <= sat(al); orr <= sat(ar); end
			POS: begin ra <= {c, 4'd13}; if(on[c]) st <= fresh[c] ? LINE : POS2; else st <= NEXT; end
			POS2: begin ra <= {c, 4'd11}; st <= SPD; end
			SPD: begin pos <= {1'b0, q[15:0]}; ra <= {c, 1'b0, q[15:13]}; st <= SPD2; end
			SPD2: begin spd <= q[15:0]; ra <= {c, 4'd12}; st <= SMP; end
			SMP: begin s <= pos[12] ? q[31:16] : q[15:0]; pos <= {1'b0, pos[15:0]} + {1'b0, spd}; st <= VOL; end
			VOL: begin vol <= {q[24:16], q[8:0]}; vv <= {1'b0, q[8:0]}; st <= VOL2; end
			VOL2: begin vv <= {1'b0, vol[17:9]}; st <= MUL; end
			MUL: begin al <= al + 24'(pr >>> 8); st <= MULR; end
			MULR: begin ar <= ar + 24'(pr >>> 8); we <= 1'b1; wa <= {c, 4'd13}; wd <= {16'd0, pos[15:0]}; st <= pos[16] ? LINE : NEXT; end
			LINE: begin ra <= {c, 4'd8}; st <= LINE2; end
			LINE2: begin ra <= {c, 4'd9}; st <= END1; end
			END1: begin line <= q[22:0]; ra <= {c, 4'd10}; st <= LOOP1; end
			LOOP1: begin                                     // q = end
				if(line >= q[22:0]) first <= 1'b1; else first <= 1'b0; // past the end: go to the loop point
				st <= FETCH;
				if(fresh[c]) begin we <= 1'b1; wa <= {c, 4'd13}; wd <= '0; end
				fresh[c] <= 1'b0;
			end
			FETCH: begin                                     // q = loop
				first <= 1'b0; wi <= '0;
				if(first && q[22:0] == 0) begin on[c] <= 1'b0; airq <= 1'b1; st <= NEXT; end
				else begin line <= first ? q[22:0] : line; x_v <= 1'b1; st <= WAITD; end
			end
			WAITD: begin
				if(x_ack) x_v <= 1'b0;
				if(x_rv) begin we <= 1'b1; wa <= {c, 1'b0, wi}; wd <= x_q; wi <= wi + 1'b1; if(x_rlast) st <= DONE; end
			end
			DONE: begin we <= 1'b1; wa <= {c, 4'd8}; wd <= {9'd0, line + 23'd8}; st <= NEXT; end
			default: begin c <= c + 1'b1; st <= c == 4'd15 ? IDLE : POS; end
		endcase
		if(rst) begin st <= IDLE; on <= '0; fresh <= '0; pw <= 1'b0; x_v <= 1'b0; div <= '0; al <= '0; ar <= '0; first <= 1'b0; ol <= '0; orr <= '0; end
	end
	logic [16:0] dl, dr;
	always_ff @(posedge clk) begin dl <= {1'b0, dl[15:0]} + {1'b0, !ol[15], ol[14:0]}; dr <= {1'b0, dr[15:0]} + {1'b0, !orr[15], orr[14:0]}; sl <= dl[16]; sr <= dr[16]; if(rst) begin dl <= '0; dr <= '0; end end
endmodule
