"""tools/audit_pack.py against small synthetic packs and a synthetic disc (no game data)."""
import hashlib
import io
import random
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

TOOL = Path(__file__).resolve().parents[1] / "tools" / "audit_pack.py"


class AuditPack(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        rng = random.Random(7)
        self.user = [rng.randbytes(2048) for _ in range(40)]
        sectors = b"".join(bytes(15) + b"\2" + bytes(8) + u + bytes(2352 - 24 - 2048) for u in self.user)
        (self.dir / "disc.bin").write_bytes(sectors)
        (self.dir / "game.toml").write_text('[game]\nload_address = "0x80010000"\ntext_size = "0x00010000"\n', encoding="utf-8")
        self.pack = self.dir / "pack"
        (self.pack / "engine").mkdir(parents=True)
        self.clean = b"\0\1" + random.Random(8).randbytes(5000)
        (self.pack / "engine" / "a.obj").write_bytes(self.clean)

    def audit(self, *more, target=None):
        r = subprocess.run([sys.executable, "-I", str(TOOL), str(target or self.pack), "--disc", str(self.dir / "disc.bin"),
                            "--toml", str(self.dir / "game.toml"), *map(str, more)], capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr

    def test_clean(self):
        code, text = self.audit()
        self.assertEqual(code, 0, text)
        self.assertEqual(text.count(": found"), 3)

    def test_disc_bytes_are_named_with_their_file(self):
        (self.pack / "engine" / "b.bin").write_bytes(self.clean[:700] + self.user[3][100:140] + b"\0" * 50)
        code, text = self.audit()
        self.assertEqual(code, 1, text)
        self.assertRegex(text, r"disc bytes: engine/b\.bin: 4\d bytes")
        self.assertNotIn("a.obj", text)

    def test_disc_bytes_inside_a_zip_in_a_zip(self):
        inner = io.BytesIO()
        with zipfile.ZipFile(inner, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("deep.dat", self.user[9][:64])
        target = self.dir / "pack.zip"
        with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("pack/x.zip", inner.getvalue())
        code, text = self.audit(target=target)
        self.assertEqual(code, 1, text)
        self.assertIn("pack/x.zip!deep.dat", text)
        self.assertIn("sha256 " + hashlib.sha256(target.read_bytes()).hexdigest(), text.splitlines())

    def test_known_file_is_not_compared_but_still_read(self):
        known = self.dir / "official.bin"
        known.write_bytes(self.user[5][:200])
        (self.pack / "copy.bin").write_bytes(known.read_bytes())
        self.assertEqual(self.audit("--known", known)[0], 0)
        self.assertEqual(self.audit()[0], 1)
        known.write_bytes(b"\0func_80012344\0")
        (self.pack / "copy.bin").write_bytes(known.read_bytes())
        self.assertEqual(self.audit("--known", known)[0], 1)

    def test_translated_function_in_a_binary(self):
        (self.pack / "engine" / "c.obj").write_bytes(self.clean + b"\0func_80012344\0")
        code, text = self.audit()
        self.assertEqual(code, 1, text)
        self.assertIn("game code: engine/c.obj", text)

    def test_function_outside_the_game_is_fine(self):
        (self.pack / "engine" / "c.obj").write_bytes(self.clean + b"\0func_BFC00000\0func_80030000\0")
        self.assertEqual(self.audit()[0], 0)

    def test_c_files(self):
        names = ["func_%08X" % (0x80010000 + 4 * i) for i in range(6)]
        (self.pack / "hook.h").write_text("/* " + names[0] + " */\n", encoding="utf-8")
        self.assertEqual(self.audit()[0], 0)
        (self.pack / "full.c").write_text("".join(f"void {n}(void);\n" for n in names), encoding="utf-8")
        self.assertEqual(self.audit()[0], 1)

    def test_private_paths(self):
        for text in (b'"C:\\\\Users\\\\somebody\\\\x"', b"c:/users/somebody/x", "C:\\Users\\somebody\\x".encode("utf-16-le"),
                     b"/home/somebody/x"):
            (self.pack / "p.json").write_bytes(text)
            code, out = self.audit()
            self.assertEqual(code, 1, (text, out))
            self.assertIn("private path: p.json", out)
        for text in (b"C:/Users/...", b"C:\\Users\\runneradmin\\x", b"/home/..."):
            (self.pack / "p.json").write_bytes(text)
            self.assertEqual(self.audit()[0], 0, text)
        (self.pack / "p.json").write_bytes(b"made by Ann Example")
        self.assertEqual(self.audit("--private", "ann example")[0], 1)

    def test_bad_input(self):
        self.assertEqual(self.audit(target=self.dir / "none")[0], 2)
        empty = self.dir / "empty"
        empty.mkdir()
        self.assertEqual(self.audit(target=empty)[0], 2)


if __name__ == "__main__":
    unittest.main()
