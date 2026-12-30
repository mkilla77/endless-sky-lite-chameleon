// The CPU's side of the memory: VexRiscv's two buses, a merging store buffer, one code line read ahead, the I/O bus and one
// extra port (sound, USB). Talks to ports 1 (data), 2 (code) and 3 (stores) of gfx/rtl/sdram_ctl.sv, which has its own clock.
//
// Order: a load waits for all older stores to its 32-byte line; otherwise loads pass stores. Writes to the I/O bus wait until
// every older store has been taken by the SDRAM controller, so "start the blitter" always finds its commands in memory.
// Stores next to each other, upwards or downwards, become one burst of up to 16 words inside a 64-byte block.
module cpumem #(parameter AGE = 16) (
	input  logic clk, rst, mclk, mrst, crst,                 // crst: the CPU and the devices are being reset (stopped from the PC), this unit is not
	// CPU, data: line = refill of 8 words, starting with the word asked for (order: see rwrap in sdram_ctl.sv)
	input  logic dc_v, output logic dc_ready, input logic dc_wr, dc_line, input logic [31:0] dc_a, dc_d, input logic [3:0] dc_m,
	output logic dr_v, dr_last, output logic [31:0] dr_d,
	// CPU, code: refills of 8 words from the start of the line
	input  logic ic_v, output logic ic_ready, input logic [31:0] ic_a, output logic ir_v, output logic [31:0] ir_d,
	// boot ROM (512 words): used for code below 8 KB while "boot" is set; one clock from address to data
	input  logic boot, output logic [8:0] rom_a, input logic [31:0] rom_q,
	// I/O bus, addresses Fxxxxxxx: io_v for one clock; a read is answered with io_rv
	output logic io_v, io_wr, output logic [19:0] io_a, output logic [31:0] io_d, input logic io_rv, input logic [31:0] io_q,
	// extra port: x_v stays until x_ack; one word written, or 8 words (from the start of the line) or 1 word read
	input  logic x_v, x_wr, x_line, input logic [22:0] x_a, input logic [31:0] x_d, input logic [3:0] x_m, output logic x_ack, x_rv, x_rlast, output logic [31:0] x_q,
	output logic idle,                                       // no store on its way
	// SDRAM controller (mclk)
	output logic [2:0] cv, cw, cwrap, output logic [68:0] ca, output logic [11:0] cl, output logic [8:0] crt, output logic curgent, input logic [2:0] cack, input logic cwpop,
	output logic [31:0] cwd, output logic [3:0] cwm, input logic dv, dlast, input logic [31:0] dd, input logic [2:0] dport, dtag);

	// ---------------------------------------------------------------- stores
	// s0: the store just taken over. run: neighbouring words so far; the last one is still here and can be changed.
	logic s0v; logic [22:0] s0a; logic [31:0] s0d; logic [3:0] s0m;
	logic rv, rdn; logic [22:0] ra0; logic [3:0] rl, la; logic [31:0] ld; logic [3:0] lm; logic [1:0] rhalf; logic [4:0] age; // rhalf: which lines of the block are touched
	logic lupok, ldnok; logic [3:0] lup, ldn;                 // the words that would continue the run
	// queue of closed runs (8): visible here for the comparison with loads, read by the SDRAM side
	logic [22:0] fa [0:7]; logic [3:0] fl [0:7]; logic fdn [0:7]; logic [1:0] fh [0:7]; logic [7:0] ev;
	logic [3:0] wp, wg, cp; (* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [3:0] rg1, rg2; logic [3:0] rg;
	function automatic logic [3:0] g4(input logic [3:0] b); return b ^ (b >> 1); endfunction
	logic same, m_same, m_up, m_dn, s0go, room, closenow, push, dpush; logic [3:0] wpn;
	logic lpend, lhit; logic [22:0] la0; logic lline, lx;      // the load that waits to be sent
	logic iopend;
	assign wpn = wp + 1'b1;
	assign room = !ev[wp[2:0]];
	assign same = rv && s0a[22:4] == ra0[22:4];
	assign m_same = same && s0a[3:0] == la;
	assign m_up = same && lupok && s0a[3:0] == lup;
	assign m_dn = same && ldnok && s0a[3:0] == ldn;
	assign s0go = s0v && (m_same || m_up || m_dn || !rv || room);           // s0 joins the run or starts a new one
	assign closenow = rv && !s0v && room && (age == 5'(AGE) || lpend || iopend);
	assign push = closenow || (s0v && rv && room && !m_same && !m_up && !m_dn);
	assign dpush = push || (s0v && (m_up || m_dn) && !m_same);
	logic stin, stready; logic xst;
	assign stready = (!s0v || s0go) && !lpend;
	assign xst = x_v && x_wr && !x_ack && !(dc_v && dc_wr);
	assign stin = (dc_v && dc_wr && !isio && dc_ready) || (xst && stready);
	always_ff @(posedge clk) begin
		rg1 <= rg; rg2 <= rg1;
		if(g4(cp) != rg2) begin cp <= cp + 1'b1; ev[cp[2:0]] <= 1'b0; end   // the SDRAM controller has taken this one
		if(stin) begin s0v <= 1'b1; s0a <= dc_v && dc_wr ? dc_a[24:2] : x_a; s0d <= dc_v && dc_wr ? dc_d : x_d; s0m <= dc_v && dc_wr ? dc_m : x_m; end
		else if(s0go) s0v <= 1'b0;
		if(s0v || closenow) age <= '0; else if(age != 5'(AGE)) age <= age + 1'b1;
		if(closenow) rv <= 1'b0;
		if(s0go) begin
			if(m_same) begin for(int i = 0; i < 4; ++i) if(s0m[i]) ld[i*8 +: 8] <= s0d[i*8 +: 8]; lm <= lm | s0m; end
			else begin
				ld <= s0d; lm <= s0m; la <= s0a[3:0]; lup <= s0a[3:0] + 1'b1; ldn <= s0a[3:0] - 1'b1;
				if(m_up || m_dn) begin
					rl <= rl + 1'b1; rdn <= m_dn; rhalf[s0a[3]] <= 1'b1; lupok <= m_up && s0a[3:0] != 4'd15; ldnok <= m_dn && s0a[3:0] != 4'd0;
				end else begin
					rv <= 1'b1; ra0 <= s0a; rl <= '0; rdn <= 1'b0; rhalf <= s0a[3] ? 2'b10 : 2'b01; lupok <= s0a[3:0] != 4'd15; ldnok <= s0a[3:0] != 4'd0;
				end
			end
		end
		if(push) begin fa[wp[2:0]] <= ra0; fl[wp[2:0]] <= rl; fdn[wp[2:0]] <= rdn; fh[wp[2:0]] <= rhalf; ev[wp[2:0]] <= 1'b1; wp <= wpn; wg <= g4(wpn); end
		idle <= !s0v && !rv && ev == 0 && !stin;
		if(rst) begin s0v <= 1'b0; rv <= 1'b0; ev <= '0; wp <= '0; wg <= '0; cp <= '0; rg1 <= '0; rg2 <= '0; age <= '0; idle <= 1'b0; end
	end
	afifo #(.W(36), .A(8)) wf (.wclk(clk), .wrst(rst), .push(dpush), .d({lm, ld}), .full(), .wempty(), .rclk(mclk), .rrst(mrst), .pop(cwpop), .q({cwm, cwd}), .empty());
	// SDRAM side of the queue
	logic [3:0] rp, rpn; (* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [3:0] wg1, wg2; logic sv; logic [22:0] sadr; logic [3:0] slen; logic sdn;
	assign rpn = rp + 4'(cack[2]);
	always_ff @(posedge mclk) begin
		wg1 <= wg; wg2 <= wg1; rp <= rpn; rg <= g4(rpn); sv <= g4(rpn) != wg2;
		sadr <= fa[rpn[2:0]]; slen <= fl[rpn[2:0]]; sdn <= fdn[rpn[2:0]];
		if(mrst) begin rp <= '0; rg <= '0; wg1 <= '0; wg2 <= '0; sv <= 1'b0; end
	end
	// stores first when the queue fills up or something waits for them
	logic urg; (* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS" *) logic [1:0] urgs;
	always_ff @(posedge clk) urg <= !rst && (ev[wp[2:0] + 3'd2] || (lpend && lhit) || iopend);
	always_ff @(posedge mclk) urgs <= {urgs[0], urg};
	assign curgent = urgs[1];

	// ---------------------------------------------------------------- loads
	logic isio, dfull, dpushl; logic lnew, lout;               // lout: a load of the CPU is on its way
	assign isio = dc_a[31:28] == 4'hF;
	always_comb begin                                          // older stores to this line? (stores taken over later have to wait while lpend)
		lhit = (s0v && s0a[22:3] == la0[22:3]) || (rv && ra0[22:4] == la0[22:4] && rhalf[la0[3]]);
		for(int i = 0; i < 8; ++i) lhit |= ev[i] && fa[i][22:4] == la0[22:4] && fh[i][la0[3]];
	end
	logic lhitq; // registered: the comparison takes most of a clock
	always_ff @(posedge clk) begin
		lhitq <= lhit; lnew <= 1'b0;
		if(dr_v && dr_last && !io_rv) lout <= 1'b0;
		if(dpushl) begin lpend <= 1'b0; if(!lx) lout <= 1'b1; end
		if(!lpend || dpushl) begin
			if(dc_v && !dc_wr && !isio && dc_ready) begin lpend <= 1'b1; lnew <= 1'b1; la0 <= dc_a[24:2]; lline <= dc_line; lx <= 1'b0; end
			else if(x_v && !x_wr && !x_ack && !(dc_v && !dc_wr)) begin lpend <= 1'b1; lnew <= 1'b1; la0 <= x_a; lline <= x_line; lx <= 1'b1; end
		end
		if(rst) begin lpend <= 1'b0; lnew <= 1'b0; lout <= 1'b0; end
	end
	assign dpushl = lpend && !lnew && !lhitq && !dfull;
	assign x_ack = xack;
	logic xack;
	always_ff @(posedge clk) xack <= !rst && x_v && !xack && (x_wr ? xst && stready : (!lpend || dpushl) && !(dc_v && !dc_wr));
	logic dempty; logic [24:0] dq;
	afifo #(.W(25), .A(2), .REGS(1)) df (.wclk(clk), .wrst(rst), .push(dpushl), .d({lx, lline, la0}), .full(dfull), .wempty(), .rclk(mclk), .rrst(mrst), .pop(cack[0]), .q(dq), .empty(dempty));

	// ---------------------------------------------------------------- I/O bus
	logic iowr, iobusy;
	always_ff @(posedge clk) begin
		io_v <= 1'b0;
		if(dc_v && dc_ready && isio) begin iopend <= 1'b1; iowr <= dc_wr; io_a <= dc_a[19:0]; io_d <= dc_d; end
		if(iopend && !io_v && (iowr ? idle : !lout)) begin io_v <= 1'b1; io_wr <= iowr; iopend <= 1'b0; iobusy <= !iowr; end
		if(io_rv) iobusy <= 1'b0;
		if(rst || crst) begin io_v <= 1'b0; iopend <= 1'b0; iobusy <= 1'b0; end // a device in reset gives no answer: waiting for it would block the CPU for good (sim/stoptest.sh)
	end
	assign dc_ready = !iopend && !iobusy && (dc_wr ? stready : !lpend);

	// ---------------------------------------------------------------- answers
	logic rempty; logic [36:0] rq; logic [2:0] rtag; logic rl1, rcode; logic [31:0] rd;
	afifo #(.W(37), .A(2), .REGS(1)) rf (.wclk(mclk), .wrst(mrst), .push(dv && (dport == 3'd1 || dport == 3'd2)), .d({dtag, dport[1], dlast, dd}), .full(), .wempty(), .rclk(clk), .rrst(rst), .pop(1'b1), .q(rq), .empty(rempty));
	assign {rtag, rcode, rl1, rd} = rq;
	assign dr_v = io_rv || (!rempty && !rcode && !rtag[0]);
	assign dr_last = io_rv || rl1;
	assign dr_d = io_rv ? io_q : rd;
	assign x_rv = !rempty && !rcode && rtag[0]; assign x_rlast = rl1; assign x_q = rd;

	// ---------------------------------------------------------------- code
	// buf: the line after the last one asked for. A miss on an even line reads both lines of the block in one burst.
	logic [31:0] b [0:7]; logic [3:0] bn; logic bv, ep; logic [19:0] bl;   // words here, line known, epoch (old read-ahead is thrown away), line number
	logic [19:0] il; logic ibusy, ichk, ihit, irom, istr, ican; logic [2:0] ip; logic [3:0] iw; logic ifull, ipush; logic [23:0] iqd; logic nxt; logic romv, roml;
	assign ic_ready = !ibusy;
	assign rom_a = {il[5:0], ip};
	assign ican = istr && {1'b0, ip} < bn;
	always_ff @(posedge clk) begin
		ir_v <= 1'b0; ipush <= 1'b0; ichk <= 1'b0; romv <= 1'b0; roml <= irom && ibusy && !ichk && !roml && ip == 3'd7;
		if(ic_v && ic_ready) begin
			ibusy <= 1'b1; ichk <= 1'b1; il <= ic_a[24:5]; ihit <= bv && ic_a[24:5] == bl; irom <= boot && ic_a[24:13] == 0; ip <= '0; // iw goes on: the rest of an old read-ahead may still arrive
		end
		if(ichk) begin
			if(irom) istr <= 1'b0;
			else if(ihit) istr <= 1'b1;
			else begin                                         // miss: {code for the CPU, both lines, epoch, line}
				ipush <= 1'b1; iqd <= {1'b0, 1'b1, !il[0], !ep, il}; ep <= !ep; bv <= 1'b1; bl <= il + 1'b1; bn <= '0; nxt <= il[0];
			end
		end
		if(nxt && !ichk && !ipush && !ifull) begin ipush <= 1'b1; iqd <= {1'b0, 1'b0, 1'b0, ep, bl}; nxt <= 1'b0; end // read ahead alone
		// out of the buffer
		if(ican) begin ir_v <= 1'b1; ir_d <= b[ip]; ip <= ip + 1'b1; if(ip == 3'd7) begin istr <= 1'b0; ibusy <= 1'b0; bl <= bl + 1'b1; bn <= '0; nxt <= 1'b1; end end
		// out of the ROM
		if(irom && ibusy && !ichk && !roml) begin romv <= 1'b1; ip <= ip + 1'b1; end
		if(romv) begin ir_v <= 1'b1; ir_d <= rom_q; if(roml) begin ibusy <= 1'b0; irom <= 1'b0; end end
		// from the SDRAM. tag: bit 0 epoch (which changes in the clock of a miss), bit 1 first 8 words for the CPU
		if(!rempty && rcode) begin
			iw <= rl1 ? '0 : iw + 1'b1;
			if(rtag[1] && !iw[3]) begin ir_v <= 1'b1; ir_d <= rd; if(iw[2:0] == 3'd7) ibusy <= 1'b0; end
			else if(rtag[0] == ep && !(ichk && !irom && !ihit)) begin b[iw[2:0]] <= rd; bn <= {1'b0, iw[2:0]} + 1'b1; end
		end
		if(boot) bv <= 1'b0;                               // the boot program may still change the code
		if(rst) begin ibusy <= 1'b0; ichk <= 1'b0; istr <= 1'b0; irom <= 1'b0; bv <= 1'b0; bn <= '0; ep <= 1'b0; nxt <= 1'b0; ipush <= 1'b0; ir_v <= 1'b0; iw <= '0; romv <= 1'b0; ip <= '0; end
	end
	logic iempty; logic [23:0] iq;
	afifo #(.W(24), .A(2), .REGS(1)) cf (.wclk(clk), .wrst(rst), .push(ipush), .d(iqd), .full(ifull), .wempty(), .rclk(mclk), .rrst(mrst), .pop(cack[1]), .q(iq), .empty(iempty));

	assign cv = {sv, !iempty, !dempty}; assign cw = 3'b100; assign cwrap = {sdn, 1'b0, dq[23] && !dq[24]};
	assign ca = {sadr, iq[19:0], 3'b000, dq[22:0]}; assign cl = {slen, iq[21], 3'b111, 1'b0, {3{dq[23]}}};
	assign crt = {3'b000, 1'b0, iq[22], iq[20], 2'b00, dq[24]};
endmodule
