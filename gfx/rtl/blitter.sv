// The ES-lite blitter: bit-exact with eslite/port/src/BlitRef.cpp. One pixel per clock; groups of 8 pixels in a row that lie
// completely outside a shape take one clock.
//
// Command words (32 bits; header: bits 0-7 op, 8-15 mode, 16-23 length in words). The CPU prepares them from the same
// values as BlitRef's commands (gfx/sim/translate.h is the reference): boxes are clipped to the screen and never empty.
//   OP_BOX (2), 14 or 16 words. Mode: bits 0-2 shape, bits 4-6 source.
//        [1] texture line address | tiles per row << 20   (RING: first step of C in y)     not in the 14-word form
//        [2] texture w | h << 16 (used by outlines only)                                   not in the 14-word form
//        [3] colour, premultiplied ARGB. PAL source: palette address / 1024 | (alpha & 255) << 24, 0 = 256
//        [4] x0 | y0 << 16   [5] x1 | y1 << 16 (exclusive)
//        Mode bit 7 for RING, RSMALL, RBIG with the source colour: soft edges. L0 and L1 are the squares half a pixel farther out (in); [2] is BlitRef::Edges::how:
//        bits 0-17 2^32 / d, d = the difference between the squares of the edge and one pixel further in, shifted by 18-19: 0 = 5 to the left, 1 = 2 to
//        the left, 2 = 1 to the right; bit 20: no inner edge. The colour's strength is the distance to the nearer edge.
//        Mode bit 7 for RECT and TRI with the sources colour and PAL: smooth. Each pixel is the mean of four samples (BlitRef::Samples), what lies outside
//        counts as empty; four clocks per pixel. [8] to [11] must be multiples of 8 then.
//        [6] A   [7] B   [8] dA/dx   [9] dB/dx   [10] dA/dy   [11] dB/dy   [12] L0   [13] L1   [14] L2   [15] L3
//        shape ALL: every pixel. RECT: L0 <= A < L1 and L2 <= B < L3. TRI: A >= 0, B >= 0, A + B < 65536.
//        RING: L1 <= C < L0; C starts at L2, its step in x at L3, both steps grow by 512.
//        RSMALL: also A <= 0 and B > 0. RBIG: also not (B <= 0 and A > 0).
//   OP_CLEAR (3), 2 words: [1] colour (opaque). Only as the first command: the whole screen gets this colour, but each piece of
//        32 pixels only when something is drawn there for the first time, or at the end of the list.
//   OP_FILL (1), 4 words: [1] colour, [2] x0 | y0 << 16, [3] x1 | y1 << 16.
//   OP_TEXT (6), 5 words: [1] as above, [2] colour, [3] first texel x | y << 16, [4] x0 | y0 << 10 | (w-1) << 20 | (h-1) << 26.
//   OP_STARPARAM (4), 49 words, as BlitRef. Overwrites the palette: load it again after a PAL box.
//   OP_STARS (5), 6 words: [1] address of the first star / 4, [2] count, [3] tx, [4] ty, [5] scale (below 2^18).
//   A header of 0 ends the list.
// Textures: 8 bits per texel in tiles of 8 x 4 texels, one tile = one 32-byte line, tiles row by row.
module blitter #(parameter CL2 = 6) (                    // log2 of the texture cache's lines (32 bytes each)
	input  logic clk, rst, start, input logic [22:0] cmds, input logic [18:0] fb, output logic busy,
	// memory port (SDRAM clock): one queue, reads and writes stay in order
	input  logic mclk, mrst, output logic rv, rw, output logic [22:0] ra, output logic [3:0] rl, output logic [1:0] rt, input logic ack,
	output logic [31:0] wd, output logic [3:0] wm, input logic wpop,
	input  logic dv, input logic [31:0] dd, input logic [1:0] dtag);

	localparam logic [1:0] T_CMD = 0, T_TEX = 1, T_DST = 2;
	localparam logic [2:0] S_ALL = 0, S_RECT = 1, S_TRI = 2, S_RING = 3, S_RSMALL = 4, S_RBIG = 5, S_STAR = 6;
	localparam logic [2:0] C_COL = 0, C_PAL = 1, C_COV = 2, C_OUT = 3, C_STAR = 4, C_SCOL = 5, C_SPAL = 6, C_RING = 7;

	typedef enum logic [4:0] {INIT, IDLE, FLUSH, HEAD, PAR, BOX, ROW, SAMP, WALK, TAIL, PALCHK, PALGET, SPWAIT, SPAR, STREQ, STGET, ST3, ST4, ST5, ST6, ST7, ST8, ST9, FINISH, FIN2, BLANK, FIN3} state_t;
	state_t st;

	// =============================== command list, 64 bytes at a time ===============================
	logic run, creq, cgnt, cpop, cempty, crst; logic [22:0] ca; logic [8:0] cused; logic [31:0] cq; logic [1:0] crs;
	always_ff @(posedge clk) begin
		if(cgnt) ca <= {ca[22:4] + 1'b1, 4'd0};
		cused <= cused + (cgnt ? 9'd16 - ca[3:0] : 9'd0) - 9'(cpop);
		creq <= run && st < FINISH && !cgnt && cused < 9'd224;
		if(st == IDLE) begin ca <= cmds; cused <= '0; creq <= 1'b0; end
	end
	always_ff @(posedge mclk) crs <= {crs[0], crst};
	afifo #(.W(32), .A(8)) cf (.wclk(mclk), .wrst(crs[1]), .push(dv && dtag == T_CMD), .d(dd), .full(), .wempty(), .rclk(clk), .rrst(crst), .pop(cpop), .q(cq), .empty(cempty));

	// =============================== lines from memory: texture tiles, palettes, stars ===============================
	logic lpush, lgnt, lpop, lempty, lfree, lroom, treq, dhalf; logic [19:0] lline, tq0, lastl; logic [63:0] lq; logic [31:0] dl; logic [5:0] lout; logic pair;
	logic [19:0] tq [0:15]; logic [15:0] tdbl; logic [4:0] twp, trp, tfill, twl;
	always_ff @(posedge mclk) begin if(dv && dtag == T_TEX) begin dhalf <= !dhalf; dl <= dd; end if(mrst) dhalf <= 1'b0; end
	afifo #(.W(64), .A(7)) lf (.wclk(mclk), .wrst(mrst), .push(dv && dtag == T_TEX && dhalf), .d({dd, dl}), .full(), .wempty(), .rclk(clk), .rrst(rst), .pop(lpop), .q(lq), .empty(lempty));
	assign treq = twp != trp; assign tq0 = tq[trp[3:0]]; assign tfill = twp - trp; assign twl = twp - 5'd1;
	assign pair = tfill > 5'd1 && lline[0] && !lastl[0] && lline[19:1] == lastl[19:1]; // the second half of 64 bytes: goes with the first
	always_ff @(posedge clk) begin
		if(lpush) begin lastl <= lline; if(pair) tdbl[twl[3:0]] <= 1'b1; else begin tq[twp[3:0]] <= lline; tdbl[twp[3:0]] <= 1'b0; end end
		twp <= twp + 5'(lpush && !pair); trp <= trp + 5'(lgnt);
		lout <= lout + 6'(lpush) - 6'(lfree);                // lines asked for and not used up yet: 32 fit
		lroom <= tfill <= 5'd4 && lout <= 6'd20;             // room for all pixels that are still in the pipe
		if(rst) begin twp <= '0; trp <= '0; lout <= '0; lroom <= 1'b0; end
	end
	// palettes and star lists: "rleft" lines from "rline" on
	logic [12:0] rleft; logic [19:0] rline; logic rpush, xpush; logic [19:0] rpl, xline;
	assign lpush = rpush | xpush; assign lline = rpush ? rpl : xline;

	// =============================== palette RAM, also holds the star parameters ===============================
	logic pwe, starmode, palstar; logic [7:0] pwa, spra, ppra; logic [31:0] pwd, pq;
	ram2 #(.W(32), .A(8)) pal (.wclk(clk), .we(pwe), .wa(pwa), .wd(pwd), .rclk(clk), .re(1'b1), .ra(palstar ? spra : ppra), .q(pq));

	// =============================== commands ===============================
	logic [31:0] A0, B0; logic [2:0] shape, src, sub; logic [4:0] pi; logic [7:0] plen, cnt; logic istext, isfill, isclear;
	logic rsm, rdisc; logic [1:0] rsh; logic sm; logic [31:0] Ap, Bp, Aq, Bq, Ar, Br, Ai, Bi; logic signed [16:0] M0, M1, M2, M3; logic [1:0] subn; logic advab; // smooth: steps between the samples, limits for groups
	// the steps between the samples: calculated one after the other, first for A, then for B
	logic [31:0] sdx, sdy, sacc, sadd; logic ssub; logic [14:0] smi;
	assign sdx = cnt[3] ? Bdx : Adx; assign sdy = cnt[3] ? Bdy : Ady; assign smi = cnt[3] ? (Bdy[31] ? ~Bdy[31:17] : Bdy[31:17]) : (Ady[31] ? ~Ady[31:17] : Ady[31:17]);
	always_comb begin
		case(cnt[2:0])
			3'd1: sadd = sdy;
			3'd2: sadd = {{2{sdy[31]}}, sdy[31:2]};
			3'd4: sadd = {{2{sdx[31]}}, sdx[31:2]};
			3'd5: sadd = {{3{sdx[31]}}, sdx[31:3]};
			3'd6: sadd = {{3{sdy[31]}}, sdy[31:3]};
			default: sadd = {sdy[31], sdy[31:1]};
		endcase
		ssub = cnt[2:0] != 3'd0 && cnt[2:0] != 3'd3;
	end
	logic [31:0] col, Adx, Bdx, Ady, Bdy, L0, L1, L2, L3;
	// walker: first groups of 8 pixels (g0, g1 with the values 8 pixels on, g2 with the verdict "nothing in here"), then pixels (A ... x)
	logic [31:0] g0A, g0B, An, Bn, Ax, Bx, g1A, g1B, g1Ae, g1Be, g2A, g2B, A, B; logic [27:0] g0C, Cn, Cx, g1C, g1Ce, g2C, C; logic [19:0] g0D, E, g1D, g2D, D, g1De; logic [31:0] w1;
	logic [9:0] g0x, g1x, g2x, gxn; logic [13:0] g0r, g1r, g2r, rc; logic [1:0] g0y, g1y, g2y, py; logic g0v, g1v, g2v, g2e, pv, adv1, take, pdone, gl, gnone, nb, pfirst; logic [2:0] pcnt;
	logic [19:0] tbase; logic [11:0] pitch; logic [15:0] tw, th;
	logic [9:0] x0, y0, x1m, y1m, x, y; logic lasty, go, step, room, drained, alldone, lazy, par; logic [23:0] bgc; logic [13:0] rs; logic [4:0] rscol; logic [1:0] rsy; logic bpush, croom;
	logic [14:0] palkey; logic palok, cfgtok; logic [34:0] cfgd;
	assign cfgtok = (st == ROW && !starmode) || (st == STREQ && drained && scount != 0) || (st == FINISH && drained);
	// stars
	logic [15:0] scount; logic [2:0] sinl, skip; logic [31:0] stx, sty, scx, scy, slo, shi; logic [17:0] sscale, srad, sinv; logic [7:0] salp;
	logic [31:0] sw, sl; assign sl = sinl[0] ? lq[63:32] : lq[31:0]; logic [11:0] ma; logic [29:0] mp; logic soff; logic [9:0] sxa, sxb; logic fillpop, ffree, sfree, sget, pget;

	assign go = pv && room;
	assign advab = go && (src != C_OUT || sub == 3'd4);        // an outline looks at five texels for each pixel
	assign step = go && (sm ? sub[1:0] == 2'd3 : src != C_OUT || sub == 3'd4); // four samples if smooth
	assign subn = sub[1:0] + 2'(go);
	assign pdone = step && (pcnt == 3'd7 || x == x1m);
	assign take = g2v && !g2e && (!pv || pdone);
	assign adv1 = !g2v || g2e || take;
	assign Ax = g0A + (Adx << 3); assign Bx = g0B + (Bdx << 3); assign Cx = g0C + 28'($signed({g0D, 3'b000})) + 28'd14336; assign gxn = g0x + 10'd8;
	always_comb begin                                         // straight edges: both ends outside the same edge. Circles: C is convex along a row
		logic ci, co;
		ci = g1C < L1[27:0] && g1Ce < L1[27:0]; co = g1C >= L0[27:0] && g1Ce >= L0[27:0] && (!g1D[19] || g1De[19]);
		case(shape)
			S_RECT: gnone = (17'($signed(g1A[31:16])) < M0 && 17'($signed(g1Ae[31:16])) < M0) || (17'($signed(g1A[31:16])) > M1 && 17'($signed(g1Ae[31:16])) > M1)
				|| (17'($signed(g1B[31:16])) < M2 && 17'($signed(g1Be[31:16])) < M2) || (17'($signed(g1B[31:16])) > M3 && 17'($signed(g1Be[31:16])) > M3);
			S_TRI: gnone = !sm && ((g1A[31] && g1Ae[31]) || (g1B[31] && g1Be[31]));
			S_RING: gnone = ci || co;
			S_RSMALL: gnone = ci || co || (!g1A[31] && g1A[30:12] != 0 && !g1Ae[31] && g1Ae[30:12] != 0) || (g1B[31] && g1Be[31]);
			S_RBIG: gnone = ci || co || (g1B[31] && g1Be[31] && !g1A[31] && g1A[30:12] != 0 && !g1Ae[31] && g1Ae[30:12] != 0);
			default: gnone = 1'b0;
		endcase
	end
	always_ff @(posedge clk) begin
		if(st == ROW) begin                                   // g0 itself is loaded in state BOX
			g0v <= 1'b1; nb <= 1'b1; g0r <= g0r + 14'(y0); An <= g0A + Ady; Bn <= g0B + Bdy; Cn <= g0C + 28'($signed(E)); E <= E + 20'd512; gl <= x1m - x0 < 10'd8; lasty <= y0 == y1m;
		end
		else if(st == BOX) begin g0A <= A0; g0B <= B0; g0C <= L2[27:0]; g0D <= L3[19:0]; E <= w1[19:0]; g0x <= x0; y <= y0; g0y <= y0[1:0]; g0r <= {y0, 4'd0} + {1'b0, y0, 3'd0}; end
		else if(adv1 && g0v) begin
			if(gl) begin
				g0A <= An; g0B <= Bn; g0C <= Cn; g0D <= L3[19:0]; An <= An + Ady; Bn <= Bn + Bdy; Cn <= Cn + 28'($signed(E)); E <= E + 20'd512; g0x <= x0; g0r <= g0r + 14'd25; g0y <= g0y + 1'b1;
				y <= y + 1'b1; lasty <= y + 1'b1 == y1m; gl <= x1m - x0 < 10'd8; if(lasty) g0v <= 1'b0;
			end
			else begin g0A <= Ax; g0B <= Bx; g0C <= Cx; g0D <= g0D + 20'd4096; g0x <= gxn; gl <= x1m - gxn < 10'd8; end
		end
		if(adv1) begin
			g1v <= g0v; g1A <= g0A; g1B <= g0B; g1C <= g0C; g1D <= g0D; g1x <= g0x; g1r <= g0r; g1y <= g0y; g1Ae <= Ax; g1Be <= Bx; g1Ce <= Cx; g1De <= g0D + 20'd3584;
			g2v <= g1v; g2e <= gnone; g2A <= g1A; g2B <= g1B; g2C <= g1C; g2D <= g1D; g2x <= g1x; g2r <= g1r; g2y <= g1y;
		end
		if(go) begin sub <= step ? 3'd0 : sub + 1'b1; pfirst <= 1'b0; end
		Ai <= !sm ? Adx : !subn[0] ? Ap : !subn[1] ? Aq : Ar; Bi <= !sm ? Bdx : !subn[0] ? Bp : !subn[1] ? Bq : Br;
		if(advab) begin A <= A + Ai; B <= B + Bi; end
		if(step) begin x <= x + 1'b1; pcnt <= pcnt + 1'b1; C <= C + 28'($signed(D)); D <= D + 20'd512; if(pdone) pv <= 1'b0; end
		if(take) begin pv <= 1'b1; pcnt <= '0; A <= g2A; B <= g2B; C <= g2C; D <= g2D; x <= g2x; rc <= g2r; py <= g2y; pfirst <= nb; nb <= 1'b0; end
		if(rst || st == IDLE) begin g0v <= 1'b0; g1v <= 1'b0; g2v <= 1'b0; g2e <= 1'b0; pv <= 1'b0; sub <= '0; end
	end

	assign cpop = !cempty && (st == HEAD || st == PAR || st == SPAR || st >= FINISH);
	assign pget = st == PALGET && !lempty;
	assign sget = st == STGET && !lempty && (scount != 0 || sinl != 0);
	assign lpop = fillpop | (pget && cnt[0]) | (sget && sinl[0]);
	assign sfree = (pget && cnt[2:0] == 3'd7) || (sget && sinl == 3'd7);
	assign lfree = ffree | sfree;
	assign busy = st != IDLE && st != INIT;

	always_ff @(posedge clk) begin
		pwe <= 1'b0; rpush <= 1'b0; crst <= rst;
		mp <= ma * sscale; bpush <= 1'b0;
		if(rleft != 0 && lroom) begin rpush <= 1'b1; rpl <= rline; rline <= rline + 1'b1; rleft <= rleft - 1'b1; end
		case(st)
		INIT: begin rs <= rs + 1'b1; if(rs == 14'h3FFF) st <= IDLE; end // all pieces belong to the frame before
		IDLE: begin run <= 1'b0; cnt <= '0; lazy <= 1'b0; rs <= '0; rscol <= '0; rsy <= '0; palok <= 1'b0; starmode <= 1'b0; palstar <= 1'b0; if(start) st <= FLUSH; end
		FLUSH: begin run <= 1'b1; cnt <= cnt + 1'b1; if(cnt == 8'((1 << CL2) - 1)) st <= HEAD; end   // empty the texture cache
		HEAD: if(!cempty) begin
			shape <= cq[10:8]; src <= cq[14:12]; plen <= cq[23:16] - 1'b1; pi <= cq[23:16] == 8'd14 ? 5'd3 : 5'd1; cnt <= '0; sm <= cq[15] && cq[7:0] == 8'd2 && !cq[10] && cq[9:8] != 2'd3; rsm <= cq[15] && cq[7:0] == 8'd2 && (cq[10] || cq[9:8] == 2'd3); istext <= 1'b0; isfill <= 1'b0; isclear <= cq[7:0] == 8'd3; starmode <= 1'b0; palstar <= 1'b0;
			Adx <= 32'd65536; Bdx <= '0; Ady <= '0; Bdy <= 32'd65536;
			case(cq[7:0])
			8'd1: begin st <= PAR; shape <= S_ALL; src <= C_COL; isfill <= 1'b1; end
			8'd2, 8'd3: st <= PAR;
			8'd4: st <= SPWAIT;
			8'd5: begin st <= PAR; starmode <= 1'b1; shape <= S_STAR; src <= C_STAR; end
			8'd6: begin st <= PAR; istext <= 1'b1; shape <= S_ALL; src <= C_COV; end
			default: st <= FINISH;
			endcase
		end
		PAR: if(!cempty) begin
			pi <= pi + 1'b1; plen <= plen - 1'b1;
			if(isclear) begin lazy <= 1'b1; bgc <= cq[23:0]; end
			else if(isfill) case(pi)
				5'd1: col <= cq;
				5'd2: begin x0 <= cq[9:0]; y0 <= cq[25:16]; end
				default: begin x1m <= cq[9:0] - 1'b1; y1m <= cq[25:16] - 1'b1; end
			endcase
			else if(istext) case(pi)
				5'd1: begin tbase <= cq[19:0]; pitch <= cq[31:20]; end
				5'd2: col <= cq;
				5'd3: begin A0 <= {cq[15:0], 16'd0}; B0 <= {cq[31:16], 16'd0}; end
				default: begin x0 <= cq[9:0]; y0 <= cq[19:10]; x1m <= cq[9:0] + 10'(cq[25:20]); y1m <= cq[19:10] + 10'(cq[31:26]); end
			endcase
			else if(starmode) case(pi)
				5'd1: begin rline <= cq[22:3]; skip <= cq[2:0]; end
				5'd2: scount <= cq[15:0];
				5'd3: stx <= cq;
				5'd4: sty <= cq;
				default: sscale <= cq[17:0];
			endcase
			else case(pi)
				5'd1: begin w1 <= cq; tbase <= cq[19:0]; pitch <= cq[31:20]; end
				5'd2: begin tw <= cq[15:0]; th <= cq[31:16]; if(rsm) begin sinv <= cq[17:0]; rsh <= cq[19:18]; rdisc <= cq[20]; salp <= 8'hFF; end end
				5'd3: col <= cq;
				5'd4: begin x0 <= cq[9:0]; y0 <= cq[25:16]; end
				5'd5: begin x1m <= cq[9:0] - 1'b1; y1m <= cq[25:16] - 1'b1; end
				5'd6: A0 <= cq;
				5'd7: B0 <= cq;
				5'd8: Adx <= cq;
				5'd9: Bdx <= cq;
				5'd10: Ady <= cq;
				5'd11: Bdy <= cq;
				5'd12: begin L0 <= cq; M0 <= 17'($signed(cq[31:16])); end
				5'd13: begin L1 <= cq; M1 <= 17'($signed(cq[31:16])); end
				5'd14: begin L2 <= cq; M2 <= 17'($signed(cq[31:16])); end
				default: begin L3 <= cq; M3 <= 17'($signed(cq[31:16])); end
			endcase
			if(plen == 8'd1) st <= isclear ? HEAD : starmode ? STREQ : sm ? SAMP : BOX;
		end
		// ---- smooth: p = dx/4 + dy/2, q = dx/4 - 3dy/4, r = dx/4 - dy/4, the first sample: dx * 3/8 to the left, dy/8 up. A group's samples reach up to dy/2 farther
		SAMP: begin
			cnt <= cnt + 1'b1; sacc <= (cnt[2:0] == 3'd0 ? {{2{sdx[31]}}, sdx[31:2]} : cnt[2:0] == 3'd4 ? (cnt[3] ? B0 : A0) : sacc) + (ssub ? ~sadd : sadd) + 32'(ssub);
			case(cnt[3:0])
				4'd1: begin Ap <= sacc; M0 <= M0 - 17'(smi) - 17'd1; M1 <= M1 + 17'(smi) + 17'd1; end
				4'd3: Aq <= sacc;
				4'd4: Ar <= sacc;
				4'd7: A0 <= sacc;
				4'd9: begin Bp <= sacc; M2 <= M2 - 17'(smi) - 17'd1; M3 <= M3 + 17'(smi) + 17'd1; end
				4'd11: Bq <= sacc;
				4'd12: Br <= sacc;
				4'd15: begin B0 <= sacc; st <= BOX; end
				default: ;
			endcase
		end
		// ---- a box is known
		BOX: st <= (src == C_PAL && !(palok && palkey == col[14:0])) ? PALCHK : ROW;
		ROW: begin if(!starmode) cfgd <= {rsm ? C_RING : !sm ? src : src == C_PAL ? C_SPAL : C_SCOL, src == C_PAL ? {23'd0, col[31:24] == 0, col[31:24]} : col}; st <= WALK; end // the colour goes ahead of the pixels
		WALK: begin cnt <= 8'd4; if(!g0v && !g1v && !(g2v && !g2e) && !pv) st <= starmode ? STGET : TAIL; end
		TAIL: begin cnt <= cnt - 1'b1; if(cnt == 0) st <= HEAD; end // the last pixels still need the parameters
		// ---- palette: 1 KB
		PALCHK: if(drained) begin st <= PALGET; cnt <= '0; palkey <= col[14:0]; palok <= 1'b1; rline <= {col[14:0], 5'd0}; rleft <= 13'd32; end
		PALGET: if(pget) begin pwe <= 1'b1; pwa <= cnt; pwd <= cnt[0] ? lq[63:32] : lq[31:0]; cnt <= cnt + 1'b1; if(cnt == 8'hFF) st <= ROW; end
		// ---- star parameters: 16 radii, 16 inverse radii, 16 alphas
		SPWAIT: begin cnt <= '0; if(drained) begin st <= SPAR; palok <= 1'b0; end end
		SPAR: if(!cempty) begin pwe <= 1'b1; pwa <= cnt; pwd <= cq; cnt <= cnt + 1'b1; plen <= plen - 1'b1; if(plen == 8'd1) st <= HEAD; end
		// ---- stars, one after the other
		STREQ: if(drained) begin palstar <= 1'b1; rleft <= 13'((17'(scount) + 17'(skip) + 17'd7) >> 3); sinl <= '0; cfgd <= {C_STAR, 32'd0}; st <= scount == 0 ? HEAD : STGET; end
		STGET: begin
			if(sget) begin
				sinl <= sinl + 1'b1; sw <= sl; spra <= {4'd0, sl[23:20]}; ma <= {sl[7:0], sl[19:16]};
				if(skip != 0) skip <= skip - 1'b1; else if(scount != 0) begin scount <= scount - 1'b1; st <= ST3; end
			end
			else if(scount == 0 && sinl == 0) begin cnt <= 8'd4; st <= TAIL; end
		end
		ST3: begin ma <= {sw[15:8], sw[27:24]}; spra[5:4] <= 2'd1; st <= ST4; end
		ST4: begin scx <= stx + 32'(mp[29:4]); srad <= pq[17:0]; spra[5:4] <= 2'd2; st <= ST5; end
		ST5: begin scy <= sty + 32'(mp[29:4]); sinv <= pq[17:0]; st <= ST6; end
		ST6: begin salp <= pq[7:0]; slo <= scx - 32'(srad); shi <= scx + 32'(srad); st <= ST7; end
		ST7: begin
			soff <= shi[31] || (!slo[31] && slo[30:16] > 15'd799);
			x0 <= slo[31] ? 10'd0 : slo[25:16]; x1m <= shi[30:16] > 15'd799 ? 10'd799 : shi[25:16];
			slo <= scy - 32'(srad); shi <= scy + 32'(srad); st <= ST8;
		end
		ST8: begin
			soff <= soff || shi[31] || (!slo[31] && slo[30:16] > 15'd599);
			y0 <= slo[31] ? 10'd0 : slo[25:16]; y1m <= shi[30:16] > 15'd599 ? 10'd599 : shi[25:16]; st <= ST9;
		end
		ST9: begin A0 <= {6'd0, x0, 16'h8000} - scx; B0 <= {6'd0, y0, 16'h8000} - scy; st <= soff ? STGET : BOX; end
		// ---- the end: close the last piece, give the untouched ones their colour
		FINISH: begin cnt <= '0; if(drained) st <= FIN2; end
		FIN2: begin cnt <= cnt + 1'b1; if(!drained) cnt <= '0; else if(cnt[4]) st <= lazy ? BLANK : FIN3; end
		BLANK: begin
			bpush <= croom && !bpush;
			if(bpush) begin rs <= rs + 1'b1; rscol <= rscol == 5'd24 ? 5'd0 : rscol + 1'b1; if(rscol == 5'd24) rsy <= rsy + 1'b1; if(rs == 14'd14999) st <= FIN3; end
		end
		FIN3: if(alldone) begin st <= IDLE; if(lazy) par <= !par; end
		default: st <= IDLE;
		endcase
		if(rst) begin st <= INIT; rs <= '0; par <= 1'b1; rleft <= '0; rpush <= 1'b0; bpush <= 1'b0; end
	end

	// =============================== pixel pipe, first half: inside? which texel? is its line here? ===============================
	// No stage ever waits; "room" keeps new pixels out in time.
	logic [7:1] v, cfg, fbx, ins; logic [4:0] x5 [1:7]; logic [15:0] pos [1:7];              // pos = piece of 32 pixels (y * 25 + x / 32), y & 3
	logic a_ge, a_lt, b_ge, b_lt, a_neg, b_neg, a_pos, b_pos, c_lt, c_ge; logic [32:0] sum; logic [18:0] aa, ab; logic [19:0] sdist;
	logic [27:0] eout, ein, enear; logic full5; logic [16:0] esoft; // soft edges of rings: differences to the squares of the radii
	always_comb case(rsh)
		2'd0: esoft = enear[27:12] != 0 ? 17'h1FFFF : {enear[11:0], 5'd0};
		2'd1: esoft = enear[27:15] != 0 ? 17'h1FFFF : {enear[14:0], 2'd0};
		default: esoft = enear[27:18] != 0 ? 17'h1FFFF : enear[17:1];
	endcase
	logic [2:0] sub1; logic [15:0] tx1, ty1, tx2, ty2, tx3; logic [1:0] ty3; logic [19:0] prod; logic [17:0] rem; logic [34:0] sm1; logic [25:0] sm2; logic [7:0] sa6;
	logic tex; assign tex = src == C_PAL || src == C_COV || src == C_OUT;
	logic [19:0] line4, line5, line6, line7, line8; logic [CL2-1:0] ix4, ix5, ix6, ix7; logic [4:0] of4, of5, of6; logic f4, f5, f6, f7; // f = needs a texel
	logic [20:0] tagq, tag6; logic m1, m2, miss; logic [35:0] fd; logic fpush; logic [13:0] TY4;
	logic outin, send, nbp; logic [13:0] lch; logic [4:0] lx, lxn; // only pixels inside go on; the first of a run without gaps is marked
	assign send = v[6] && (ins[6] || src == C_OUT || sm);
	always_comb case(sub1)
		3'd1: outin = tx1 != 0;
		3'd2: outin = tx1 + 1'b1 != tw;
		3'd3: outin = ty1 != 0;
		3'd4: outin = ty1 + 1'b1 != th;
		default: outin = 1'b1;
	endcase
	ram2 #(.W(21), .A(CL2)) tags (.wclk(clk), .we(st == FLUSH || (f6 && miss)), .wa(st == FLUSH ? cnt[CL2-1:0] : ix6), .wd(st == FLUSH ? 21'd0 : {1'b1, line6}), .rclk(clk), .re(1'b1), .ra(ix4), .q(tagq));
	assign miss = m1 ? line6 != line7 : m2 ? line6 != line8 : tag6 != {1'b1, line6};
	always_ff @(posedge clk) begin
		v <= {v[6:1], go}; cfg <= {cfg[6:1], cfgtok}; fbx <= {fbx[6:1], pfirst};
		x5[1] <= x[4:0]; pos[1] <= {rc + 14'(x[9:5]), py}; for(int i = 2; i <= 7; ++i) begin x5[i] <= x5[i-1]; pos[i] <= pos[i-1]; end
		// 1: compare
		a_ge <= $signed(A) >= $signed(L0); a_lt <= $signed(A) < $signed(L1); b_ge <= $signed(B) >= $signed(L2); b_lt <= $signed(B) < $signed(L3);
		a_neg <= A[31]; b_neg <= B[31]; a_pos <= !A[31] && A[30:0] != 0; b_pos <= !B[31] && B[30:0] != 0; sum <= {1'b0, A} + {1'b0, B};
		c_lt <= C < L0[27:0]; c_ge <= C >= L1[27:0]; aa <= A[31] ? 19'(-A[18:0]) : A[18:0]; ab <= B[31] ? 19'(-B[18:0]) : B[18:0];
		eout <= L0[27:0] - C; ein <= C - L1[27:0]; enear <= rdisc || eout <= ein ? eout : ein;
		sub1 <= sub; tx1 <= A[31:16]; ty1 <= B[31:16];
		// 2: inside; neighbours for an outline
		case(shape)
			S_RECT: ins[2] <= a_ge && a_lt && b_ge && b_lt && (src != C_OUT || outin);
			S_TRI: ins[2] <= !a_neg && !b_neg && sum[32:16] == 0;
			S_RING: ins[2] <= c_lt && c_ge;
			S_RSMALL: ins[2] <= c_lt && c_ge && !a_pos && b_pos;
			S_RBIG: ins[2] <= c_lt && c_ge && !(!b_pos && a_pos);
			default: ins[2] <= 1'b1;
		endcase
		sdist <= 20'(aa) + 20'(ab);
		tx2 <= src != C_OUT ? tx1 : sub1 == 3'd1 ? tx1 - 1'b1 : sub1 == 3'd2 ? tx1 + 1'b1 : tx1;
		ty2 <= src != C_OUT ? ty1 : sub1 == 3'd3 ? ty1 - 1'b1 : sub1 == 3'd4 ? ty1 + 1'b1 : ty1;
		// 3: tile row * tiles per row; distance to a star's edge
		prod <= ty2[15:2] * pitch; TY4 <= ty2[15:2]; tx3 <= tx2; ty3 <= ty2[1:0];
		ins[3] <= ins[2] && (shape != S_STAR || sdist < 20'(srad)); rem <= rsm ? {1'b0, esoft} : srad - sdist[17:0];
		// 4: line address, place in the cache
		line4 <= tbase + prod + 20'(tx3[15:3]); of4 <= {ty3, tx3[2:0]}; f4 <= v[3] && ins[3] && tex;
		ix4 <= {TY4[CL2-4:0] ^ tx3[6 +: CL2-3], tx3[5:3]};
		sm1 <= rem[16:0] * sinv; ins[7:4] <= ins[6:3];
		// 5: tags
		line5 <= line4; ix5 <= ix4; of5 <= of4; f5 <= f4; sm2 <= sm1[33:16] * salp; full5 <= rsm && sm1[34:32] != 0;
		// 6: the tag is here; the two pixels before may have changed it
		tag6 <= tagq; line6 <= line5; ix6 <= ix5; of6 <= of5; f6 <= f5; m1 <= f6 && ix5 == ix6; m2 <= f7 && ix5 == ix7; sa6 <= full5 || sm2[25:24] != 0 ? 8'hFF : sm2[23:16];
		// 7: into the queue
		line7 <= line6; line8 <= line7; ix7 <= ix6; f7 <= f6;
		fpush <= send || cfg[6]; xpush <= f6 && miss; xline <= line6; if(v[6]) nbp <= (nbp || fbx[6]) && !send; if(send) begin lch <= pos[6][15:2]; lx <= x5[6]; lxn <= x5[6] + 1'b1; end
		fd <= cfg[6] ? {1'b1, cfgd} : {1'b0, f6 && miss, nbp || fbx[6] || lch != pos[6][15:2] || (x5[6] != lxn && x5[6] != lx), ins[6], src == C_STAR || rsm ? 11'(sa6) : {ix6, of6}, x5[6], pos[6]};
		if(rst) begin v <= '0; cfg <= '0; f4 <= 1'b0; f5 <= 1'b0; f6 <= 1'b0; f7 <= 1'b0; fpush <= 1'b0; xpush <= 1'b0; end
	end

	// =============================== pixel queue: misses have time to arrive while older pixels are drawn ===============================
	logic [35:0] fq; logic fempty, fpop; logic [8:0] fused; logic fpush1;
	sfifo #(.W(36), .A(8)) pq0 (.clk, .rst, .push(fpush), .d(fd), .pop(fpop), .q(fq), .empty(fempty), .used(fused));
	always_ff @(posedge clk) begin room <= (lroom || !tex) && fused < 9'd236; fpush1 <= fpush; end

	// =============================== second half: texel, colour, pieces of 32 pixels ===============================
	logic filled, bbusy; logic [1:0] fcnt; logic [63:0] ctq;
	logic b1, b2, b3, b4, b5, n1, n2, n3, n4, n5, i1, i2, i3, i4, i5; logic [7:0] t1, t2, t3, sa2, sa3; logic [4:0] bx [1:5]; logic [15:0] bp [1:5];
	logic [2:0] bsrc, os; logic [31:0] bcol, c4, c5; logic [8:0] k4; logic oc, oi, on, cov; logic bsm, bl3; logic [31:0] smp; logic [39:0] acc, accn; // smooth: the sum of the samples
	assign bsm = bsrc == C_SCOL || bsrc == C_SPAL; assign smp = bsrc[1] ? pq : bcol;
	always_comb for(int j = 0; j < 4; ++j) accn[10*j +: 10] = (os[1:0] == 0 ? 10'd2 : acc[10*j +: 10]) + (i3 ? 10'(smp[8*j +: 8]) : 10'd0);
	assign bbusy = b1 | b2 | b3 | bl3 | b4 | b5;
	always_comb begin
		fpop = 1'b0; fillpop = 1'b0;
		if(!fempty) begin
			if(fq[35]) fpop = !bbusy;                         // a new colour waits until the older pixels have theirs
			else if(fq[34] && !filled) fillpop = !lempty;     // copy the line that was missing
			else fpop = croom;
		end
	end
	assign ffree = fillpop && fcnt == 2'd3;
	ram2 #(.W(64), .A(CL2 + 2)) cache (.wclk(clk), .we(fillpop), .wa({fq[26 +: CL2], fcnt}), .wd(lq), .rclk(clk), .re(1'b1), .ra({fq[26 +: CL2], fq[25:24]}), .q(ctq));
	assign ppra = t2;
	assign cov = i3 && t3[7];
	always_ff @(posedge clk) begin
		if(fillpop) begin fcnt <= fcnt + 1'b1; if(fcnt == 2'd3) filled <= 1'b1; end
		if(fpop) filled <= 1'b0;
		if(fpop && fq[35]) begin bsrc <= fq[34:32]; bcol <= fq[31:0]; os <= '0; end
		b1 <= fpop && !fq[35]; n1 <= fq[33]; i1 <= fq[32]; t1 <= fq[28:21]; bx[1] <= fq[20:16]; bp[1] <= fq[15:0];
		b2 <= b1; n2 <= n1; i2 <= i1; t2 <= ctq[8*t1[2:0] +: 8]; sa2 <= t1; bx[2] <= bx[1]; bp[2] <= bp[1];
		b3 <= b2; n3 <= n2; i3 <= i2; t3 <= t2; sa3 <= sa2; bx[3] <= bx[2]; bp[3] <= bp[2];
		// colour and strength
		b4 <= b3; n4 <= n3; i4 <= i3; bx[4] <= bx[3]; bp[4] <= bp[3];
		c4 <= bsrc == C_PAL ? pq : bsrc == C_STAR ? {4{sa3}} : bcol;
		if(bsm) for(int j = 0; j < 4; ++j) c4[8*j +: 8] <= acc[10*j+2 +: 8];
		k4 <= bsrc == C_PAL || bsrc == C_SPAL ? bcol[8:0] : bsrc == C_COV ? 9'(t3) + 9'(t3[7]) : bsrc == C_RING ? 9'(sa3) + 9'(sa3[7]) : 9'd256;
		if(bsm) begin
			bl3 <= b3 && os == 3'd3; b4 <= bl3; n4 <= on; i4 <= 1'b1; // one clock later: the sum is complete
			if(bl3) begin bx[4] <= bx[4]; bp[4] <= bp[4]; end
			if(b3) begin os <= os == 3'd3 ? 3'd0 : os + 1'b1; acc <= accn; if(os == 0) on <= n3; end
		end
		if(bsrc == C_OUT) begin
			b4 <= b3 && os == 3'd4; n4 <= on; i4 <= oc && !(oi && cov);
			if(b3) begin os <= os == 3'd4 ? 3'd0 : os + 1'b1; if(os == 0) begin oc <= cov; on <= n3; end else oi <= cov && (oi || os == 3'd1); end
		end
		b5 <= b4; n5 <= n4; i5 <= i4; bx[5] <= bx[4]; bp[5] <= bp[4];
		for(int j = 0; j < 4; ++j) c5[8*j +: 8] <= 8'((17'(c4[8*j +: 8]) * 17'(k4)) >> 8);
		if(rst) begin filled <= 1'b0; fcnt <= '0; b1 <= 1'b0; b2 <= 1'b0; b3 <= 1'b0; bl3 <= 1'b0; b4 <= 1'b0; b5 <= 1'b0; os <= '0; end
	end

	// ---- pieces: runs of up to 32 pixels of one row, inside one 64-byte block; 8 of them wait for their background or for their turn
	logic [3:0] wp, dp, bpt, bdone, qp;                       // next to fill, to ask the background for, to blend, blended, to write
	logic [15:0] d_pos [0:7]; logic [4:0] d_lo [0:7], d_hi [0:7]; logic [7:0] d_need, d_blank, d_fresh, d_void;
	logic vis, cop, cany, cneed, close, store; logic [4:0] clo, chi; logic [15:0] cpos; logic [3:0] cuse; logic qadv; logic [32:0] sq; logic [7:0] sra; logic [2:0] wpn;
	assign vis = i5 && c5 != 0;
	assign close = cop && ((b5 && n5) || (fpop && fq[35])); assign store = close && cany;
	assign wpn = wp[2:0] + 3'(store);
	ram2 #(.W(33), .A(8)) slots (.wclk(clk), .we(b5), .wa({wpn, bx[5]}), .wd({vis, c5}), .rclk(clk), .re(1'b1), .ra(sra), .q(sq));
	always_ff @(posedge clk) begin
		if(store || bpush) begin
			wp <= wp + 1'b1; d_pos[wp[2:0]] <= bpush ? {rs, rsy} : cpos; d_lo[wp[2:0]] <= bpush ? 5'd31 : clo; d_hi[wp[2:0]] <= bpush ? 5'd0 : chi; d_need[wp[2:0]] <= cneed && !bpush; d_blank[wp[2:0]] <= bpush;
		end
		if(close) begin cop <= 1'b0; cany <= 1'b0; cneed <= 1'b0; end
		if(b5) begin
			if(n5) begin cop <= 1'b1; cpos <= bp[5]; end
			if(vis) begin cany <= 1'b1; cneed <= (cneed && !n5) || c5[31:24] != 8'hFF; chi <= bx[5]; if(!cany || n5) clo <= bx[5]; end
		end
		cuse <= cuse + 4'((fpop && !fq[35] && fq[33]) || bpush) - 4'(close && !cany) - 4'(qadv);
		croom <= cuse < 4'd6;
		if(rst) begin wp <= '0; cop <= 1'b0; cany <= 1'b0; cneed <= 1'b0; cuse <= '0; croom <= 1'b0; end
	end

	// ---- ask for the background, but not before older writes to the same piece are in the queue. Pieces that nobody has touched
	// in this frame ("fresh") need none: it is the clear colour, and the whole piece is written.
	logic dreq, dgnt, dchk, conf, dlast, dfr, tq1; logic [7:0] inwin; logic [2:0] di;
	assign di = dp[2:0];
	ram2 #(.W(1), .A(14)) touched (.wclk(clk), .we(st == INIT || (dlast && dfr)), .wa(st == INIT ? rs : d_pos[di][15:2]), .wd(st != INIT && par), .rclk(clk), .re(1'b1), .ra(d_pos[di][15:2]), .q(tq1));
	always_comb for(int j = 0; j < 8; ++j) inwin[j] = 3'(j - qp[2:0]) < 4'(dp - qp) && d_pos[j][15:2] == d_pos[di][15:2];
	assign dreq = dlast && !conf && !dfr && d_need[di];
	always_ff @(posedge clk) begin                            // dchk: the flag is being read; dlast: everything is known
		conf <= |inwin; dchk <= dp != wp && !dchk && !dlast; dfr <= lazy && tq1 != par;
		dlast <= dchk || dlast;
		if(dlast && (dfr || (!conf && (!d_need[di] || dgnt)))) begin dp <= dp + 1'b1; dlast <= 1'b0; d_fresh[di] <= dfr; d_void[di] <= d_blank[di] && !dfr; end
		if(rst) begin dp <= '0; dchk <= 1'b0; dlast <= 1'b0; end
	end

	// ---- blend, two pixels per memory word
	logic bl, adv, dempty, dpop; logic [4:0] bi, bend, blo, bhi; logic k1; logic bneed; logic [31:0] dq; logic [15:0] dhold; logic [1:0] by;
	logic e1, e2, e3, e4, e5; logic [1:0] px1, px2, px3, px4; logic o1, o2, o3, o4, o5, z1, z2, z3, z4, z5; logic [15:0] dp1; logic vi2, vi3, vi4, vi5, fr2, fr3, fr4;
	logic [23:0] s2, s3; logic [8:0] inv2; logic [14:0] dp2; logic [23:0] pr3, o4c; logic [14:0] px5, lowpx; logic lowm;
	logic [33:0] wfd; logic wfpush; logic wempty;
	afifo #(.W(32), .A(8)) df (.wclk(mclk), .wrst(mrst), .push(dv && dtag == T_DST), .d(dd), .full(), .wempty(), .rclk(clk), .rrst(rst), .pop(dpop), .q(dq), .empty(dempty));
	assign adv = bl && (!bneed || bi[0] || !dempty);
	assign dpop = bl && bneed && !bi[0] && !dempty;
	assign sra = {bpt[2:0], bi};
	logic bfr, bbl, fr1; logic [2:0] bs; logic pidle; logic [14:0] dcol, dcol1; // fresh piece, blank piece (no pixels: two at a time)
	assign bs = bpt[2:0]; assign pidle = !(e1 | e2 | e3 | e4 | e5 | wfpush);
	function automatic logic [3:0] bayer(input logic [1:0] yy, input logic [1:0] xx); // 4 x 4 dither, halved
		case({yy, xx}) 4'd0: return 0; 4'd1: return 4; 4'd2: return 1; 4'd3: return 5; 4'd4: return 6; 4'd5: return 2; 4'd6: return 7; 4'd7: return 3;
		4'd8: return 1; 4'd9: return 5; 4'd10: return 0; 4'd11: return 4; 4'd12: return 7; 4'd13: return 3; 4'd14: return 6; default: return 2; endcase
	endfunction
	function automatic logic [7:0] wide(input logic [4:0] c); return {c, c[4:2]}; endfunction
	function automatic logic [7:0] sat(input logic [7:0] a, input logic [7:0] b); logic [8:0] s; s = 9'(a) + 9'(b); return s[8] ? 8'hFF : s[7:0]; endfunction
	function automatic logic [4:0] dith(input logic [7:0] a, input logic [3:0] b); logic [8:0] s; s = 9'(a) + 9'(b); return s[8] ? 5'd31 : s[7:3]; endfunction
	logic [1:0] y1q, y2q, y3q, y4q;
	function automatic logic [14:0] dith3(input logic [23:0] c, input logic [3:0] b); return {dith(c[23:16], b), dith(c[15:8], b), dith(c[7:0], b)}; endfunction
	assign dcol = dith3(bgc, bayer(bbl ? by : y1q, bbl ? {bi[1], 1'b0} : px1)); assign dcol1 = dith3(bgc, bayer(by, {bi[1], 1'b1}));
	always_ff @(posedge clk) begin
		bbl <= 1'b0;
		if(!bl && !bbl && bpt != dp) begin
			by <= d_pos[bs][1:0]; blo <= d_lo[bs]; bhi <= d_hi[bs]; bneed <= d_need[bs] && !d_fresh[bs]; bfr <= d_fresh[bs]; bi <= d_fresh[bs] ? 5'd0 : {d_lo[bs][4:1], 1'b0}; bend <= d_fresh[bs] ? 5'd31 : {d_hi[bs][4:1], 1'b1};
			if(!d_blank[bs]) bl <= 1'b1;
			else if(pidle) begin if(d_void[bs]) begin bpt <= bpt + 1'b1; bdone <= bdone + 1'b1; end else bbl <= 1'b1; end
		end
		if(bbl) begin bi <= bi + 5'd2; bbl <= bi[4:1] != 4'd15; if(bi[4:1] == 4'd15) begin bpt <= bpt + 1'b1; bdone <= bdone + 1'b1; end end
		if(adv) begin bi <= bi + 1'b1; if(bi == bend) begin bl <= 1'b0; bpt <= bpt + 1'b1; end end
		if(dpop) dhold <= dq[31:16];
		// 1: source pixel comes out of its RAM
		e1 <= adv; k1 <= bi >= blo && bi <= bhi; px1 <= bi[1:0]; y1q <= by; o1 <= bi[0]; z1 <= bi == bend; dp1 <= bi[0] ? dhold : dq[15:0]; fr1 <= bfr;
		// 2: background from memory or the clear colour; a pixel that is not drawn passes it on unchanged
		e2 <= e1; px2 <= px1; y2q <= y1q; o2 <= o1; z2 <= z1; vi2 <= sq[32] && k1; fr2 <= fr1; s2 <= sq[32] && k1 ? sq[23:0] : 24'd0; inv2 <= sq[32] && k1 ? 9'd256 - (9'(sq[31:24]) + 9'(sq[31])) : 9'd256; dp2 <= fr1 ? dcol : dp1[14:0];
		// 3: background * (1 - alpha)
		e3 <= e2; px3 <= px2; y3q <= y2q; o3 <= o2; z3 <= z2; vi3 <= vi2; fr3 <= fr2; s3 <= s2;
		for(int j = 0; j < 3; ++j) pr3[8*j +: 8] <= 8'((17'(wide(dp2[5*j +: 5])) * 17'(inv2)) >> 8);
		// 4: add
		e4 <= e3; px4 <= px3; y4q <= y3q; o4 <= o3; z4 <= z3; vi4 <= vi3; fr4 <= fr3;
		for(int j = 0; j < 3; ++j) o4c[8*j +: 8] <= sat(s3[8*j +: 8], pr3[8*j +: 8]);
		// 5: dither to 5 bits
		e5 <= e4; o5 <= o4; z5 <= z4; vi5 <= vi4 || fr4;
		for(int j = 0; j < 3; ++j) px5[5*j +: 5] <= dith(o4c[8*j +: 8], vi4 ? bayer(y4q, px4) : 4'd0);
		// two pixels make a word
		wfpush <= e5 && o5; if(e5 && !o5) begin lowpx <= px5; lowm <= vi5; end
		wfd <= {vi5, lowm, 1'b0, px5, 1'b0, lowpx};
		if(bbl) begin wfpush <= 1'b1; wfd <= {2'b11, 1'b0, dcol1, 1'b0, dcol}; end
		if(e5 && z5) bdone <= bdone + 1'b1;
		if(rst) begin bl <= 1'b0; bbl <= 1'b0; bpt <= '0; bdone <= '0; e1 <= 1'b0; e2 <= 1'b0; e3 <= 1'b0; e4 <= 1'b0; e5 <= 1'b0; wfpush <= 1'b0; end
	end
	logic [33:0] wfq;
	afifo #(.W(34), .A(8)) wf (.wclk(clk), .wrst(rst), .push(wfpush), .d(wfd), .full(), .wempty(wempty), .rclk(mclk), .rrst(mrst), .pop(wpop), .q(wfq), .empty());
	assign wd = wfq[31:0]; assign wm = {{2{wfq[33]}}, {2{wfq[32]}}};

	// =============================== one request at a time to memory: writes, backgrounds, lines, commands ===============================
	logic ra_v, rc_v, radv, rfull, rempty, wreq; logic [3:0] bdq; logic [2:0] qi;              // two stages: choose, add the base
	logic ra_w, ra_f; logic [1:0] ra_t; logic [22:0] ra_a; logic [3:0] ra_l; logic [29:0] rc0;
	assign radv = !rfull; assign qi = qp[2:0];
	assign wreq = qp != bdq;
	assign qadv = radv && wreq;
	assign dgnt = radv && !wreq && dreq;
	assign lgnt = radv && !wreq && !dreq && treq;
	assign cgnt = radv && !wreq && !dreq && !treq && creq;
	always_ff @(posedge clk) begin
		bdq <= bdone;                                         // a clock later: the data are in their queue first
		if(radv) begin
			ra_v <= wreq ? !d_void[qi] : dreq || treq || creq; ra_w <= wreq; ra_f <= wreq || dreq; ra_t <= dreq ? T_DST : treq ? T_TEX : T_CMD;
			if(wreq) begin ra_a <= {5'd0, d_pos[qi][15:2], d_fresh[qi] ? 4'd0 : d_lo[qi][4:1]}; ra_l <= d_fresh[qi] ? 4'd15 : d_hi[qi][4:1] - d_lo[qi][4:1]; end
			else if(dreq) begin ra_a <= {5'd0, d_pos[di][15:2], d_lo[di][4:1]}; ra_l <= d_hi[di][4:1] - d_lo[di][4:1]; end
			else if(treq) begin ra_a <= {tq0, 3'd0}; ra_l <= tdbl[trp[3:0]] ? 4'd15 : 4'd7; end
			else begin ra_a <= ca; ra_l <= 4'd15 - ca[3:0]; end
			rc_v <= ra_v; rc0 <= {ra_w, ra_t, ra_l, ra_a[22:4] + (ra_f ? fb : 19'd0), ra_a[3:0]};
		end
		if(qadv) qp <= qp + 1'b1;
		if(rst) begin ra_v <= 1'b0; rc_v <= 1'b0; qp <= '0; bdq <= '0; end
	end
	logic [29:0] rq; logic rqe;
	afifo #(.W(30), .A(2), .REGS(1)) rf (.wclk(clk), .wrst(rst), .push(rc_v && radv), .d(rc0), .full(rfull), .wempty(rempty), .rclk(mclk), .rrst(mrst), .pop(ack), .q(rq), .empty(rqe));
	assign rv = !rqe; assign {rw, rt, rl, ra} = rq;

	always_ff @(posedge clk) begin
		drained <= !(|v) && !(|cfg) && !cfgtok && !go && !fpush && !fpush1 && fempty && fused == 0 && !bbusy && rleft == 0 && !rpush && lout == 0;
		alldone <= drained && wp == qp && !cop && cuse == 0 && !ra_v && !rc_v && rempty && wempty && st == FIN3 && cused == 0 && !creq;
	end
`ifdef STATS
	// where the time goes (simulation only)
	int s_all, s_go, s_st [0:31], s_lroom, s_fq, s_pop, s_cfgw, s_fill, s_missw, s_croom, s_empty, s_bl, s_dstw, s_blidle, s_start, s_px [0:7], s_piece, s_miss, s_need, s_fresh, s_skip, s_blank, s_t, s_none; logic wasbusy;
	always_ff @(posedge clk) begin
		wasbusy <= busy;
		if(busy) begin
			s_all++; s_st[st]++; if(go) begin s_go++; s_px[shape]++; end if(g2v && g2e) s_skip++;
			if(pv && !go) begin if(!lroom) s_lroom++; else s_fq++; end if(!pv && st == WALK) s_none++;
			if(fpop) s_pop++; else if(fempty) s_empty++; else if(fq[35]) s_cfgw++; else if(fillpop) s_fill++; else if(fq[34] && !filled) s_missw++; else s_croom++;
			if(adv) s_bl++; else if(bl) s_dstw++; else if(bbl) s_blank++; else if(bpt != dp) s_start++; else s_blidle++;
			if(store) begin s_piece++; if(cneed) s_need++; end if(dlast && dfr && !d_blank[di]) s_fresh++; if(xpush) s_miss++; if(lgnt) s_t++;
		end
		if(s_all == 15000000) $display("  stuck: state %0d rs %0d croom %0d cuse %0d wp %0d dp %0d bpt %0d bdone %0d qp %0d | drained %0d fempty %0d fused %0d lout %0d rleft %0d lempty %0d scount %0d sinl %0d | cop %0d bl %0d bbl %0d bneed %0d dempty %0d dchk %0d dlast %0d conf %0d dfr %0d rfull %0d pv %0d g0v %0d g1v %0d g2v %0d g2e %0d room %0d", st, rs, croom, cuse, wp, dp, bpt, bdone, qp, drained, fempty, fused, lout, rleft, lempty, scount, sinl, cop, bl, bbl, bneed, dempty, dchk, dlast, conf, dfr, rfull, pv, g0v, g1v, g2v, g2e, room);
		if(wasbusy && !busy) begin
			$display("  clocks %0d: pixels %0d (all %0d rect %0d tri %0d ring %0d small %0d big %0d star %0d), groups skipped %0d, no pixel ready %0d, waits for lines %0d, for queue %0d; other states: head %0d par %0d box %0d tail %0d palette %0d stars %0d finish %0d blank %0d end %0d", s_all, s_go, s_px[0], s_px[1], s_px[2], s_px[3], s_px[4], s_px[5], s_px[6], s_skip, s_none, s_lroom, s_fq,
				s_st[HEAD], s_st[PAR], s_st[BOX]+s_st[ROW], s_st[TAIL], s_st[PALCHK]+s_st[PALGET], s_st[STREQ]+s_st[STGET]+s_st[ST3]+s_st[ST4]+s_st[ST5]+s_st[ST6]+s_st[ST7]+s_st[ST8]+s_st[ST9], s_st[FINISH]+s_st[FIN2], s_st[BLANK], s_st[FIN3]);
			$display("  queue: pop %0d, empty %0d, colour waits %0d, line copy %0d, line waits %0d, pieces full %0d | blend: %0d, blank %0d, waits for background %0d, start %0d, idle %0d | misses %0d in %0d requests, pieces %0d (fresh %0d, blended %0d)", s_pop, s_empty, s_cfgw, s_fill, s_missw, s_croom, s_bl, s_blank, s_dstw, s_start, s_blidle, s_miss, s_t, s_piece, s_fresh, s_need);
			s_all <= 0; s_go <= 0; s_lroom <= 0; s_fq <= 0; s_pop <= 0; s_cfgw <= 0; s_fill <= 0; s_missw <= 0; s_croom <= 0; s_empty <= 0; s_bl <= 0; s_dstw <= 0; s_blidle <= 0; s_start <= 0; s_piece <= 0; s_miss <= 0; s_need <= 0; s_fresh <= 0; s_skip <= 0; s_blank <= 0; s_t <= 0; s_none <= 0;
			for(int i = 0; i < 32; ++i) s_st[i] <= 0; for(int i = 0; i < 8; ++i) s_px[i] <= 0;
		end
	end
`endif
endmodule
