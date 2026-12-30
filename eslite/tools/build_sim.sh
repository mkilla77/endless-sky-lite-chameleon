#!/bin/bash
# Stage 2b: the final PGO build (rv32fc-float-pgo4) plus the --snapshot option, built from the
# same profiles as build/rv32fc-float-sim. Only bench.cpp differs.
cd /work/eslite
python3 -I tools/floatport.py
FROM=rv32fc-float-pgo4; TO=rv32fc-float-sim
rm -rf build/$TO build/pgo-data/$TO; mkdir -p build/pgo-data/$TO
for f in build/pgo-data/$FROM/*.gcda; do b=$(basename "$f"); cp "$f" "build/pgo-data/$TO/${b//$FROM/$TO}"; done
make VARIANT=rv32fc FLOAT=1 OPT="-O2 -flto=auto" TAG=-float-sim PGO=use -j${1:-6} 2>&1 | grep -E "error|built|warning: .*profile" | head -20
riscv-none-elf-size build/$TO/eslite.elf
