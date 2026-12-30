"""What is new in the content: compares the texts on the card (DATA.PAK) with those of a release."""
import os, re, struct
from .words import tokens

KINDS = [("ship", "ships"), ("outfit", "outfits"), ("mission", "missions"), ("system", "systems"), ("planet", "planets"), ("fleet", "fleets"), ("event", "events"), ("government", "governments")]


def entries(text):
    """{(kind, name): text} of all entries of a data file; the same name twice is joined."""
    out, key, body = {}, None, []

    def end():
        if key:
            out[key] = out.get(key, "") + "\n".join(body)
    for l in text.replace("\r\n", "\n").split("\n"):
        if l and l[0] not in "\t #":
            end()
            t = tokens(l)
            key, body = (t[0], " / ".join(t[1:])), [l]
        elif l.strip() and not l.lstrip().startswith("#"):
            body.append(l.rstrip())
    end()
    return out


def join(texts):
    all_ = {}
    for t in texts:
        for k, v in entries(t).items():
            all_[k] = all_.get(k, "") + v
    return all_


def of_card(path):
    """All texts in a DATA.PAK (eslite/tools/mkgame.py)."""
    with open(path, "rb") as f:
        d = f.read()
    magic, n = struct.unpack_from("<2I", d)
    if magic != 0x31445345:
        raise ValueError("not a DATA.PAK")
    texts = []
    for i in range(n):
        _, pos, size = struct.unpack_from("<3I", d, 8 + 12 * i)
        texts.append(d[pos:pos + size].decode("utf-8", "replace"))
    return join(texts)


def of_release(release):
    """The texts our game uses; the screens and rules (data/_ui, gamerules.txt) belong to the program."""
    texts, data = [], os.path.join(release.folder, "data")
    for d, _, names in os.walk(data):
        top = os.path.relpath(d, data).split(os.sep)[0]
        if top == "_ui" or "data/" + top in release.exclude.split(","):
            continue
        for n in sorted(names):
            if n.endswith(".txt") and not (top == "." and n == "gamerules.txt"):
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    texts.append(f.read())
    return join(texts)


def price(text):
    m = re.search(r'^\t(?:\t)?"?cost"?\s+([\d.]+)', text, re.M)
    return float(m.group(1)) if m else None


def changes(old, new):
    """Lines for the report: what is new, changed, or has another price."""
    out = []
    for kind, plural in KINDS:
        n = {k[1]: v for k, v in new.items() if k[0] == kind}
        o = {k[1]: v for k, v in old.items() if k[0] == kind}
        fresh = sorted(k for k in n if k not in o)
        other = [k for k in n if k in o and n[k] != o[k]]
        cost = [k for k in other if kind in ("ship", "outfit") and price(n[k]) != price(o[k])]
        if fresh or other:
            out.append("  %-12s %d new, %d changed%s%s" % (plural, len(fresh), len(other), ", %d with another price" % len(cost) if cost else "",
                                                          (": new are " if len(fresh) > 1 else ": new is ") + ", ".join(fresh[:6]) + (" ..." if len(fresh) > 6 else "") if fresh else ""))
    return out
