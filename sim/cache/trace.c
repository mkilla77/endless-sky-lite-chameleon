/* QEMU plugin: address trace of the measured steps, for cachesim.cpp.
 * Arguments: out=<file>, from=<step>, steps=<n> (counted by marker 10 after marker 4).
 * One 8-byte record per event: word 0 = address, word 1 = kind << 28 | bytes or marker;
 * kind 0 = code block, 1 = load, 2 = store, 3 = marker.
 * Build: gcc -shared -fPIC -O2 -I/opt/qemu/include $(pkg-config --cflags glib-2.0) trace.c -o trace.so */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static FILE *out; static int on, started, from, steps = 10, step = -1;
static void put(uint32_t a, uint32_t k) { uint32_t r[2] = {a, k}; if(on) fwrite(r, 4, 2, out); }
typedef struct { uint32_t addr, bytes; } Span;
static void TbExec(unsigned c, void *u) { const Span *s = u; put(s->addr, s->bytes); }
static void Mem(unsigned c, qemu_plugin_meminfo_t i, uint64_t v, void *u)
{ put((uint32_t)v, (qemu_plugin_mem_is_store(i) ? 2u : 1u) << 28 | 1u << qemu_plugin_mem_size_shift(i)); }
static void Marker(unsigned c, void *u)
{
	unsigned id = (unsigned)(uintptr_t)u;
	if(id == 4) started = 1;
	if(id == 10 && started) { ++step; on = step >= from && step < from + steps; if(step == from + steps) fflush(out); }
	put(0, 3u << 28 | id);
}
static void Trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
	size_t n = qemu_plugin_tb_n_insns(tb); Span *s = malloc(sizeof *s); s->addr = qemu_plugin_tb_vaddr(tb); s->bytes = 0;
	for(size_t i = 0; i < n; ++i)
	{
		struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, i); uint32_t w = 0;
		s->bytes += qemu_plugin_insn_size(in);
		qemu_plugin_register_vcpu_mem_cb(in, Mem, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
		if(qemu_plugin_insn_size(in) == 4 && qemu_plugin_insn_data(in, &w, 4) == 4 && (w & 0xFFFFF) == 0x2013)
			qemu_plugin_register_vcpu_insn_exec_cb(in, Marker, QEMU_PLUGIN_CB_NO_REGS, (void *)(uintptr_t)(w >> 20));
	}
	qemu_plugin_register_vcpu_tb_exec_cb(tb, TbExec, QEMU_PLUGIN_CB_NO_REGS, s);
}
static void End(qemu_plugin_id_t id, void *p) { fclose(out); }
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
	for(int i = 0; i < argc; ++i)
	{
		if(!strncmp(argv[i], "out=", 4)) out = fopen(argv[i] + 4, "wb");
		if(!strncmp(argv[i], "from=", 5)) from = atoi(argv[i] + 5);
		if(!strncmp(argv[i], "steps=", 6)) steps = atoi(argv[i] + 6);
	}
	if(!out) return -1;
	qemu_plugin_register_vcpu_tb_trans_cb(id, Trans); qemu_plugin_register_atexit_cb(id, End, NULL);
	return 0;
}
