"""Build eslite/assets/image_manifest.tsv: every image path of Endless Sky v0.11.4
with its pixel size, read from the file headers only (HTTP range requests to
raw.githubusercontent.com: 8 bytes of a PNG, the first 64 KB of a JPEG).

The images themselves are not downloaded. The list of paths comes from the
partial clone's tree (git ls-tree), which has no image blobs.

Usage:  python -I image_manifest.py <es-clone-dir> <out.tsv>
"""
import concurrent.futures
import subprocess
import sys
import urllib.parse
import urllib.request

TAG = "v0.11.4"
BASE = f"https://raw.githubusercontent.com/endless-sky/endless-sky/{TAG}/"


def fetch(path, first, last):
    url = BASE + urllib.parse.quote(path, safe="/")
    req = urllib.request.Request(url, headers={"Range": f"bytes={first}-{last}",
                                               "User-Agent": "es-manifest"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def png_size(path):
    b = fetch(path, 16, 23)
    return int.from_bytes(b[0:4], "big"), int.from_bytes(b[4:8], "big")


def jpg_size(path):
    data = fetch(path, 0, 65535)
    i = 2
    while i + 9 < len(data):
        if data[i] != 0xFF:
            i += 1
            continue
        marker = data[i + 1]
        if marker in (0xD8, 0x01) or 0xD0 <= marker <= 0xD7:
            i += 2
            continue
        seglen = int.from_bytes(data[i + 2:i + 4], "big")
        if marker in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7, 0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
            h = int.from_bytes(data[i + 5:i + 7], "big")
            w = int.from_bytes(data[i + 7:i + 9], "big")
            return w, h
        i += 2 + seglen
    return 0, 0


def size_of(path):
    ext = path.rsplit(".", 1)[-1].lower()
    try:
        if ext == "png":
            return path, *png_size(path)
        if ext in ("jpg", "jpeg"):
            return path, *jpg_size(path)
    except Exception as e:  # report and keep going
        print(f"error {path}: {e}", file=sys.stderr)
    return path, 0, 0


def main():
    clone, out = sys.argv[1], sys.argv[2]
    paths = subprocess.run(["git", "-C", clone, "ls-tree", "-r", "--name-only", "HEAD", "images"],
                           capture_output=True, text=True, check=True).stdout.splitlines()
    paths = [p for p in paths if p.rsplit(".", 1)[-1].lower() in ("png", "jpg", "jpeg", "avif")]
    with concurrent.futures.ThreadPoolExecutor(max_workers=32) as ex:
        rows = list(ex.map(size_of, paths))
    rows.sort()
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# path\twidth\theight  (Endless Sky " + TAG + ", from image headers)\n")
        for p, w, h in rows:
            f.write(f"{p}\t{w}\t{h}\n")
    bad = sum(1 for _, w, h in rows if not w or not h)
    print(f"{len(rows)} images, {bad} without a size, {sum(w * h for _, w, h in rows) / 1e6:.1f} Mpx")


if __name__ == "__main__":
    main()
