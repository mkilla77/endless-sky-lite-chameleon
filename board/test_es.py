#!/usr/bin/env python3
"""es.py must leave every other core alone: a pretended board that is not the ES-lite core may be read, but nothing may ever be written to it."""
import os, socket, struct, subprocess, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__)); ID = 0x40000000
def identity(kind, n):
    us = int(time.time() * 1e6) & 0xFFFFFFFF; ok = 0x45534C31
    return {"c64": None, "frozen": (ok, 0x26122301, 1234567, 0x800), "flicker": (ok if n & 1 else 0, 0x26122301, us, 0x800), "build": (ok, 0x26122301 + n, us, 0x800), "byteorder": (0x314C5345, 0x26122301, us, 0x800), "zero": (0,) * 4, "ones": (0xFFFFFFFF,) * 4}[kind]
def serve(kind, s, seen):
    n = 0
    while True:
        try: c, _ = s.accept()
        except OSError: return
        with c:
            b = b""
            while True:
                k = c.recv(4096)
                if not k: break
                b += k
                while len(b) >= 34:
                    f, b = b[:34], b[34:]; a = struct.unpack_from("<I", f, 2)[0]; seen.append((f[0], a)); r = f
                    if f[0] == 0x90:
                        w = identity(kind, n) if a == ID else None; n += a == ID; d = struct.pack("<4I", *w).ljust(32, b"\0") if w else bytes((a + i * 37) & 255 for i in range(32)); r = b"\x80\x20" + d
                    c.sendall(r)
bad = n = 0; jobs = []
for kind in ("c64", "frozen", "flicker", "build", "byteorder", "zero", "ones"):
    s = socket.create_server(("127.0.0.1", 0)); seen = []; threading.Thread(target=serve, args=(kind, s, seen), daemon=True).start()
    for cmd in ("status", "kit", "memtest 0.1", "window", "clock 1", "soak 0.01", "frames", "coremark", "scene idle", "stop", "shot " + os.devnull, "card", "menu", "menu 4", "input 1", "sound", "log", "log 1"):
        if cmd == "scene idle" and not os.path.exists(os.path.join(HERE, "scenes", "idle.pak")): continue   # a large file, made by scenes/build.sh
        p = subprocess.run([sys.executable, "-B", os.path.join(HERE, "es.py"), "--sim", str(s.getsockname()[1]), *cmd.split()], capture_output=True, text=True, timeout=30); n += 1
        if p.returncode != 1 or "Nothing was written" not in p.stdout: bad += 1; print("FAILED:", kind, cmd, p.returncode, p.stdout[-300:], p.stderr[-600:])
    w = [x for x in seen if x[0] != 0x90 or x[1] != ID]; n += 1
    if w: bad += 1; print("FAILED:", kind, "got more than the question who is there:", w[:4])
    s.close()
