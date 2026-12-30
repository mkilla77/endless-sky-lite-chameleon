/* ES-lite port: newlib system calls for running bare-metal rv32 code under
 * qemu-riscv32 (Linux user mode). The xPack libgloss uses the old proxy-kernel
 * numbering (open = 1024, stat = 1038), which Linux rejects with ENOSYS; these
 * replacements use the rv32 Linux calls (openat, statx, llseek) and translate
 * newlib's O_* flags and struct stat. On the FPGA they become FatFs calls.
 * Public domain / CC0. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <time.h>

#undef errno
extern int errno;

#define NR_mkdirat 34
#define NR_unlinkat 35
#define NR_openat 56
#define NR_close 57
#define NR_llseek 62
#define NR_read 63
#define NR_write 64
#define NR_exit_group 94
#define NR_getpid 172
#define NR_getrandom 278
#define NR_statx 291
#define NR_clock_gettime64 403
#define NR_clock_nanosleep_time64 407
#define AT_FDCWD_LINUX (-100)
#define AT_EMPTY_PATH_LINUX 0x1000

#ifdef ES_HW
/* On the core, without anybody below: PortCard.cpp. */
extern volatile uint32_t hwRun;
extern long hwWhence, hwResult;
long hwCall(long n, long a, long b, long c, long d, long e);
#endif

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
#ifdef ES_HW
	if(hwRun == 2)
	{
		hwWhence = hwResult = e;
		return hwCall(n, a, b, c, d, e);
	}
#endif
	register long a0 __asm__("a0") = a;
	register long a1 __asm__("a1") = b;
	register long a2 __asm__("a2") = c;
	register long a3 __asm__("a3") = d;
	register long a4 __asm__("a4") = e;
	register long a5 __asm__("a5") = f;
	register long a7 __asm__("a7") = n;
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7) : "memory");
	return a0;
}

static long check(long r)
{
	if(r < 0 && r > -4096)
	{
		errno = (int)-r;
		return -1;
	}
	return r;
}

int _open(const char *path, int flags, int mode)
{
	int lf = flags & 3;
	if(flags & O_CREAT) lf |= 0100;
	if(flags & O_EXCL) lf |= 0200;
	if(flags & O_TRUNC) lf |= 01000;
	if(flags & O_APPEND) lf |= 02000;
	return (int)check(sys6(NR_openat, AT_FDCWD_LINUX, (long)path, lf, mode, 0, 0));
}

int _close(int fd) { return (int)check(sys6(NR_close, fd, 0, 0, 0, 0, 0)); }
ssize_t _read(int fd, void *buf, size_t n) { return check(sys6(NR_read, fd, (long)buf, (long)n, 0, 0, 0)); }
ssize_t _write(int fd, const void *buf, size_t n) { return check(sys6(NR_write, fd, (long)buf, (long)n, 0, 0, 0)); }

off_t _lseek(int fd, off_t offset, int whence)
{
	int64_t result = 0;
	int64_t off = offset;
	long r = check(sys6(NR_llseek, fd, (long)(off >> 32), (long)(uint32_t)off, (long)&result, whence, 0));
	return r < 0 ? -1 : (off_t)result;
}

/* struct statx, Linux uapi, 256 bytes. */
struct linux_statx {
	uint32_t mask, blksize;
	uint64_t attributes;
	uint32_t nlink, uid, gid;
	uint16_t mode, spare0;
	uint64_t ino, size, blocks, attributes_mask;
	struct { int64_t sec; uint32_t nsec; int32_t reserved; } atime, btime, ctime, mtime;
	uint32_t rdev_major, rdev_minor, dev_major, dev_minor;
	uint64_t spare[14];
};

