#!/bin/bash
# Runs one benchmark case under qemu-riscv32 with the insnmark plugin, inside
# the gamecore-stage1 container. The game files are copied into the container
# first (reading thousands of small files through the Windows mount is slow).
# Usage: tools/run.sh <name> <variant> <cache 0|1> [plugin options] -- [bench args]
set -e
name=$1; variant=$2; cache=$3; shift 3
popts=""
while [ $# -gt 0 ] && [ "$1" != "--" ]; do popts="$popts,$1"; shift; done
[ "$1" = "--" ] && shift
RES=/tmp/es
if [ ! -d $RES ]; then
	mkdir -p $RES
	(cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd $RES && tar -xf -)
fi
OUT=/work/eslite/results
mkdir -p $OUT
start=$(date +%s)
qemu-riscv32 -plugin ${PLUGIN:-/work/eslite/tools/insnmark/insnmark.so},out=$OUT/$name.marks,cache=$cache$popts -d plugin \
	/work/eslite/build/$variant/eslite.elf -r $RES --index /work/eslite/build/eslite-index.txt "$@" \
	> $OUT/$name.txt 2> $OUT/$name.err || echo "exit $?" >> $OUT/$name.err
echo "$name: $(( $(date +%s) - start )) s"
