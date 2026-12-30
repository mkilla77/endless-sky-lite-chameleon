// A small RV32IMAFC interpreter for the ES-lite core's processor: machine mode, one interrupt line. CC0.
#pragma once
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <utility>
#include <vector>
struct Cpu {
	static constexpr uint32_t MASK = 0x1FFFFFF; uint8_t *mem; uint32_t x[33] = {}, pc = 0; union F { uint32_t u; float f; }; F f[32] = {}; uint64_t count = 0;
	uint32_t mstatus = 0, mie = 0, mtvec = 0, mscratch = 0, mepc = 0, mcause = 0, mtval = 0, fcsr = 0; bool irq = false, stop = false; uint32_t reserved = 1;
	struct Op { uint16_t op; uint8_t rd, a, b, c, rm, len; int32_t imm; }; Op *ops; std::vector<uint32_t> used; std::vector<uint8_t> known; long wild = 0; uint32_t lastPc[16] = {}; unsigned trace = 0;
	uint32_t (*ioRead)(uint32_t) = nullptr; void (*ioWrite)(uint32_t, uint32_t) = nullptr; void (*note)(const char *, uint32_t, uint32_t) = nullptr; void (*mark)(int) = nullptr;
	Cpu() { mem = (uint8_t *)mmap(nullptr, MASK + 1 + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); ops = (Op *)mmap(nullptr, (MASK + 1) / 2 * sizeof(Op), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); known.resize((MASK + 1) >> 12); }
	enum { NONE, LUI, AUIPC, JAL, JALR, BEQ, BNE, BLT, BGE, BLTU, BGEU, LB, LH, LW, LBU, LHU, SB, SH, SW, ADDI, SLTI, SLTIU, XORI, ORI, ANDI, SLLI, SRLI, SRAI, ADD, SUB, SLL, SLT, SLTU, XOR, SRL, SRA, OR, AND,
		MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU, FENCE, FENCEI, ECALL, EBREAK, MRET, WFI, CSRRW, CSRRS, CSRRC, CSRRWI, CSRRSI, CSRRCI, FLW, FSW, FMADD, FMSUB, FNMSUB, FNMADD, FADD, FSUB, FMUL, FDIV, FSQRT, FSGNJ, FSGNJN, FSGNJX,
		FMIN, FMAX, FCVTWS, FCVTWUS, FMVXW, FCLASS, FEQ, FLT, FLE, FCVTSW, FCVTSWU, FMVWX, LRW, SCW, AMOSWAP, AMOADD, AMOXOR, AMOAND, AMOOR, AMOMIN, AMOMAX, AMOMINU, AMOMAXU, BAD };
	void forget() { for(uint32_t p : used) { memset((void *)&ops[p * 2048], 0, 2048 * sizeof(Op)); known[p] = 0; } used.clear(); }
	static int32_t sx(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }
	static uint32_t R(int f7, int b, int a, int f3, int d, int o) { return f7 << 25 | b << 20 | a << 15 | f3 << 12 | d << 7 | o; }
	static uint32_t I(int imm, int a, int f3, int d, int o) { return (uint32_t)(imm & 4095) << 20 | a << 15 | f3 << 12 | d << 7 | o; }
	static uint32_t S(int imm, int b, int a, int f3, int o) { return (uint32_t)(imm >> 5 & 127) << 25 | b << 20 | a << 15 | f3 << 12 | (imm & 31) << 7 | o; }
	static uint32_t B(int i, int b, int a, int f3) { return (uint32_t)(i >> 12 & 1) << 31 | (i >> 5 & 63) << 25 | b << 20 | a << 15 | f3 << 12 | (i >> 1 & 15) << 8 | (i >> 11 & 1) << 7 | 0x63; }
	static uint32_t J(int i, int d) { return (uint32_t)(i >> 20 & 1) << 31 | (i >> 1 & 1023) << 21 | (i >> 11 & 1) << 20 | (i >> 12 & 255) << 12 | d << 7 | 0x6F; }
	static uint32_t expand(uint32_t c) { // a compressed instruction as its long form; 0 = none
		const int f3 = c >> 13 & 7, d = c >> 7 & 31, s2 = c >> 2 & 31, dq = (c >> 2 & 7) + 8, aq = (c >> 7 & 7) + 8; auto b = [&](int from, int to) { return (int)(c >> from & 1) << to; }; const int i6 = sx(b(12, 5) | (c >> 2 & 31), 6);
		switch((c & 3) << 3 | f3) {
		case 0: { int n = b(12, 5) | b(11, 4) | b(10, 9) | b(9, 8) | b(8, 7) | b(7, 6) | b(6, 2) | b(5, 3); return n ? I(n, 2, 0, dq, 0x13) : 0; }
		case 2: case 3: { int n = b(12, 5) | b(11, 4) | b(10, 3) | b(6, 2) | b(5, 6); return I(n, aq, 2, dq, f3 == 2 ? 0x03 : 0x07); }
		case 6: case 7: { int n = b(12, 5) | b(11, 4) | b(10, 3) | b(6, 2) | b(5, 6); return S(n, dq, aq, 2, f3 == 6 ? 0x23 : 0x27); }
		case 8: return I(i6, d, 0, d, 0x13);
		case 9: case 13: { int n = sx(b(12, 11) | b(11, 4) | b(10, 9) | b(9, 8) | b(8, 10) | b(7, 6) | b(6, 7) | b(5, 3) | b(4, 2) | b(3, 1) | b(2, 5), 12); return J(n, f3 == 1 ? 1 : 0); }
		case 10: return I(i6, 0, 0, d, 0x13);
		case 11: if(d == 2) { int n = sx(b(12, 9) | b(6, 4) | b(5, 6) | b(4, 8) | b(3, 7) | b(2, 5), 10); return n ? I(n, 2, 0, 2, 0x13) : 0; } return i6 ? (uint32_t)i6 << 12 | d << 7 | 0x37 : 0;
		case 12: switch(c >> 10 & 3) { case 0: return I(i6 & 31, aq, 5, aq, 0x13); case 1: return I((i6 & 31) | 1024, aq, 5, aq, 0x13); case 2: return I(i6, aq, 7, aq, 0x13); default: if(c >> 12 & 1) return 0; switch(c >> 5 & 3) { case 0: return R(32, dq, aq, 0, aq, 0x33); case 1: return R(0, dq, aq, 4, aq, 0x33); case 2: return R(0, dq, aq, 6, aq, 0x33); default: return R(0, dq, aq, 7, aq, 0x33); } }
		case 14: case 15: { int n = sx(b(12, 8) | b(11, 4) | b(10, 3) | b(6, 7) | b(5, 6) | b(4, 2) | b(3, 1) | b(2, 5), 9); return B(n, 0, aq, f3 == 6 ? 0 : 1); }
		case 16: return I(s2, d, 1, d, 0x13);
		case 18: case 19: { int n = b(12, 5) | b(6, 4) | b(5, 3) | b(4, 2) | b(3, 7) | b(2, 6); return I(n, 2, 2, d, f3 == 2 ? 0x03 : 0x07); }
		case 20: if(!(c >> 12 & 1)) return s2 ? R(0, s2, 0, 0, d, 0x33) : d ? I(0, d, 0, 0, 0x67) : 0; return s2 ? R(0, s2, d, 0, d, 0x33) : d ? I(0, d, 0, 1, 0x67) : 0x00100073;
		case 22: case 23: { int n = b(12, 5) | b(11, 4) | b(10, 3) | b(9, 2) | b(8, 7) | b(7, 6); return S(n, s2, 2, 2, f3 == 6 ? 0x23 : 0x27); }
		}
		return 0;
	}
	void decode(uint32_t p) {
		Op &o = ops[p >> 1]; const uint32_t page = p >> 12; if(!known[page]) { known[page] = 1; used.push_back(page); } uint32_t w; memcpy(&w, mem + p, 4); o.len = (w & 3) == 3 ? 4 : 2; if(o.len == 2) w = expand(w & 0xFFFF);
		o.rd = w >> 7 & 31; o.a = w >> 15 & 31; o.b = w >> 20 & 31; o.c = w >> 27; o.rm = w >> 12 & 7; const int f3 = w >> 12 & 7, f7 = w >> 25; o.imm = (int32_t)w >> 20; o.op = BAD;
		static const uint8_t br[8] = {BEQ, BNE, BAD, BAD, BLT, BGE, BLTU, BGEU}, ld[8] = {LB, LH, LW, BAD, LBU, LHU, BAD, BAD}, st[8] = {SB, SH, SW, BAD, BAD, BAD, BAD, BAD}, mu[8] = {MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU}, al[8] = {ADD, SLL, SLT, SLTU, XOR, SRL, OR, AND}, im[8] = {ADDI, SLLI, SLTI, SLTIU, XORI, SRLI, ORI, ANDI}, cs[8] = {BAD, CSRRW, CSRRS, CSRRC, BAD, CSRRWI, CSRRSI, CSRRCI};
		switch(w & 127) {
		case 0x37: o.op = LUI; o.imm = w & 0xFFFFF000; break; case 0x17: o.op = AUIPC; o.imm = w & 0xFFFFF000; break;
		case 0x6F: o.op = JAL; o.imm = sx((w >> 31) << 20 | (w >> 12 & 255) << 12 | (w >> 20 & 1) << 11 | (w >> 21 & 1023) << 1, 21); break;
		case 0x67: o.op = JALR; break; case 0x63: o.op = br[f3]; o.imm = sx((w >> 31) << 12 | (w >> 7 & 1) << 11 | (w >> 25 & 63) << 5 | (w >> 8 & 15) << 1, 13); break;
		case 0x03: o.op = ld[f3]; break; case 0x23: o.op = st[f3]; o.imm = sx(f7 << 5 | o.rd, 12); break;
		case 0x13: o.op = im[f3]; if(f3 == 5 && f7 & 32) o.op = SRAI; if(f3 == 1 || f3 == 5) o.imm = o.b; break;
		case 0x33: o.op = f7 == 1 ? mu[f3] : f7 == 32 ? (f3 == 0 ? SUB : f3 == 5 ? SRA : BAD) : f7 == 0 ? al[f3] : BAD; break;
		case 0x0F: o.op = f3 == 1 ? FENCEI : FENCE; break;
		case 0x73: if(f3) { o.op = cs[f3]; o.imm = w >> 20; } else o.op = w == 0x73 ? ECALL : w == 0x100073 ? EBREAK : w == 0x30200073 ? MRET : w == 0x10500073 ? WFI : BAD; break;
		case 0x07: if(f3 == 2) o.op = FLW; break; case 0x27: if(f3 == 2) { o.op = FSW; o.imm = sx(f7 << 5 | o.rd, 12); } break;
		case 0x43: o.op = FMADD; break; case 0x47: o.op = FMSUB; break; case 0x4B: o.op = FNMSUB; break; case 0x4F: o.op = FNMADD; break;
		case 0x53: switch(f7) { case 0: o.op = FADD; break; case 4: o.op = FSUB; break; case 8: o.op = FMUL; break; case 12: o.op = FDIV; break; case 44: o.op = FSQRT; break; case 16: o.op = f3 == 0 ? FSGNJ : f3 == 1 ? FSGNJN : FSGNJX; break; case 20: o.op = f3 ? FMAX : FMIN; break;
			case 96: o.op = o.b ? FCVTWUS : FCVTWS; break; case 112: o.op = f3 ? FCLASS : FMVXW; break; case 80: o.op = f3 == 2 ? FEQ : f3 == 1 ? FLT : FLE; break; case 104: o.op = o.b ? FCVTSWU : FCVTSW; break; case 120: o.op = FMVWX; break; } break;
		case 0x2F: switch(w >> 27) { case 2: o.op = LRW; break; case 3: o.op = SCW; break; case 1: o.op = AMOSWAP; break; case 0: o.op = AMOADD; break; case 4: o.op = AMOXOR; break; case 12: o.op = AMOAND; break; case 8: o.op = AMOOR; break; case 16: o.op = AMOMIN; break; case 20: o.op = AMOMAX; break; case 24: o.op = AMOMINU; break; case 28: o.op = AMOMAXU; break; } break;
		}
		if(o.op != BAD) { bool intRd = o.op < FLW || (o.op >= FCVTWS && o.op <= FLE) || o.op >= LRW; if(intRd && !o.rd) o.rd = 32; } // x0 is never written: 32 is a waste basket
	}
	static bool strange(uint32_t a) { return a < 0x1000 || a > MASK; } static uint32_t place(uint32_t a) { return a > MASK ? 0x1FF0000 | (a & 0xFFFF) : a; } // as in chip.sv
	void check(uint32_t a, const char *what) { if(__builtin_expect(strange(a), 0) && wild++ < 40 && note) note(what, pc, a); }
	uint32_t load(uint32_t a, int size) { if(a >> 28 == 15) return ioRead(a); check(a, "READ FROM A STRANGE ADDRESS"); uint32_t v = 0; memcpy(&v, mem + place(a), size); return v; }
	void store(uint32_t a, uint32_t v, int size) { if(a >> 28 == 15) { ioWrite(a, v); return; } check(a, "WRITE TO A STRANGE ADDRESS"); memcpy(mem + place(a), &v, size); }
	uint32_t *csr(int n) { switch(n) { case 0x300: return &mstatus; case 0x304: return &mie; case 0x305: return &mtvec; case 0x340: return &mscratch; case 0x341: return &mepc; case 0x342: return &mcause; case 0x343: return &mtval; case 3: return &fcsr; } static uint32_t other; other = 0; return &other; }
	void trap(uint32_t cause, uint32_t value) { mepc = pc; mcause = cause; mtval = value; mstatus = (mstatus & ~0x1888u) | 0x1800 | (mstatus & 8) << 4; pc = mtvec & ~3u; }
	static float nan(float v) { F q; if(v != v) { q.u = 0x7FC00000; return q.f; } return v; }
	uint32_t toInt(float v, int rm, bool sign) const { if(rm == 7) rm = fcsr >> 5; double d = v, r; if(v != v) return sign ? 0x7FFFFFFF : ~0u; switch(rm) { case 0: r = nearbyint(d); break; case 1: r = trunc(d); break; case 2: r = floor(d); break; case 3: r = ceil(d); break; default: r = round(d); }
		if(sign) return r >= 2147483648. ? 0x7FFFFFFFu : r < -2147483648. ? 0x80000000u : (uint32_t)(int32_t)r; return r >= 4294967296. ? ~0u : r < 0 ? 0 : (uint32_t)r; }
	static uint32_t classify(F v) { uint32_t s = v.u >> 31, e = v.u >> 23 & 255, m = v.u & 0x7FFFFF; if(e == 255) return m ? (m >> 22 ? 512 : 256) : s ? 1 : 128; if(!e) return m ? (s ? 4 : 32) : s ? 8 : 16; return s ? 2 : 64; }
	// Clocks like the chip's (--timed): what an instruction takes on average when everything is in the caches (measured on the exact chip simulation, chip/sim tbs prof= and sim/where.py),
	// two caches of 16 KB, 2 ways, lines of 32 bytes, replaced in turn, the code cache with one line read ahead, the data cache written through. "busy": the blitter works, so the memory is slower.
	struct Timing { uint32_t i[256][2], d[256][2]; unsigned iw = 0, dw = 0; uint32_t line = ~0u, ahead = ~0u; double clocks = 0; bool busy = false; uint64_t im = 0, dm = 0, ib = 0; double cost[BAD + 1]; double iMiss[2] = {24, 31}, iAhead[2] = {9, 10}, dMiss[2] = {22, 30}; } T; bool timed = false; std::vector<std::pair<uint32_t, double>> where; bool whereOn = false; std::vector<std::pair<uint32_t, uint32_t>> missed; /* data that was not in the cache: instruction, address */
	FILE *trace2 = nullptr; uint32_t block = 0; void put(uint32_t a, uint32_t k) { uint32_t r[2] = {a, k}; fwrite(r, 4, 2, trace2); }
	void timing(double scale) { timed = true; memset(T.i, 255, sizeof(T.i)); memset(T.d, 255, sizeof(T.d)); for(int o = 0; o <= BAD; ++o) { double c = 1.45; if(o >= BEQ && o <= BGEU) c = 1.75; else if(o == JAL || o == JALR) c = 1.0; else if(o >= LB && o <= LHU) c = 2.45; else if(o >= SB && o <= SW) c = 1.35; else if(o >= DIV && o <= REMU) c = 33; else if(o >= MUL && o <= MULHU) c = 1.4;
		else if(o == FLW) c = 3.0; else if(o == FSW) c = 3.0; else if(o >= FMADD && o <= FMUL) c = 3.2; else if(o == FDIV || o == FSQRT) c = 4.8; else if(o >= FSGNJ && o <= FMVWX) c = 5.2; T.cost[o] = c * scale; } }
	void account(const Op *o, uint32_t p) {
		double c = T.cost[o->op]; for(uint32_t l = p >> 5, e = (p + o->len - 1) >> 5; l <= e; ++l) if(l != T.line) { T.line = l; uint32_t *s = T.i[l & 255]; if(s[0] != l && s[1] != l) { s[T.iw++ & 1] = l; if(T.ahead == l) { c += T.iAhead[T.busy]; ++T.ib; } else { c += T.iMiss[T.busy]; ++T.im; } T.ahead = l + 1; } }
		if((o->op >= LB && o->op <= LHU) || o->op == FLW || o->op >= LRW) { const uint32_t a = x[o->a] + (o->op >= LRW ? 0 : o->imm); if(a >> 28 != 15) { const uint32_t l = a >> 5; uint32_t *s = T.d[l & 255]; if(s[0] != l && s[1] != l) { s[T.dw++ & 1] = l; c += T.dMiss[T.busy]; ++T.dm; if(__builtin_expect(whereOn, 0)) missed.push_back({p, a}); } } }
		T.clocks += c; if(!where.empty() && whereOn) { auto &w = where[p >> 1]; ++w.first; w.second += c; }
	}
	void run(long n) {
		if(irq && mstatus & 8 && mie & 0x800) trap(0x8000000B, 0);
		while(n-- > 0) {
			const uint32_t p = pc & MASK; Op *o = &ops[p >> 1]; if(__builtin_expect(!o->op, 0)) decode(p); uint32_t next = pc + o->len; const uint32_t a = x[o->a], b = x[o->b]; const int32_t i = o->imm; uint32_t &d = x[o->rd]; F &fd = f[o->rd]; const F fa = f[o->a], fb = f[o->b], fc = f[o->c]; ++count; if(__builtin_expect(timed, 0) && o->op != BAD) account(o, p);
			switch(o->op) {
			case LUI: d = i; break; case AUIPC: d = pc + i; break; case JAL: d = next; next = pc + i; break; case JALR: { uint32_t t = (a + i) & ~1u; d = next; next = t; if(__builtin_expect(t < 0x1000 || t > MASK, 0) && t < 0xF0000000u && note) note("JUMP TO A STRANGE ADDRESS", pc, t); break; }
			case BEQ: if(a == b) next = pc + i; break; case BNE: if(a != b) next = pc + i; break; case BLT: if((int32_t)a < (int32_t)b) next = pc + i; break; case BGE: if((int32_t)a >= (int32_t)b) next = pc + i; break; case BLTU: if(a < b) next = pc + i; break; case BGEU: if(a >= b) next = pc + i; break;
			case LW: { const uint32_t t = a + i; if(__builtin_expect(t < 0x2000000 && t >= 0x1000, 1)) { uint32_t v; memcpy(&v, mem + t, 4); d = v; } else d = load(t, 4); break; }
			case LB: d = (int8_t)load(a + i, 1); break; case LH: d = (int16_t)load(a + i, 2); break; case LBU: d = load(a + i, 1); break; case LHU: d = load(a + i, 2); break;
			case SB: store(a + i, b, 1); break; case SH: store(a + i, b, 2); break; case SW: { const uint32_t t = a + i; if(__builtin_expect(t < 0x2000000 && t >= 0x1000, 1)) memcpy(mem + t, &b, 4); else store(t, b, 4); break; }
			case ADDI: d = a + i; break; case SLTI: d = (int32_t)a < i; if(o->rd == 32 && !o->a && mark) mark(i); break; case SLTIU: d = a < (uint32_t)i; break; case XORI: d = a ^ i; break; case ORI: d = a | i; break; case ANDI: d = a & i; break; case SLLI: d = a << i; break; case SRLI: d = a >> i; break; case SRAI: d = (int32_t)a >> i; break;
			case ADD: d = a + b; break; case SUB: d = a - b; break; case SLL: d = a << (b & 31); break; case SLT: d = (int32_t)a < (int32_t)b; break; case SLTU: d = a < b; break; case XOR: d = a ^ b; break; case SRL: d = a >> (b & 31); break; case SRA: d = (int32_t)a >> (b & 31); break; case OR: d = a | b; break; case AND: d = a & b; break;
			case MUL: d = a * b; break; case MULH: d = (int64_t)(int32_t)a * (int32_t)b >> 32; break; case MULHSU: d = (int64_t)(int32_t)a * (int64_t)(uint64_t)b >> 32; break; case MULHU: d = (uint64_t)a * b >> 32; break;
			case DIV: d = !b ? ~0u : a == 0x80000000u && b == ~0u ? a : (uint32_t)((int32_t)a / (int32_t)b); break; case DIVU: d = b ? a / b : ~0u; break; case REM: d = !b ? a : a == 0x80000000u && b == ~0u ? 0 : (uint32_t)((int32_t)a % (int32_t)b); break; case REMU: d = b ? a % b : a; break;
			case FENCE: break; case FENCEI: forget(); break; case WFI: break;
			case ECALL: trap(11, 0); next = pc; break; case EBREAK: trap(3, pc); next = pc; break; case MRET: mstatus = (mstatus & ~8u) | (mstatus >> 4 & 8) | 0x80; next = mepc; pc = next; if(irq && mstatus & 8 && mie & 0x800) { trap(0x8000000B, 0); next = pc; } break;
			case CSRRW: { uint32_t *c = csr(i), v = *c; *c = a; d = v; break; } case CSRRS: { uint32_t *c = csr(i), v = *c; if(o->a) *c |= a; d = v; break; } case CSRRC: { uint32_t *c = csr(i), v = *c; if(o->a) *c &= ~a; d = v; break; }
			case CSRRWI: { uint32_t *c = csr(i), v = *c; *c = o->a; d = v; break; } case CSRRSI: { uint32_t *c = csr(i), v = *c; *c |= o->a; d = v; break; } case CSRRCI: { uint32_t *c = csr(i), v = *c; *c &= ~(uint32_t)o->a; d = v; break; }
			case FLW: fd.u = load(a + i, 4); break; case FSW: store(a + i, fb.u, 4); break;
			case FMADD: fd.f = nan(fmaf(fa.f, fb.f, fc.f)); break; case FMSUB: fd.f = nan(fmaf(fa.f, fb.f, -fc.f)); break; case FNMSUB: fd.f = nan(fmaf(-fa.f, fb.f, fc.f)); break; case FNMADD: fd.f = nan(fmaf(-fa.f, fb.f, -fc.f)); break;
			case FADD: fd.f = nan(fa.f + fb.f); break; case FSUB: fd.f = nan(fa.f - fb.f); break; case FMUL: fd.f = nan(fa.f * fb.f); break; case FDIV: fd.f = nan(fa.f / fb.f); break; case FSQRT: fd.f = nan(sqrtf(fa.f)); break;
			case FSGNJ: fd.u = (fa.u & 0x7FFFFFFF) | (fb.u & 0x80000000); break; case FSGNJN: fd.u = (fa.u & 0x7FFFFFFF) | (~fb.u & 0x80000000); break; case FSGNJX: fd.u = fa.u ^ (fb.u & 0x80000000); break;
			case FMIN: if(fa.f != fa.f) fd.f = nan(fb.f); else if(fb.f != fb.f) fd = fa; else if(fa.f == fb.f) fd.u = fa.u | fb.u; else fd.f = fa.f < fb.f ? fa.f : fb.f; break; case FMAX: if(fa.f != fa.f) fd.f = nan(fb.f); else if(fb.f != fb.f) fd = fa; else if(fa.f == fb.f) fd.u = fa.u & fb.u; else fd.f = fa.f > fb.f ? fa.f : fb.f; break;
			case FCVTWS: d = toInt(fa.f, o->rm, true); break; case FCVTWUS: d = toInt(fa.f, o->rm, false); break; case FMVXW: d = fa.u; break; case FCLASS: d = classify(fa); break; case FEQ: d = fa.f == fb.f; break; case FLT: d = fa.f < fb.f; break; case FLE: d = fa.f <= fb.f; break;
			case FCVTSW: fd.f = (float)(int32_t)a; break; case FCVTSWU: fd.f = (float)a; break; case FMVWX: fd.u = a; break;
			case LRW: d = load(a, 4); reserved = a; break; case SCW: if(reserved == a) { store(a, b, 4); d = 0; } else d = 1; reserved = 1; break;
#define AMO(N, E) case N: { const uint32_t v = load(a, 4); store(a, E, 4); d = v; break; }
			AMO(AMOSWAP, b) AMO(AMOADD, v + b) AMO(AMOXOR, v ^ b) AMO(AMOAND, v & b) AMO(AMOOR, v | b) AMO(AMOMIN, (int32_t)v < (int32_t)b ? v : b) AMO(AMOMAX, (int32_t)v > (int32_t)b ? v : b) AMO(AMOMINU, v < b ? v : b) AMO(AMOMAXU, v > b ? v : b)
			default: if(note) note("UNKNOWN INSTRUCTION", pc, *(uint32_t *)(mem + p)); trap(2, 0); next = pc; }
			if(__builtin_expect(trace2 != nullptr, 0) && next != p + o->len) { put(block, p + o->len - block); block = next; }
			pc = next; if(__builtin_expect(stop, 0)) return;
		}
	}
};
