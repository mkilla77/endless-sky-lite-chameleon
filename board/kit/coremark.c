/* CoreMark (EEMBC, sim/coremark, unchanged) as a function for the test kit: coremark(rounds, result): result[0] = clocks, result[1] = 0 when all checksums
 * are the known ones. The port: the CPU's clock counter instead of a clock, and a "printf" that only listens for the benchmark's verdict. CC0. */
#include "coremark.h"
#include <stdarg.h>
#define CLOCK (*(volatile ee_u32 *)CLOCKREG)
volatile ee_s32 seed1_volatile = 0, seed2_volatile = 0, seed3_volatile = 0x66, seed4_volatile = 0, seed5_volatile = 0;
ee_u32 default_num_contexts = 1;
static ee_u32 t0, t1, errors, known;
void start_time(void) { t0 = CLOCK; }
void stop_time(void) { t1 = CLOCK; }
CORE_TICKS get_time(void) { return t1 - t0; }
secs_ret time_in_secs(CORE_TICKS ticks) { (void)ticks; return 10; } /* the PC tool works out the score from the clocks */
void portable_init(core_portable *p, int *argc, char *argv[]) { (void)argc; (void)argv; p->portable_id = 1; }
void portable_fini(core_portable *p) { p->portable_id = 0; }
static int has(const char *s, const char *what) { for(; *s; ++s) { const char *a = s, *b = what; while(*b && *a == *b) ++a, ++b; if(!*b) return 1; } return 0; }
int ee_printf(const char *fmt, ...) { if(has(fmt, "ERROR") || has(fmt, "Errors detected") || has(fmt, "Cannot validate")) ++errors; if(has(fmt, "2K performance run")) known = 1; return 0; }
int main(int, char **);
__attribute__((section(".init"))) ee_u32 coremark(ee_u32 rounds, volatile ee_u32 *result) {
	seed4_volatile = (ee_s32)rounds; errors = known = 0; main(0, 0); result[0] = t1 - t0; result[1] = known ? errors : 99; return result[1];
}
