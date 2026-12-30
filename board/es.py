#!/usr/bin/env python3
"""PC tool for the ES-lite core on the Chameleon V2 (Stage 3). It talks to the core over USB: memory only, never the flash.

  es.py [--sim PORT] <command> [options]
    status              is our core running? boot program, build number, memory check, clock position
    watch               for starting and testing cores: says every second in words whether a core runs, loads or stands still, and shows the important
                        lines of the game. It only reads. The questions also keep the USB connection awake: without them a start from the
                        Chameleon's menu can wait for ever (2026-12-29). It stays away while flash.py works. Ctrl+C ends it
    kit                 stop what runs and start the test kit (board/kit); the other commands do this when needed
    memtest [MB]        write and compare the memory with six patterns (default: all 32 MB)
    window [--to N]     find the range in which the SDRAM chip's clock may lie, step by step; stops at the first errors in each direction
    clock N             leave the SDRAM chip's clock N steps from its usual place (-12 to 12), until power off
    soak MINUTES        memory test again and again while the blitter and the scan-out run
    frames              the stored game pictures drawn by the real blitter, compared by checksum
    coremark            the CPU benchmark
    scene NAME [--check]   the real game from a prepared memory image (board/scenes): f10a, sola or idle; --check: compares every picture (slow)
    shot FILE.bmp       a picture of the screen memory (about 30 seconds)
    card [FOLDER]       the SD card: kind, speed, time to spare, files; FOLDER: every file of it (board/card) must be on the card, compared by checksum
    menu [N]            the kit's menu on the screen (it also runs without a PC); N: runs one point: 1-3 game scenes from the card, 4 speed, 5 sound, 6 memory, 7 card
    input [SECONDS]     shows what the joysticks, keyboards, mouse and buttons do
    sound               tones on the left and right, all 16 channels together (listen)
    log [MINUTES]       what the playable game (step 3d) has written since it started; MINUTES: go on reading that long, then a summary: pictures per
                        second, steps that were left out, faults. Only reads, the game goes on. Ctrl+C ends it early
    stop                stop the program; the boot program comes back (and does not read the card this time)

--sim PORT talks to the simulated board (chip/sim/board.sh) instead of the real one.

Safety: before anything is written, the tool must have seen our core's own answer twice with a running clock (read-only addresses that only our core
answers). The C64 core and every other core are left alone. Only the harmless USB commands exist here (chamhid.py refuses the rest).
"""
import argparse, json, os, re, struct, sys, time, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); CHAMHID = HERE
MASK = 0xFFFFFFFF; SCREENS = (0x1D90000, 0x1E7A600); LOGS = 0x1D70000; ID = 0x40000000; KIT = 0x1000; HWMAGIC = 0x45534C31; MAGIC = 0x314C5345
LOG = None

def say(*x):
    s = " ".join(str(i) for i in x); print(s, flush=True)
    if LOG: LOG.write(time.strftime("%H:%M:%S ") + s + "\n"); LOG.flush()

class Refused(Exception): pass

def usb(): # the real board: chamhid.py, with its lease, so that no other session talks to the board at the same time
    sys.path.insert(0, CHAMHID); import chamhid
    return chamhid.Chameleon()

def sim(port): # the same class, frames over TCP instead of HID: everything above the USB driver is tested
    sys.path.insert(0, CHAMHID); import chamhid, collections, socket
    class Sim(chamhid.Chameleon):
        def __init__(self): self.s = socket.create_connection(("127.0.0.1", port)); self.discarded = collections.deque(maxlen=100); self.opened = 0; self.h = None
        def close(self): self.s.close()
        def flush(self): pass
        def send(self, frame, timeout_ms=1000): self.s.sendall(bytes(frame).ljust(34, b"\0"))
        def get(self, n):
            b = b""
            while len(b) < n:
                k = self.s.recv(min(1 << 20, n - len(b)))
                if not k: raise chamhid.ChameleonGone("the simulated board has ended")
                b += k
            return b
        def recv(self, timeout_ms=1000): return self.get(34)
        def drain(self, timeout_ms=5): return []
        def poke(self, a, data): self.send(b"\xE0\0" + struct.pack("<2I", a, len(data))); self.s.sendall(data); self.get(34)  # simulation only
        def peek(self, a, n): self.send(b"\xE1\0" + struct.pack("<2I", a, n)); return self.get(n)                              # simulation only
        def state(self): self.send(b"\xE2"); return struct.unpack_from("<7i", self.get(34), 2)
    return Sim()

def mix(v): # checksum over 32-bit words, as kit.c does it
    h = 0x811C9DC5
    for w in v: h = (h ^ w) * 0x01000193 & MASK
    return h
