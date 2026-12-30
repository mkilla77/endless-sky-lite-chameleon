#!/bin/bash
# The joint simulation (work container): chip/sim/build.sh [name] [verilator options]   -> /work/chip/sim/build/<name>
# Faster: PROF="-fprofile-generate=/tmp/prof" build.sh, run a part, then PROF="-fprofile-use=/tmp/prof -fprofile-partial-training -Wno-missing-profile" build.sh
set -eu; cd "$(dirname "$0")"; N=${1:-tb}; shift || true; D=$PWD; B=/tmp/chip_$N; mkdir -p "$B/rtl" build
riscv-none-elf-gcc -march=rv32if_zicsr -mabi=ilp32f -nostdlib -Wl,-Ttext=0 -Wl,--no-warn-rwx-segments stub.S -o "$B/stub.elf"; riscv-none-elf-objcopy -O binary "$B/stub.elf" "$B/stub.bin"
riscv-none-elf-gcc -march=rv32if_zicsr -mabi=ilp32f -nostdlib -Wl,-Ttext=0 -Wl,--no-warn-rwx-segments resume.S -o "$B/resume.elf"; riscv-none-elf-objcopy -O binary "$B/resume.elf" "$B/resume.bin"
python3 -I - "$B" <<'PY'
import sys
with open(sys.argv[1] + '/stub.h', 'w') as o:
    for n in ('stub', 'resume'):
        d = open(sys.argv[1] + '/' + n + '.bin', 'rb').read()
        o.write('static const unsigned char ' + n + '_bin[] = {' + ','.join(map(str, d)) + '}; static const unsigned ' + n + '_bin_len = %d;\n' % len(d))
PY
# signals the bench looks at (marked in copies, so that the sources stay clean)
sed -E '/lastStage(Instruction|Pc|IsFiring) /! s#/\* *verilator public *\*/##; s#/\* *verilator public *\*/#/* verilator public_flat_rd */#' ../../cpu/gen/VxP.v > "$B/rtl/VxP.v"
cp ../rtl/*.sv ../../gfx/rtl/*.sv "$B/rtl/"
cat > "$B/rtl/public.vlt" <<'VLT'
`verilator_config
public_flat_rd -module "chip" -var "dc_*"
public_flat_rd -module "chip" -var "dr_*"
public_flat_rd -module "chip" -var "ic_*"
public_flat_rd -module "chip" -var "ir_v"
public_flat_rd -module "chip" -var "io_*"
public_flat_rd -module "chip" -var "bbusy"
public_flat_rw -module "io" -var "pics"
public_flat_rw -module "io" -var "usec"
public_flat_rd -module "chip" -var "flip"
public_flat_rd -module "chip" -var "cl"
public_flat_rd -module "gfx_top" -var "ack"
public_flat_rd -module "gfx_top" -var "bl"
VLT
verilator --cc --exe --build -j 4 -O3 --x-assign fast --x-initial fast --noassert -DSIM -Wno-fatal -Wno-lint -Wno-style --prefix Vchip --top-module chip -GBOOT=0 -GINIT=100 '-GROM="/work/chip/rom/rom.hex"' "$@" --Mdir "$B/obj" \
	-CFLAGS "-O3 -march=native -std=gnu++20 ${PROF:-} -I$B -I$D/../../eslite/port/include" "$B"/rtl/public.vlt "$B"/rtl/*.v "$B"/rtl/*.sv "$D/tb.cpp" "$D/../../eslite/port/src/BlitRef.cpp" ${PROF:+-LDFLAGS "$PROF"} -o "$N" > "$B/log" 2>&1 || { grep -E "rror" "$B/log" | head -20; exit 1; }
cp "$B/obj/$N" build/; ls -la "build/$N"
