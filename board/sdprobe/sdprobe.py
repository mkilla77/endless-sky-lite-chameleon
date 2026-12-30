"""Asks the card in the Chameleon how it can be brought back, without writing to it (probe.c refuses every write command).
   python sdprobe.py [--sim PORT] [--fat SECTOR] [--lists 0,3,4]     stops the game that runs, loads probe.bin into the memory over USB, runs the lists of steps below. No flash. CC0."""
import os, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.dirname(HERE)); import es
def crc7(b):
    c = 0
    for v in b:
        for i in range(8): x = (c >> 6 ^ v >> 7) & 1; c = (c << 1 & 127) ^ (9 if x else 0); v = v << 1 & 255
    return c << 1 | 1
def sectors(c): return (((c[7] & 63) << 16 | c[8] << 8 | c[9]) + 1) << 10 if c[0] >> 6 else (((c[6] & 3) << 10 | c[7] << 2 | c[8] >> 6) + 1) << (((c[9] & 3) << 1 | c[10] >> 7) + 2 + (c[5] & 15) - 9)
S = lambda div, on: (0, 0, div | on << 8)                                # the line: divider, card selected
FF = lambda n: (1, 0, n); WAIT = lambda us: (4, 0, us); READY = lambda arg: (5, 0, arg); BLOCK = lambda at: (6, 0, at)
C = lambda n, arg=0, more=0: (2, n | more << 8, arg); REG = lambda n: (3, n, 0)
HCS = 1 << 30; SLOW = 124
def first(div=SLOW, clocks=12): return [S(div, 0), FF(clocks), S(div, 1), FF(2)]
END = [C(12), FF(530)]                                                    # what start() does for a card that was reading
def zero(div=SLOW): return [S(div, 0), FF(1), S(div, 1), C(0)]
def rest(arg=HCS): return [C(59, 1), READY(arg), C(58, 0, 4), REG(9), REG(10)]
def lists(start): # start: first sector of the file system
    look = [S(1, 1), FF(2), C(13, 0, 1), C(58, 0, 4), REG(9), S(1, 0), FF(1)]
    game = first() + END + zero() + [C(8, 0x1AA, 4)]
    return [("0 as the game left it, only asked", look),
        ("1 as the game starts it, card taken for an old one", game + rest(0)),
        ("2 the same again", game + rest(0)),
        ("3 as the game starts it, card taken for a big one", game + rest()),
        ("4 blocks after it", [S(SLOW, 1), BLOCK(0), BLOCK(start), S(1, 1), BLOCK(start), S(1, 0), FF(1)]),
        ("5 without the stop command before", first() + zero() + [C(8, 0x1AA, 4), C(8, 0x1AA, 4)] + rest()),
        ("6 CMD8 three times", game + [C(8, 0x1AA, 4), C(8, 0x1AA, 4)] + rest()),
        ("7 CMD0 three times, a pause before CMD8", first() + zero() + zero() + zero() + [WAIT(100000), FF(10), C(8, 0x1AA, 4)] + rest()),
        ("8 card left alone for 1 s, 1000 clocks, then as 5", [S(SLOW, 0), WAIT(1000000), FF(125)] + zero() + [C(8, 0x1AA, 4)] + rest()),
        ("9 at 200 kHz", first(248) + zero(248) + [C(8, 0x1AA, 4)] + rest()),
        ("10 as the game starts it, at the end", game + rest()),
        ("11 blocks after it", [S(SLOW, 1), BLOCK(0), BLOCK(start), S(1, 1), BLOCK(start), BLOCK(start + 1), S(1, 0), FF(1)])]
class Probe(es.Board):
    def go(self):
        image = open(os.path.join(HERE, "probe.bin"), "rb").read(); image += bytes(-len(image) % 4); self.stop(); self.write(es.KIT, image); back = self.read(es.KIT, len(image))
        if back != image: raise es.Refused("the probe did not arrive correctly in memory")
        self.write(0xFF44, struct.pack("<2I", es.KIT, 0)); self.write(0xFF40, b"ESGO"); t = time.time()
        while self.page()[1] != 0x3154494B:
            if time.time() - t > 60: raise es.Refused("the probe does not start")
            time.sleep(0.02)
    def steps(self, l):
        self.write(0x100000, b"".join(struct.pack("<2I", w | k << 8, v & 0xFFFFFFFF) for w, k, v in l)); r = self.call(30, 0x100000, len(l), 0x110000, limit=60)
        if r[0] != len(l): raise es.Refused("%d of %d steps done" % (r[0], len(l)))
        return [es.words(self.read(0x110000 + 32 * i, 32)) for i in range(len(l))]
def show(l, a):
    for (w, k, v), o in zip(l, a):
        if w in (0, 4): continue
        ans = "%02x after %d" % (o[0] & 255, o[0] >> 16) if o[0] != 255 else "NO ANSWER"
        if w == 1: t = "%d x FF: line %02x, all together %02x" % (v, o[0], o[2]) if o[2] != 255 else None
        elif w == 2: t = "CMD%d %08x: %s%s" % (k & 63, v, ans, "  then %0*x" % (2 * (k >> 8), o[2]) if k >> 8 else "")
        elif w == 5: t = "ACMD41 %08x: %s, %d times, %.1f ms" % (v, ans, o[2], o[1] / 1e3)
        elif w == 3:
            d = struct.pack("<4I", *o[3:7]); t = "CMD%d: %s, " % (k, ans) + ("no data (%x)" % o[2] if o[2] & 0x700 not in (0, 0x300) else "%s, checksums %s %s" % (d.hex(), "BAD" if o[2] else "right", "right" if crc7(d[:15]) == d[15] else "BAD") + (", version %d, %d sectors" % ((d[0] >> 6) + 1, sectors(d)) if k == 9 else ", " + repr(d[1:8])))
        elif w == 6: t = "block %d: %s, " % (v, ans) + ("no data (%x)" % o[2] if o[2] & 0x700 not in (0, 0x300) else "%s, checksum %s, %.1f ms" % (struct.pack("<5I", *o[3:8]).hex(), "BAD" if o[2] else "right", o[1] / 1e3))
        if t: print("   ", t)
if __name__ == "__main__":
    a = sys.argv[1:]; sim = int(a[a.index("--sim") + 1]) if "--sim" in a else 0
    with (es.sim(sim) if sim else es.usb()) as ch:
        b = Probe(ch, bool(sim)); i = b.check(); print("core", i["build"], "program %08x" % b.page()[1], flush=True); at = int(a[a.index("--fat") + 1]) if "--fat" in a else 8192
        b.go(); print("the probe runs; the file system starts at sector", at, flush=True)
        only = a[a.index("--lists") + 1].split(",") if "--lists" in a else None
        for name, l in [x for x in lists(at) if not only or x[0].split()[0] in only]: print(name, flush=True); show(l, b.steps(l)); sys.stdout.flush()
