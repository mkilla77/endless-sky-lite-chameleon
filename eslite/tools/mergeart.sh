#!/bin/bash
# Work container: /b/art = the pictures (assets/art) and the sounds (assets/sound, tools/mksound.py) in one ART.PAK with one table.
set -e; W=/work/eslite; mkdir -p /b/art; N=$(($(stat -c %s $W/assets/art/ART.PAK) / 512))
cat $W/assets/art/ART.PAK $W/assets/sound/sound.bin > /b/art/ART.new
(cat $W/assets/art/art.tsv; awk -F'\t' -v n=$N '{split($2, a, " "); print $1 "\t" a[1], a[2], a[3], a[4] + n, a[5]}' $W/assets/sound/sound.tsv) > /b/art/art.new
mv /b/art/ART.new /b/art/ART.PAK; mv /b/art/art.new /b/art/art.tsv; ls -l /b/art | awk '{print $5, $9}'
