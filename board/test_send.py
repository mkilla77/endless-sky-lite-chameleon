#!/usr/bin/env python3
"""The transfer of large blocks as on the real board (packed pieces, two at a time), on the simulated board: test_send.py <port>"""
import random, sys, time
import es
ch = es.sim(int(sys.argv[1])); b = es.Board(ch, True); b.start(); r = random.Random(5); t = time.time()
class Real(es.Board): simulated = property(lambda s: False, lambda s, v: None) # no short cut
b2 = Real(ch, True); b2.ours, b2.kit, b2.n = True, b.kit, b.n + 1000
base = bytes(r.randrange(256) for _ in range(700)); one = b"".join(base[i % 600:i % 600 + 64] + bytes([i & 255, i >> 8]) * 32 for i in range(4500))[:560000]; two = bytes(r.randrange(256) for _ in range(3000))
blocks = [(0x300100, one), (0x500004, two), (0x7FFFFC, b"abcd")]
def compare():
    for at, d in blocks: assert ch.peek(at, len(d)) == d, "wrong data at %x" % at
es_print = []; es.say = lambda *x: es_print.append(" ".join(map(str, x)))
real_post = b2.post; n = [0]
def post(cmd, *a): n[0] += cmd == 3; return real_post(cmd, *a)
b2.post = post; es.send(b2, blocks, "all"); compare(); first = n[0]; assert first >= 3, first
one = one[:200000] + b"\x55" * 9 + one[200009:]; blocks[0] = (0x300100, one); n[0] = 0; es.send(b2, blocks, "again"); compare(); assert n[0] == 1, n[0] # only what changed
n[0] = 0; es.send(b2, blocks, "same"); assert n[0] == 0
print("transfer: %d pieces, then 1, then 0; all data right; %.0f s" % (first, time.time() - t)); print("\n".join(es_print[-1:]))
