#!/bin/bash
# CoreMark on a simulated CPU, timed with marks: coremark.sh <cpu> [bench options]
cd /work/sim/coremark; N=$1; shift; IT=${IT:-20}
cp -r simple /tmp/cmport
python3 -I - <<'PY'
p = '/tmp/cmport/core_portme.c'; s = open(p).read()
s = s.replace('GETMYTIME(&start_time_val);', 'GETMYTIME(&start_time_val); __asm__ volatile("slti x0, x0, 20" ::: "memory");')
s = s.replace('GETMYTIME(&stop_time_val);', '__asm__ volatile("slti x0, x0, 21" ::: "memory"); GETMYTIME(&stop_time_val);')
open(p, 'w').write(s)
PY
riscv-none-elf-gcc -march=${ARCH:-rv32imafc_zicsr_zaamo_zalrsc} -mabi=ilp32f -O3 -funroll-loops -finline-functions -falign-functions=16 -falign-jumps=4 -falign-loops=4 \
	-DITERATIONS=$IT -DPERFORMANCE_RUN=1 '-DFLAGS_STR="-O3"' -I/tmp/cmport -I. core_*.c /tmp/cmport/core_portme.c /work/eslite/port/src/syscalls.c -o /tmp/cm.elf || exit 1
../build/tb_$N /tmp/cm.elf marks=/tmp/cm.marks out=/tmp/cm.out "$@" > /tmp/cm.log
grep -iE "crc|correct|error" /tmp/cm.out | head -8
awk -v it=$IT '$2==20{c=$8;n=$3} $2==21{printf "CoreMark/MHz %.3f, CPI %.3f\n", it*1e6/($8-c), ($8-c)/($3-n)}' /tmp/cm.marks
