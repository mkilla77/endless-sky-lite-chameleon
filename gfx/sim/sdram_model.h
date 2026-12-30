// A 32 MB SDRAM chip (4 banks x 8192 rows x 512 columns x 16 bits, burst length 2, CAS 2 or 3 as the mode register says) that checks every
// timing rule. The times are the slowest of all grades of the W9825G6KH (-75; data sheet A04, p. 15). CC0.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct SdramModel {
	std::vector<uint16_t> m = std::vector<uint16_t>(1 << 24);      // 16-bit words by linear address
	double tck; int CL = 0;                                        // clock in ns; CAS latency
	double tRCD = 20, tRP = 20, tRC = 65, tRAS = 45, tWR = 15, tRRD = 15, tMRD = 2; // ns (tMRD in clocks)
	int64_t k = 0;                                                 // clock edge number
	struct Bank { bool open = false; int row = 0; int64_t act = -1000, pre = -1000; bool ap = false; } b[4]; // pre: when the (automatic) precharge starts
	int64_t lastAct = -1000, lastRef = 0, refBusy = -1000, readEnd = -1000, mrs = -1000; int refs = 0, errors = 0; bool mode = false;
	int64_t maxRefGap = 0, nact = 0, nrd = 0, nwr = 0, busy = 0, refsDone = 0, minTurn = 1000;
	uint16_t out[8] = {}; bool outv[8] = {};                       // data for the coming edges
	int wleft = 0, wcol = 0, wbank = 0;
	explicit SdramModel(double t) : tck(t) {}
	int ck(double ns) const { int n = int(ns / tck); return n * tck < ns - 1e-6 ? n + 1 : n; }
	void err(const char *s) { if(++errors <= 20) printf("SDRAM error at clock %lld: %s\n", (long long)k, s); }
	static uint32_t lin(int bank, int row, int col) { return row << 11 | (col >> 5) << 7 | bank << 5 | (col & 31); }
	// one rising clock edge with the pins as they were before it; returns what the pins show for the next edge
	uint16_t edge(bool cs_n, bool ras_n, bool cas_n, bool we_n, int ba, int a, int dqm, uint16_t dq, bool oe) {
		if(++k <= 2) return 0;                                     // before the reset has set the pins
		for(auto &x : b) if(x.open && x.ap && k >= x.pre) x.open = false;
		if(oe && k <= readEnd) err("both sides drive the data pins");
		if(oe && readEnd > 0 && k - readEnd < minTurn) minTurn = k - readEnd;
		if(wleft) {                                                // second word of a write
			if(!oe) err("no write data");
			put(wbank, b[wbank].row, wcol ^ 1, dq, dqm); wleft = 0;
			if(!(cs_n || (ras_n && cas_n && we_n)) && !cas_n && ras_n) err("command inside a write burst");
		}
		int cmd = cs_n ? 7 : ras_n << 2 | cas_n << 1 | we_n;
		if(cmd != 7 && k < refBusy) err("command during refresh");
		if(cmd != 7 && k < mrs + 2) err("command right after the mode register");
		Bank &x = b[ba];
		switch(cmd) {
		case 3:                                                    // activate
			if(!mode) err("activate before the mode register is set");
			if(x.open) err("activate: bank is open");
			if(k - x.act < ck(tRC)) err("tRC");
			if(k - x.pre < ck(tRP)) err("tRP");
			if(k - lastAct < ck(tRRD)) err("tRRD");
			x.open = true; x.row = a & 8191; x.act = lastAct = k; x.ap = false; ++nact; break;
		case 5: case 4: {                                          // read, write
			if(!x.open || x.ap) err("read or write: bank is not open");
			if(k - x.act < ck(tRCD)) err("tRCD");
			if(a & 1) err("odd column");
			int col = a & 511;
			if(cmd == 5) {
				if(k - 1 < lastCol + 1) err("reads too close");
				for(int i = 0; i < 2; ++i) { out[(k + CL - 1 + i) & 7] = m[lin(ba, x.row, col ^ i)]; outv[(k + CL - 1 + i) & 7] = true; }
				readEnd = k + CL + 1; ++nrd; x.pre = k + 2;
			} else {
				if(!oe) err("no write data");
				put(ba, x.row, col, dq, dqm); wleft = 1; wcol = col; wbank = ba; ++nwr; x.pre = k + 1 + ck(tWR);
			}
			lastCol = k; busy += 2;
			if(a >> 10 & 1) { x.ap = true; if(x.pre - x.act < ck(tRAS)) err("tRAS"); }
			break; }
		case 2: for(auto &y : b) { if(y.open && k - y.act < ck(tRAS)) err("tRAS"); y.open = false; y.pre = k; } break; // precharge (all)
		case 1:                                                    // refresh
			for(auto &y : b) { if(y.open) err("refresh: a bank is open"); if(k - y.pre < ck(tRP)) err("refresh: tRP"); if(k - y.act < ck(tRC)) err("refresh: tRC"); }
			refBusy = k + ck(tRC); if(mode) { if(k - lastRef > maxRefGap) maxRefGap = k - lastRef; ++refsDone; } lastRef = k; ++refs; break;
		case 0: if(refs < 8) err("less than 8 refreshes before the mode register"); CL = a >> 4 & 7; if((a & 0x3FF) != (CL << 4 | 1) || CL < 2 || CL > 3 || tck < 7.499) err("mode register value"); printf("SDRAM: CAS %d, %.2f ns\n", CL, tck); mode = true; mrs = k; lastRef = k; break;
		case 6: err("burst stop"); break;
		default: break;
		}
		int i = k & 7; uint16_t q = outv[i] ? out[i] : uint16_t(rand()); outv[i] = false;
		return q;
	}
	int64_t lastCol = -1000;
	void put(int ba, int row, int col, uint16_t d, int dqm) {
		uint16_t &w = m[lin(ba, row, col)]; uint16_t mask = (dqm & 1 ? 0 : 0x00FF) | (dqm & 2 ? 0 : 0xFF00); w = (w & ~mask) | (d & mask);
	}
	uint32_t rd32(uint32_t byte) const { return m[byte >> 1] | uint32_t(m[(byte >> 1) + 1]) << 16; }
	void wr32(uint32_t byte, uint32_t v) { m[byte >> 1] = uint16_t(v); m[(byte >> 1) + 1] = uint16_t(v >> 16); }
	void wr8(uint32_t byte, uint8_t v) { uint16_t &w = m[byte >> 1]; w = byte & 1 ? (w & 0x00FF) | v << 8 : (w & 0xFF00) | v; }
};

// The PLL's dynamic phase shift as the Cyclone 10 LP handbook describes it: phasestep must be high for at least two clocks of scanclk; phasedone
// then goes low for a while. edge(): one rising edge of scanclk, returns phasedone.
struct PllModel {
	int pos = 0, high = 0, busy = 0, bad = 0; bool old = false;
	bool edge(bool step, bool up) {
		high = step ? high + 1 : 0;
		if(busy) --busy;
		if(high == 2) { if(busy) { ++bad; printf("PLL: step while busy\n"); } pos += up ? 1 : -1; busy = 8; }
		if(old && !step && high < 0) ++bad;
		old = step; return !busy;
	}
};
