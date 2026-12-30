#!/bin/bash
# Clocks per operation on a simulated CPU: timing.sh <cpu> [bench options]
cd /work/sim/tests; N=$1; shift
riscv-none-elf-gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O1 /work/eslite/port/src/syscalls.c timing.c -o /tmp/timing.elf || exit 1
../build/tb_$N /tmp/timing.elf marks=/tmp/timing.marks "$@" | grep -E "CACHE|STORES|SDRAM" 
python3 -I - <<'PY'
names = {20: 'nop', 21: 'add, dependent', 22: 'mul, dependent', 23: 'divu', 24: 'lw, pointer chase (hit)', 25: 'lw (hit)', 26: 'fadd.s, dependent', 27: 'fadd.s, same result register',
 28: 'fmul.s, dependent', 29: 'fmadd.s, dependent', 30: 'fdiv.s', 31: 'fsqrt.s', 32: 'flw + fadd.s using it', 33: 'flt.s', 34: 'flt.s + branch on it',
 35: 'fcvt.s.w', 36: 'fcvt.w.s', 37: 'jump', 38: 'taken branch', 39: 'sw, same word', 40: 'fadd.s, independent', 41: 'fmul.s, independent', 42: 'fmadd.s, independent', 43: 'flw, independent', 44: 'fsw', 45: 'fmv.x.w',
 50: 'lw, missing every line', 51: 'sw, consecutive words', 52: 'sw, 64 bytes apart'}
last = None
for line in open('/tmp/timing.marks'):
    f = line.split(); i = int(f[1]); c = int(f[7])
    if i == 99 and last:
        n = {50: 8192, 51: 16384, 52: 4096, 40: 25600, 41: 25600, 42: 25600, 43: 25600}.get(last[0], 3200)
        print('%-28s %6.2f' % (names[last[0]], (c - last[1]) / n))
    last = (i, c) if i != 99 else None
PY
