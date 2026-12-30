"""savechip.py PORT NAME OUTPUT: waits for the words of savechip.c in the simulated board's memory (board.cpp, frame E1)."""
import socket, struct, sys, time
port, name, out = int(sys.argv[1]), sys.argv[2], sys.argv[3]
for i in range(100):
    try: s = socket.create_connection(("127.0.0.1", port), 5); break
    except OSError: time.sleep(.1)
s.settimeout(20)
def peek(at, n):
    s.sendall((b"\xE1\0" + struct.pack("<2I", at, n)).ljust(34, b"\0")); d = b""
    while len(d) < n:
        x = s.recv(n - len(d))
        if not x: raise EOFError
        d += x
    return d
t = time.time(); w = None
while time.time() - t < 270:
    try: w = struct.unpack("<32I", peek(0x100000, 128))
    except (OSError, ConnectionError, struct.error, EOFError): print(name, "- the simulation has ended:", open(out).read().strip()[-200:]); sys.exit(0 if "cutwrite" in name else 1)
    if w[0] == 0x54564153: break
    time.sleep(.5)
else: print(name, "- NOTHING AFTER 270 s", [hex(x) for x in w[:24]]); sys.exit(1)
print("%s: %d saves, errors %d, retries %d, times %s us, numbers %s, card errors %s, dates %s; %s; %.0f s" % (name, w[1], w[2], w[7], w[8:11], w[12:15], w[20:23], " ".join("%d-%02d-%02d %02d:%02d:%02d" % ((d >> 25) + 1980, d >> 21 & 15, d >> 16 & 31, d >> 11 & 31, d >> 5 & 63, (d & 31) * 2) if d else "none(%s)" % (chr(n - 1) if n else "") for d, n in zip(w[24:27], w[28:31])), open(out).read().strip()[-300:] or "the card has no complaints", time.time() - t)); sys.exit(1 if w[2] else 0)
