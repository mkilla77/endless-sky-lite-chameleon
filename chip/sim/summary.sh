#!/bin/bash
# Results of the joint simulation: chip/sim/summary.sh <tag> ...
cd "$(dirname "$0")"
for t in "$@"; do for f in results/${t}_*.log; do echo "== $(basename $f .log): $(grep -h RESULT $f)"; grep -hE "^(CACHE|MEMORY|PICTURES|TIME)| ns: " $f | head -${LINES_MAX:-8}; done; done
SNAP=$PWD/snap RES=$PWD/results python3 -I ../../sim/report.py "$@"
