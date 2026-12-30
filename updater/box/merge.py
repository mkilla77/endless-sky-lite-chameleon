"""ART.PAK and its table from the pictures (mkart) and the sounds (mksound.py), as eslite/tools/mergeart.sh does it, plus pictures taken over from the program's own version.
merge.py PICTURES SOUNDS OLD KEPT.txt OUT        OLD: folder with ART.PAK and art.tsv of the program's version; KEPT.txt: the names to take from there"""
import os, shutil, sys

pic, snd, old, kept, out = sys.argv[1:]


def table(path):
    with open(path, encoding="utf-8") as f:
        return [l.rstrip("\n") for l in f]


def moved(line, by):                                                           # name TAB width height frames SECTOR bytes ...
    name, rest = line.split("\t")
    r = rest.split(" ")
    return "%s\t%s" % (name, " ".join(r[:3] + [str(int(r[3]) + by)] + r[4:5]))


lines = table(os.path.join(pic, "art.tsv"))
with open(os.path.join(out, "ART.PAK"), "wb") as f:
    for part, name in ((pic, "ART.PAK"), (snd, "sound.bin")):
        at = f.tell() // 512
        with open(os.path.join(part, name), "rb") as g:
            shutil.copyfileobj(g, f, 1 << 22)
        if part == snd:
            lines += [moved(l, at) for l in table(os.path.join(snd, "sound.tsv")) if l]
    names = set(table(kept)) - {""}
    names |= {"cover:" + n for n in names}
    for l in table(os.path.join(old, "art.tsv")):
        if l.startswith("#") or l.split("\t")[0] not in names:
            continue
        sector, size = (int(x) for x in l.split("\t")[1].split(" ")[3:5])
        with open(os.path.join(old, "ART.PAK"), "rb") as g:
            g.seek(sector * 512)
            record = g.read(1536 + size)
        lines.append(moved(l, f.tell() // 512 - sector))
        f.write(record + bytes(-len(record) % 512))
with open(os.path.join(out, "art.tsv"), "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(lines) + "\n")
print("%d pictures and sounds, %d taken over from the program's own version" % (len(lines) - 1, len([n for n in names if not n.startswith("cover:")])))
