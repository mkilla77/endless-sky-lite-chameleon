#!/bin/bash
# The conversion, one step per call, inside the updater's own container (image gamecore-stage1).
#   /work: the project (read only)   /upd: this updater (read only)   /rel: the Endless Sky release (read only)   /out: the work folder of this release
# In the container: /tmp/es is the release's copy (the game keeps the names /tmp/es/... in its memory, so this path must stay), /b holds everything else.
# Needs from the PC side: /out/images.tsv (sizes), /out/jpg (JPG files as PNG), /out/exclude.txt (folders of data left out, with commas)
set -eo pipefail; STEP=$1; shift || true; B=/b; O=/out; P=/upd/bin; J=${J:-8}; mkdir -p $B
case $STEP in
copy)       # the release into the container: many small files, so several folders at a time
	rm -rf /tmp/es; mkdir -p /tmp/es; cd /rel; cp copyright credits.txt license.txt /tmp/es/
	(ls -d data sounds shaders 2>/dev/null; ls -d images/* ) | xargs -d '\n' -P $J -I{} bash -c 'mkdir -p "/tmp/es/$(dirname "$1")"; tar --exclude="*.jpg" --exclude="*.JPG" --exclude="*.jpeg" -cf - "$1" | tar -C /tmp/es -xf -' _ {}
	chmod -R u+w /tmp/es; cp /work/eslite/build/final/game.elf $B/game.elf
	# The screens, the rules of the game and the key settings belong to the program, not to the content: they always come from the version our program was made from.
	rm -rf /tmp/es/data/_ui /tmp/es/data/gamerules.txt; cp -r /work/upstream/endless-sky/data/_ui /work/upstream/endless-sky/data/gamerules.txt /tmp/es/data/; cp /work/upstream/endless-sky/keys.txt /tmp/es/
	# the names of all files, also of the JPG files that were not copied
	((cd /tmp/es; ls | grep -E '^(copyright|credits.txt|keys.txt|license.txt)$'; find data -type f); (cd /rel; find images sounds shaders -type f)) | LC_ALL=C sort > $O/index.txt; wc -l < $O/index.txt ;;
fonts)      # the game measures its letters from the pixels
	mkdir -p $B/raw; cd /tmp/es; python3 -I /work/eslite/tools/png_to_raw.py /tmp/es $B/raw images/font/ubuntu14r.png images/font/ubuntu18r.png ;;
check)      # the sprite table; every warning about all data, then about the part we use
	$P/escheck -r /tmp/es --index $O/index.txt --manifest $O/images.tsv --raw $B/raw --no-diet --write-sprites $O/sprites.tsv --log $O/all.log > $O/check-all.txt 2> $B/check-all.err & A=$!
	$P/escheck -r /tmp/es --index $O/index.txt --manifest $O/images.tsv --raw $B/raw --no-diet --exclude "$(cat $O/exclude.txt)" --log $O/used.log > $O/check-used.txt 2> $B/check-used.err & C=$!
	r=0; wait $A || r=1; wait $C || r=1; cat $O/check-all.txt $O/check-used.txt; exit $r ;;
pictures)   # ART.PAK without sounds
	mkdir -p $B/pic; $P/mkart /tmp/es/images,$O/jpg $O/sprites-new.tsv $B/pic threads=$J 2> $B/pic.err || { grep -vE "is not in the sprite table" $B/pic.err | head -20 >&2; exit 1; }; cat $B/pic.err >&2 ;;
outlines)   # collision outlines of ships and asteroids from the real pixels (MALLOC_PERTURB_: pixels that no file sets are 0, not chance)
	rm -rf $B/rawall; mkdir -p $B/rawart; cp -r $B/raw $B/rawall; $P/mkart /tmp/es/images,$O/jpg $O/sprites-new.tsv $B/rawart threads=$J raw=$B/rawall prefix=ship/,asteroid/ 2> $B/raw.err || { grep -vE "is not in the sprite table" $B/raw.err | head -20 >&2; exit 1; }
	MALLOC_PERTURB_=255 $P/escheck -r /tmp/es --index $O/index.txt --manifest $O/images.tsv --sprites $O/sprites.tsv --no-diet --raw $B/rawall --write-masks $O/masks.tsv 2> $B/masks.err | tail -1; rm -rf $B/rawall $B/rawart; wc -l < $O/masks.tsv ;;
sounds)
	mkdir -p $B/snd; python3 -I /work/eslite/tools/mksound.py /tmp/es/sounds $B/snd ;;
merge)      # pictures and sounds in one file with one table
	mkdir -p $B/art; python3 -I /upd/box/merge.py $B/pic $B/snd /work/eslite/assets/art $O/kept.txt $B/art; cp $B/art/art.tsv $O/art.tsv; rm -rf $B/pic $B/snd ;;
game)       # the finished game memory and the card's files -> /out/card
	/upd/box/mkgame.sh $B/card/play ""; rm -rf $O/card; mkdir -p $O/card; cp -r $B/card/play/. $O/card/ ;;
*) echo "unknown step $STEP" >&2; exit 2 ;;
esac