static int do_statx(int dirfd, const char *path, int flags, struct stat *st)
{
	struct linux_statx sx;
	memset(&sx, 0, sizeof(sx));
	if(check(sys6(NR_statx, dirfd, (long)path, flags, 0x7ff, (long)&sx, 0)) < 0)
		return -1;
	memset(st, 0, sizeof(*st));
	st->st_mode = sx.mode;
	st->st_nlink = sx.nlink;
	st->st_uid = sx.uid;
	st->st_gid = sx.gid;
	st->st_ino = (ino_t)sx.ino;
	st->st_size = (off_t)sx.size;
	st->st_blksize = sx.blksize;
	st->st_blocks = sx.blocks;
	st->st_mtim.tv_sec = sx.mtime.sec;
	st->st_mtim.tv_nsec = sx.mtime.nsec;
	st->st_atim.tv_sec = sx.atime.sec;
	st->st_ctim.tv_sec = sx.ctime.sec;
	return 0;
}

int _fstat(int fd, struct stat *st) { return do_statx(fd, "", AT_EMPTY_PATH_LINUX, st); }
int _stat(const char *path, struct stat *st) { return do_statx(AT_FDCWD_LINUX, path, 0, st); }
int _lstat(const char *path, struct stat *st) { return do_statx(AT_FDCWD_LINUX, path, 0x100, st); }

int _isatty(int fd)
{
	if(fd >= 0 && fd <= 2)
		return 1;
	errno = ENOTTY;
	return 0;
}

int _unlink(const char *path) { return (int)check(sys6(NR_unlinkat, AT_FDCWD_LINUX, (long)path, 0, 0, 0, 0)); }
int mkdir(const char *path, mode_t mode) { return (int)check(sys6(NR_mkdirat, AT_FDCWD_LINUX, (long)path, mode, 0, 0, 0)); }
int _getpid(void) { return (int)sys6(NR_getpid, 0, 0, 0, 0, 0, 0); }
/* One line in the log, without asking for memory: a text and two numbers (hexadecimal). */
void port_say(const char *what, unsigned long a, unsigned long b)
{
	char line[120];
	size_t n = 0;
	while(*what && n < 90)
		line[n++] = *what++;
	const unsigned long v[2] = {a, b};
	for(int i = 0; i < 2; ++i)
	{
		line[n++] = ' ';
		for(int s = 28; s >= 0; s -= 4)
			line[n++] = "0123456789ABCDEF"[v[i] >> s & 15];
	}
	line[n++] = '\n';
	sys6(NR_write, 1, (long)line, (long)n, 0, 0, 0);
}
/* One thread: malloc needs no lock. */
struct _reent;
void __malloc_lock(struct _reent *r) { (void)r; }
void __malloc_unlock(struct _reent *r) { (void)r; }

/* The C library has an _exit of its own, with a call that only QEMU knows. */
void _exit(int code) { for(;;) sys6(NR_exit_group, code, 0, 0, 0, 0, 0); }
/* Instead of the C library's: say where it came from. */
void abort(void)
{
	port_say("ABORT, CALLED FROM", (unsigned long)__builtin_return_address(0), 0);
	_exit(134);
}
int _kill(int pid, int sig) { (void)pid; (void)sig; errno = EINVAL; return -1; }

struct ts64 { int64_t sec; int32_t nsec; int32_t pad; };

int _gettimeofday(struct timeval *tv, void *tz)
{
	(void)tz;
	struct ts64 ts;
	if(check(sys6(NR_clock_gettime64, 0, (long)&ts, 0, 0, 0, 0)) < 0)
		return -1;
	if(tv)
	{
		tv->tv_sec = (time_t)ts.sec;
		tv->tv_usec = ts.nsec / 1000;
	}
	return 0;
}

int clock_gettime(clockid_t clk, struct timespec *tp)
{
	struct ts64 ts;
	if(check(sys6(NR_clock_gettime64, clk, (long)&ts, 0, 0, 0, 0)) < 0)
		return -1;
	tp->tv_sec = (time_t)ts.sec;
	tp->tv_nsec = ts.nsec;
	return 0;
}

