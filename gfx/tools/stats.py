#!/usr/bin/env python3
"""What the stored frames ask of a blitter: commands, pixels per kind, value ranges.
Usage: stats.py [render folders]"""
import glob, os, struct, sys
H = os.path.dirname(os.path.abspath(__file__)); R = os.path.join(H, "..", "..", "eslite", "results")
OP = {0: "?0", 1: "op1", 2: "op2", 3: "op3", 4: "op4", 5: "op5", 6: "op6", 7: "op7"}
S = lambda v: v - (1 << 32) if v >> 31 else v
for d in sys.argv[1:] or ["render_f10", "render_f30", "render_sol", "render_map"]:
    n = {}; box = {}; rng = {}; frames = 0; small = 0; tiny = {}
    def r(k, v):
        a = rng.setdefault(k, [v, v]); a[0] = min(a[0], v); a[1] = max(a[1], v)
    for f in sorted(glob.glob(os.path.join(R, d, "frame_*.cmd"))):
        b = open(f, "rb").read(); w = struct.unpack(f"<{len(b) // 4}I", b); i = 0; frames += 1
        while i < len(w):
            op, mode, ln = w[i] & 255, w[i] >> 8 & 255, w[i] >> 16; c = w[i:i + ln]; k = (op, mode); n[k] = n.get(k, 0) + 1; i += ln
            if ln == 17:
                x0, y0, x1, y1 = c[4] & 65535, c[4] >> 16, min(800, c[5] & 65535), min(600, c[5] >> 16)
                box[k] = box.get(k, 0) + max(0, x1 - x0) * max(0, y1 - y0)
                for q, a, bb in ((c[6], c[8], c[10]), (c[7], c[9], c[11])):
                    for yy in (0, max(0, y1 - y0 - 1)):
                        for xx in (0, max(0, x1 - x0)): r("uv", S(q) + xx * S(a) + yy * S(bb))
                    r("duv", S(a)); r("duv", S(bb))
                for q in c[12:16]: r("limits", S(q))
                r("alpha", c[16]); r("frame", c[2]); r("w", x1 - x0); r("h", y1 - y0)
            elif ln == 12:
                x0, y0, x1, y1 = c[1] & 65535, c[1] >> 16, min(800, c[2] & 65535), min(600, c[2] >> 16)
                box[k] = box.get(k, 0) + max(0, x1 - x0) * max(0, y1 - y0)
                r("cx,cy", S(c[3])); r("cx,cy", S(c[4])); r("rout2", c[5]); r("rin2", c[6])
                for q in c[7:11]: r("dir", S(q))
                for xx in (x0, x1):
                    for yy in (y0, y1): r("d2", (xx * 16 + 8 - S(c[3])) ** 2 + (yy * 16 + 8 - S(c[4])) ** 2)
            elif ln == 4: 
                x0, y0, x1, y1 = c[1] & 65535, c[1] >> 16, min(800, c[2] & 65535), min(600, c[2] >> 16); box[k] = box.get(k, 0) + (x1 - x0) * (y1 - y0)
            elif ln == 6: box[("stars", 0)] = box.get(("stars", 0), 0) + c[2]; r("star t", S(c[3])); r("star t", S(c[4])); r("star scale", S(c[5]))
            elif ln == 5: r("cellW", c[2] >> 16); r("text x", (c[3] & 65535) - (65536 if c[3] >> 15 & 1 else 0))
            elif ln == 49:
                for q in c[1:17]: r("star r", S(q))
                for q in c[17:33]: r("star inv", q)
    print(f"{d}: {frames} frames"); 
    for k in sorted(n, key=str): print(f"   op {k}: {n[k] / frames:7.1f} per frame, box pixels {box.get(k, 0) / frames:9.0f}")
    print("   stars read per frame", box.get(("stars", 0), 0) / frames); print("  ", {k: v for k, v in rng.items()})
