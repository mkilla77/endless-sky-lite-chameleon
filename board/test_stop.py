#!/usr/bin/env python3
"""Stopping on the simulated board while the test kit does something: the boot program must come back, with a right test picture: test_stop.py <port>"""
import sys, time
import es
b = es.Board(es.sim(int(sys.argv[1])), True); b.start(); t = time.time(); lst = es.load_set(b, es.frames_file(), "f10")[0]; out = []
for what, cmd in (("drawing", (8, lst, es.SCREENS[0], 1)), ("filling the memory", (4, 0x100000, 0x800000, 5, 1)), ("waiting", None)):
    b.start()
    if cmd: b.post(*cmd)
    p = b.stop(); s = b.identity()["state"]; assert p[1] == 0x544F4F42 and not p[4] and not s >> 9 & 1, (what, p, hex(s)); out.append(what)
print("stopped while %s: the boot program came back each time, test picture right; %.0f s" % (", ".join(out), time.time() - t))
