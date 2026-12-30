"""Convert PNG files to the raw pixel files the ES-lite port loads instead of PNGs.

Output format (little endian): uint32 width, uint32 height, then width*height
uint32 pixels as ES's ImageBuffer holds them (bytes R, G, B, A in memory),
not premultiplied. Pure Python (zlib only), 8-bit PNGs of every colour type,
no interlacing.

Usage:  python -I png_to_raw.py <src-root> <dst-root> <relative-path>...
        writes <dst-root>/<relative-path>.raw for each <src-root>/<relative-path>
"""
import os
import struct
import sys
import zlib


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def decode(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, palette, trns = 8, [], None, None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = body
        elif kind == b"tRNS":
            trns = body
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
    if depth != 8 or interlace:
        raise ValueError(f"unsupported PNG: depth {depth}, interlace {interlace}")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(b"".join(idat))
    stride = w * channels
    out, prev, i = bytearray(), bytearray(stride), 0
    for _ in range(h):
        ftype, line = raw[i], bytearray(raw[i + 1:i + 1 + stride])
        i += 1 + stride
        for x in range(stride):
            a = line[x - channels] if x >= channels else 0
            b, c = prev[x], prev[x - channels] if x >= channels else 0
            if ftype == 1:
                line[x] = (line[x] + a) & 255
            elif ftype == 2:
                line[x] = (line[x] + b) & 255
            elif ftype == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 255
            elif ftype == 4:
                line[x] = (line[x] + paeth(a, b, c)) & 255
        for x in range(w):
            px = line[x * channels:(x + 1) * channels]
            if ctype == 6:
                out += px
            elif ctype == 2:
                out += px + b"\xff"
            elif ctype == 4:
                out += bytes((px[0], px[0], px[0], px[1]))
            elif ctype == 0:
                out += bytes((px[0], px[0], px[0], 255))
            else:
                k = px[0]
                alpha = trns[k] if trns and k < len(trns) else 255
                out += palette[3 * k:3 * k + 3] + bytes((alpha,))
        prev = line
    return w, h, bytes(out)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    for rel in sys.argv[3:]:
        with open(os.path.join(src, rel), "rb") as f:
            w, h, pixels = decode(f.read())
        target = os.path.join(dst, rel + ".raw")
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as f:
            f.write(struct.pack("<II", w, h) + pixels)
        print(f"{rel}: {w}x{h}")


if __name__ == "__main__":
    main()
