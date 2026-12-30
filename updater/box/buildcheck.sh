#!/bin/bash
# In the container: builds native/check.cpp with the sources of our program -> /out/escheck, and the picture converter and the emulator.
#   buildcheck.sh JOBS      /work: the project (read only), /upd: updater (read only), /out: where the programs go
set -e; J=${1:-8}; mkdir -p /b/eslite; cd /work/eslite
tar -cf - --exclude='*.o' src port Makefile | tar -C /b/eslite -xf -; mkdir -p /b/eslite/updcheck; cp /upd/native/check.cpp /b/eslite/updcheck/
(g++ -O2 -std=c++20 -Wno-misleading-indentation -o /b/mkart /work/eslite/tools/art/mkart.cpp -lz -lpthread && cp /b/mkart /out/mkart.new) & A=$!
(cd /work/board/emu && g++ -O2 -std=c++20 emu.cpp -o /b/emu && cp /b/emu /out/emu.new) & B=$!
cd /b/eslite; make VARIANT=native OPT=-O1 MAIN=updcheck/check.cpp -j$J > /b/make.log 2>&1 || { grep -E "error|undefined|Error" /b/make.log | head -20; exit 1; }
wait $A; wait $B
strip -o /out/escheck.new build/native/eslite.elf; for p in escheck mkart emu; do mv /out/$p.new /out/$p; done; ls -l /out
