"""Exercise the Bash entry point in a miniature port, offline."""
import hashlib
import io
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
BASE = ["BUILD_FROM_DISC.txt", "recomplauncher.json", "play.sh", "build_from_disc.sh", "scripts/extra.py",
        "psxrecomp/generated/OpenBIOS_full.c", "psxrecomp/tests/oracle_dispatch.c", "psxrecomp/bios/openbios.bin"]


def checksum(path, marker=" *", newline="\n"):
    sidecar = Path(str(path) + ".sha256")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    sidecar.write_bytes((digest + marker + path.name + newline).encode())
    return sidecar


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
