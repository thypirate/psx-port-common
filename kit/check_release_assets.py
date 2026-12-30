"""Apply one path policy to a staged tree or a folder of release assets. Called through port_env.sh."""
import argparse
import gzip
import hashlib
import re
import sys
import tarfile
import zipfile
import zlib
from pathlib import Path

# Only load the pinned validator beside this script, never code in the archive or stage.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import audit_release

# Keep the kit-specific rules in addition to the generic Skills policy.
DENY = [re.compile(pattern, re.I) for pattern in audit_release.DENY + [
    r"^kit/bios/", r"\.(car|mp4)$", r"(^|/)overlays_static[^/]*\.c$",
    r"(^|/)SCPH[0-9]*_(full|dispatch)[^/]*\.c$",
]]
ALLOW = [re.compile(r"^kit/(?:bios/(?:openbios\.bin|OpenBIOS\.LICENSE)|psxrecomp/(?:bios/openbios\.bin|"
                    r"generated/OpenBIOS_(?:dispatch|full)\.c))$")]

# Pictures, sound and video. A kit ships none of the game's, and none of another game's, so every such file is refused
# unless it is listed here by name. Look at a new file before adding it: screenshots, covers and logos stay out.
MEDIA = re.compile(r"\.(png|jpe?g|jfif|gif|tga|bmp|webp|svg|ico|icns|psd|tiff?|dds|avif|tim|pdf|"
                   r"wav|mp3|ogg|opus|flac|aac|m4a|midi?|vag|xa|str|avi|webm|mov|mkv|mpe?g|mp4)$", re.I)
_LAUNCHER_ART = r"(?:brand_mark|caret|check_off|check_on|verdict_(?:bad|none|ok|warn))\.tga|flags\.png"
_PSX_ART = r"(?:memcard|pad_analog|pad_digital)\.tga"
MEDIA_ALLOW = [re.compile(pattern) for pattern in (
    r"^kit/(?:psxrecomp/)?assets/psxrecomp\.(?:ico|png|svg)$",             # the app icon
    r"^kit/assets/img/(?:" + _LAUNCHER_ART + "|" + _PSX_ART + r")$",        # staged beside the Windows setup launcher
    r"^kit/recomp-ui/assets/common/img/(?:" + _LAUNCHER_ART + r")$",
    r"^kit/recomp-ui/assets/consoles/psx/img/(?:" + _PSX_ART + r")$",
    # Small synthetic pictures for the framework's decoder tests.
    r"^kit/psxrecomp/runtime/tests/fixtures/texture_images/"
    r"(?:animated\.webp|opaque-lossy\.webp|opaque\.jpg|progressive\.jpg|rgba\.png|rgba\.webp)$",
    # Icons in the manuals of two vendored libraries.
    r"^kit/psxrecomp/recompiler/lib/ELFIO/doc/images/(?:(?:callouts|colorsvg)/)?[a-z0-9_-]+\.(?:gif|png|svg|tif)$",
    r"^kit/psxrecomp/recompiler/lib/fmt/doc/_static/fonts/glyphicons-halflings-regular\.svg$",
)]


def check_paths(paths, exe):
    # A fixed top folder gives the staged tree and every archive the same project-relative rules.
    files = {"kit/" + name: size for name, size in paths.items()}
    game = re.compile(r"(^|/)" + re.escape(exe) + r"(\.exe)?$", re.I)
    bad = audit_release.audit(files, DENY + [game], ALLOW)
    if bad:
        raise ValueError("refusing prohibited kit files: " + ", ".join(name for name, _ in bad))
    media = sorted(name for name in files
                   if MEDIA.search(name) and not any(allowed.search(name) for allowed in MEDIA_ALLOW))
    if media:
        raise ValueError("refusing pictures, sound or video not on the allow list (MEDIA_ALLOW): " + ", ".join(media))


def check_digest(path):
    sidecar = path.with_name(path.name + ".sha256")
    # GNU text and binary markers, with LF or CRLF. Never open a path taken from the checksum file.
    match = re.fullmatch(r"([0-9a-fA-F]{64}) [ *]" + re.escape(path.name) + r"\n?",
                         sidecar.read_text(encoding="utf-8"))
    if not match:
        raise ValueError(f"{sidecar.name}: expected exactly one checksum for {path.name}")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    if digest.hexdigest() != match[1].lower():
        raise ValueError(f"{path.name}: SHA-256 mismatch")


def archive_paths(path):
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            files = audit_release.zip_paths(archive)
            bad = archive.testzip()
            if bad is not None:
                raise ValueError(f"{path.name}: failed ZIP integrity check for {bad}")
    else:
        with gzip.open(path, "rb") as stream:
            with tarfile.open(fileobj=stream, mode="r:") as archive:
                files = audit_release.tar_paths(archive)
            # tar ends before the gzip trailer. Read through it to verify the CRC.
            while stream.read(1024 * 1024):
                pass
    top = audit_release.single_top(files)
    if not top:
        raise ValueError(f"{path.name}: expected one kit root")
    return {name[len(top):]: size for name, size in files.items()}


def check_assets(folder, exe, setup, required):
    assets = {p.name: p for p in folder.iterdir() if p.is_file() or p.is_symlink()}
    kits = sorted(name for name in assets if name.endswith(("-build-kit.zip", "-build-kit.tar.gz")))
    if not kits:
        raise ValueError("no build kit attached")
    expected = set(kits) | {name + ".sha256" for name in kits}
    if expected != set(assets):
        raise ValueError("missing or unexpected assets: " + ", ".join(sorted(expected ^ set(assets))))
    for path in assets.values():
        if path.is_symlink():
            raise ValueError(f"linked asset: {path.name}")
    for name in kits:
        path = assets[name]
        check_digest(path)
        files = archive_paths(path)
        check_paths(files, exe)
        need = {"BUILD_FROM_DISC.txt", "recomplauncher.json", *required}
        if name.endswith("-windows-x64-build-kit.zip"):
            need.update([setup, "bios/openbios.bin", "Build_From_Disc.cmd"])
        elif name.endswith(("-linux-x64-build-kit.tar.gz", "-macos-universal-build-kit.zip")):
            need.update(["play.sh", "build_from_disc.sh"])
        else:
            raise ValueError(f"unknown kit platform: {name}")
        missing = need.difference(files)
        if missing:
            raise ValueError(f"{name}: missing " + ", ".join(sorted(missing)))
        print(f"{name}: OK ({len(files)} files)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["stage", "assets"])
    parser.add_argument("folder", type=Path)
    parser.add_argument("exe")
    parser.add_argument("setup")
    parser.add_argument("required", nargs="*")
    args = parser.parse_args()
    try:
        if args.mode == "stage":
            check_paths(audit_release.list_paths(args.folder), args.exe)
        else:
            check_assets(args.folder, args.exe, args.setup, args.required)
    except (OSError, EOFError, ValueError, tarfile.TarError, zipfile.BadZipFile, zlib.error, RuntimeError) as e:
        print(f"::error::{args.folder}: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
