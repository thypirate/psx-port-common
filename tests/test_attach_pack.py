"""kit/attach_translate_pack.py with a small synthetic pack and a stand-in for the GitHub CLI (offline)."""
import contextlib
import hashlib
import io
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "kit"), str(ROOT / "tests")]
import attach_translate_pack as attach  # noqa: E402
from test_release_assets import PACK, checksum  # noqa: E402

NOTES = ("\n### Added\n\n- Something.\n\n## Downloads: build kits\n\n"
         "These archives do **not** contain the game. Each is the source at this tag.\n\n| Platform | File |\n")
KIT = "Example-v1-windows-x64-build-kit.zip"


class AttachPack(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        (self.dir / "packaging").mkdir()
        (self.dir / "packaging/port.env").write_text("PRODUCT=Example\nNOTES_DISC=Example (USA) disc dump\n", encoding="utf-8")
        listed = {name: hashlib.sha256(data).hexdigest() for name, data in PACK.items()}
        meta = {"format": 1, "product": "Example", "version": "1", "files": listed, "exe": "Example_Recompiled.exe",
                "link": {"inputs": ["@game-dispatch", "@game-full"]}}
        self.pack = self.dir / "Example-v1-windows-x64-translate.zip"
        with zipfile.ZipFile(self.pack, "w") as archive:
            for name, data in {**PACK, "engine/pack.json": json.dumps(meta).encode()}.items():
                archive.writestr("Example-1-translate/" + name, data)
        checksum(self.pack)
        self.log = self.dir / "audit.log"
        self.good = ["pack: 9 files", "sha256 " + hashlib.sha256(self.pack.read_bytes()).hexdigest(), "control, disc bytes: found",
                     "control, game code: found", "control, private paths: found", "clean"]
        self.release = {"assets": [{"name": KIT}], "body": NOTES, "isDraft": False}
        self.commits = {"release": "a" * 40, "run": "a" * 40}
        self.calls = []
        real = attach.gh
        attach.gh = self.gh
        self.addCleanup(setattr, attach, "gh", real)

    def gh(self, *args):
        self.calls.append(args)
        if args[:2] == ("release", "view"):
            return json.dumps(self.release)
        if args[0] == "api":
            return json.dumps({"sha": self.commits["release"]})
        if args[:2] == ("run", "view"):
            return json.dumps({"headSha": self.commits["run"]})
        if args[:2] == ("release", "edit"):
            self.notes = Path(args[args.index("--notes-file") + 1]).read_text(encoding="utf-8")
        return ""

    def attach(self, *more, log=None):
        self.calls.clear()
        self.log.write_text("\n".join(self.good if log is None else log), encoding="utf-8")
        with contextlib.redirect_stdout(io.StringIO()) as out:
            attach.main([str(self.pack), "--audit-log", str(self.log), "--run", "7", "--repo", "a/b", "--root", str(self.dir), *more])
        return out.getvalue()

    def changes(self):
        return [c[:2] for c in self.calls if c[:2] in (("release", "upload"), ("release", "edit"), ("workflow", "run"))]

    def test_shows_first_and_publishes_only_when_told(self):
        self.assertIn("Nothing was changed", self.attach())
        self.assertEqual(self.changes(), [])
        self.attach("--publish")
        self.assertEqual(self.changes(), [("release", "upload"), ("release", "edit"), ("workflow", "run")])
        upload = next(c for c in self.calls if c[:2] == ("release", "upload"))
        self.assertEqual(upload[2:5], ("v1", str(self.pack), str(self.pack) + ".sha256"))
        self.assertIn("`Example-v1-windows-x64-translate.zip`, the translation pack", self.notes)
        self.assertIn("**your own** Example (USA) disc dump", self.notes)
        self.assertTrue(self.notes.startswith("\n### Added\n\n- Something.\n\n## Downloads\n"))
        self.assertIn("### Build kits\n\nThe build kits do **not** contain the game either. Each is the source", self.notes)

    def refused(self, text, **kw):
        with self.assertRaisesRegex(ValueError, text):
            self.attach("--publish", **kw)
        self.assertEqual(self.changes(), [])

    def test_audit_log_must_fit(self):
        g = self.good
        self.refused("not about this file", log=[g[0], "sha256 " + "0" * 64, *g[2:]])
        for n in (2, 3, 4):
            self.refused("control", log=[*g[:n], g[n].replace("found", "NOT FOUND"), *g[n + 1:]])
        self.refused("clean", log=[*g[:5], "NOT CLEAN: 1 finding(s)"])
        self.refused("not about this file", log=[])

    def test_release_must_fit(self):
        for change, text in (({"isDraft": True}, "draft"), ({"assets": []}, "no Windows kit"),
                             ({"assets": [{"name": KIT}, {"name": self.pack.name}]}, "already has"),
                             ({"body": "Other notes"}, "release notes")):
            with self.subTest(text):
                keep, self.release = self.release, {**self.release, **change}
                self.refused(text)
                self.release = keep
        self.commits["run"] = "b" * 40
        self.refused("built commit")

    def test_changed_pack(self):
        with zipfile.ZipFile(self.pack, "a") as archive:
            archive.writestr("Example-1-translate/mods/late.txt", b"x")
        self.refused("SHA-256")
        checksum(self.pack)
        self.refused("not about this file")
        self.good[1] = "sha256 " + hashlib.sha256(self.pack.read_bytes()).hexdigest()
        self.refused("differ from engine/pack.json")

    def test_notes_texts_are_the_workflows(self):
        workflow = (ROOT / ".github/workflows/kit-release.yml").read_text(encoding="utf-8")
        self.assertEqual(workflow.count(attach.KITS_HEADING), 1)
        self.assertEqual(workflow.count(attach.KITS_START), 1)


if __name__ == "__main__":
    unittest.main()
