#!/bin/bash
# Work container: mkimage.sh OUT.img [options of mkfat.py]: a card with the kit, the sounds and the very small game
set -e; H=$(cd "$(dirname "$0")"; pwd); O=$1; shift; D=$(mktemp -d); python3 $H/../../board/mkcard.py $D --only "" > /dev/null; python3 $H/minigame.py $D/ESLITE/F10A.GAM; python3 $H/../../soft/test/mkfat.py $O $D "$@"; rm -r $D
