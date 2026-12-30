#!/bin/bash
# Generate CPU Verilog into cpu/gen (runs inside gamecore-stage2).
# Usage: gen.sh vex   "name=A icache=16 ..., name=B ..."      (options: EsVex.scala)
#        gen.sh vexii <name> <VexiiRiscv options...>
set -e
OUT=/work/cpu/gen; mkdir -p $OUT
case $1 in
vex)
	mkdir -p /opt/VexRiscv/src/main/scala/vexriscv/eslite
	cp /work/cpu/EsVex.scala /opt/VexRiscv/src/main/scala/vexriscv/eslite/
	cp /work/cpu/patched/{FpuCore,Interface}.scala /opt/VexRiscv/src/main/scala/vexriscv/ip/fpu/   # shorter FPU waits, off by default
	cp /work/cpu/patched/DataCache.scala /opt/VexRiscv/src/main/scala/vexriscv/ip/                 # early restart of refills, off by default
	cd /opt/VexRiscv
	LIST=$(echo "$2" | tr '\n' ' ' | sed "s#name=#out=$OUT name=#g")
	sbt -batch "runMain vexriscv.eslite.EsVex $LIST" ;;
vexii)
	NAME=$2; shift 2
	cd /opt/VexiiRiscv && rm -f VexiiRiscv.v*
	echo "$NAME: $*" >> $OUT/vexii-options.txt
	sbt -batch "runMain vexiiriscv.Generate $*"
	# One module name per configuration
	sed "s/\bmodule VexiiRiscv\b/module $NAME/; s/VexiiRiscv\.v_toplevel/$NAME.v_toplevel/g" VexiiRiscv.v > $OUT/$NAME.v
	for f in VexiiRiscv.v_*.bin; do [ -e "$f" ] && cp "$f" "$OUT/$NAME${f#VexiiRiscv}"; done; true ;;
esac
