#!/bin/bash
# In the container: runs the finished game program once up to the title menu and makes the card's files.   mkgame.sh FOLDER SCRIPT|"" [title]
# As eslite/tools/mkgame.sh, but with the tables of this release.
set -eo pipefail; D=$1; S=$2; O=/out; B=/b; N=$(basename $D); mkdir -p $D $B/snap; A=(); [ -z "$S" ] || A=(--script "$S")
qemu-riscv32 $B/game.elf -r /tmp/es --index $O/index.txt --exclude "$(cat $O/exclude.txt)" --sprites $O/sprites.tsv --raw $B/raw --half-art --masks $O/masks.tsv --art $B/art "${A[@]}" --snapshot $B/snap/$N.snap > $B/snap/$N.txt 2> $B/snap/$N.err \
	|| { echo "the game program stopped while it loaded the data:"; tail -n 5 $B/snap/$N.txt; tail -n 5 $B/snap/$N.err; exit 1; }
grep READY $B/snap/$N.txt; python3 /work/eslite/tools/mkgame.py $B/snap/$N.snap $B/game.elf $D --es /tmp/es --art $B/art/ART.PAK --title "${3:-ENDLESS SKY LITE, HUMAN SPACE}"; rm -f $B/snap/$N.snap
