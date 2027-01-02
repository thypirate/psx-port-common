"""Attach a tested translation pack to a published release of its port, and name it in the release notes.

  python port-common/kit/attach_translate_pack.py PACK.zip --audit-log FILE --run ID [--repo OWNER/NAME] [--publish]

The release workflow publishes the kits only: the pack must first be compared with the disc, which GitHub does not have.
Without --publish this only checks, and shows the new notes. It goes on only when all of this holds:

- PACK.zip has its .sha256 beside it and passes the release check (check_release_assets.py).
- FILE is the output of tools/audit_pack.py for this very file: its SHA-256, all three controls found, "clean".
- Actions run ID, which built the pack, and the release are at the same commit.
- The release is published, holds the Windows kit of the same version and no translation pack yet.

Then it uploads the pack and its .sha256, changes the notes and starts the port's check-release.yml. Look at that run: it
downloads everything again. Run this in the port's folder. Needs the GitHub CLI, signed in.

Shared by the ports (psx-port-common, MIT).
"""
import argparse
import hashlib
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import check_release_assets as gate  # noqa: E402
from build_translate_pack import read_env  # noqa: E402

KITS_HEADING = "## Downloads: build kits\n"  # kit-release.yml, "Release notes"
KITS_START = "These archives do **not** contain the game. Each is"
CONTROLS = ("disc bytes", "game code", "private paths")


def gh(*args):
    r = subprocess.run(["gh", *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        raise ValueError(f"gh {' '.join(args[:3])}: {r.stderr.strip()[-400:]}")
    return r.stdout


def check_audit(text, digest):
    """The log must be a clean result for the file with this SHA-256."""
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    if f"sha256 {digest}" not in lines:
        raise ValueError("the audit log is not about this file (no line with its SHA-256)")
    missing = [c for c in CONTROLS if f"control, {c}: found" not in lines]
    if missing:
        raise ValueError("the audit log does not show this control as found: " + ", ".join(missing))
    if "clean" not in lines or any(line.startswith("NOT CLEAN") for line in lines):
        raise ValueError("the audit log does not say that the pack is clean")


def new_notes(body, pack, setup, disc):
    """The workflow's notes with the pack in front of the kits."""
    body = body.replace("\r\n", "\n")
    for text in (KITS_HEADING, KITS_START):
        if body.count(text) != 1:
            raise ValueError(f"the release notes do not hold this text once: {text.strip()}")
    head = f"""## Downloads

**Windows, the easy way:** `{pack}`, the translation pack. Unpack it, start
`{setup}`, pick the `.cue` file of **your own** {disc} and press Translate and play.
It needs no build tools and no network connection. It does not contain the game: no disc image, BIOS dump or recompiled
game code is included.

### Build kits
"""
    return body.replace(KITS_HEADING, head).replace(KITS_START, "The build kits do **not** contain the game either. Each is")


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("pack", type=Path)
    p.add_argument("--audit-log", type=Path, required=True)
    p.add_argument("--run", required=True, help="the Actions run that built the pack")
    p.add_argument("--repo", help="OWNER/NAME (default: the repository of this folder)")
    p.add_argument("--root", type=Path, default=Path("."), help="the port's folder")
    p.add_argument("--publish", action="store_true")
    a = p.parse_args(argv)

    env = read_env(a.root / "packaging" / "port.env")
    product, setup = env["PRODUCT"], env.get("SETUP_EXE") or env["PRODUCT"] + ".exe"
    name = gate.PACK_NAME.fullmatch(a.pack.name)
    if not name or name[1] != product:
        raise ValueError(f"{a.pack.name} is not a translation pack of {product}")
    version = name[2]
    gate.check_digest(a.pack)
    digest = hashlib.sha256(a.pack.read_bytes()).hexdigest()
    check_audit(a.audit_log.read_text(encoding="utf-8", errors="replace"), digest)
    files = gate.check_pack(a.pack, env.get("EXE_NAME") or product + "_Recompiled", setup)
    print(f"{a.pack.name}: OK ({files} files), the audit log fits")

    repo = a.repo or json.loads(gh("repo", "view", "--json", "nameWithOwner"))["nameWithOwner"]
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", repo) or not a.run.isdigit():
        raise ValueError("--repo must be OWNER/NAME and --run a number")
    tag = "v" + version
    release = json.loads(gh("release", "view", tag, "--repo", repo, "--json", "assets,body,isDraft"))
    assets = {asset["name"] for asset in release["assets"]}
    if release["isDraft"]:
        raise ValueError(f"{tag} is a draft")
    if f"{product}-{tag}-windows-x64-build-kit.zip" not in assets:
        raise ValueError(f"{tag} has no Windows kit")
    if a.pack.name in assets or a.pack.name + ".sha256" in assets:
        raise ValueError(f"{tag} already has a translation pack. Delete it there first, if it must be replaced")
    commit = json.loads(gh("api", f"repos/{repo}/commits/{tag}"))["sha"]
    run = json.loads(gh("run", "view", a.run, "--repo", repo, "--json", "headSha"))["headSha"]
    if commit != run:
        raise ValueError(f"run {a.run} built commit {run[:12]}, but {tag} is at {commit[:12]}")
    notes = new_notes(release["body"], a.pack.name, setup, env["NOTES_DISC"])
    print(f"{repo} {tag}: at commit {commit[:12]} like run {a.run}, no pack yet")
    if not a.publish:
        print("\n" + notes[notes.index("## Downloads\n"):] + "\nNothing was changed. Add --publish to attach the pack.")
        return 0

    gh("release", "upload", tag, str(a.pack), str(a.pack) + ".sha256", "--repo", repo)
    print("attached")
    with tempfile.TemporaryDirectory() as tmp:
        file = Path(tmp) / "notes.md"
        file.write_text(notes, encoding="utf-8", newline="\n")
        gh("release", "edit", tag, "--repo", repo, "--notes-file", str(file))
    print("release notes changed")
    gh("workflow", "run", "check-release.yml", "--repo", repo, "-f", "tag=" + tag)
    print(f"started check-release.yml for {tag}: look at its result (gh run list --repo {repo} --limit 1)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, OSError) as error:
        sys.exit(f"attach_translate_pack: error: {error}")
