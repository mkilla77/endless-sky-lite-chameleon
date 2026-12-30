"""What our program does not understand in a release: all its warnings, put together by keyword, with the files they come from."""
import collections, os, re
from .project import PROGRAM_DATA, UPDATER

KNOWN = os.path.join(UPDATER, "base", "known.txt")                             # what it already says about its own version
STAMP = re.compile(r"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d \| \w \| ")
TOKEN = re.compile(r'"([^"]*)"|`([^`]*)`|(\S+)')


def tokens(line):
    return [a or b or c for a, b, c in TOKEN.findall(line)]


def records(path):
    """[(message, [trace lines])]: the log has the message and every line of its trace as separate entries."""
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for r in f.read().split("\x1e"):
            r = STAMP.sub("", r).rstrip("\n")
            if not r.strip():
                continue
            if out and re.match(r"L\d+: ", r):
                out[-1][1].append(r)
            else:
                out.append((r, []))
    return out


def _files(release_data, folders):
    """(line number, words of the line) -> file, for all top lines of the data in use."""
    where = {}
    for d in folders:
        for root, _, names in os.walk(d) if os.path.isdir(d) else [(os.path.dirname(d), [], [os.path.basename(d)])]:
            for n in names:
                if n.endswith(".txt"):
                    with open(os.path.join(root, n), encoding="utf-8", errors="replace") as f:
                        for i, l in enumerate(f, 1):
                            if l[0] not in "\t #\r\n":
                                where.setdefault((i, tuple(tokens(l))), os.path.relpath(os.path.join(root, n), release_data).replace(os.sep, "/"))
    return where


class Unknown:
    """One keyword that our program does not know."""
    def __init__(self, kind, word):
        self.kind, self.word, self.count, self.places, self.lost = kind, word, 0, collections.OrderedDict(), False


def describe(message, trace):
    """(kind, keyword) in plain words."""
    last = tokens(trace[-1].split(": ", 1)[1]) if trace else []
    m = message.rstrip(":")
    if m.startswith("Skipping unrecognized root object"):
        return "new kind of entry", last[0] if last else "?"
    if m.startswith("Skipping unrecognized") and last:
        return "new keyword", last[0] if len(last[0]) > 3 else " ".join(last[:2])
    if "Unsupported assignment operator" in m and last:
        return "new instruction", " ".join(last[:2])
    if m.startswith("Cannot convert value") and last:
        return "new value", "%s %s" % (last[0], " ".join(last[1:2]))
    return "other", re.sub(r'\s+', " ", message)


def unknown(log, release, base=True):
    """[Unknown], the most frequent first. base: without those that also come with the program's own version."""
    known = set()
    if base and os.path.exists(KNOWN):
        with open(KNOWN, encoding="utf-8") as f:
            known = {l.rstrip("\n") for l in f}
    data = os.path.join(release.folder, "data")
    left = set(release.exclude.replace("data/", "").split(","))
    where = _files(data, [os.path.join(data, n) for n in os.listdir(data) if n not in left and n not in ("_ui", "gamerules.txt")])   # those two always come from the program
    found = {}
    for message, trace in records(log):
        kind, word = describe(message, trace)
        if kind + "\t" + word in known:
            continue
        u = found.setdefault((kind, word), Unknown(kind, word))
        u.count += 1
        if trace:
            n, text = trace[0].split(": ", 1)
            name = " ".join(tokens(text))
            u.places.setdefault((where.get((int(n[1:]), tuple(tokens(text))), "?"), name), 0)
    before = set()                                                             # the words of the program's own data: a word that worked there and is skipped now is worse than a new one
    for d, _, names in os.walk(PROGRAM_DATA):
        for n in names:
            if n.endswith(".txt"):
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    before.update(t[0] for t in map(tokens, f) if t)
    for u in found.values():
        u.lost = u.kind == "new keyword" and u.word in before
    return sorted(found.values(), key=lambda u: (not u.lost, -u.count, u.word))


def save_known(log):
    os.makedirs(os.path.dirname(KNOWN), exist_ok=True)
    with open(KNOWN, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(sorted({"%s\t%s\n" % describe(m, t) for m, t in records(log)})))


def text(list_, names=3):
    """Lines for the report."""
    out = []
    for u in list_:
        places = ["%s (%s)" % (n, f) if f != "?" else n for f, n in list(u.places)[:names]]
        more = len(u.places) - names
        out.append("  %-17s %-34s %4d x%s" % ("no longer works" if u.lost else u.kind, u.word if len(u.word) < 200 else u.word[:200] + "...", u.count, ("  in " + ", ".join(places) + (" and %d more" % more if more > 0 else "")) if places else ""))
    return out
