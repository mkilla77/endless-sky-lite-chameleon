"""Convert the reference blitter's 16-bit BMP frames (X1R5G5B5) to PNG.
Usage (from eslite/): python -I tools/bmp2png.py results/render_f10/frame_00003.bmp [...]"""
import struct
import sys
import zlib


def convert(path):
    data = open(path, 'rb').read()
    offset, = struct.unpack_from('<I', data, 10)
    width, height = struct.unpack_from('<ii', data, 18)
    bpp, = struct.unpack_from('<H', data, 28)
    assert bpp == 16, path
    rows = []
    for y in range(abs(height)):
        src = height - 1 - y if height > 0 else y
        line = bytearray([0])
        base = offset + src * width * 2
        for x in range(width):
            p, = struct.unpack_from('<H', data, base + 2 * x)
            for v in ((p >> 10) & 31, (p >> 5) & 31, p & 31):
                line.append(v << 3 | v >> 2)
        rows.append(bytes(line))

    def chunk(kind, body):
        c = struct.pack('>I', len(body)) + kind + body
        return c + struct.pack('>I', zlib.crc32(kind + body) & 0xFFFFFFFF)

    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, abs(height), 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b'')
    out = path[:-4] + '.png'
    open(out, 'wb').write(png)
    print(out)


for arg in sys.argv[1:]:
    convert(arg)
