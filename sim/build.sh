#!/bin/bash
# Build the simulation of one generated CPU: sim/build/tb_<name>. Runs inside gamecore-stage2.
# Usage: sim/build.sh <name>      (cpu/gen/<name>.v)
# With a snapshot present (scenarios.sh snap) it is compiled twice, the second time with a
# profile of a short game run, which makes the simulation faster.
set -e
N=$1; cd /work/sim; mkdir -p build /tmp/b_$N; B=/tmp/b_$N
riscv-none-elf-gcc -march=rv32if_zicsr -mabi=ilp32f -nostdlib -Wl,-Ttext=0 -Wl,--no-warn-rwx-segments stub.S -o $B/stub.elf
riscv-none-elf-objcopy -O binary $B/stub.elf $B/stub.bin
python3 -I - $B <<'PY'
import sys
d = open(sys.argv[1] + '/stub.bin', 'rb').read()
open(sys.argv[1] + '/stub.h', 'w').write('static const unsigned char stub_bin[] = {' + ','.join(map(str, d)) + '}; static const unsigned stub_bin_len = %d;\n' % len(d))
PY
# Only the retire signals need to be visible; the other public marks would slow the model down.
sed -E '/lastStage(Instruction|Pc|IsFiring) /! s#/\* *verilator public *\*/##' ../cpu/gen/$N.v > $B/$N.v
make_tb() {
	rm -rf $B/obj
	verilator --cc --exe --build -j ${J:-4} -O3 --x-assign fast --x-initial fast --noassert -Wno-fatal -Wno-lint -Wno-style \
		--prefix Vcpu --top-module $N --Mdir $B/obj -CFLAGS "-O3 -march=native -std=gnu++20 -DCPU_MODULE=$N -include Vcpu_$N.h -I$B $1" \
		-LDFLAGS "$1" $B/$N.v /work/sim/tb.cpp -o tb_$N > $B/log 2>&1 || { grep -E "rror" $B/log | head -20; exit 1; }
}
if [ -f snap/f10a.snap ]; then
	make_tb "-fprofile-generate -fprofile-update=single -fprofile-dir=$B/prof"
	$B/obj/tb_$N snap/f10a.snap blit=f10 steps=8 out=/dev/null > $B/train.log
	make_tb "-fprofile-use -fprofile-dir=$B/prof -Wno-missing-profile -fprofile-correction"
else
	make_tb ""
fi
cp $B/obj/tb_$N build/
echo "built sim/build/tb_$N"
