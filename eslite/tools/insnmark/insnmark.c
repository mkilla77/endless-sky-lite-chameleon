/* insnmark: QEMU TCG plugin for the ES-lite Stage 1 benchmark.
 *
 * Counts executed instructions, loads and stores, and simulates a small
 * instruction cache and a write-through, no-write-allocate data cache (the
 * VexRiscv cache policy). Every time the guest executes a marker instruction,
 * "slti x0, x0, ID" (a RISC-V HINT: it does nothing on real hardware), the
 * running totals are written to the output file as one line:
 *   M <id> <insns> <loads> <stores> <icache misses> <dcache load misses>
 * The benchmark puts markers around each phase of each game step, so the
 * differences between lines give the cost of each phase of each step.
 *
 * Arguments (all optional):
 *   out=<file>           output file (default: stderr)
 *   cache=0|1            simulate caches (default 1; 0 is several times faster)
 *   icache=<bytes>,iline=<bytes>,iways=<n>   default 8192, 32, 1
 *   dcache=<bytes>,dline=<bytes>,dways=<n>   default 8192, 32, 1
 *   profile=<file>       also count, between markers 4 and 9 (the measured steps),
 *                        instructions and I-cache misses per translation block and
 *                        stores and D-cache load misses per instruction, and write
 *                        "<address> <instructions> <icache misses> <dcache load misses> <stores>"
 *                        lines to <file> (the misses only with cache=1)
 *
 * Build: gcc -shared -fPIC -O2 -I/opt/qemu/include $(pkg-config --cflags glib-2.0) insnmark.c -o insnmark.so
 * Public domain / CC0.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

typedef struct {
	unsigned sets, ways, lineShift;
	uint64_t *tags;     /* sets * ways, tag+1 (0 = empty) */
	uint64_t *stamps;   /* LRU stamps */
	uint64_t clock;
	uint64_t misses;
} Cache;

static struct qemu_plugin_scoreboard *board;
static qemu_plugin_u64 insnCount;
static uint64_t loads, stores;
static int simulate = 1;
static Cache icache, dcache;
static FILE *out;
static FILE *profileOut;
static int profiling;

/* Counts per code address (open addressing): instructions and I-cache misses
   under a block's start address, stores and D-cache load misses under the
   address of the instruction. */
typedef struct { uint64_t vaddr, insns, imiss, dmiss, stores; } ProfileEntry;
static ProfileEntry *profile;
static size_t profileSize = 1 << 21;

static ProfileEntry *ProfileFind(uint64_t vaddr)
{
	size_t i = (size_t)((vaddr >> 1) * 0x9E3779B97F4A7C15ull) & (profileSize - 1);
	while(profile[i].vaddr && profile[i].vaddr != vaddr)
		i = (i + 1) & (profileSize - 1);
	profile[i].vaddr = vaddr;
	return &profile[i];
}

static unsigned Log2(unsigned v)
{
	unsigned r = 0;
	while((1u << r) < v)
		++r;
	return r;
}

static void CacheInit(Cache *c, unsigned bytes, unsigned line, unsigned ways)
{
	c->lineShift = Log2(line);
	c->ways = ways;
	c->sets = bytes / line / ways;
	c->tags = calloc((size_t)c->sets * ways, sizeof(uint64_t));
	c->stamps = calloc((size_t)c->sets * ways, sizeof(uint64_t));
	c->clock = 0;
	c->misses = 0;
}

/* Returns 1 on a hit. On a miss, fills the line if fill is set. */
static int CacheAccess(Cache *c, uint64_t addr, int fill)
{
	uint64_t line = addr >> c->lineShift;
	unsigned set = (unsigned)(line % c->sets);
	uint64_t tag = line / c->sets + 1;
	uint64_t *tags = c->tags + (size_t)set * c->ways;
	uint64_t *stamps = c->stamps + (size_t)set * c->ways;
	++c->clock;
	unsigned victim = 0;
	for(unsigned w = 0; w < c->ways; ++w)
	{
		if(tags[w] == tag)
		{
			stamps[w] = c->clock;
			return 1;
		}
		if(stamps[w] < stamps[victim])
			victim = w;
	}
	++c->misses;
	if(fill)
	{
		tags[victim] = tag;
		stamps[victim] = c->clock;
	}
	return 0;
}

typedef struct {
	uint64_t vaddr;
	uint64_t bytes;
	uint64_t insns;
} TbSpan;

static void TbExec(unsigned int vcpu, void *udata)
{
	(void)vcpu;
	const TbSpan *span = udata;
	ProfileEntry *entry = profiling ? ProfileFind(span->vaddr) : NULL;
	if(entry)
		entry->insns += span->insns;
	if(!simulate)
		return;
	uint64_t first = span->vaddr >> icache.lineShift;
	uint64_t last = (span->vaddr + span->bytes - 1) >> icache.lineShift;
	for(uint64_t line = first; line <= last; ++line)
		if(!CacheAccess(&icache, line << icache.lineShift, 1) && entry)
			++entry->imiss;
}

