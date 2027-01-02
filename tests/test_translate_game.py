"""kit/translate_game.py with the compiler and the translation replaced by stand-ins."""
import collections
import contextlib
import hashlib
import io
import json
import sys
import time
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "kit"))
import translate_game as tg


class TranslateGame(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve() / "pa ck"
        for name, text in {"engine/parts/000-a.obj": "part", "engine/cache/llvmcache-1": "result", "product/game.toml": "x",
                           "product/overlay_toolchain/python/python313._pth": "own", "python/python.exe": "py",
                           "python/python313._pth": "pack"}.items():
            (self.root / name).parent.mkdir(parents=True, exist_ok=True)
            (self.root / name).write_text(text, encoding="utf-8")
        self.write_pack()
        self.disc = self.root.parent / "d.cue"
        self.disc.write_text("disc", encoding="utf-8")
        self.sources = {"G_full_0.c": "int a;", "G_full_1.c": "int b;", "G_dispatch.c": "int c;"}
        self.calls, self.break_on = [], None

    def write_pack(self, **more):
        files = {f.relative_to(self.root).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
                 for f in self.root.rglob("*") if f.is_file() and f.name != "pack.json"}
        (self.root / "engine" / "pack.json").write_text(json.dumps({
            "format": 1, "version": "1.0.0", "exe": "Game.exe", "disc_bytes": 1, "compile": ["-O3"], "files": files,
            "game": {"full_glob": "G_full_*.c", "dispatch": "G_dispatch.c"},
            "link": {"flags": [], "inputs": ["@game-full", "@game-dispatch", "parts/000-a.obj", "-lx"]}, **more}), encoding="utf-8")

    def fake_translate(self, root, pack, disc, skip_hash, progress):
        folder = root / "translate" / "generated"
        folder.mkdir(parents=True, exist_ok=True)
        for name, text in self.sources.items():
            (folder / name).write_text(text, encoding="utf-8")
        return sorted(folder.glob("G_full_*.c")), folder / "G_dispatch.c"

    def fake_run(self, cmd, root, what, cwd=None):
        self.calls.append(what)
        if self.break_on and self.break_on in what:
            raise tg.Failed("broken")
        out = Path(cmd[cmd.index("-o") + 1])
        out.write_text("built", encoding="utf-8")
        if what == "linking the game":
            self.response = (root / "work" / "link.rsp").read_text(encoding="utf-8").splitlines()
            self.cache = [f.name for f in (root / "work" / "cache").iterdir()]

    def go(self, *more):
        self.calls, out = [], io.StringIO()
        with patch.object(tg, "__file__", str(self.root / "translate_game.py")), patch.object(tg, "run", self.fake_run), \
                patch.object(tg, "translate", self.fake_translate), contextlib.redirect_stdout(out), \
                patch.object(sys, "argv", ["translate_game.py", "--disc", str(self.disc), "--json-progress", "--jobs", "1", *more]):
            code = tg.main()
        return code, [json.loads(line) for line in out.getvalue().splitlines()]

    def test_whole_run(self):
        code, events = self.go()
        self.assertEqual(code, 0, events)
        game = self.root / "game"
        self.assertEqual(events[-1]["exe"], str(game / "Game.exe"))
        self.assertEqual([Path(r.strip('"')).name for r in self.response],
                         ["G_full_0.c.obj", "G_full_1.c.obj", "G_dispatch.c.obj", "000-a.obj", "-lx"])
        self.assertEqual(self.cache, ["llvmcache-1"])
        self.assertEqual((game / "overlay_toolchain/python/python313._pth").read_text(encoding="utf-8"), "own")
        self.assertTrue((game / "overlay_toolchain/python/python.exe").is_file())
        self.assertIn(str(self.root / "compiler"), (game / "overlay_toolchain/compiler.txt").read_text(encoding="utf-8"))
        self.assertFalse((self.root / "work").exists() or (self.root / "translate/generated").exists())
        parts = [e["pct"] for e in events if e["event"] == "phase"]
        self.assertEqual(parts, sorted(parts))

    def test_goes_on_after_a_stop(self):
        self.break_on = "linking"
        code, events = self.go()
        self.assertEqual((code, events[-1]["event"]), (1, "error"))
        self.assertFalse((self.root / "game").exists())
        self.break_on = None
        self.assertEqual(self.go("--keep-work")[0], 0)
        self.assertEqual(self.calls, ["linking the game"])
        self.sources["G_full_1.c"] = "int changed;"
        self.assertEqual(self.go("--keep-work")[0], 0)
        self.assertEqual(self.calls, ["compiling G_full_1.c", "linking the game"])
        self.write_pack(compile=["-O2"])
        self.assertEqual(self.go()[0], 0)
        self.assertEqual(len(self.calls), 4)

    def test_half_written_object_is_not_used(self):
        self.break_on = "G_full_1"
        self.assertEqual(self.go()[0], 1)
        self.assertFalse((self.root / "work/obj/G_full_1.c.obj").exists())

    def test_damaged_pack(self):
        (self.root / "engine/parts/000-a.obj").write_text("other", encoding="utf-8")
        code, events = self.go()
        self.assertEqual(code, 2)
        self.assertIn("000-a.obj", events[-1]["message"])
        (self.root / "engine/pack.json").unlink()
        self.assertEqual(self.go()[0], 2)

    def test_no_disc_and_no_space(self):
        with patch.object(tg.shutil, "disk_usage", lambda p: collections.namedtuple("U", "free")(5)):
            self.assertEqual(self.go()[0], 4)
        self.disc.unlink()
        self.assertEqual(self.go()[0], 3)

    def test_lines_fit_the_setup_program(self):
        """It looks for "key":"value" without spaces, one object per line, and knows no escapes but a quote and a backslash."""
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            tg.Progress(True).error("cannot open\nD:\\J\u00f6rg\\disc.cue", 1)
        line = out.getvalue()
        self.assertEqual(line.count("\n"), 1)
        self.assertTrue(line.startswith('{"event":"error","message":"Cannot open D:'))
        self.assertIn("J\u00f6rg", line)
        self.assertNotIn("\\u", line)

    def test_time_left(self):
        self.assertEqual([tg.time_left(s) for s in (-3, 12, 54, 58, 100, 200)],
                         ["Almost done.", "About 10 seconds left.", "About 55 seconds left.", "About 1 minute left.",
                          "About 2 minutes left.", "About 3 minutes left."])

    def test_time_left_while_linking(self):
        """Measured links of Road Rash 3D: seconds since the start, results so far (of 229)."""
        runs = {(8, 15): (21, {1: 1, 3: 26, 5: 54, 7: 91, 9: 112, 11: 139, 13: 174, 15: 215, 17: 227, 19: 227}),
                (20, 3): (39, {2: 3, 6: 13, 10: 28, 14: 45, 18: 69, 22: 95, 26: 123, 30: 150, 34: 185, 38: 228}),
                (52, 1): (83, {4: 0, 12: 6, 20: 33, 28: 63, 36: 95, 44: 117, 52: 136, 60: 158, 68: 182, 76: 212})}
        for (compiling, jobs), (real, seen) in runs.items():
            expected, progress, last = tg.link_time(compiling, jobs), tg.Progress(True), None
            self.assertLess(abs(expected - real), 0.2 * real)
            for gone, results in seen.items():
                left = progress.left(tg.link_left(gone, results / 229, expected))
                self.assertLess(abs(left - (real - gone)), 13, (jobs, gone))
                self.assertGreater(left, 0)
                self.assertTrue(last is None or left <= last, (jobs, gone))
                last = left

    def test_time_left_goes_up_only_when_far_too_low(self):
        progress = tg.Progress(True)
        self.assertEqual([progress.left(s) for s in (40, 30, 50, 29, 60)], [40, 30, 30, 29, 60])

    def test_link_progress_never_ends_early(self):
        out, seen = io.StringIO(), iter(range(10**6))
        with patch.object(tg.threading.Event, "wait", lambda self, t=None: self.is_set() or time.sleep(0.002)), \
                contextlib.redirect_stdout(out):
            with tg.watching(tg.Progress(True), "link", lambda: min(1.0, next(seen) / 20), 0.05, "Linking."):
                time.sleep(0.3)
        parts = [json.loads(line)["pct"] for line in out.getvalue().splitlines()]
        self.assertGreater(len(parts), 30)
        self.assertEqual(parts, sorted(parts))
        self.assertLess(parts[-1], tg.PHASES["link"][1])

    def test_wrong_disc_is_said_plainly(self):
        tool = self.root / "translate/psxrecomp/psxrecomp_cli.py"
        tool.parent.mkdir(parents=True, exist_ok=True)
        tool.write_text("import sys\nprint('{\"event\": \"error\", \"message\": \"digests differ\"}')\nsys.exit(3)\n",
                        encoding="utf-8")
        with self.assertRaises(tg.Failed) as caught:
            tg.translate(self.root, {}, self.disc, False, tg.Progress(True))
        self.assertEqual(caught.exception.code, 3)
        self.assertIn("not the disc", str(caught.exception))
        self.assertIn("digests differ", str(caught.exception))


if __name__ == "__main__":
    unittest.main()