clock_t _times(struct tms *buf)
{
	struct ts64 ts;
	sys6(NR_clock_gettime64, 2 /* CLOCK_PROCESS_CPUTIME_ID */, (long)&ts, 0, 0, 0, 0);
	clock_t t = (clock_t)(ts.sec * 100 + ts.nsec / 10000000);
	if(buf)
	{
		buf->tms_utime = t;
		buf->tms_stime = 0;
		buf->tms_cutime = 0;
		buf->tms_cstime = 0;
	}
	return t;
}

int usleep(useconds_t us)
{
	struct ts64 ts = { us / 1000000, (int32_t)(us % 1000000) * 1000, 0 };
	sys6(NR_clock_nanosleep_time64, 1, 0, (long)&ts, 0, 0, 0);
	return 0;
}

unsigned sleep(unsigned s)
{
	struct ts64 ts = { s, 0, 0 };
	sys6(NR_clock_nanosleep_time64, 1, 0, (long)&ts, 0, 0, 0);
	return 0;
}

/* std::random_device. ES seeds its generator from it; the benchmark then
 * overrides the seed, so a fixed pattern keeps runs repeatable. */
int _getentropy(void *buf, size_t len)
{
	unsigned char *b = (unsigned char *)buf;
	for(size_t i = 0; i < len; ++i)
		b[i] = (unsigned char)(i * 151u + 7u);
	return 0;
}

/* Atomic helpers. The rv32imf/rv32imfd multilibs have no A extension, so GCC
 * calls these for read-modify-write atomics. ES-lite has one thread. */
#define ATOMIC_RMW(N, T)                                                                  \
	T __atomic_fetch_add_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = o + v; return o; } \
	T __atomic_fetch_sub_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = o - v; return o; } \
	T __atomic_fetch_and_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = o & v; return o; } \
	T __atomic_fetch_or_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = o | v; return o; } \
	T __atomic_fetch_xor_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = o ^ v; return o; } \
	T __atomic_add_fetch_##N(volatile void *p, T v, int m) { (void)m; return *(volatile T *)p += v; } \
	T __atomic_sub_fetch_##N(volatile void *p, T v, int m) { (void)m; return *(volatile T *)p -= v; } \
	T __atomic_exchange_##N(volatile void *p, T v, int m) { (void)m; T o = *(volatile T *)p; *(volatile T *)p = v; return o; } \
	T __atomic_load_##N(const volatile void *p, int m) { (void)m; return *(const volatile T *)p; } \
	void __atomic_store_##N(volatile void *p, T v, int m) { (void)m; *(volatile T *)p = v; } \
	_Bool __atomic_compare_exchange_##N(volatile void *p, void *e, T d, _Bool w, int s, int f) \
	{ (void)w; (void)s; (void)f; T o = *(volatile T *)p; if(o == *(T *)e) { *(volatile T *)p = d; return 1; } *(T *)e = o; return 0; }

ATOMIC_RMW(1, uint8_t)
ATOMIC_RMW(2, uint16_t)
ATOMIC_RMW(4, uint32_t)
ATOMIC_RMW(8, uint64_t)

/* Heap from the Linux brk call, tracking the highest break (peak heap). */
#define NR_brk 214
size_t port_heap_peak = 0;
uint32_t port_heap_end = 0;
void *_sbrk(ptrdiff_t increment)
{
	static uintptr_t start = 0, end = 0;
	if(!start)
		start = end = (uintptr_t)sys6(NR_brk, 0, 0, 0, 0, 0, 0);
	uintptr_t want = end + increment;
	if((uintptr_t)sys6(NR_brk, (long)want, 0, 0, 0, 0, 0) < want)
	{
		errno = ENOMEM;
		return (void *)-1;
	}
	uintptr_t old = end;
	end = want;
	port_heap_end = end;
	if(end - start > port_heap_peak)
		port_heap_peak = end - start;
	return (void *)old;
}