static void MemAccess(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t vaddr, void *udata)
{
	(void)vcpu;
	uint64_t pc = (uint64_t)(uintptr_t)udata;
	if(qemu_plugin_mem_is_store(info))
	{
		++stores;
		if(profiling)
			++ProfileFind(pc)->stores;
		/* Write-through, no write-allocate: a store never fills a line. */
		if(simulate)
			CacheAccess(&dcache, vaddr, 0) ? (void)0 : (void)--dcache.misses;
	}
	else
	{
		++loads;
		if(simulate && !CacheAccess(&dcache, vaddr, 1) && profiling)
			++ProfileFind(pc)->dmiss;
	}
}

static void Marker(unsigned int vcpu, void *udata)
{
	unsigned id = (unsigned)(uintptr_t)udata;
	if(profileOut && id == 4)
		profiling = 1;
	else if(id == 9)
		profiling = 0;
	fprintf(out, "M %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
		(unsigned)(uintptr_t)udata, qemu_plugin_u64_get(insnCount, vcpu), loads, stores,
		icache.misses, dcache.misses);
}

static void TbTrans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
	(void)id;
	size_t n = qemu_plugin_tb_n_insns(tb);
	uint64_t bytes = 0;
	for(size_t i = 0; i < n; ++i)
	{
		struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
		bytes += qemu_plugin_insn_size(insn);
		qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(insn, QEMU_PLUGIN_INLINE_ADD_U64, insnCount, 1);
		qemu_plugin_register_vcpu_mem_cb(insn, MemAccess, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW,
			(void *)(uintptr_t)qemu_plugin_insn_vaddr(insn));
		uint32_t word = 0;
		if(qemu_plugin_insn_size(insn) == 4 && qemu_plugin_insn_data(insn, &word, 4) == 4
				&& (word & 0x000FFFFFu) == 0x00002013u)
			qemu_plugin_register_vcpu_insn_exec_cb(insn, Marker, QEMU_PLUGIN_CB_NO_REGS,
				(void *)(uintptr_t)(word >> 20));
	}
	if(simulate || profileOut)
	{
		TbSpan *span = malloc(sizeof(*span));
		span->vaddr = qemu_plugin_tb_vaddr(tb);
		span->bytes = bytes;
		span->insns = n;
		qemu_plugin_register_vcpu_tb_exec_cb(tb, TbExec, QEMU_PLUGIN_CB_NO_REGS, span);
	}
}

static void AtExit(qemu_plugin_id_t id, void *p)
{
	(void)id;
	(void)p;
	fprintf(out, "T %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
		qemu_plugin_u64_sum(insnCount), loads, stores, icache.misses, dcache.misses);
	fflush(out);
	if(out != stderr)
		fclose(out);
	if(profileOut)
	{
		for(size_t i = 0; i < profileSize; ++i)
			if(profile[i].vaddr)
				fprintf(profileOut, "%" PRIx64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", profile[i].vaddr,
					profile[i].insns, profile[i].imiss, profile[i].dmiss, profile[i].stores);
		fclose(profileOut);
	}
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
	(void)info;
	unsigned isize = 8192, iline = 32, iways = 1, dsize = 8192, dline = 32, dways = 1;
	out = stderr;
	for(int i = 0; i < argc; ++i)
	{
		char *eq = strchr(argv[i], '=');
		if(!eq)
			continue;
		*eq = 0;
		const char *key = argv[i], *value = eq + 1;
		if(!strcmp(key, "out"))
			out = fopen(value, "w");
		else if(!strcmp(key, "profile"))
		{
			profileOut = fopen(value, "w");
			profile = calloc(profileSize, sizeof(ProfileEntry));
		}
		else if(!strcmp(key, "cache"))
			simulate = atoi(value);
		else if(!strcmp(key, "icache"))
			isize = (unsigned)atoi(value);
		else if(!strcmp(key, "iline"))
			iline = (unsigned)atoi(value);
		else if(!strcmp(key, "iways"))
			iways = (unsigned)atoi(value);
		else if(!strcmp(key, "dcache"))
			dsize = (unsigned)atoi(value);
		else if(!strcmp(key, "dline"))
			dline = (unsigned)atoi(value);
		else if(!strcmp(key, "dways"))
			dways = (unsigned)atoi(value);
	}
	if(!out)
		return -1;
	CacheInit(&icache, isize, iline, iways);
	CacheInit(&dcache, dsize, dline, dways);
	fprintf(out, "# insnmark cache=%d icache=%u/%u/%u dcache=%u/%u/%u (bytes/line/ways)\n",
		simulate, isize, iline, iways, dsize, dline, dways);
	board = qemu_plugin_scoreboard_new(sizeof(uint64_t));
	insnCount = qemu_plugin_scoreboard_u64(board);
	qemu_plugin_register_vcpu_tb_trans_cb(id, TbTrans);
	qemu_plugin_register_atexit_cb(id, AtExit, NULL);
	return 0;
}
