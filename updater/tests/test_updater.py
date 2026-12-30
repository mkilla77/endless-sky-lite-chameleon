"""Quick tests without Docker and without the internet:  python -m unittest discover -s tests   (in the folder updater)"""
import io, json, os, struct, sys, tempfile, unittest, zipfile
from unittest import mock
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from eslup import card, content, github, job, pictures, release, words
from eslup.project import Problem, Stopped


def put(folder, name, data=b"x"):
    p = os.path.join(folder, *name.split("/"))
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())
    return p


def get(folder, name):
    with open(os.path.join(folder, *name.split("/")), "rb") as f:
        return f.read()


def small_release(folder, version="0.11.5"):
    for n, t in (("credits.txt", "Endless Sky\nversion %s\n" % version), ("copyright", "c"), ("license.txt", "l"), ("data/human/ships.txt", 'ship "A"\n\tcost 5\n'), ("data/map.txt", "system X\n"),
                 ("data/_ui/interfaces.txt", "color a\n"), ("data/hai/hai.txt", "ship H\n"), ("images/a.png", "p"), ("sounds/a.wav", "w")):
        put(folder, n, t)
    return folder


class Temp(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.new, self.card = os.path.join(t.name, "new"), os.path.join(t.name, "card")
        os.makedirs(self.new)
        os.makedirs(self.card)


class Card(Temp):
    def fill(self):
        big = os.urandom(3 << 20)
        put(self.new, "ESLITE/ART.PAK", big + b"1")
        put(self.new, "ESLITE/DATA.PAK", b"same")
        put(self.new, "ESLITE.BIN", b"new")
        put(self.card, "ESLITE/ART.PAK", big + b"2")                           # same size, other content
        put(self.card, "ESLITE/DATA.PAK", b"same")
        put(self.card, "ESLITE/PILOT.TXT", b"the user's own file")
        return card.compare(self.new, self.card)

    def test_only_changed_files(self):
        self.assertEqual([(n.replace("\\", "/"), w) for n, _, w in self.fill()], [("ESLITE.BIN", "new"), ("ESLITE/ART.PAK", "changed")])

    def test_copy(self):
        plan = self.fill()
        before = os.stat(os.path.join(self.card, "ESLITE", "DATA.PAK")).st_mtime_ns
        card.copy(self.new, self.card, plan)
        for n in ("ESLITE.BIN", "ESLITE/ART.PAK", "ESLITE/DATA.PAK"):
            self.assertEqual(get(self.new, n), get(self.card, n))
        self.assertEqual(before, os.stat(os.path.join(self.card, "ESLITE", "DATA.PAK")).st_mtime_ns)
        self.assertEqual(get(self.card, "ESLITE/PILOT.TXT"), b"the user's own file")
        self.assertEqual(card.compare(self.new, self.card), [])
        self.assertEqual([n for n in card.files(self.card) if n.endswith(".new")], [])

    def test_a_card_that_writes_wrongly_keeps_the_old_files(self):
        plan, old = self.fill(), get(self.card, "ESLITE/ART.PAK")
        with mock.patch.object(card, "read_back", lambda path, *a: "0" * 64 if path.endswith("ART.PAK.new") else card.sha256(path)):
            with self.assertRaises(Problem):
                card.copy(self.new, self.card, plan)
        self.assertEqual(get(self.card, "ESLITE/ART.PAK"), old)
        self.assertEqual(sorted(n.replace("\\", "/") for n in card.files(self.card)), ["ESLITE/ART.PAK", "ESLITE/DATA.PAK", "ESLITE/PILOT.TXT"])

    def test_stop_while_copying(self):
        plan, old, n = self.fill(), get(self.card, "ESLITE/ART.PAK"), [0]

        def stop():
            n[0] += 1
            return n[0] > 3
        with self.assertRaises(Stopped):
            card.copy(self.new, self.card, plan, stop)
        self.assertEqual(get(self.card, "ESLITE/ART.PAK"), old)
        self.assertFalse(os.path.exists(os.path.join(self.card, "ESLITE.BIN")))

    def test_no_space(self):
        plan = self.fill()
        with mock.patch.object(card.shutil, "disk_usage", lambda p: mock.Mock(free=1000)):
            with self.assertRaisesRegex(Problem, "Nothing was changed"):
                card.copy(self.new, self.card, plan)

    def test_read_back(self):
        for size in (0, 1, 4096, (1 << 20) + 17):
            p = put(self.new, "f%d" % size, os.urandom(size))
            self.assertEqual(card.read_back(p), card.sha256(p))

    def test_version(self):
        self.assertEqual(card.version(self.card), (None, {}))
        put(self.card, "ESLITE/GAME.GAM")
        self.assertEqual(card.version(self.card)[0], "unknown")
        put(self.card, "ESLITE/CREDITS.TXT", "Endless Sky\nversion 0.11.4\n")
        self.assertEqual(card.version(self.card)[0], "0.11.4")
        put(self.card, "ESLITE/VERSION.TXT", "Endless Sky: 0.11.5\r\nProgram checksum: ab\r\n")
        self.assertEqual(card.version(self.card), ("0.11.5", {"Endless Sky": "0.11.5", "Program checksum": "ab"}))

    def test_wrong_targets(self):
        for bad in ("", os.path.join(self.card, "nothing"), small_release(self.new), job.WORK, os.path.dirname(os.path.dirname(job.WORK))):
            with self.assertRaises(Problem):
                card.check_target(bad)
        card.check_target(self.card)


class Release(Temp):
    def test_find(self):
        small_release(os.path.join(self.new, "inner"))
        put(self.new, "inner/data/newaliens/a.txt", "ship N\n")
        r = release.find(self.new)
        self.assertEqual((r.version, r.new_folders, r.gone_folders, r.exclude), ("0.11.5", ["newaliens"], [], "data/hai,data/newaliens"))

    def test_not_complete(self):
        small_release(self.new)
        os.remove(os.path.join(self.new, "license.txt"))
        with self.assertRaisesRegex(Problem, "license.txt"):
            release.find(self.new)

    def test_numbers(self):
        n = [release.number(x) for x in ("0.11.4", "0.11.5-alpha", "v0.11.5", "0.11.10", "0.12")]
        self.assertEqual(n, sorted(n))


class GitHub(Temp):
    A = {"name": "EndlessSky-win64-v0.11.5.zip", "size": 10, "digest": "sha256:ab", "browser_download_url": "https://github.com/endless-sky/endless-sky/releases/download/v0.11.5/EndlessSky-win64-v0.11.5.zip"}

    def offer(self, **more):
        return github.Offer({"tag_name": "v0.11.5", "published_at": "2027-01-02T03:04:05Z", "assets": [{**self.A, "name": "EndlessSky-win32-v0.11.5.zip"}, {**self.A, **more}]})

    def test_offer(self):
        o = self.offer()
        self.assertEqual((o.version, o.date, o.name, o.digest), ("0.11.5", "2027-01-02", self.A["name"], "ab"))
        for bad in ({"browser_download_url": "https://example.com/a.zip"}, {"name": "../win64.zip"}):
            with self.assertRaises(Problem):
                self.offer(**bad)

    def test_damaged_download(self):
        with mock.patch.object(github, "DOWNLOADS", self.new), mock.patch.object(github, "_get", lambda *a: io.BytesIO(b"0123456789")):
            with self.assertRaisesRegex(Problem, "damaged"):
                github.download(self.offer())
            self.assertEqual(card.files(self.new), [])
            with mock.patch.object(github, "_get", lambda *a: io.BytesIO(b"01234")):
                with self.assertRaisesRegex(Problem, "too early"):
                    github.download(self.offer())

    def test_good_download(self):
        import hashlib
        put(self.new, "v0.11.4/old.zip")
        with mock.patch.object(github, "DOWNLOADS", self.new), mock.patch.object(github, "_get", lambda *a: io.BytesIO(b"0123456789")):
            p = github.download(self.offer(digest="sha256:" + hashlib.sha256(b"0123456789").hexdigest()))
        self.assertEqual(card.files(self.new), [os.path.join("v0.11.5", self.A["name"])])
        self.assertTrue(p.endswith(".zip"))

    def test_unpack(self):
        small_release(self.new)
        p = os.path.join(self.card, "r.zip")
        with zipfile.ZipFile(p, "w") as z:
            for n in card.files(self.new):
                z.write(os.path.join(self.new, n), n)
            z.writestr("Endless Sky.exe", b"MZ")
            z.writestr("../../outside.txt", b"no")
        r = github.unpack(p)
        self.assertEqual(r.version, "0.11.5")
        self.assertFalse(os.path.exists(os.path.join(r.folder, "Endless Sky.exe")))
        self.assertFalse(os.path.exists(os.path.join(os.path.dirname(self.card), "outside.txt")))
        put(self.card, "bad.zip", b"not a zip")
        with self.assertRaises(Problem):
            github.unpack(os.path.join(self.card, "bad.zip"))


class Words(Temp):
    LOG = ["2026-01-01 00:00:00 | W | Skipping unrecognized attribute:", '2026-01-01 00:00:00 | W | L1: ship "A"', "2026-01-01 00:00:00 | W | L2:   \"cost\"\n",
           "2026-01-01 00:00:00 | W | Skipping unrecognized attribute:", '2026-01-01 00:00:00 | W | L1: ship "A"', "2026-01-01 00:00:00 | W | L3:   \"brand new thing\" 5\n",
           "2026-01-01 00:00:00 | W | Skipping unrecognized root object:", "2026-01-01 00:00:00 | W | L1: gizmo\n"]

    def test_all_are_listed(self):
        r = release.find(small_release(self.new))
        log = put(self.card, "log", "\x1e".join(self.LOG))
        u = words.unknown(log, r)
        self.assertEqual([(x.kind, x.word, x.lost, x.count) for x in u], [("new keyword", "cost", True, 1), ("new keyword", "brand new thing", False, 1), ("new kind of entry", "gizmo", False, 1)])
        self.assertEqual(list(u[0].places), [("human/ships.txt", "ship A")])
        self.assertIn("no longer works", words.text(u)[0])


class Content(Temp):
    def test_changes(self):
        old = content.join(['ship "A"\n\tcost 5\n\nmission M\n\tname x\n'])
        new = content.join(['ship "A"\n\tcost 7\n\nmission M\n\tname x\n\nmission "N 2"\n\tname y\n'])
        self.assertEqual(content.changes(old, old), [])
        c = content.changes(old, new)
        self.assertIn("0 new, 1 changed, 1 with another price", c[0])
        self.assertIn("1 new, 0 changed: new is N 2", c[1])

    def test_data_pak(self):
        t = b"ship Q\n\tcost 1\n"
        p = put(self.card, "D", struct.pack("<2I", 0x31445345, 1) + struct.pack("<3I", 0, 20, len(t)) + t)
        self.assertEqual(list(content.of_card(p)), [("ship", "Q")])


class Job(unittest.TestCase):
    def test_reasons(self):
        self.assertEqual(job.why("BAD round | exit 0  SCRIPT FAILED at step 5397, line 73: did not happen: system Arcturus "), '"system Arcturus" was expected and did not happen')
        self.assertEqual(job.why("BAD random1 | exit 1 did not reach its end "), "the game crashed")
        self.assertEqual(job.why("BAD random2 | exit 0 did not reach its end "), "the game stopped answering")

    def test_one_at_a_time(self):
        with tempfile.TemporaryDirectory() as t, mock.patch.object(job, "WORK", t):
            with job.Lock():
                with self.assertRaisesRegex(Problem, "already running"):
                    with job.Lock():
                        pass
            with job.Lock():
                pass

    def test_every_script_has_a_name(self):
        from eslup import convert
        self.assertEqual(set(job.MEANING), set(convert.SCRIPTS + [convert.LONG]))


class Whole(Temp):
    """The whole way from the choice to the card; only the conversion in Docker is replaced by a small one."""
    def go(self, answer=True, failed=(), warnings=(), version="0.11.4", again=False, room=4 << 20):
        if not again:
            small_release(self.new, version)
            self.asked, self.lines, self.made = [], [], 0

        def convert_(release, out, say, step, stop, scripts, tested):
            self.made += 1
            os.makedirs(out, exist_ok=True)
            for n in ("ESLITE.BIN", "ESLITE/GAME.GAM", "ESLITE/ART.PAK"):
                put(os.path.join(out, "card"), n, n)
            put(out, "used.log", "\x1e".join(warnings))
            return {"kept": [], "ready": "READY", "tests": {n: "BAD %s | exit 0  did not happen: menu " % n if n in failed else "ok %s | 28.0 pictures a second | 1500000" % n for n in scripts}, "heap": 0x1500000, "room": room,
                    "failed": list(failed)}
        ui = job.Ui()
        ui.report = self.lines.append
        ui.confirm = lambda title, text: (self.asked.append(text), answer)[1]
        w = os.path.join(os.path.dirname(self.new), "work")
        with (mock.patch.multiple(job, WORK=w, BUILD=os.path.join(w, "build")), mock.patch.object(job.box, "ready", lambda: None), mock.patch.object(job.github, "DOWNLOADS", os.path.join(w, "download")),
              mock.patch.object(job.github, "program_changes", lambda *a: {"files": 7, "more": False, "commits": 9}), mock.patch.object(job.convert, "make_tools", lambda *a: None), mock.patch.object(job.convert, "convert", convert_)):
            job.run(self.card, ui, self.new, long=False)

    def test_copied_after_yes_and_not_made_twice(self):
        self.go()
        self.assertEqual(len(self.asked), 1)
        self.assertEqual(len(card.files(self.card)), 4)
        self.assertEqual(card.version(self.card)[0], "0.11.4")
        self.assertTrue(job.Status(self.card, installed=release.find(self.new)).up_to_date)
        self.go(again=True)
        self.assertEqual((len(self.asked), self.made), (1, 1))
        self.assertIn("up to date", self.lines[-1])

    def test_no_means_no(self):
        self.go(answer=False)
        self.assertEqual((len(self.asked), card.files(self.card)), (1, []))

    def test_card_changed_while_the_question_is_open(self):
        class Swap:                                                            # the answer is Yes, but the folder is another one by then
            def __bool__(me):
                put(self.card, "ESLITE.BIN", b"another card")
                return True
        with self.assertRaisesRegex(Problem, "was changed while"):
            self.go(answer=Swap())
        self.assertEqual(card.files(self.card), ["ESLITE.BIN"])
        self.assertEqual(get(self.card, "ESLITE.BIN"), b"another card")

    def test_failed_test_copies_nothing(self):
        with self.assertRaises(job.Failed) as e:
            self.go(failed=["round", "menu"], warnings=Words.LOG, version="0.11.5")
        self.assertEqual((self.asked, card.files(self.card)), ([], []))
        for t in ("2 of 12 tests failed", "the title menu", '("cost")', "brought to version 0.11.5"):
            self.assertIn(t, str(e.exception))
        for t in ("NOT INCLUDED: 7 changed files since 0.11.4", "brand new thing", "FAILED the title menu"):
            self.assertIn(t, self.lines[0])

    def test_too_big_for_the_memory(self):
        with self.assertRaisesRegex(job.Failed, "no longer fits"):
            self.go(room=1 << 19)
        self.assertEqual((self.asked, card.files(self.card)), ([], []))

    def test_unknown_words_are_in_the_question(self):
        self.go(warnings=Words.LOG, version="0.11.5")
        self.assertIn("does not understand 3 new keywords", self.asked[0])


if __name__ == "__main__":
    unittest.main()
