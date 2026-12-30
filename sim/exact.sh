#!/bin/bash
# Do the savings change the game? Builds the old sources (sim/ref-src) and the current ones the
# same way, without fused multiply-adds, link-time or profile-guided optimisation, so that only
# the source can make a difference, and compares a hash of the whole game state, the random
# numbers and the drawing commands after every step.
#   exact.sh build [old] [new]     about 2 minutes each on 4 cores
#   exact.sh run                   every scenario below: the old code, the new code, and the new
#                                  code with --check (it runs the old searches next to the new
#                                  ones and stops at the first difference)
mkdir -p /work/sim/build /tmp/x
OPT="-O2 -ffp-contract=off -include /work/sim/tests/effectorder.h"
build() {
	mkdir -p /tmp/$1; cp -r $2/src $2/bench $2/port $2/Makefile $2/tools /tmp/$1/; cd /tmp/$1
	# The old code sent a ring of undefined radius as a whole-screen command that draws nothing.
	[ $1 = old ] && sed -i 's/if(!colour || rout <= 0.)/if(!colour || !(rout > 0.))/' port/src/PortRender.cpp
	python3 -I tools/floatport.py && make VARIANT=rv32fc FLOAT=1 OPT="$OPT" TAG=-x -k -j${J:-4} 2>&1 | grep -E "error|Error|built" | head -20
	cp build/rv32fc-x/eslite.elf /work/sim/build/exact-$1.elf && echo "$1 built"
}
case $1 in
build)
	shift; for w in ${@:-old new}; do
		if [ $w = old ]; then build old /work/sim/ref-src > /tmp/x/b_old 2>&1 & else build new /work/eslite > /tmp/x/b_new 2>&1 & fi
	done; wait; cat /tmp/x/b_* ;;
run)
	[ -d /tmp/es ] || { mkdir -p /tmp/es; (cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -); }
	while read -r name args; do
		for w in old new check; do
			while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-8}" ]; do wait -n; done
			c=; e=$w; [ $w = check ] && { c=--check; e=new; }
			(qemu-riscv32 /work/sim/build/exact-$e.elf -r /tmp/es --index /work/eslite/build/eslite-index.txt $args --record --hash $c > /tmp/x/$name.$w 2> /tmp/x/$name.$w.err; echo $? > /tmp/x/$name.$w.rc) &
		done
	done <<< "${LIST:-f10 --scenario fight --ships 10 --steps 600 --warmup 60
f10s2 --scenario fight --ships 10 --steps 600 --warmup 60 --seed 2
f10s3 --scenario fight --ships 10 --steps 600 --warmup 60 --seed 3
f30 --scenario fight --ships 30 --steps 300 --warmup 60
f30s4 --scenario fight --ships 30 --steps 300 --warmup 60 --seed 4
sol --system Sol --steps 1800 --warmup 600 --ship-cap 24
vega --system Vega --steps 1200 --warmup 200 --seed 9
idle --steps 300 --warmup 60}"
	wait
	first() {	# the first step whose hash number $3 differs between $1 and $2
		diff <(awk -v c=$3 '/^H /{print $2, $c}' $1) <(awk -v c=$3 '/^H /{print $2, $c}' $2) | awk '/^[<>]/{print $2; exit}'
	}
	for o in /tmp/x/*.old; do
		n=$(basename $o .old); f=/tmp/x/$n.new; k=/tmp/x/$n.check
		line="$n: $(grep -c '^H ' $o)/$(grep -c '^H ' $f)/$(grep -c '^H ' $k) steps, exit $(cat $o.rc)/$(cat $f.rc)/$(cat $k.rc)"
		for c in 3 4; do
			[ $c = 3 ] && w=state || w=drawing
			for g in $f $k; do
				d=$(first $o $g $c); [ -z "$d" ] && line="$line; $w equal" || line="$line; $w DIFFERENT from step $d"
			done
		done
		echo "$line; $(grep CHECK $k)"
	done ;;
esac
