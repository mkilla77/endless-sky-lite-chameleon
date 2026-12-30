# How strongly sprites are shrunk on screen, and what each texture costs: python gfx/tools/scale.py <render dir> <frame>
import struct, sys, collections
d, f = sys.argv[1], int(sys.argv[2])
tex = [l.rstrip('\n').split('\t') for l in open(d + '/textures.tsv')][1:]
c = open(f'{d}/frame_{f:05d}.cmd', 'rb').read(); w = struct.unpack('<%dI' % (len(c) // 4), c)
s = lambda v: v - (v >> 31 << 32)
i = 0; tot = collections.Counter(); per = collections.defaultdict(list)
while i < len(w):
    n = w[i] >> 16
    if w[i] & 255 == 2 and (w[i] >> 8 & 255) == 0:
        c = w[i:i + n]; a, b, cc, dd = [s(x) / 65536 for x in c[8:12]]
        det = abs(a * dd - b * cc); box = ((c[5] & 65535) - (c[4] & 65535)) * ((c[5] >> 16) - (c[4] >> 16))
        t = tex[c[1]]; area = (s(c[13]) - s(c[12])) / 65536 * (s(c[15]) - s(c[14])) / 65536; per[c[1]].append((det, box, area / det if det else 0, area))
    i += n
for k, v in sorted(per.items(), key=lambda x: -sum(y[1] for y in x[1])):
    print(f'{tex[k][-1]:28s} {tex[k][2]}x{tex[k][3]:5s} drawn {len(v):3d}, texels per pixel {v[0][0]:.2f}, box px {sum(y[1] for y in v):7d}, inside {sum(y[2] for y in v):9.0f}, texels {sum(y[3] for y in v):9.0f}')
