#!/bin/bash
# In the work container: gfx/sim/frames.sh <build> [options of tb] : all 28 frames, one line per set, details in /tmp/gfx/r_<build>_<set>.txt
b=$1; shift; cd /work/eslite/results
# CPU traffic in MB/s for each set: data, code with read-ahead, stores (sim/results/p90_*; the map has no run of its own and takes fight 10's)
rate() { case $1 in f30) echo dmb=25.9 imb=14.3 smb=11.5 ;; sol) echo dmb=26.3 imb=28.3 smb=12.2 ;; *) echo dmb=23.7 imb=23.0 smb=14.0 ;; esac; }
for d in f10 f30 sol map; do timeout 1500 /tmp/gfx/$b/tb render_$d $(rate $d) "$@" > /tmp/gfx/r_${b}_$d.txt & done; wait
for d in f10 f30 sol map; do awk -v d=$d '/^frame/{n++; for(i=1;i<=NF;++i){if($i=="ms,"){m=$(i-1); s+=m; if(m>x)x=m} if($i=="different")p+=$(i-1); if($i=="D"){D+=$(i+1); f+=$(i+4)} if($i=="I")I+=$(i+1); if($i=="store")S+=$(i+1)}} /passed|FAILED/{r=$1} /while drawing/{c=$(NF-1)} /ran dry: YES/{r=r " DRY"} /HANG/{r=r " HANG"}
 END{printf "%s %d frames: mean %6.2f max %6.2f ms, %d different pixels, D %.1f (first %.1f) I %.1f store %.1f clocks, CPU %.1f MB/s, %s\n", d, n, s/n, x, p, D/n, f/n, I/n, S/n, c, r}' /tmp/gfx/r_${b}_$d.txt; done
