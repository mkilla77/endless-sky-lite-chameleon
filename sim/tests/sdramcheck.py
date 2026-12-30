#!/usr/bin/env python3
"""Check an SDRAM trace of the test bench (trace=FILE) against the chip's rules, written
independently of tb.cpp. Usage: sdramcheck.py <trace> <SDRAM MHz>
The rules are for one 16-bit chip with 4 banks, CAS latency 2 and auto-precharge."""
import math, sys
mhz = float(sys.argv[2]); T = lambda ns: math.ceil(ns * mhz / 1000 - 1e-6)
RCD, RP, WR, RC, CL = T(20), T(20), T(15), T(63), 2
acts, refreshes, bad = [], [], {}
def fail(rule, line):
    bad.setdefault(rule, []).append(line.strip())
lastAct = -99; ready = [0] * 4; actOf = [-99] * 4
busEnd = 0; busWrite = False; cmds = {}; end = 0; portWords = {}
for line in open(sys.argv[1]):
    f = line.split()
    if f[0] == "R":
        t = int(f[1])
        if t < busEnd or any(t < r for r in ready): fail("refresh with a busy bank", line)
        refreshes.append(t); ready = [t + RC] * 4; end = t + RC
        continue
    t, port, bank, wr, first, words, arrive = map(int, f[1:])
    if t < arrive: fail("served before it arrived", line)
    if t < ready[bank]: fail("bank not precharged", line)
    if t - actOf[bank] < RC: fail("tRC", line)
    column = first if wr else first - CL       # the clock of the first READ or WRITE command
    if column - t < RCD: fail("tRCD", line)
    if first < busEnd: fail("two bursts on the data bus", line)
    if wr and not busWrite and first < busEnd + 1: fail("no turnaround from read to write", line)
    for c in (t, column):                      # one command per clock on the command bus
        if c in cmds: fail("two commands in one clock", line)
        cmds[c] = 1
    busEnd, busWrite = first + words, bool(wr)
    # Precharge: tWR after the last word written; a read may precharge with its last word at the earliest
    ready[bank] = busEnd + (WR if wr else 0) + RP; actOf[bank] = t; end = busEnd
    portWords[port] = portWords.get(port, 0) + words
    acts.append(t)
gaps = [b - a for a, b in zip(refreshes, refreshes[1:])]
print(f"{len(acts)} accesses, {len(refreshes)} refreshes in {end} clocks, mean gap {sum(gaps) / max(1, len(gaps)) / mhz:.2f} us, longest {max(gaps, default=0) / mhz:.2f} us")
print("words per port (0 scan-out, 1 instruction, 2 data, 3 store, 4 blitter):", dict(sorted(portWords.items())), f"= {100 * sum(portWords.values()) / end:.1f} % of the peak")
for rule, lines in bad.items(): print(f"BROKEN: {rule}: {len(lines)} times, first: {lines[0]}")
print("all rules kept" if not bad else "RULES BROKEN")
