#!/bin/bash
# Work container: build in a copy inside the container, because reading headers through the Windows mount is slow.
#   fastbuild.sh native|rv32fc... [make variables...]      e.g.  fastbuild.sh native        fastbuild.sh rv32fc FLOAT=1 TAG=-game
# The copy is /b/eslite; only changed files are copied, so later builds are incremental. Result: /b/eslite/build/<variant><tag>/eslite.elf
set -e
V=$1; shift; mkdir -p /b/eslite; cd /work/eslite
for d in src port bench game tools Makefile gen; do [ -e $d ] && (tar -cf - --exclude='*.o' $d | tar -C /b/eslite -xf - --keep-newer-files 2>/dev/null || true); done
cd /b/eslite; r=0; time make VARIANT=$V "$@" -j${J:-4} > /b/make-$V.log 2>&1 || r=1
grep -E "error|undefined|built|Error|warning: unused" /b/make-$V.log | head -${LINES_MAX:-40}
exit $r
