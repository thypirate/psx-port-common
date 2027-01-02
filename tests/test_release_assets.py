"""Exercise the Bash entry point in a miniature port, offline."""
import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "kit"))
import pack_launcher

BASE = ["BUILD_FROM_DISC.txt", "recomplauncher.json", "play.sh", "build_from_disc.sh", "scripts/extra.py",
        "psxrecomp/generated/OpenBIOS_full.c", "psxrecomp/tests/oracle_dispatch.c", "psxrecomp/bios/openbios.bin"]


def checksum(path, marker=" *", newline="\n"):
    sidecar = Path(str(path) + ".sha256")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    sidecar.write_bytes((digest + marker + path.name + newline).encode())
    return sidecar

# The launcher file of a kit, as the ports write it, and the one that the builder makes of it.
KIT_LAUNCHER = {
    "format": 1, "name": "Example", "repo": "somebody/example",
    "inputs": [{"id": "game", "role": "game", "label": "Example (USA). Pick a .cue with its .bin beside it, or a .chd. Keep both.",
                "formats": [{"type": "file", "extensions": ["cue", "chd"]}], "check": {"ids": ["SLUS-00000"]}}],
    "prepare": {"program": ["Example.exe", "build_from_disc.sh"], "args": ["--prepare", "--disc={input:game}"],
                "env": {"CCACHE_DIR": "{data}/cache/ccache"}, "label": "Building",
                "done": ["{install}/build-release/psxrecomp_prepared.txt"]},
    "start": {"program": ["Example.exe", "play.sh"], "args": ["--disc", "{input:game}"], "env": {"RECOMP_UPDATE_CHECK": "0"}},
    "saves": ["{install}/saves/*.mcd"]}
PACK_LAUNCHER = pack_launcher.make(json.dumps(KIT_LAUNCHER), "Example.exe", "Example_Recompiled.exe")

# A small translation pack. Compiled files start with a zero byte; the build folder is GitHub's.
PACK = {"Example.exe": b"\0D:\\a\\_temp\\work\\src\\main.c\0", "LICENSE": b"x", "VERSION": b"1\n", "game.toml": b"x",
        "recomplauncher.json": PACK_LAUNCHER.encode(), "translate_game.py": b"x", "python/python.exe": b"\0D:\\a\\1\\b\\python.pdb\0", "python/LICENSE.txt": b"x",
        "compiler/bin/clang.exe": b"\0F:\\dd\\vctools\\crt\\x.c\0", "compiler/LICENSE.TXT": b"x",
        "bios/openbios.bin": b"\0x", "bios/OpenBIOS.LICENSE": b"x", "product/bios/openbios.bin": b"\0x",
        "product/assets/img/flags.png": b"x", "translate/psxrecomp/bios/openbios.bin": b"\0x",
        "translate/psxrecomp/generated/OpenBIOS_full.c": b"void func_BFC00000(void);\n",
        "translate/build-recompiler/psxrecomp-game.exe": b"\0x", "engine/parts/000-main.c.obj": b"\0D:/a/_temp/work/src/build\0",
        "translate/game.toml": b'[game]\nload_address = "0x80010000"\ntext_size = "0x00010000"\n'}


class AssetsTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.dist = self.root / "dist"
        self.dist.mkdir()
        (self.root / "packaging").mkdir()
        keys = "PRODUCT DISPLAY GAME ENV_PREFIX GAME_STEM DISC_SERIAL DISC_CUE DISC_PROMPT NOTES_DISC"
        (self.root / "packaging/port.env").write_text("".join(k + "=Example\n" for k in keys.split())
                                                       + "KIT_REQUIRED_FILES=scripts/extra.py\n")
        for folder in ("kit", "tools"):
            shutil.copytree(ROOT / folder, self.root / "port-common" / folder)

    def kit(self, version="1", files=BASE, linux=False):
        suffix = "linux-x64-build-kit.tar.gz" if linux else "macos-universal-build-kit.zip"
        path = self.dist / f"Example-v{version}-{suffix}"
        if linux:
            with tarfile.open(path, "w:gz") as archive:
                for name in files:
                    member = tarfile.TarInfo("kit/" + name)
                    member.size = 1
                    archive.addfile(member, io.BytesIO(b"x"))
        else:
            with zipfile.ZipFile(path, "w") as archive:
                for name in files:
                    archive.writestr("kit/" + name, b"x")
        return checksum(path)

    def run_script(self, ok, *args):
        env = os.environ.copy()
        env["PATH"] = str(Path(sys.executable).parent) + os.pathsep + env["PATH"]
        bash = "bash"
        if os.name == "nt":
            bash = str(Path(os.environ["ProgramFiles"]) / "Git/bin/bash.exe")
        result = subprocess.run([bash, *args], cwd=self.root, env=env,
                                text=True, capture_output=True)
        self.assertEqual(result.returncode, 0 if ok else 1, result.stdout + result.stderr)
        if not ok:
            self.assertIn("::error::", result.stderr)

    def test_known_bad_archive_with_correct_digest(self):
        sidecar = self.kit(linux=True)
        path = sidecar.with_suffix("")
        # Truncate just the gzip trailer, leaving the full tar directory readable.
        path.write_bytes(path.read_bytes()[:-4])
        checksum(path)
        self.verify(False)

    def test_required_programs_in_two_roots(self):
        sidecar = self.kit(files=[f for f in BASE if f != "play.sh"])
        path = sidecar.with_suffix("")
        with zipfile.ZipFile(path, "a") as archive:
            archive.writestr("other/play.sh", b"x")
        checksum(path)
        self.verify(False)

    def verify(self, ok):
        self.run_script(ok, "port-common/kit/check_release_assets.sh", "dist")

    def test_stage_and_archive_apply_same_policy(self):
        stage = self.root / "stage"
        shell = "source port-common/kit/port_env.sh && port_env_load . && port_check_kit stage stage"
        for name in BASE:
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"x")
        self.run_script(True, "-c", shell)
        for name in ("save.sav", "game_dispatch.c", "game_full.c", "psxrecomp/generated/OpenBIOS_extra_full.c"):
            path = stage / name
            path.write_bytes(b"x")
            self.run_script(False, "-c", shell)
            path.unlink()

    def test_windows_layout_and_missing_sidecar(self):
        path = self.dist / "Example-v1-windows-x64-build-kit.zip"
        for with_launcher in (False, True):
            with zipfile.ZipFile(path, "w") as archive:
                for name in BASE + ["bios/openbios.bin", "bios/OpenBIOS.LICENSE", "Build_From_Disc.cmd"]:
                    archive.writestr("kit/" + name, b"x")
                if with_launcher:
                    archive.writestr("kit/Example.exe", b"x")
            sidecar = checksum(path, "  ", "\r\n")
            self.verify(with_launcher)
        sidecar.unlink()
        self.verify(False)

    def test_valid_tar_and_zip_then_wrong_sidecar(self):
        a = self.kit()
        b = self.kit(linux=True)
        b.write_bytes(b.read_bytes().replace(b" *", b"  "))
        self.verify(True)
        b.write_bytes(a.read_bytes())
        self.verify(False)

    def windows_kit(self):
        path = self.dist / "Example-v1-windows-x64-build-kit.zip"
        with zipfile.ZipFile(path, "w") as archive:
            for name in [*BASE, "bios/openbios.bin", "Build_From_Disc.cmd", "Example.exe"]:
                archive.writestr("kit/" + name, b"x")
        checksum(path)

    def pack(self, change=None, late=None, version="1", inputs=("@game-dispatch", "@game-full")):
        """A pack next to its kit. `change` is in the builder's list of files, `late` came in afterwards."""
        files = {name: data for name, data in {**PACK, **(change or {})}.items() if data is not None}
        listed = {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}
        files["engine/pack.json"] = json.dumps({"format": 1, "product": "Example", "version": version, "files": listed,
                                                "exe": "Example_Recompiled.exe", "link": {"inputs": inputs}}).encode()
        path = self.dist / "Example-v1-windows-x64-translate.zip"
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in {**files, **(late or {})}.items():
                archive.writestr("Example-1-translate/" + name, data)
        return checksum(path)

    def test_translation_pack(self):
        sidecar = self.pack()
        self.verify(False)  # no kit beside it
        self.windows_kit()
        self.verify(True)
        sidecar.write_bytes(b"0" * 64 + sidecar.read_bytes()[64:])
        self.verify(False)
        sidecar.unlink()
        self.verify(False)

    def test_translation_pack_contents(self):
        self.windows_kit()
        code = b"\0func_80011234\0"
        for change in (
                {"engine/parts/001-x.obj": code}, {"engine/cache/llvmcache-1": code},
                {"translate/x.c": b"".join(b"void func_8001%04X(void);\n" % i for i in range(0, 20, 4))},
                {"engine/parts/001-x.obj": b"\0D:\\projects\\work\\src\0"}, {"engine/parts/001-x.obj": b"\0D:/projects/work/src\0"},
                {"Example.exe": "\0D:\\projects\\work\\src\0".encode("utf-16-le")},
                {"mods/readme.txt": b"see C:\\Users\\somebody\\file"}, {"python/x.pyd": b"\0C:/Users/somebody/x\0"},
                {"Example_Recompiled.exe": b"\0"}, {"product/other.exe": b"\0"}, {"game/x.txt": b"x"}, {"work/x.txt": b"x"},
                {"translate/generated/x.c": b"x"}, {"product/saves/card.txt": b"x"}, {"translate/disc.cue": b"x"},
                {"product/bios/scph1001.bin": b"x"}, {"product/assets/cover.png": b"x"}, {"docs/x.txt": b"x"},
                {"Example.exe": None}, {"compiler/LICENSE.TXT": None}, {"translate/game.toml": b"[game]\n"},
                {"recomplauncher.json": None}, {"recomplauncher.json": b"x"}, {"recomplauncher.json": json.dumps(KIT_LAUNCHER).encode()},
                {"recomplauncher.json": PACK_LAUNCHER.replace("game/saves", "saves").encode()},
                {"recomplauncher.json": PACK_LAUNCHER.replace('"cue"', '"cue", "chd"').encode()}):
            with self.subTest(change=str(change)[:70]):
                self.pack(change)
                self.verify(False)
        for more in (dict(late={"mods/late.txt": b"x"}), dict(version="2"), dict(inputs=("@game-dispatch", "parts/0.obj"))):
            with self.subTest(**more):
                self.pack(**more)
                self.verify(False)

    def test_pack_launcher_file(self):
        made, kit = json.loads(PACK_LAUNCHER), KIT_LAUNCHER
        self.assertEqual(made["inputs"][0]["label"], "Example (USA). Pick a .cue with its .bin beside it. Keep both.")
        self.assertEqual(made["inputs"][0]["formats"], [{"type": "file", "extensions": ["cue"]}])
        self.assertEqual(made["prepare"]["done"], ["{install}/game/Example_Recompiled.exe"])
        self.assertNotIn("env", made["prepare"])
        self.assertEqual(made["saves"], ["{install}/game/saves/*.mcd"])
        self.assertEqual(made["start"], {**kit["start"], "program": ["Example.exe"]})
        self.assertEqual({k: made[k] for k in ("format", "name", "repo")}, {k: kit[k] for k in ("format", "name", "repo")})
        # A kit without a prepare step gets one in its pack, and a text that this cannot change stops the build.
        plain = {k: v for k, v in kit.items() if k != "prepare"}
        self.assertEqual(json.loads(pack_launcher.make(json.dumps(plain), "Example.exe", "Example_Recompiled.exe")), made)
        for change in ({"saves": ["{data}/saves"]}, {"saves": []}, {"saves": ["{install}/build-release/card.mcd"]},
                       {"inputs": [{**kit["inputs"][0], "label": "A .cue or .chd file"}]}):
            with self.subTest(change=str(change)[:60]), self.assertRaises(ValueError):
                pack_launcher.make(json.dumps({**kit, **change}), "Example.exe", "Example_Recompiled.exe")

    def test_translation_pack_changed_after_the_build(self):
        self.windows_kit()
        path = self.pack().with_suffix("")
        with zipfile.ZipFile(path) as archive:
            files = {i.filename: archive.read(i) for i in archive.infolist()}
        files["Example-1-translate/LICENSE"] = b"y"
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in files.items():
                archive.writestr(name, data)
        checksum(path)
        self.verify(False)

    def test_orphan_multiple_and_bad_hash(self):
        a = self.kit()
        record = a.read_bytes()
        a.write_bytes(record * 2)
        self.verify(False)
        a.write_bytes(b"0" * 64 + record[64:])
        self.verify(False)
        a.write_bytes(record)
        (self.dist / "extra-build-kit.zip.sha256").write_bytes(record)
        self.verify(False)

    def test_pictures_need_the_allow_list(self):
        allowed = ["assets/psxrecomp.png", "assets/psxrecomp.ico", "assets/img/pad_analog.tga",
                   "psxrecomp/assets/psxrecomp.svg", "recomp-ui/assets/common/img/flags.png",
                   "recomp-ui/assets/consoles/psx/img/memcard.tga",
                   "psxrecomp/runtime/tests/fixtures/texture_images/rgba.png",
                   "psxrecomp/recompiler/lib/ELFIO/doc/images/callouts/1.gif"]
        self.kit(files=BASE + allowed)
        self.verify(True)
        # A README screenshot, another game in the framework docs, a cover, another console, sound, video, a disguise
        # by case, and an allowed name in another folder.
        for name in ("assets/example-gameplay.jpg", "psxrecomp/docs/assets/games/other-game.png",
                     "launcher_assets/img/boxart.jpg", "recomp-ui/assets/consoles/n64/img/pad_n64.tga",
                     "music/track02.ogg", "movies/intro.webm", "assets/SHOT.PNG", "docs/psxrecomp.png"):
            with self.subTest(name=name):
                self.kit(files=BASE + [name])
                self.verify(False)

    def test_forbidden_paths_and_missing_programs(self):
        for name in ("save.sav", "game_dispatch.c", "game_full.c", "bios/private.txt", "Example_Recompiled.exe",
                     "movie.mp4", "overlays_static_extra.c", "disc.cue"):
            with self.subTest(name=name):
                self.kit(files=BASE + [name])
                self.verify(False)
        for missing in ("play.sh", "scripts/extra.py"):
            self.kit(files=[f for f in BASE if f != missing])
            self.verify(False)
