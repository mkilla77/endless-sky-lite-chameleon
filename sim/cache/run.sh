#!/bin/bash
# Address traces of 10 steps from five scenes and the cache what-ifs on them. FW=<build>
cd /work/sim/cache; FW=${FW:-rv32fc-float-pgo6}; T=/tmp/tr; mkdir -p $T
[ trace.so -nt trace.c ] || gcc -shared -fPIC -O2 -I/opt/qemu/include $(pkg-config --cflags glib-2.0) trace.c -o trace.so
g++ -O2 -std=c++20 cachesim.cpp -o /tmp/cachesim
F10="--scenario fight --ships 10 --record"; SOL="--system Sol --ship-cap 24 --record"
while read -r p from args; do
	(../build/qemu-riscv32-vex -plugin $PWD/trace.so,out=$T/$p.$FW,from=2,steps=10 -d plugin /work/eslite/build/$FW/eslite.elf -r /tmp/es \
		--index /work/eslite/build/eslite-index.txt $args --steps 13 --warmup $from > /dev/null 2>&1; /tmp/cachesim $T/$p.$FW 10 > $T/$p.$FW.txt) &
done <<< "vol 100 $F10
f10 360 $F10
sol 1050 $SOL
f20s7 200 --scenario fight --ships 20 --seed 7 --record
alioth 600 --system Alioth --seed 5 --record"
wait; cat $T/{vol,f10,sol}.$FW.txt
