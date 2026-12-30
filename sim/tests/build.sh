#!/bin/bash
# Build the test programs for the simulated CPU into sim/build (inside gamecore-stage2).
set -e
cd /work/sim/tests
CC="riscv-none-elf-gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 /work/eslite/port/src/syscalls.c"
$CC fpu.c -DN=${FPU_N:-3000} -o ../build/fpu.elf
[ -f timing.c ] && $CC timing.c -o ../build/timing.elf
true
