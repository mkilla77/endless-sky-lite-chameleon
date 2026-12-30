import sys, os, math
sys.path.insert(0, 'tools')
import analyze
R = 'results'
def vec(name):
    marks = analyze.read_marks(os.path.join(R, name + '.marks'))
    return marks
# reuse analyze's own grouping by monkeypatching summary
got = {}
def cap(label, vectors, *a, **k):
    got[label.strip()] = [sum(v[i] for v in vectors) / max(1, len(vectors)) for i in range(5)]
analyze.summary = cap
import io, contextlib
def load(name):
    got.clear()
    with contextlib.redirect_stdout(io.StringIO()):
        analyze.analyze(R, name)
    return dict(got)
G = 'g_rv32fc-float-pgo4_rec_'
print('mean per step / draw: insns loads stores imiss dmiss')
data = {}
for s in ('f10', 'sol_cap24', 'sol', 'idle'):
    d = load(G + s); keys = list(d)
    st = d[[k for k in keys if 'both' in k][0]]; dr = d[[k for k in keys if k.startswith('draw')][0]]
    data[s] = (st, dr); print('%-10s step %s | draw %s' % (s, [round(x / 1e3, 1) for x in st], [round(x / 1e3, 1) for x in dr]))
def cyc(v, cpi, ref, sto): return cpi * v[0] + ref * (v[3] + v[4]) + sto * v[2]
print('\nclock (MHz) needed: f10 25 fps / f10 30 fps / Sol cap24 30 fps / Sol no cap 30 fps')
for cpi, ref, sto in ((1.6, 25, 2), (1.6, 45, 2), (1.6, 60, 2), (1.6, 60, 4), (1.6, 80, 4), (1.6, 80, 8), (1.6, 100, 8)):
    out = []
    for s, fps in (('f10', 25), ('f10', 30), ('sol_cap24', 30), ('sol', 30)):
        st, dr = data[s]; out.append((60 * cyc(st, cpi, ref, sto) + fps * cyc(dr, cpi, ref, sto)) / 1e6)
    print('  CPI %.1f refill %3d store %d: ' % (cpi, ref, sto) + '  '.join('%5.0f' % x for x in out))
def sd(f):
    c = lambda ns: math.ceil(ns * f / 1000 - 1e-9)
    return dict(rcd=c(20), rp=c(20), wr=c(15), rc=c(63))
def busy(f, n, write, interleave):
    t = sd(f)
    if interleave: return n + 1
    return max(t['rc'], t['rcd'] + n + t['rp'] + (t['wr'] if write else 0))
blit = {'f10': (666e3, 61e3, 14.7e3, 5062), 'sol_cap24': (635e3, 50e3, 21.5e3, 4620)}
print('\nSDRAM clocks per 33.3 ms frame at 30 fps, share of the time available')
for s in ('f10', 'sol_cap24'):
    st, dr = data[s]; miss = 2 * (st[3] + st[4]) + dr[3] + dr[4]; sto = 2 * st[2] + dr[2]
    w, r, lines, cmd = blit[s]
    print('%s: misses %.1fk, stores %.1fk per frame; CPU data %.1f MB/s, blitter %.1f, scan-out 57.6' % (s, miss / 1e3, sto / 1e3,
        (miss * 32 + sto * 4) * 30 / 1e6, (2 * (w + r) + lines * 32 + cmd * 4) * 30 / 1e6))
    for f in (100, 114, 133):
        avail = f * 1e6 / 30
        for lab, il, wc in (('simple controller, every store its own access', 0, 1), ('banks interleaved, every store alone (8 clk)', 1, 1), ('banks interleaved, stores merged 4:1', 1, 4)):
            cpur = miss * busy(f, 16, 0, il)
            cpuw = (sto / wc) * (busy(f, 2, 1, 0) if wc == 1 else busy(f, 2 * wc, 1, 1))
            bl = (w / 32) * busy(f, 32, 1, il) + (r / 32) * busy(f, 32, 0, il) + lines * busy(f, 16, 0, il) + cmd * 2 * 1.2
            so = 2 * 480e3 / 64 * busy(f, 64, 0, il)
            rf = 64e-3 and 4096 / 64e-3 / 30 * sd(f)['rc']
            tot = cpur + cpuw + bl + so + rf
            print('  %d MHz %-46s CPU rd %3.0f%% wr %3.0f%% blit %3.0f%% scan %3.0f%% = %3.0f%%' % (f, lab, 100 * cpur / avail, 100 * cpuw / avail, 100 * bl / avail, 100 * so / avail, 100 * tot / avail))