def words(b): return struct.unpack("<%dI" % (len(b) // 4), b)

class Board:
    def __init__(self, ch, simulated):
        self.ch, self.simulated, self.ours, self.n = ch, simulated, False, None
    # ---- who is there. Reads only.
    def identity(self): return dict(zip(("magic", "build", "us", "state"), words(self.ch.read(ID, 16))))
    def check(self):
        a = self.identity(); time.sleep(0.02); b = self.identity(); time.sleep(0.02); c = self.identity()
        if not a["magic"] == b["magic"] == c["magic"] == HWMAGIC: raise Refused("this is not the ES-lite core (answer %08x). Nothing was written." % a["magic"])
        if not (a["us"] != b["us"] and b["us"] != c["us"]): raise Refused("the core's clock stands still. Nothing was written.")
        if not a["build"] == b["build"] == c["build"]: raise Refused("the core's answers change (%08x, %08x). Nothing was written." % (a["build"], b["build"]))
        self.ours = True; return c
    def read(self, a, n, progress=None): return self.ch.read(a, n, progress)
    def write(self, a, data, progress=None):
        if not self.ours: raise Refused("not checked yet that this is our core")
        if a + len(data) > 0x2000000: raise Refused("address outside the memory")
        self.ch.write(a, data, progress)
    def big(self, a, data): # a large block: the simulated serial line would take hours
        if self.simulated: self.check() if not self.ours else None; self.ch.poke(a, data)
        else: self.write(a, data)
    def stop(self): # a write to an address with bit 31 set stops our CPU until the next command; the boot program then starts again. On the C64 core this would be a reset, so check first
        self.check(); ch = self.ch; self.write(0xFF4C, b"STAY") # else the boot program would start ESLITE.BIN from the card again
        ch.begin(); ch.xfer(0x92, 0, b"\0\0\0\x80"); ch.xfer(0x93, 1, b"\0"); ch.xfer(0x9F)
        t = time.time()
        while time.time() - t < 120:
            p = self.page()
            if p[1] == 0x544F4F42 and p[0] == MAGIC:
                time.sleep(0.05); q = self.page()
                if q[3] != p[3]:
                    if self.identity()["state"] >> 9 & 1: say("WARNING: the blitter still draws (a broken list?). If it does not end, press the right button on the Chameleon (reset).")
                    return q
            time.sleep(0.05)
        raise Refused("the boot program does not come back. Press the right button on the Chameleon (reset).")
    def page(self): return words(self.read(0xFF00, 32))
    # ---- the kit
    def start(self, force=False):
        image = open(os.path.join(HERE, "kit", "kit.bin"), "rb").read(); image += bytes(-len(image) % 4); self.check()
        if not force and self.page()[1] == 0x3154494B:
            a = self.page()[3]; time.sleep(0.05)
            if self.page()[3] != a and self.read(KIT, 64) == image[:64]: self.kit = image; return
        p = self.stop()
        if p[4]: say("WARNING: the boot program found %d wrong words in the test picture, the first at %07x: %08x instead of %08x" % tuple(p[4:8]))
        k = 0 if not self.simulated else len(image) - 2048 & ~3 # the simulated line is slow: only the last part goes the real way
        if k: self.ch.poke(KIT, image[:k])
        self.write(KIT + k, image[k:]); back = image[:k] + self.read(KIT + k, len(image) - k)
        if back != image: raise Refused("the kit did not arrive correctly in memory (%d wrong bytes)" % sum(x != y for x, y in zip(back, image)))
        self.kit = image; self.write(0xFF44, struct.pack("<2I", KIT, 0)); self.write(0xFF40, b"ESGO"); t = time.time()
        while self.page()[1] != 0x3154494B:
            if time.time() - t > 60: raise Refused("the kit does not start")
            time.sleep(0.02)
    def post(self, cmd, *args): # the number goes last: it tells the kit that the rest is there
        # the kit ignores a number it has just answered, so go on from its last one (numbers from the clock gave two runs in one second the same number)
        if self.n is None: self.n = words(self.read(0xFE40, 4))[0]
        self.n = (self.n + 1) & 0x7FFFFFFF or 1; self.write(0xFE04, struct.pack("<%dI" % (len(args) + 1), cmd, *[a & MASK for a in args])); self.write(0xFE00, struct.pack("<I", self.n)); self.t = time.time()
    def done(self): a = words(self.read(0xFE40, 64)); return a[1:] if a[0] == self.n else None
    def call(self, cmd, *args, limit=60, tick=None):
        self.post(cmd, *args); wait = 0.002
        while True:
            r = self.done()
            if r:
                if r[13]: raise Refused("the kit does not know this command: %d %s" % (cmd, args))
                return r
            if tick: tick()
            if time.time() - self.t > (limit * 400 if self.simulated else limit): raise Refused("no answer from the kit after %d seconds (command %d)" % (time.time() - self.t, cmd))
            time.sleep(wait); wait = min(wait * 1.5, 0.25)

def ms(clocks): return clocks / 1e5  # at 100 MHz

# ---------------------------------------------------------------- commands
def status(b, a):
    i = b.check(); s = i["state"]; p = b.page(); pos = (s & 255) - (256 if s & 128 else 0)
    say("ES-lite core, build %08x, running for %.1f s" % (i["build"], i["us"] / 1e6))
    say("SDRAM ready: %s; scan-out: %s; SDRAM clock: %+d steps; boot ROM %s" % ("yes" if s >> 11 & 1 else "NO", "RAN DRY" if s >> 12 & 1 else "never dry", pos, "on" if s >> 10 & 1 else "off"))
    if p[1] not in (0x544F4F42, 0x3154494B, 0x454D4147) and words(b.read(GAMELOG, 4))[0] == 0x31474F4C: # the playable game uses this page for other things
        n = words(b.read(GAMELOG, 8))[1]; k = min(n, 400); at = (n - k) % RING; new = b""
        while k: o = at & ~3; m = min(k, RING - at); new += b.read(GAMELOG + 16 + o, (at + m - o + 3) & ~3)[at - o:at - o + m]; k -= m; at = 0
        say("program: the playable game, started from the card; the last line of its log (es.py log shows all):"); say("  " + ([""] + new.decode("latin-1").strip().splitlines())[-1]); return True if not b.simulated else (say("simulation: %.1f ms, pictures %d, SDRAM errors %d, LED %d, clock %d" % (b.ch.state()[0] / 1e3, *b.ch.state()[1:5])), True)[1]
    what = {0x544F4F42: "the boot program waits for the PC", 0x3154494B: "the test kit runs", 0x454D4147: "the game runs"}.get(p[1], "unknown: still loading from the card (about 8 seconds), or crashed"); time.sleep(0.05); say("program: %s; its counter %s" % (what, "runs" if b.page()[3] != p[3] else "stands still"))
    card = words(b.read(0xFF20, 4))[0]; say("program from the SD card at the start: %s" % BOOT.get(card, "no answer yet, or its place in memory is in use (%08x)" % card))
    if p[1] == 0x544F4F42: say("test picture in memory: %s" % ("correct" if not p[4] else "%d WRONG words, the first at %07x: %08x instead of %08x" % tuple(p[4:8])))
    if b.simulated: say("simulation: %.1f ms, pictures %d, SDRAM errors %d, LED %d, clock %d" % (b.ch.state()[0] / 1e3, *b.ch.state()[1:5]))
    return not p[1] == 0x544F4F42 or not p[4]

BOOT = {0: "no error (if the PC or the left button did not want the board for itself, the program came from the card)", 1: "no card", 2: "the card does not take 3.3 V", 3: "the card does not get ready", 4: "the card refuses a command", 5: "read error", 6: "no FAT32 file system", 7: "ESLITE.BIN is not on the card",
    8: "ESLITE.BIN is not a program of this core", 9: "read error or file cut short", 10: "ESLITE.BIN has a wrong checksum"}
NAMES = ("address", "address inverted", "neighbours", "all lines", "one line", "noise")
def memtest(b, a):
    b.start(); top = 0x10000 + int(a.mb * 1048576) if a.mb < 32 else 0x2000000; bad = 0
    # the kit's own 64 KB are tested from the outside: written and read by the PC
    for k, name in enumerate(NAMES):
        w = b.call(4, 0x10000, top, k, 0x5A17 * k); r = b.call(5, 0x10000, top, k, 0x5A17 * k); size = (top - 0x10000) / 1e6; bad += r[0]
        say("%-17s %5.1f MB: write %5.0f MB/s, read %5.0f MB/s, %s" % (name, size, size / ms(w[12]) * 1e3, size / ms(r[12]) * 1e3, "no error" if not r[0] else "%d ERRORS, first at %07x: %08x instead of %08x, wrong lines %08x" % r[:5]))
    low = os.urandom(0x2000 if not b.simulated else 0x400); b.write(0xC000, low); e = b.read(0xC000, len(low)) != low; bad += e; say("over USB, %d bytes behind the test program: %s" % (len(low), "WRONG" if e else "no error"))
    say("MEMORY TEST %s" % ("passed" if not bad else "FAILED")); return not bad

def window(b, a):
    b.start(); home = b.call(6, 0)[0]; assert home == 0; size = (4 << 20) if not b.simulated else (16 << 10); lim = {}; rounds = 4; failed = False
    for d in (1, -1):
        for n in range(1, a.to + 1):
            r = b.call(7, d * n, 0x400000, 0x400000 + size, rounds, limit=120); ok = not r[0]; say("%+3d steps (%+.2f ns): %s" % (d * n, d * n * 0.3125, "no error" if ok else "%d errors, wrong lines %08x" % r[:2])); lim[d] = n - 1 if not ok else n; failed |= not ok
            if r[3] & 255: raise Refused("the clock did not come back to the middle")
            code = len(b.kit.rstrip(b"\0")) # behind it lie the kit's variables, which may change
            if b.read(KIT, code) != b.kit[:code]: say("the test damaged the kit in memory: starting it again"); b.start(force=True)
            if not ok: break
    say("without errors from %d to +%d steps: %.2f ns earlier, %.2f ns later" % (-lim[-1], lim[1], lim[-1] * 0.3125, lim[1] * 0.3125)); good = min(lim.values()) >= 2
    r = b.call(5, 0x400000, 0x400004, 3, 0); r = b.call(4, 0x100000, 0x100000 + size, 5, 1); r = b.call(5, 0x100000, 0x100000 + size, 5, 1); good &= not r[0]
    # 24 steps are a whole period, so somewhere within 12 steps the memory must fail. If it never does, the clock did not move (2026-12-23: the core eslite_a1 moves the CPU clock)
    if not failed: say("NOT MEASURED: no position fails%s" % (". That is impossible within a whole period: this core does not move the SDRAM chip's clock" if a.to >= 12 else "; use --to 12")); return False
    say("WINDOW %s (needed: 2 steps on each side)" % ("wide enough" if good else "TOO NARROW")); return good

def clock(b, a):
    if b.check()["build"] == 0x26122302: say("this core (eslite_a2) moves the clock but does not count the steps: start the core again to be sure of the middle. Nothing was moved"); return False
    b.start(); r = b.call(6, a.steps); p = r[0] - (1 << 32 if r[0] >> 31 else 0); say("the SDRAM chip's clock is now at %+d steps" % p); return p == a.steps

def soak(b, a):
    b.start(); art = frames_file(); lst = load_set(b, art, "f10")[0]; end = time.time() + a.minutes * 60; total = bad = 0; size = (8 << 20) if not b.simulated else (32 << 10); t0 = time.time(); shown = 0
    while time.time() < end:
        r = b.call(11, 6, 0x100000, 0x100000 + size, lst, total * 77 + 1, limit=120); bad += r[0]; total += r[5]
        if r[0] or time.time() - shown > 60: shown = time.time(); say("%5.1f minutes: %d rounds of %.1f MB, %s" % ((shown - t0) / 60, total, size / 1e6, "no error" if not bad else "%d ERRORS, last at %07x: %08x instead of %08x" % (bad, *r[1:4])))
    dry = b.identity()["state"] >> 12 & 1; say("SOAK %s: %d rounds in %.1f minutes, %d errors, scan-out %s" % ("FAILED" if bad or dry else "passed", total, (time.time() - t0) / 60, bad, "RAN DRY" if dry else "never dry")); return not bad and not dry

# ---- a container of memory blocks (chip/sim/pack.cpp): "ESPK", length of the JSON text, the text, then the data
def container(name):
    f = open(os.path.join(HERE, "scenes", name), "rb"); m, n = struct.unpack("<4sI", f.read(8)); assert m == b"ESPK", name
    j = json.loads(f.read(n)); data = f.read(); return j, data
_frames = None
def frames_file():
    global _frames
    if _frames is None: _frames = container("frames.pak")
    return _frames
def load_set(b, art, name): # palettes, textures and stars of one set of pictures, then its lists: only what differs is sent
    j, data = art; s = j["sets"][name]; send(b, [(x["at"], data[x["pos"]:x["pos"] + x["len"]]) for x in s["blocks"]]); return [f["list"] for f in s["frames"]]

def send(b, blocks, title=None):
    """Brings memory blocks onto the board: first the board tells the checksum of every 4 KB, then only the different ones go over, packed."""
    PAGE = 4096; want = {}; low = [x for x in blocks if x[0] & 3 or len(x[1]) & 3]; assert not low
    for at, data in blocks:
        pos = 0
        while pos < len(data):
            n = min(PAGE - (at + pos) % PAGE, len(data) - pos); want[at + pos] = data[pos:pos + n]; pos += n
    todo = []; runs = []
    for at in sorted(want): # neighbours of full size are asked for together
        n = len(want[at])
        if runs and n == PAGE == runs[-1][1] and runs[-1][0] + runs[-1][1] * runs[-1][2] == at and runs[-1][2] < 2048: runs[-1][2] += 1
        else: runs.append([at, n, 1])
    for at, n, k in runs:
        b.call(2, at, k, n, SCREENS[1]); have = words(b.read(SCREENS[1], 4 * k))
        todo += [at + i * n for i in range(k) if have[i] != mix(words(want[at + i * n]))]
    size = sum(len(want[x]) for x in todo); t = time.time(); sent = i = 0; IN = (SCREENS[1], SCREENS[1] + 0x40000); OUT = SCREENS[1] + 0x80000; ROOM = 0x60000
    if b.simulated and size > 200000: # the simulated line is slow: only the last pieces go the real way
        for x in todo[:-8]: b.ch.poke(x, want[x])
        i = max(0, len(todo) - 8)
    side = 0; ready = None
    def piece(i): # packs as many pages as fit
        raw = bytearray(); k = i
        while k < len(todo) and len(raw) + len(want[todo[k]]) + 16 <= ROOM and k - i < 64: raw += struct.pack("<2I", todo[k], len(want[todo[k]])) + want[todo[k]]; k += 1
        raw += bytes(8); z = zlib.compressobj(9, zlib.DEFLATED, -15); p = z.compress(bytes(raw)) + z.flush(); p += bytes(-len(p) % 4); return k, bytes(raw), p
    def finish():
        while True:
            r = b.done()
            if r: break
            if time.time() - b.t > (20 if not b.simulated else 8000): raise Refused("unpacking does not end")
            time.sleep(0.002)
        if r[0] != ready or r[1]: raise Refused("unpacking failed: error %d, %d of %d bytes" % (r[1], r[0], ready))
    shown = 0
    while i < len(todo): # one piece travels while the board unpacks the one before
        i, raw, p = piece(i); assert len(p) <= 0x40000; b.write(IN[side], p); sent += len(p)
        if ready is not None: finish()
        ready = len(raw); b.post(3, IN[side], len(p), OUT, ROOM + 64, mix(words(raw))); side ^= 1
        if title and time.time() - shown > 15: shown = time.time(); say("  %s: %3.0f %%, %.1f MB sent, %.0f KB/s" % (title, 100 * i / len(todo), sent / 1e6, sent / 1e3 / (time.time() - t)))
    if ready is not None: finish()
    for at, n, k in runs: # everything is there?
        b.call(2, at, k, n, SCREENS[1]); have = words(b.read(SCREENS[1], 4 * k)); w = [i for i in range(k) if have[i] != mix(words(want[at + i * n]))]
        if w: raise Refused("wrong data in memory at %07x" % (at + w[0] * n))
    if title: say("  %s: %.1f of %.1f MB were different, %.1f MB sent in %.0f s, checked" % (title, size / 1e6, sum(len(x[1]) for x in blocks) / 1e6, sent / 1e6, time.time() - t))

def frames(b, a):
    b.start(); art = frames_file(); bad = n = 0
    for name, s in art[0]["sets"].items():
        if a.only and name not in a.only.split(","): continue
        lists = load_set(b, art, name); times = []
        for f, l in zip(s["frames"], lists):
            r = b.call(8, l, SCREENS[0], 1); times.append(ms(r[0])); n += 1
            if r[2] != f["sum"] or r[1]: bad += 1; say("%s picture %d: WRONG (checksum %08x, reference %08x)%s" % (name, f["n"], r[2], f["sum"], ", the blitter hangs" if r[1] else ""))
        say("%-4s %d pictures: mean %.1f ms, longest %.1f ms" % (name, len(times), sum(times) / len(times), max(times)))
    say("FRAMES %s: %d pictures, %d wrong" % ("FAILED" if bad else "passed", n, bad)); return not bad

def coremark(b, a):
    b.start(); image = open(os.path.join(HERE, "kit", "coremark.bin"), "rb").read(); image += bytes(-len(image) % 4); j = json.load(open(os.path.join(HERE, "kit", "coremark.json"))); it = a.iterations or (4000 if not b.simulated else 4)
    send(b, [(j["at"], image)]); r = b.call(10, j["entry"], it, j["result"], limit=120); v = words(b.read(j["result"], 32)); clocks = v[0]; ok = v[1] == 0
    say("CoreMark: %d rounds in %.2f s: %.2f per MHz, %.0f at 100 MHz; checksums %s" % (it, clocks / 1e8, it * 1e6 / clocks, it * 1e8 / clocks, "right" if ok else "WRONG (%d)" % v[1])); return ok

def scene(b, a):
    j, data = container(a.name + ".pak"); b.start(); say("%s: %s" % (a.name, j["what"]))
    table = b"".join(struct.pack("<2I", p, i) for p, i in j["marks"]) + bytes(8); blocks = [(x["at"], data[x["pos"]:x["pos"] + x["len"]]) for x in j["blocks"]]
    # the marks in the game's code become system calls, so that the kit can take the time
    code = bytearray(blocks[0][1]); base = blocks[0][0]
    for p, i in j["marks"]:
        assert struct.unpack_from("<I", code, p - base)[0] == 0x00002013 | i << 20; struct.pack_into("<I", code, p - base, 0x00000073)
    blocks[0] = (base, bytes(code)); send(b, blocks, "loading"); b.write(LOGS + 0x11000, table)
    b.write(0xFE1C, struct.pack("<2I", j["brk"], j["hwRun"])); b.post(9, j["gp"], 0xE000, j["a0"], j["pc"], 1 if a.check else 0); t = time.time()
    while True:
        r = b.done()
        if r: break
        time.sleep(0.25 if not b.simulated else 2)
        if time.time() - t > (40 if not b.simulated else 5000): raise Refused("the game does not end (crashed?)")
    code, outN, markN, sumN, wrong, call = r[:6]; out = b.read(LOGS, outN).decode("ascii", "replace") if not b.simulated else b.ch.peek(LOGS, (outN + 3) & ~3)[:outN].decode("ascii", "replace")
    marks = [struct.unpack_from("<4I", b.read(LOGS + 0x12000, 16 * markN) if not b.simulated else b.ch.peek(LOGS + 0x12000, 16 * markN), 16 * i) for i in range(0)] ; raw = b.read(LOGS + 0x12000, 16 * markN) if not b.simulated else b.ch.peek(LOGS + 0x12000, 16 * markN)
    marks = [struct.unpack_from("<4I", raw, 16 * i) for i in range(markN)]; sums = list(words(b.read(LOGS + 0x10000, 4 * sumN))) if sumN else []; ok = True
    if wrong or code: ok = False; say("the game ended with %x (trap or system call %x at %08x)" % (code, wrong, call))
    lines = [l for l in out.splitlines() if l.startswith("S ")]; diff = next((i for i, (x, y) in enumerate(zip(lines, j["steps"])) if x != y), None)
    if lines != j["steps"]: ok = False; say("GAME STATE DIFFERENT from the PC: %d of %d steps, first difference in step %s: %s instead of %s" % (len(lines), len(j["steps"]), diff, lines[diff] if diff is not None else "-", j["steps"][diff] if diff is not None else "-"))
    else: say("game state: all %d steps as on the PC" % len(lines))
    if a.check:
        n = sum(x != y for x, y in zip(sums, j["sums"])) + abs(len(sums) - len(j["sums"])); ok &= n == 0; say("pictures: %d compared, %d different" % (len(sums), n))
    # time: a mark 10 begins a step, 13 ends the drawing of a picture; the CPU's work for a picture is from the blitter's start to the end of the next picture's list
    ends = [(m[1], m[2]) for m in marks if m[0] == 13]; begins = [m for m in marks if m[0] == 10]; wait = []; period = [(y[0] - x[0]) & MASK for x, y in zip(ends, ends[1:])]
    if len(ends) > 1 and not a.check:
        shown = [(y[1] - x[1]) for x, y in zip(ends, ends[1:])]; first = [m for m in marks]; work = []
        for k in range(len(first) - 1): # from the first mark after a picture's end (the wait for the screen is over) to the next picture's end
            if first[k][0] == 13:
                e = next((x for x in first[k + 1:] if x[0] == 13), None)
                if e: work.append(((e[1] - first[k + 1][1]) & MASK, 1))
        say("time per picture (33.2 ms): CPU mean %.1f ms, longest %.1f ms (simulation: %.1f and %.1f); pictures later than 40 ms: %d" % (ms(sum(w[0] for w in work) / len(work)), ms(max(w[0] for w in work)), j["cpu"][0], j["cpu"][1], sum(x > 4e6 for x in period)))
        fps = (len(ends) - 1) / (((ends[-1][0] - ends[0][0]) & MASK) / 1e8); say("%.1f pictures per second" % fps); ok &= fps > 29.5 or a.name == "x"
    dry = b.identity()["state"] >> 12 & 1; ok &= not dry; say("SCENE %s %s%s" % (a.name, "passed" if ok else "FAILED", ", scan-out RAN DRY" if dry else "")); os.makedirs(os.path.join(HERE, "results"), exist_ok=True)
    json.dump(dict(out=out, marks=marks, sums=sums), open(os.path.join(HERE, "results", a.name + ("_check" if a.check else "") + ("_sim" if b.simulated else "") + ".json"), "w")); return ok

TEXT = 0x1D60000 # names go here, and what the board writes back
def path(b, s): d = s.encode("latin-1", "replace") + b"\0"; b.write(TEXT, d + bytes(-len(d) % 4)); return TEXT
CARD = {0: "ok", 1: "no card", 2: "the card does not take 3.3 V", 3: "the card does not get ready", 4: "the card refuses a command", 5: "the card does not answer in time", 6: "the card reports a read error", 7: "wrong checksum", 8: "bad address",
    16: "no FAT32 file system", 17: "the card is exFAT: please format it as FAT32", 18: "the card is FAT12 or FAT16: please format it as FAT32", 19: "file not found", 20: "the file system is damaged", 21: "end of the file", 100: "not a 16-bit mono WAV file"}
def paused(f): # the menu on the screen works in the same memory (the sounds' 64 KB) and takes keys at any time: off while the PC works, on again afterwards
    def g(b, a):
        b.start(); b.call(20, 0)
        try: return f(b, a)
        finally: b.call(20, 1, limit=20)
    return g
@paused
def card(b, a):
    r = b.call(13, 1, 1, limit=20)
    if not r[10]: say("SD card:", CARD.get(r[0], r[0])); return False
    cid = b.read(r[6], 16); csd = b.read(r[6] + 16, 16); say("SD card: %s, %s, %.0f MB, maker %02x, made %d/%d" % (cid[3:8].decode("latin-1"), "SDHC/SDXC" if r[2] else "standard capacity", r[1] / 2048, cid[0], (cid[13] & 15) << 4 | cid[14] >> 4 and 2000 + ((cid[13] & 15) << 4 | cid[14] >> 4), cid[14] & 15))
    if r[0]: say("file system:", CARD.get(r[0], r[0])); return False
    say("FAT32 from sector %d, %d clusters of %.1f KB" % (r[5], r[4], r[3] / 2)); ok = True; n = 8192 if not b.simulated else 128; first = None
    for div, what in ((1, "25 MHz"), (513, "25 MHz, 10 ns less time"), (2, "16.7 MHz"), (3, "12.5 MHz")): # from the start of the file system, so that data and FAT sectors are read
        v = b.call(13, div, 0); v = b.call(15, r[5], n, 0x100000, limit=60)
        if v[0]: say("  %-24s %s" % (what, CARD.get(v[0], v[0]))); ok &= div == 513; continue
        first = first or v[4]; good = v[4] == first; ok &= good or div == 513; say("  %-24s %.2f MB/s, %s, repeated %d times" % (what, n * 512 / v[1], "data right" if good else "DATA DIFFERENT", v[2]))
    v = b.call(13, 1, 0); wait = v[9]; w = b.call(16, r[5], n // 2, 0x100000, 0); good = not w[0] and not w[3]; ok &= good; say("in the background: %.2f MB/s, the CPU keeps %.1f %% of its speed%s" % (n // 2 * 512 / max(w[1], 1), w[2] / 10, "" if good else ", FAILED: %s, %d memory errors" % (CARD.get(w[0], w[0]), w[3])))
    v = b.call(13, 1, 0); say("longest wait for a block: %.2f ms; reads repeated so far: %d" % (wait / 1e3, v[7]))
    for d in ("", "ESLITE"):
        v = b.call(17, path(b, d), TEXT + 0x1000, 0xE000); say("/%s: %s" % (d, CARD.get(v[0], v[0]) if v[0] else ""))
        for l in b.read(TEXT + 0x1000, (v[1] + 3) & ~3)[:v[1]].decode("latin-1").splitlines() if not v[0] else []: x = l.split(" ", 2); say("    %11s  %s" % ("folder" if x[0] == "1" else x[1], x[2]))
    if a.folder: # the PC's files against the card's
        bad = files = size = us = 0
        for root, _, names in os.walk(a.folder):
            for name in sorted(names):
                p = os.path.join(root, name); q = os.path.relpath(p, a.folder).replace(os.sep, "/"); data = open(p, "rb").read(); files += 1; at = 0
                v = b.call(14, path(b, q), 0, 0, 0x100000); wrong = CARD.get(v[0], v[0]) if v[0] else "" if v[1] == len(data) else "%d bytes instead of %d" % (v[1], len(data))
                while not wrong and at < len(data):
                    k = min(16 << 20, len(data) - at); part = data[at:at + k]; v = b.call(14, path(b, q), at, k, 0x100000, limit=60); us += v[4]; at += k; size += k
                    if k & 3: wrong = wrong or (CARD.get(v[0], v[0]) if v[0] else ""); tail = b.read(0x100000 + (k & ~3), 4)[:k & 3]; wrong = wrong or ("" if tail == part[k & ~3:] and b.call(2, 0x100000, 1, k & ~3, TEXT) and words(b.read(TEXT, 4))[0] == mix(words(part[:k & ~3])) else "DIFFERENT")
                    elif v[0] or v[5] != mix(words(part)): wrong = CARD.get(v[0], v[0]) if v[0] else "DIFFERENT"
                if wrong: bad += 1; say("  %s: %s" % (q, wrong))
        say("files: %d compared, %.1f MB, %d wrong, %.2f MB/s with the file system" % (files, size / 1e6, bad, size / max(us, 1))); ok &= not bad
    say("CARD", "passed" if ok else "FAILED"); return ok

def menu(b, a):
    b.start()
    if a.n is None: b.call(20, 1, limit=20); say("the menu is on the screen; it takes keys from the C64 keyboard, a PS/2 keyboard and the mouse"); return True
    r = b.call(21, a.n, 10 if b.simulated else 1000, limit=120); t = b.read(r[1], r[2] * r[0]) if r[0] else b""; lines = [t[i * r[2]:(i + 1) * r[2]].split(b"\n")[0].decode("latin-1") for i in range(r[0])]
    for l in lines: say("  " + l)
    return not any(w in l for l in lines for w in ("WRONG", "NOT AS", "ERRORS", "NOT THOSE", "NOT FOUND", "DAMAGED"))

KEYS = "DEL RETURN CRSR-R/L F7 F1 F3 F5 CRSR-U/D 3 W A 4 Z S E LSHIFT 5 R D 6 C F T X 7 Y G 8 B H U V 9 I J 0 M K O N + P L - . : @ , POUND * ; HOME RSHIFT = ARROW-UP / 1 ARROW-LEFT CTRL 2 SPACE C= Q STOP".split()
@paused
def inputs(b, a):
    r = b.call(18, 1, 1000, limit=20); say("mouse: %s" % ("none", "found", "found, with a wheel")[r[6] >> 8 & 3]); old = r; end = time.time() + a.seconds; seen = set()
    while time.time() < end:
        r = b.call(18, 0, 50000); new = []
        for j in range(4): new += ["joystick %d %s" % (j + 1, w) for i, w in enumerate(("up", "down", "left", "right", "fire", "fire 2", "fire 3")) if (old[0] & ~r[0]) >> (8 * j + i) & 1]
        for w in (0, 1): new += ["C64 key " + KEYS[(i & 7) * 8 + (i >> 3)] for i in range(32 * w, 32 * w + 32) if (old[1 + w] & ~r[1 + w]) >> (i & 31) & 1]
        new += [w for i, w in enumerate(("left button", "middle button", "restore")) if (old[3] & ~r[3]) >> i & 1]
        if r[4] >> 16 != old[4] >> 16: new.append("PS/2 key code %02x (%d bytes)" % (r[7], r[4] >> 16))
        if r[4] & 65535 != old[4] & 65535: new.append("mouse x %d y %d buttons %d wheel %d" % (r[5] & 65535, r[5] >> 16, r[6] & 7, r[8] - (1 << 32 if r[8] >> 31 else 0)))
        for x in new: say("  " + x); seen.add(x.split(" x ")[0].split(" code")[0])
        old = r
    say("seen:", ", ".join(sorted(seen)) or "nothing", "; parity errors %d" % (r[6] >> 16)); return bool(seen)

@paused
def sound(b, a):
    b.call(19, 0, TEXT + 0x8000, 16000); t = 1.0 if not b.simulated else 0.0
    for what, l, r in (("left", 180, 0), ("right", 0, 180), ("both sides", 180, 180)): say("a clean tone of 422 Hz:", what); b.call(19, 1, 0, 432000, l | r << 16); time.sleep(t); b.call(19, 2, 0); time.sleep(t / 5)
    say("16 voices"); [b.call(19, 1, i, f * 1024, (28 if i < 8 else 6) | (6 if i < 8 else 28) << 16) for i, f in enumerate((131, 165, 196, 262, 330, 392, 523, 659, 132, 166, 197, 263, 331, 393, 524, 660))]; time.sleep(2 * t); r = b.call(19, 9); say("channels playing: %d of 16" % bin(r[5]).count("1")); [b.call(19, 2, i) for i in range(16)]; return r[5] == 0xFFFF

def steady(rows, passes=5): # a picture that is drawn again all the time while the PC reads it (30 seconds): every piece of 32 pixels counts once two readings agree
    seen = [{} for _ in range(15000)]; out = bytearray(960000); open_ = set(range(600)); best = lambda i: max(seen[i].items(), key=lambda e: e[1]) # piece i = row * 25 + column
    for n in range(passes):
        for y0 in range(0, 600, 8):
            ys = [y for y in range(y0, y0 + 8) if y in open_]
            if not ys: continue
            d = rows(ys[0], ys[-1] - ys[0] + 1)
            for y in range(ys[0], ys[-1] + 1):
                for i in range(y * 25, y * 25 + 25): k = bytes(d[(i - ys[0] * 25) * 64:(i - ys[0] * 25) * 64 + 64]); seen[i][k] = seen[i].get(k, 0) + 1
        open_ = {y for y in open_ if any(best(i)[1] < 2 for i in range(y * 25, y * 25 + 25))}
        if not open_: break
    for i in range(15000): out[i * 64:i * 64 + 64] = best(i)[0]
    if open_: say("%d of 600 rows changed all the time (something moves there)" % len(open_))
    return bytes(out)
def snapshot(b): # the game draws one picture a second time, to a place where it stays (hwmap.h); None: this game cannot do it yet
    head = words(b.read(GAMELOG, 16)); wait = lambda: any(time.sleep(.3) or words(b.read(GAMELOG + 8, 4))[0] == 0 for _ in range(30))
    if head[0] != 0x31474F4C or not head[3]: return None
    b.write(GAMELOG + 8, struct.pack("<I", 0x100 + int(time.time()) % 0xFFFF))
    if not wait(): raise Refused("the game did not answer: it is loading or stands still")
    at = words(b.read(GAMELOG + 12, 4))[0]
    if at < 0x10000 or at + 960000 > GAMELOG: raise Refused("the game has no room for a picture")
    d = b.ch.peek(at, 960000) if b.simulated else b.read(at, 960000); b.write(GAMELOG + 8, struct.pack("<I", 2)); return d
def shot(b, a):
    i = b.check(); at = SCREENS[a.screen]; d = snapshot(b) or (b.ch.peek(at, 960000) if b.simulated else steady(lambda y, n: b.read(at + y * 1600, n * 1600))); rows = bytearray()
    for y in range(599, -1, -1): rows += d[y * 1600:y * 1600 + 1600]
    open(a.file, "wb").write(b"BM" + struct.pack("<IIIIiiHHIIiiII", 54 + 960000, 0, 54, 40, 800, 600, 1, 16, 0, 960000, 2835, 2835, 0, 0) + rows); say("written:", a.file); return True

GAMELOG = 0x1D80000; RING = 0x10000 - 16 # eslite/port/include/hwmap.h
def summary(text): # of the game's log; the game writes a TIME line every 10 seconds of flight
    import re
    rows = [tuple(int(x) for x in m) for m in re.findall(r"^TIME (\d+): (\d+) pictures/s, slowest second (\d+), processor (\d+)%.*?, (\d+) steps lost, (\d+) pauses of (\d+) ms", text, re.M)]; out = []
    bad = [l for l in text.splitlines() if re.search(r"FAULT|STOPPED|ERROR|could not|out of memory", l)]; starts = len(re.findall(r"^CORE .* started", text, re.M))
    if rows:
        lost, pauses, still = (sum(max(0, y[k] - x[k]) if y[0] > x[0] else y[k] for x, y in zip(rows, rows[1:])) + rows[0][k] for k in (4, 5, 6)); slow = [r for r in rows if r[1] < 25]
        out.append("%d pieces of 10 seconds: %.1f pictures per second on average, slowest piece %d, slowest single second %d; processor (sampled once per piece) %d %% on average, %d %% at most" % (len(rows), sum(r[1] for r in rows) / len(rows), min(r[1] for r in rows), min(r[2] for r in rows), sum(r[3] for r in rows) / len(rows), max(r[3] for r in rows)))
        out.append("%d pieces below 25 pictures per second%s; slow pictures cost the game %.1f seconds; %d pauses for loading (landing, departing, jumping), together %.1f seconds" % (len(slow), " (at %s s)" % ", ".join(str(r[0]) for r in slow[:12]) if slow else "", lost / 60, pauses, still / 1000))
    out.append("the game was loaded %d times; %s" % (starts, "%d lines with faults, the first: %s" % (len(bad), bad[0]) if bad else "no faults")); return out, bool(rows) and not bad
def gamelog(b, a):
    b.check(); at = 0; text = b""; end = time.time() + (a.minutes or 0) * 60; magic = words(b.read(GAMELOG, 8))[0]
    if magic != 0x31474F4C: raise Refused("the playable game does not run (no log in the memory)")
    try:
        while True:
            head, n = words(b.read(GAMELOG, 8))
            if head != 0x31474F4C or n - at > 1 << 24: say("(the game has ended: Quit, power off or another core)"); break
            if n < at: at = 0; text += b"\n"; say("(the game was loaded again: another pilot, or after a fault)")
            if n - at > RING: say("(%d characters were missed)" % (n - at - RING)) if at else None; at = n - RING
            new = b""
            while at < n: o = at % RING; k = min(n - at, RING - o); lo = o & ~3; new += b.read(GAMELOG + 16 + lo, (o + k - lo + 3) & ~3)[o - lo:o - lo + k]; at += k
            text += new; new and say(new.decode("latin-1").rstrip("\n"))
            if time.time() >= end: break
            time.sleep(min(5, max(0, end - time.time())))
    except KeyboardInterrupt: pass
    lines, ok = summary(text.decode("latin-1")); [say("SUMMARY:", l) for l in lines]; return ok or not a.minutes

class Watch:
    """One look at the board after the other. Each opens the connection and closes it again, so that other tools get their turn."""
    LOADS = 11 # seconds from the core's start to the game's first picture (2026-12-30, emulator: 10 to 11; a slow card takes longer)
    TELL = re.compile(r"^(CORE|RESUME|SAVES|SAVED|NOT SAVED|CARD|FAULT|STOPPED|.*(ERROR|out of memory))")
    def __init__(self, connect): self.connect, self.at, self.us, self.build, self.hours = connect, None, 0, 0, 0
    def look(self):
        """(state, what to say about it, new lines of the game)"""
        try: ch = self.connect()
        except Exception as e:
            if type(e).__module__ != "chamhid": raise
            return ("busy", "another program talks to the Chameleon", []) if type(e).__name__ == "ChameleonBusy" else ("off", "the Chameleon is off, or its USB cable is out", [])
        try: return self.ask(ch)
        except Exception as e:
            if type(e).__module__ != "chamhid": raise
            return ("off", "the Chameleon is off, or its USB cable is out", []) if type(e).__name__ == "ChameleonGone" else ("none", "NO CORE ANSWERS: it is being started, or waits. This question wakes it; if this stays for more than 10 seconds, the start has failed", [])
        finally: ch.close()
    def ask(self, ch):
        magic, build, us, state = words(ch.read(ID, 16))
        if magic != HWMAGIC: self.at = None; self.us = 0; return "other", "another core runs (the C64 core, for example)", []
        if build != self.build or us < self.us: self.hours = self.hours + 1 if build == self.build and self.us - us > 1 << 31 else 0; self.at = self.at if self.hours else None # its clock starts again after 71 minutes
        self.build, self.us = build, us; run = (us + (self.hours << 32)) / 1e6; who = "our core, build %08x, " % build
        head, n = words(ch.read(GAMELOG, 8))
        if run < 5 or head != 0x31474F4C or n > 1 << 24: # a log from before the start may still be in the memory
            page = words(ch.read(KIT, 8))[1]
            if page == 0x544F4F42: return "boot", who + "runs, but no program from the card: is the card in, with ESLITE.BIN on it?", []
            if page == 0x3154494B: return "kit", who + "runs the test kit", []
            if run < 2 * self.LOADS: return "load", who + "LOADS THE GAME: %d of about %d seconds" % (run, self.LOADS), []
            return "late", who + "started %d seconds ago, but the game has not begun. The Chameleon's screen says why" % run, []
        if self.at is None or n < self.at: self.at = max(0, n - 4000)
        new = b""; self.at = max(self.at, n - RING)
        while self.at < n: o = self.at % RING; k = min(n - self.at, RING - o); lo = o & ~3; new += ch.read(GAMELOG + 16 + lo, (o + k - lo + 3) & ~3)[o - lo:o - lo + k]; self.at += k
        return "game", who + "THE GAME RUNS, core started %d:%02d minutes ago" % (run // 60, run % 60), [l for l in new.decode("latin-1").splitlines() if self.TELL.match(l)]

def watch(connect, rounds=None):
    w = Watch(connect); last = None; since = time.time(); live = sys.stdout.isatty(); say("Watching the Chameleon. Start the core from its menu now. Ctrl+C ends this, the Chameleon goes on")
    try:
        while rounds is None or rounds > 0:
            state, text, lines = w.look(); rounds = rounds and rounds - 1
            if state != last: live and last and print(); since = time.time(); last = state; say(time.strftime("%H:%M:%S"), text)
            elif live: print("\r%s %s (%d s)   " % (time.strftime("%H:%M:%S"), text, time.time() - since), end="", flush=True)
            if lines: live and print(); [say("         ", l) for l in lines]
            time.sleep(1)
    except KeyboardInterrupt: print()
    return True

def main():
    if hasattr(sys.stdout, "reconfigure"): sys.stdout.reconfigure(errors="replace") # a log may hold characters that this window cannot show
    global LOG
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--sim", type=int); sub = ap.add_subparsers(dest="cmd", required=True)
    p = lambda n, f: (lambda q: (q.set_defaults(f=f), q)[1])(sub.add_parser(n)); p("status", status); p("watch", None); p("kit", lambda b, a: (b.start(True), say("the test kit runs"), True)[2]); p("memtest", memtest).add_argument("mb", nargs="?", type=float, default=32)
    p("window", window).add_argument("--to", type=int, default=12); p("clock", clock).add_argument("steps", type=int); p("soak", soak).add_argument("minutes", type=float); p("frames", frames).add_argument("--only"); p("coremark", coremark).add_argument("--iterations", type=int)
    q = p("scene", scene); q.add_argument("name"); q.add_argument("--check", action="store_true"); q = p("shot", shot); q.add_argument("file"); q.add_argument("--screen", type=int, default=0); p("card", card).add_argument("folder", nargs="?"); p("menu", menu).add_argument("n", type=int, nargs="?"); p("input", inputs).add_argument("seconds", type=float, nargs="?", default=30); p("sound", sound); p("log", gamelog).add_argument("minutes", type=float, nargs="?"); p("stop", lambda b, a: (b.stop(), say("stopped; the boot program runs"), True)[2])
    a = ap.parse_args(); os.makedirs(os.path.join(HERE, "results"), exist_ok=True); LOG = open(os.path.join(HERE, "results", "session%s.log" % ("_sim" if a.sim else "")), "a"); LOG.write("\n%s %s\n" % (time.strftime("%Y-%m-%d"), " ".join(sys.argv[1:])))
    if a.cmd == "watch": sys.exit(0 if watch(lambda: sim(a.sim) if a.sim else usb()) else 1)
    try: ch = sim(a.sim) if a.sim else usb()
    except Exception as e:
        if type(e).__module__ != "chamhid": raise
        say("STOPPED: USB:", e); sys.exit(1)
    try: ok = a.f(Board(ch, bool(a.sim)), a)
    except Refused as e: say("STOPPED:", e); ok = False
    except Exception as e: # the USB driver's own errors: busy, gone, no answer
        if type(e).__module__ != "chamhid": raise
        say("STOPPED: USB:", e); ok = False
    finally: ch.close()
    sys.exit(0 if ok else 1)
if __name__ == "__main__": main()
