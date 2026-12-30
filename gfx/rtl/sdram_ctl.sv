// SDRAM controller for the Chameleon V2's 32 MB, 16-bit SDRAM (4 banks, 13 row, 9 column bits), CAS 3 or 2.
//
// Everything is counted in 32-bit words (two bus clocks, burst length 2). A request reads or writes 1-16 words inside
// one 64-byte block, so it never leaves its bank and row. Banks change every 64 bytes and are opened for the next
// request while the present one still moves data; each request closes its bank itself (auto-precharge).
// Order of the ports: port 0 (scan-out) first when "urgent[0]", then port 3 when "urgent[3]" (stores piling up),
// then 1 (data refill), 2 (code refill), 0, 3, 4 (blitter).
module sdram_ctl #(
	parameter NP = 5, TW = 3,                       // ports, tag bits
	parameter tRCD = 3, tRP = 3, tRC = 9, tRAS = 6, tWR = 2, tRRD = 2, CL = 3, LA = 1, tREFI = 930, INIT = 27000
) (
	input  logic clk, rst,
	input  logic [NP-1:0] rv, rw, rwrap,            // request there; write; reads: line order for an early restart, writes: downwards from ra
	input  logic [NP*23-1:0] ra,                    // address of the first word (byte address / 4)
	input  logic [NP*4-1:0] rl,                     // number of words - 1
	input  logic [NP*TW-1:0] rt,
	input  logic [3:0] urgent,
	output logic [NP-1:0] ack,                      // request taken (one clock)
	output logic [NP-1:0] wpop,                     // write word used, show the next one
	input  logic [NP*32-1:0] wd, input logic [NP*4-1:0] wm, // write data and byte enables, must be there with the request
	output logic dv, dlast, output logic [31:0] dd, output logic [2:0] dport, output logic [TW-1:0] dtag, // read data
	output logic ready,
	// chip
	output logic [12:0] sa, output logic [1:0] sba, output logic scs_n, sras_n, scas_n, swe_n,
	output logic [1:0] sdqm, output logic [15:0] sdo, (* dont_merge *) output logic [15:0] soe, input logic [15:0] sdi);

	// Everything for the pins is worked out one clock early ("p_"), so that the last registers sit in the pins' I/O cells without logic in front.
	logic [12:0] p_sa; logic [1:0] p_sba, p_sdqm; logic p_scs_n, p_sras_n, p_scas_n, p_swe_n, p_soe; logic [15:0] p_sdo;
	always_ff @(posedge clk) begin sa <= p_sa; sba <= p_sba; {scs_n, sras_n, scas_n, swe_n} <= {p_scs_n, p_sras_n, p_scas_n, p_swe_n}; sdqm <= p_sdqm; sdo <= p_sdo; soe <= {16{p_soe}}; end

	typedef struct packed { logic [2:0] port; logic wr, wrap; logic [22:0] a; logic [3:0] len; logic [TW-1:0] tag; } req_t;
	function automatic logic [1:0] bank(input logic [22:0] a); return a[5:4]; endfunction
	function automatic logic [12:0] row(input logic [22:0] a); return a[22:10]; endfunction

	// ---- start-up: wait, precharge all, 8 refreshes, mode register
	logic [14:0] icnt; logic init; logic [3:0] istep;
	assign ready = !init;

	// ---- refresh timer
	logic [10:0] rcnt; logic rdue; logic [3:0] rwait;

	// ---- banks
	logic [3:0] open; logic [3:0] bc [0:3]; logic [3:0] bfree, bsoon;                 // free now; free when a request chosen now gets there
	always_comb for(int b = 0; b < 4; ++b) begin bfree[b] = !open[b] && bc[b] == 0; bsoon[b] = !open[b] && bc[b] <= 4'd2; end

	// ---- pick the next request (registered: "w")
	logic [NP-1:0] el, sel; logic wv; req_t w, wn; logic look, any; logic [1:0] urg;
	always_ff @(posedge clk) urg <= {urgent[3], urgent[0]};
	always_comb begin                               // one bit for the winner, then AND-OR: much faster than a multiplexer with an index
		logic u0, u3, no;
		u0 = el[0] && urg[0]; u3 = el[3] && urg[1] && !u0; no = !u0 && !u3; any = |el;
		sel = '0;
		sel[1] = no && el[1];
		sel[2] = no && el[2] && !el[1];
		sel[0] = u0 || (el[0] && !u3 && !el[1] && !el[2]);
		sel[3] = u3 || (el[3] && !u0 && el[2:0] == 0);
		sel[4] = el[4] && el[3:0] == 0;
		wn = '0;
		for(int p = 0; p < NP; ++p) wn |= {3'(p), rw[p], rwrap[p], ra[p*23 +: 23], rl[p*4 +: 4], rt[p*TW +: TW]} & {$bits(req_t){sel[p]}};
	end

	// ---- the request that moves data ("c") and the one whose bank is being opened ("n")
	logic cv, nv; req_t c, n; logic [2:0] nrcd; logic [2:0] nras, cras; logic [4:0] cleft; logic [3:0] cidx;
	logic half;                                     // second bus clock of a word
	logic [2:0] wrok; logic [1:0] rrd;
	logic col, act, lastcol, take;
	logic [3:0] wcol;                               // word inside the block
	always_comb begin
		if(c.wrap && c.wr) wcol = c.a[3:0] - cidx;
		else if(c.wrap) wcol = {c.a[3], cidx[2] ? {~c.a[2], cidx[1:0]} : {c.a[2], c.a[1:0] + cidx[1:0]}};
		else wcol = c.a[3:0] + cidx;
		lastcol = cleft == 5'd1;
		col = cv && !half && (!c.wr || wrok == 0) && !(lastcol && cras != 0);
		act = !init && wv && !nv && !col && rrd == 0 && !(cv && cleft > 5'd2) && bfree[bank(w.a)];
		take = nv && nrcd <= 3'd2 && (!cv || (col && lastcol)); // "n" becomes "c"
		look = !init && !rdue && !(cv && cleft > 5'd3) && !(nv && n.len > 4'(LA)) && (!wv || act);
	end

	// ---- read data: what comes back when
	localparam RL = CL + 2;
	logic [RL+1:0] pv, plast; logic [2:0] pport [0:RL+1]; logic [TW-1:0] ptag [0:RL+1];
	logic [15:0] di, dlow; logic hv;

	always_ff @(posedge clk) begin
		// defaults: NOP
		{p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0111; ack <= '0; p_sdqm <= 2'b00; p_soe <= 1'b0;
		for(int b = 0; b < 4; ++b) if(bc[b] != 0) bc[b] <= bc[b] - 1'b1;
		if(nrcd != 0) nrcd <= nrcd - 1'b1;
		if(nras != 0) nras <= nras - 1'b1;
		if(cras != 0) cras <= cras - 1'b1;
		if(rrd != 0) rrd <= rrd - 1'b1;
		if(wrok != 0) wrok <= wrok - 1'b1;
		if(rwait != 0) rwait <= rwait - 1'b1;
		if(rcnt == 0) begin rcnt <= 11'(tREFI - 1); rdue <= !init; end else rcnt <= rcnt - 1'b1;

		// choose
		for(int p = 0; p < NP; ++p) el[p] <= rv[p] && !ack[p] && bsoon[bank(ra[p*23 +: 23])] && !(wv && bank(w.a) == bank(ra[p*23 +: 23]));
		if(act) wv <= 1'b0;
		if(look && any && rwait == 0) begin
			wv <= 1'b1; ack <= sel; el <= '0; w <= wn;
		end
		// open its bank
		if(act) begin
			{p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0011; p_sba <= bank(w.a); p_sa <= row(w.a);
			open[bank(w.a)] <= 1'b1; bc[bank(w.a)] <= 4'(tRC - 1); rrd <= 2'(tRRD - 1);
			nv <= 1'b1; n <= w; nrcd <= 3'(tRCD); nras <= 3'(tRAS - 3);
		end
		// read or write a word
		half <= 1'b0;
		if(col) begin
			{p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= {2'b01, 1'b0, !c.wr}; p_sba <= bank(c.a); p_sa <= {2'b00, lastcol, 1'b0, c.a[9:6], wcol, 1'b0};
			half <= 1'b1; cidx <= cidx + 1'b1; cleft <= cleft - 1'b1;
			if(c.wr) begin p_soe <= 1'b1; p_sdo <= wd[c.port*32 +: 16]; p_sdqm <= ~wm[c.port*4 +: 2]; end
			else wrok <= 3'(CL + 2);
			if(lastcol) begin
				cv <= 1'b0; open[bank(c.a)] <= 1'b0;
				if(bc[bank(c.a)] <= (c.wr ? 4'(tWR + tRP) : 4'(tRP + 1))) bc[bank(c.a)] <= c.wr ? 4'(tWR + tRP) : 4'(tRP + 1);
			end
		end
		if(half && hw) begin p_soe <= 1'b1; p_sdo <= hd; p_sdqm <= hm; end
		if(take) begin
			cv <= 1'b1; c <= n; cleft <= {1'b0, n.len} + 1'b1; cidx <= '0; cras <= nras == 0 ? 3'd0 : nras - 1'b1; nv <= 1'b0;
			if(act) nv <= 1'b1;
		end
		// refresh when everything is quiet
		if(rdue && !cv && !nv && !wv && &bfree && !half && rwait == 0 && !init) begin
			{p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0001; rdue <= 1'b0; rwait <= 4'(tRC); el <= '0;
			for(int b = 0; b < 4; ++b) bc[b] <= 4'(tRC);
		end
		if(init) begin
			icnt <= icnt - 1'b1;
			if(icnt == 0) begin
				icnt <= 15'(tRC + 1); istep <= istep + 1'b1;
				if(istep == 0) begin {p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0010; p_sa <= 13'h0400; end
				else if(istep <= 8) {p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0001;
				else if(istep == 9) begin {p_scs_n, p_sras_n, p_scas_n, p_swe_n} <= 4'b0000; p_sba <= 2'b00; p_sa <= 13'(CL << 4 | 1); end // burst 2, sequential
				else init <= 1'b0;
			end
		end
		// read data
		di <= sdi;
		pv <= {pv[RL:0], col && !c.wr}; plast <= {plast[RL:0], lastcol};
		pport[0] <= c.port; ptag[0] <= c.tag;
		for(int i = 1; i <= RL + 1; ++i) begin pport[i] <= pport[i-1]; ptag[i] <= ptag[i-1]; end
		if(pv[RL]) dlow <= di;
		dv <= pv[RL+1]; dd <= {di, dlow}; dlast <= plast[RL+1]; dport <= pport[RL+1]; dtag <= ptag[RL+1];
		if(rst) begin
			init <= 1'b1; icnt <= 15'(INIT); istep <= '0; rcnt <= 11'(tREFI); rdue <= 1'b0; rwait <= '0; open <= '0; el <= '0; wv <= 1'b0; cv <= 1'b0; nv <= 1'b0;
			half <= 1'b0; wrok <= '0; rrd <= '0; nrcd <= '0; nras <= '0; cras <= '0; pv <= '0; dv <= 1'b0; ack <= '0;
			for(int b = 0; b < 4; ++b) bc[b] <= '0;
		end
	end
	// the upper half of a write word goes out in the clock after its command
	logic [15:0] hd; logic [1:0] hm; logic hw;
	always_ff @(posedge clk) begin hd <= wd[c.port*32+16 +: 16]; hm <= ~wm[c.port*4+2 +: 2]; hw <= col && c.wr; end
	always_comb begin wpop = '0; if(col && c.wr) wpop[c.port] = 1'b1; end
endmodule
