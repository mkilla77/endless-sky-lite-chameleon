"""How evenly do the credits of the title menu scroll? python scrolltest.py FOLDER: pictures scroll-01.bmp ... taken while they scroll.
For every line of text: its middle (weighted by brightness) in each picture. Even scrolling: all lines move by the same way from one picture to the next. CC0."""
import glob, struct, sys
X0, X1, Y0, Y1 = (int(v) for v in sys.argv[2:6]) if len(sys.argv) > 5 else (20, 230, 180, 420)
def rows(name):
    d = open(name, "rb").read(); o, = struct.unpack_from("<I", d, 10); w, h, _, bits = struct.unpack_from("<iiHH", d, 18); b = bits // 8; pitch = (w * b + 3) & ~3; out = []
    for y in range(abs(h)):
        r = o + (y if h < 0 else abs(h) - 1 - y) * pitch; out.append([sum(d[r + x * b:r + x * b + 3]) if b > 2 else (d[r + x * 2 + 1] << 8 | d[r + x * 2]) >> 5 & 31 for x in range(X0, X1)])
    return out
pics = [rows(n) for n in sorted(glob.glob(sys.argv[1] + "/scroll-*.bmp"))]
back = [[min(p[y][x] for p in pics) for x in range(X1 - X0)] for y in range(Y0 - 10, Y1 + 10)]       # what does not move
tracks = []
for p in pics:
    e = [sum(max(0, p[y][x] - back[y - Y0 + 10][x]) for x in range(X1 - X0)) for y in range(Y0 - 10, Y1 + 10)]; low = max(e) * .04; mids = []; y = 0
    while y < len(e):
        if e[y] > low:
            z = y
            while z < len(e) and e[z] > low: z += 1
            if z - y > 5 and y > 0 and z < len(e): mids.append((Y0 - 10 + sum(i * e[i] for i in range(y, z)) / sum(e[y:z]), sum(e[y:z])))
            y = z
        y += 1
    tracks.append(mids)
moves = []
for a, b in zip(tracks, tracks[1:]): # the same line has the same brightness; all lines move by about the same way
    pairs = [(v - u) for u, p in a for v, q in b if abs(p - q) < .07 * p]
    way = max((sum(abs(d - s / 4) < 1.2 for d in pairs), -abs(s), s / 4) for s in range(-80, 81))[2]
    moves.append([d for d in pairs if abs(d - way) < 1.2])
spread = [max(m) - min(m) for m in moves if len(m) > 1]
print("%d pictures, %d lines followed; from picture to picture the lines shift against each other by %.2f pixels at most, %.2f on average" % (len(pics), sum(map(len, moves)), max(spread), sum(spread) / len(spread)))
