#!/bin/bash
# In a container of the image gamecore-stage1, this repository at /work: builds exactly the program of the release -> eslite/build/final/game.elf
# (stored training data and the stored order of the functions; the same as tools/gamerepair.sh). J=<jobs>
set -e; N=-n1; W=/work/eslite; V=rv32fc; X=/b/order$N; D=/b/eslite/build/$V$N; WANT=992d2489ad7f460e1ef69620b9b86e7478265778fde379e823d1022885799c2a; export J=${J:-$(nproc)}
[ -f $W/tools/order$N.txt ] || { echo "put the repository at /work: docker run --rm -v \"\${PWD}:/work\" gamecore-stage1 bash /work/eslite/release/build.sh"; exit 1; }
mkdir -p $W/build/pgo-data $W/build/final $X; tar -C $W/build/pgo-data -xzf $W/release/profiles$N.tar.gz
cd $W; bash tools/gamebuild.sh use $N; bash /work/sim/cache/syms.sh $D/game.elf > $X/syms
python3 tools/orderld.py make tools/order$N.txt $X/syms $D/game.map > $D/order.ld
riscv-none-elf-g++ -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -Wl,--gc-sections -Wl,--section-ordering-file=$D/order.ld -Wl,-Map,$D/game.map $D/ltrans/*.o $D/gen/float/port/src/softfloat_fast.o $D/soft/*.o -o $D/game.elf -lm
cp $D/game.elf $W/build/final/game.elf; HAVE=$(sha256sum < $D/game.elf | cut -d' ' -f1); echo "eslite/build/final/game.elf  $HAVE"
[ $HAVE = $WANT ] && echo "This is exactly the program of the release." || echo "Not the program of the release ($WANT): the sources or the tools are different."