# the summary of the game's log: two pieces, a new start in between, a fault
sys.path.insert(0, HERE); import es
line = lambda t, p, lost, k, ms: "TIME %d: %d pictures/s, slowest second 24, processor 40%%, step 5 us, drawing 6 us, %d steps lost, %d pauses of %d ms, heap up to 1, 2 KB of pictures in memory, 3 read, 0 thrown out\n" % (t, p, lost, k, ms)
text = "CORE 1 started, card\n" + line(10, 30, 6, 1, 500) + line(20, 20, 66, 3, 1700) + "CORE 1 started, card\n" + line(10, 28, 60, 1, 300); out, ok = es.summary(text); n += 3
want = ("3 pieces of 10 seconds: 26.0 pictures", "1 pieces below 25 pictures per second (at 20 s); slow pictures cost the game 2.1 seconds; 4 pauses for loading (landing, departing, jumping), together 2.0 seconds", "loaded 2 times; no faults")
if not ok or not all(w in o for w, o in zip(want, out)): bad += 1; print("FAILED: summary", out)
if es.summary(text + "FAULT at 1\n")[1]: bad += 1; print("FAILED: summary with a fault")
if es.summary("CORE 1 started\n")[1]: bad += 1; print("FAILED: summary without a TIME line")
# a clean picture: the game answers a request, the PC reads the picture and gives the place back; or the game is an old one, stands still, has no room
class Game:
    simulated = False
    def __init__(self, kind): self.kind, self.log, self.back = kind, [0x31474F4C if kind != "none" else 0, 5, 0, 0 if kind == "old" else 1], False
    def read(self, at, size):
        if at == es.GAMELOG: return struct.pack("<4I", *self.log)[:size]
        if at > es.GAMELOG: return struct.pack("<I", self.log[(at - es.GAMELOG) // 4])
        return b"picture!" * (size // 8) if at == 0x1500000 else b""
    def write(self, at, d):
        w = struct.unpack("<I", d)[0]; assert at == es.GAMELOG + 8
        if w == 2: self.back = True
        elif self.kind != "still": self.log[3] = 0x1500000 if self.kind == "good" else 1; self.log[2] = 0; return
        self.log[2] = w
es.time.sleep = lambda s: None
for kind, want in (("good", b"picture!" * 120000), ("old", None), ("none", None), ("still", es.Refused), ("full", es.Refused)):
    g = Game(kind); n += 1
    try: got = es.snapshot(g)
    except es.Refused: got = es.Refused
    if got != want or g.back != (kind == "good"): bad += 1; print("FAILED: snapshot", kind)
# following the log: the game is loaded again, then the user quits and the memory belongs to another core
class LogGame:
    simulated = False
    def __init__(self): a = b"CORE x started\nTIME 10: a\n"; self.next = [a, a, a + b"TIME 21: b\n", b"CORE y started\n", None]; self.now = b""
    def check(self): pass
    def read(self, at, size):
        if at == es.GAMELOG: self.now = self.next.pop(0); return struct.pack("<2I", 0x31474F4C, len(self.now)) if self.now is not None else struct.pack("<2I", 0x9E009E9E, 875986493)
        o = at - es.GAMELOG - 16; return self.now.ljust(4096, b"\0")[o:o + size]
import io, types
old, sys.stdout = sys.stdout, io.StringIO()
try: es.gamelog(LogGame(), types.SimpleNamespace(minutes=1)); got = sys.stdout.getvalue(); err = ""
except Exception as e: got = ""; err = repr(e)
finally: sys.stdout = old
for ok, what in ((not err, "no error " + err), (got.count("TIME 10: a") == 1 and "TIME 21: b" in got, "each line once"), ("loaded again" in got and "CORE y started" in got, "the second start"), ("the game has ended" in got, "the end"), ("loaded 2 times" in got, "the summary")):
    n += 1
    if not ok: bad += 1; print("FAILED: log,", what, got[-600:])
# watching a start: every state in its own words; a log from before the start is not taken for a running game; nothing is ever written
class Gone(Exception): pass
class Late(Exception): pass
class Held(Exception): pass
for c, name in ((Gone, "ChameleonGone"), (Late, "ChameleonTimeout"), (Held, "ChameleonBusy")): c.__name__ = name; c.__module__ = "chamhid"
class Channel: # what: an error, or (magic, build, microseconds, page, log or None)
    def __init__(self, what): self.what = what
    def close(self): closed.append(1)
    def read(self, at, size, progress=None):
        if isinstance(self.what, Exception): raise self.what
        magic, build, us, page, log = self.what
        if at == es.ID: return struct.pack("<4I", magic, build, us, 0x800)
        if at == es.KIT: return struct.pack("<2I", 0, page)
        if at == es.GAMELOG: return struct.pack("<2I", 0x31474F4C, len(log)) if log is not None else bytes(8)
        o = at - es.GAMELOG - 16; return log.ljust(4096, b"\0")[o:o + size]
O, B, S = es.HWMAGIC, 0x26122901, 1000000; closed = []; a = b"CORE x started\nSTORE noise\n"; wrap = (1 << 32) - S
steps = [(Held(), "busy", []), (Gone(), "off", []), (Channel(Late()), "none", []), (Channel(Gone()), "off", []), (Channel((0x12345678, 0, 0, 0, None)), "other", []), (Channel((O, B, S, 0, a)), "load", []), (Channel((O, B, 7 * S, 0, None)), "load", []),
    (Channel((O, B, 40 * S, 0, None)), "late", []), (Channel((O, B, 41 * S, 0x544F4F42, None)), "boot", []), (Channel((O, B, 42 * S, 0x3154494B, None)), "kit", []), (Channel((O, B, 43 * S, 0, a)), "game", ["CORE x started"]),
    (Channel((O, B, 44 * S, 0, a + b"NOT SAVED on the card: x\n")), "game", ["NOT SAVED on the card: x"]), (Channel((O, B, wrap, 0, a + b"NOT SAVED on the card: x\n")), "game", []), (Channel((O, B, S, 0, a + b"NOT SAVED on the card: x\nSAVED y\n")), "game", ["SAVED y"]),
    (Channel((O, B + 1, 2 * S, 0, a)), "load", [])]
def connect():
    c = todo.pop(0)
    if isinstance(c, Exception): raise c
    return c
todo = [s[0] for s in steps]; w = es.Watch(connect)
for i, (c, state, lines) in enumerate(steps):
    got = w.look(); n += 1
    if got[0] != state or got[2] != lines: bad += 1; print("FAILED: watch, step", i, got, "instead of", state, lines)
n += 1
if len(closed) != sum(isinstance(s[0], Channel) for s in steps): bad += 1; print("FAILED: watch leaves a connection open")
print("es.py: %d checks, %d failed" % (n, bad)); sys.exit(bad != 0)
