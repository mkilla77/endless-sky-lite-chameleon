#!/usr/bin/env python3
"""awake.pyw without a board: it opens the Chameleon once, notices that it went away or came back in between, closes what it opened, and reports each change once."""
import importlib.machinery, importlib.util, os, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.dont_write_bytecode = True
l = importlib.machinery.SourceFileLoader("awake", os.path.join(HERE, "awake.pyw")); awake = importlib.util.module_from_spec(importlib.util.spec_from_loader("awake", l)); l.exec_module(awake)
class Usb:
    def __init__(self): self.on, self.refuse, self.open_now, self.dead, self.n = False, False, [], set(), 0
    def find(self): return ["cham"] if self.on else []
    def open(self, path):
        if self.refuse: return None
        self.n += 1; self.open_now.append(self.n); return self.n
    def alive(self, h): return h not in self.dead
    def close(self, h): self.open_now.remove(h)
u, said = Usb(), []; h = awake.Hold(u, said.append); bad = n = 0
def look(what, opened, texts, times=3):
    global bad, n
    said.clear(); [h.step() for _ in range(times)]; n += 1
    if u.open_now != opened or said != texts: bad += 1; print("FAILED:", what, u.open_now, said, "instead of", opened, texts)
ON, OFF, NO = "the Chameleon is on: kept awake", "the Chameleon is off or unplugged", "the Chameleon is there, but cannot be opened"
look("off", [], []); u.on = True; look("switched on", [1], [ON]); u.on = False; look("switched off", [], [OFF]); u.on = True; look("on again", [2], [ON])
u.dead.add(2); look("off and on between two looks", [3], [OFF, ON]); u.on = False; look("off", [], [OFF]); u.on = u.refuse = True; look("cannot be opened", [], [NO]); u.refuse = False; look("now it can", [4], [ON])
h.release(); h.release(); n += 1
if u.open_now: bad += 1; print("FAILED: the end leaves it open")
print("awake.pyw: %d checks, %d failed" % (n, bad)); sys.exit(bad != 0)
