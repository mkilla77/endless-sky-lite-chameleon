#!/bin/bash
# Final build in two halves, so that the order of the functions can be chosen (Stage 2):
#   relayout.sh compile <build> <from build> [extra compiler options]   code generation with the profiles
#                       of another build (only what changed since the last time); keeps the link-time objects in build/<build>/ltrans
#   relayout.sh link <build> [order file]      links them, the functions in the order file first
# Runs inside the container. J=<jobs>.
cd /work/eslite; B=$2; D=build/$B
case $1 in
compile)
	FROM=$3; shift 3; P=build/pgo-data/$B; mkdir -p $P $D
	for f in build/pgo-data/$FROM/*.gcda; do cp -p "$f" "$P/$(basename "$f" | sed "s/#$FROM#/#$B#/")"; done
	python3 -I tools/floatport.py                    # the build compiles the generated copies in gen/float
	rm -f $D/eslite.elf
	LTO_KEEP=$PWD/$D/ltrans make VARIANT=rv32fc FLOAT=1 OPT="-O2 -flto=${J:-8} $XOPT $*" TAG=${B#rv32fc} PGO=use \
		LINK="-ffunction-sections -fdata-sections -B$PWD/tools/ltokeep/" -j${J:-8} > $D/build.log 2>&1
	grep -E " error|built" $D/build.log | head -5; rm -f $D/eslite.elf; ls $D/ltrans | wc -l ;;
link)
	(echo ".text : {"; [ -z "$3" ] || sed 's/.*/ *(.text.hot.& .text.&)/' "$3"; echo " *(.text.hot .text.hot.*)"; echo "}") > $D/order.ld
	S="-Wl,--section-ordering-file=$D/order.ld"
	riscv-none-elf-g++ -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -Wl,--gc-sections $S -Wl,-Map,$D/eslite.map \
		$D/ltrans/*.o $D/gen/float/port/src/softfloat_fast.o -o $D/eslite.elf -lm && ls -l $D/eslite.elf | awk '{print $5, $9}' ;;
esac
