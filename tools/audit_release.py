"""Refuse a release package (zip, tar, or a staged folder) that holds game data, BIOS files, saves, generated code,
private notes or account files, or anything outside the kit's manifest.

Usage:
  python3 audit_release.py PACKAGE.zip|PACKAGE.tar.gz|FOLDER [--manifest FILE] [--allow REGEX ...] [--deny REGEX ...]
      [--max-size-mb N] [--no-content] [--user-name NAME ...]

Three checks (zip and tar paths are normalised to '/'). Only regular files and directories are supported.
Links, special entries, absolute paths, parent components and duplicate normalized filenames are refused.

1. Allowlist (--manifest FILE): every file must match one of the manifest's glob patterns, or it is refused as
   "not in manifest". One pattern per line, '#' starts a comment, patterns are matched case-sensitively against the
   whole path inside the package and '*' also crosses '/' (so 'Game-1.0/psxrecomp/*' takes the whole framework).
   Write the manifest from what the packaging script means to ship (its git archive roots, launcher, licences), not
   from what one built package happened to hold. Packaging from an allowlist is the real protection; this check
   proves the package matches it.
2. Deny list (built in, plus any --deny; case-insensitive): even a manifest pattern cannot let these through.
   A path that matches an --allow pattern is accepted by this check (for a bundled open-source BIOS and the
   framework's generated OpenBIOS code: --allow '(^|/)bios/openbios\\.bin$' --allow '(^|/)generated/openbios_').

Built-in deny list: disc images and their sidecars (.bin .cue .iso .img .chd .ccd .sub .mds .mdf .pbp .ecm), retail
BIOS files and BIOS code (SCPH*.bin/.rom/.img/.c/.h; SCPH*.toml configs are fine), memory cards and savestates
(.mcr .mcd .mc .gme .pst .sav .state), replays (.psxrpl), the project's generated/extracted/evidence/analysis/disc/
saves folders at the package root or in its single top folder (deeper ones are third-party sources), generated
game C wherever it sits (*_dispatch.c outside test folders, *_full.c and numbered *_full_NN.c shards,
*_full.ranges, overlays_static*.c, sources named after a PS-EXE such as ABCD_123.45_decls.h; the framework's
generated OpenBIOS code needs an --allow), private project notes at the package root or in its single top folder
(scratchpad.md, plan.md, why.md, handoff.md; framework docs deeper down are fine), and account or secret files
(.env, credentials*, secrets*, auth.json, token(s).json, .netrc, .git-credentials, .npmrc, .pypirc, SSH keys,
.pem/.key/.p12, a local agent settings file). Every .bin is refused unless allowed: games and BIOSes both use it.

3. Contents (unless --no-content): every file is read, binaries too, and refused when it holds
   - a PS-X EXE header at its start (a game executable, whatever its name or extension),
   - a GitHub token (ghp_, gho_, ghu_, ghs_, ghr_, github_pat_ followed by the token characters),
   - a local user path with the packager's own user name (a drive letter, then Users and the name; /Users/<name>;
     /home/<name>), in plain or UTF-16 text. The names checked: the USERNAME and USER variables, the home folder's
     name, and every --user-name. A setup launcher built on a developer machine holds its temp path, user name
     included, and so do compiler caches. Other people's names in vendored third-party files (test binaries,
     upstream docs) are not refused, and neither are generic names (CI runners, Public, Default).
   An --allow pattern exempts a path from this check too (an open-source homebrew test executable, for one).
   Files over 512 MB are not read; give --max-size-mb to refuse them.

Warnings (not refusals): a local user path with someone else's name, in a file at most one folder below the
project root (the package root, or its single top folder when it has one): the project's own launcher, tools and
settings, where such a path is most likely a teammate's or an old machine's. Deeper files are mostly vendored
sources and framework docs whose upstream authors' paths are harmless, so they are not reported. Read each warned
file before publishing. An --allow pattern silences a warning.

Exit 0 = clean (warnings may be printed), 1 = refused (offending paths printed with the rule that caught them),
2 = usage error.

In Git Bash on Windows, run with MSYS_NO_PATHCONV=1 when a pattern contains '/', or MSYS rewrites it as a path.
"""

import argparse
import fnmatch
import os
import re
import stat
import sys
import tarfile
import zipfile
from pathlib import Path

DENY = [
    r"\.(bin|cue|iso|img|chd|ccd|sub|mds|mdf|pbp|ecm)$",
    r"(^|/)scph[^/]*\.(bin|rom|img|c|h)$",
    r"\.(mcr|mcd|mc|gme|pst|sav|state)$",
    r"\.psxrpl$",
    # The project's own data folders, at the package root or in its single top folder. Deeper folders with these
    # names are third-party sources (a disassembler's analysis/ and generated/ headers, a test ROM's disc/).
    r"^([^/]+/)?(generated|extracted|evidence|analysis|disc|prepared_disc|saves|gameplay-recording)/",
    # Generated game C, wherever a copy step put it.
    r"^(?!(.*/)?tests?/).*_dispatch\.c$",
    r"_full(_[0-9]+)?\.c$",
    r"_full\.ranges$",
    r"(^|/)overlays_static(_[0-9]+)?\.c$",
    r"(^|/)[a-z]{4}[_-][0-9]{3}\.?[0-9]{2}[^/]*\.(c|h|ranges)$",
    # Private project notes: only at the package root or in its single top folder.
    r"^([^/]+/)?(scratchpad|plan|why|handoff)\.md$",
    # Accounts and secrets.
    r"(^|/)\.env(\..*)?$",
    r"(^|/)(credentials|secrets)[^/]*$",
    r"(^|/)(auth|tokens?)\.json$",
    r"(^|/)\.(netrc|git-credentials|npmrc|pypirc)$",
    r"(^|/)id_(rsa|dsa|ecdsa|ed25519)(\.pub)?$",
    r"\.(pem|key|p12)$",
    r"(^|/)\.claude/settings\.local\.json$",
]

# Contents. Patterns are written so that this file passes the repository's own public-content lint.
PSX_EXE = b"PS-X EXE"
TOKEN = re.compile(rb"(?<![A-Za-z0-9_])(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{40,})")
USER_PATH = re.compile(rb"(?:(?<![A-Za-z0-9])[A-Za-z]:[\\/]{1,2}[Uu][Ss][Ee][Rr][Ss][\\/]{1,2}|"
                       rb"(?<![A-Za-z0-9_.~])/[Uu]sers/|(?<![A-Za-z0-9_.])/hom[e]/)([A-Za-z0-9][A-Za-z0-9._ -]{0,63})")
GENERIC_USERS = {"public", "default", "default user", "all users", "runneradmin", "runner", "user", "username",
                 "users", "you", "your", "yourname", "your name", "name", "me", "someone", "example", "admin",
                 "administrator", "guest", "shared", "foo", "bar", "test", "vsts", "builder", "build", "ubuntu"}
MAX_READ = 512 * 1048576


def own_names(extra=()):
    """The packager's user names, lower case: environment, home folder, --user-name. Generic names are dropped."""
    names = {os.environ.get("USERNAME", ""), os.environ.get("USER", ""), Path.home().name, *extra}
    return {n.strip().lower() for n in names if n and n.strip().lower() not in GENERIC_USERS}


def inspect_content(data, names=frozenset()):
    """Classify both kinds of user paths in one scan of each encoding."""
    hits = []
    if data.startswith(PSX_EXE):
        hits.append("content: PS-X EXE header (a game executable)")
    if TOKEN.search(data):
        hits.append("content: GitHub token")
    if b"/" not in data and b"\\" not in data:
        return hits, set()
    found = set()
    for blob in (data, data.replace(b"\x00", b"") if b"\x00" in data else b""):
        for m in USER_PATH.finditer(blob):
            name = m.group(1).decode("ascii", "replace").strip().rstrip(".").lower()
            if name:
                found.add(name)
    own = found & names
    if own:
        hits.append("content: local user path with your user name (" + ", ".join(sorted(own)) + ")")
    return hits, found - names - GENERIC_USERS


def content_hits(data, names=frozenset()):
    return inspect_content(data, names)[0]


def project_depth(path, top):
    """Folders between the project root and this file; the root is the package's single top folder, if any."""
    rel = path[len(top):] if top and path.startswith(top) else path
    return rel.count("/")


def single_top(paths):
    """'Top/' when every path sits in one top folder, else ''."""
    tops = {p.split("/", 1)[0] for p in paths}
    return next(iter(tops)) + "/" if len(tops) == 1 and all("/" in p for p in paths) else ""


def iter_contents(target, paths):
    """(path, bytes) for every file of the package that is small enough to read."""
    if target.is_dir():
        for p in sorted(paths):
            if paths[p] <= MAX_READ:
                yield p, (target / p).read_bytes()
    elif zipfile.is_zipfile(target):
        with zipfile.ZipFile(target) as z:
            for i in z.infolist():
                if not i.is_dir() and i.file_size <= MAX_READ:
                    yield member_name(i.filename), z.read(i)
    else:
        with tarfile.open(target) as t:
            for m in t.getmembers():
                if m.isfile() and m.size <= MAX_READ:
                    yield member_name(m.name), t.extractfile(m).read()


class InvalidPackage(ValueError):
    """An entry cannot be checked as an ordinary file."""


def member_name(raw):
    name = raw.replace("\\", "/")
    parts = [part for part in name.split("/") if part and part != "."]
    if name.startswith("/") or ".." in parts or ":" in name or any(ord(c) < 32 for c in name):
        raise InvalidPackage(f"invalid package path: {raw!r}")
    return "/".join(parts)


def checked_paths(entries):
    paths = {}
    for raw, size, is_dir, regular in entries:
        name = member_name(raw)
        if is_dir:
            continue
        if not regular or not name:
            raise InvalidPackage(f"unsupported package entry: {raw!r}")
        if name in paths:
            raise InvalidPackage(f"duplicate package path: {name}")
        paths[name] = size
    return paths


def zip_paths(archive):
    def entries():
        for i in archive.infolist():
            kind = stat.S_IFMT(i.external_attr >> 16)
            if kind not in (0, stat.S_IFDIR if i.is_dir() else stat.S_IFREG):
                raise InvalidPackage(f"unsupported ZIP entry: {i.filename!r}")
            yield i.filename, i.file_size, i.is_dir(), True
    return checked_paths(entries())


def tar_paths(archive):
    return checked_paths((m.name, m.size, m.isdir(), m.isfile()) for m in archive)


def folder_entries(target):
    def fail(error):
        raise error

    for root, dirs, files in os.walk(target, onerror=fail):
        for leaf in dirs + files:
            path = Path(root) / leaf
            info = path.lstat()
            if "\\" in leaf or getattr(info, "st_reparse_tag", 0):
                raise InvalidPackage(f"unsupported local path: {path}")
            yield (path.relative_to(target).as_posix(), info.st_size,
                   stat.S_ISDIR(info.st_mode), stat.S_ISREG(info.st_mode))


def list_paths(target):
    """{path: size} for every file in a folder, zip or tar package."""
    if target.is_dir():
        return checked_paths(folder_entries(target))
    if zipfile.is_zipfile(target):
        with zipfile.ZipFile(target) as z:
            return zip_paths(z)
    if tarfile.is_tarfile(target):
        with tarfile.open(target) as t:
            return tar_paths(t)
    raise ValueError(f"{target} is neither a folder, a zip nor a tar file")


def read_manifest(path):
    pats = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            pats.append(line)
    if not pats:
        raise ValueError(f"manifest {path} has no patterns")
    return pats


def audit(paths, deny, allow, manifest=None, max_bytes=0, contents=None):
    """[(path, [reasons])] for every path that must not ship. contents: {path: [content reasons]}."""
    bad = []
    contents = contents or {}
    for p in sorted(paths):
        hits = []
        if manifest is not None and not any(fnmatch.fnmatchcase(p, m) for m in manifest):
            hits.append("not in manifest")
        exempt = any(r.search(p) for r in allow)
        if not exempt:
            hits += [r.pattern for r in deny if r.search(p)]
        if max_bytes and paths[p] > max_bytes:
            hits.append(f"> {max_bytes / 1048576:g} MB")
        if not exempt:
            hits += contents.get(p, [])
        if hits:
            bad.append((p, hits))
    return bad


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("target", type=Path)
    ap.add_argument("--manifest", type=Path, help="allowlist: glob patterns, one per line, every file must match one")
    ap.add_argument("--allow", action="append", default=[], metavar="REGEX",
                    help="exempt matching paths from the deny list")
    ap.add_argument("--deny", action="append", default=[], metavar="REGEX")
    ap.add_argument("--max-size-mb", type=float, default=0,
                    help="also refuse any single file larger than this (0 = no limit); disc data is large")
    ap.add_argument("--no-content", action="store_true",
                    help="check paths only; skip the PS-X EXE, token and local-path checks of the file contents")
    ap.add_argument("--user-name", action="append", default=[], metavar="NAME",
                    help="another user name that must not appear in a local path (the current one is always checked)")
    a = ap.parse_args(argv)
    if not a.target.exists():
        print(f"{a.target} does not exist", file=sys.stderr)
        return 2
    try:
        paths = list_paths(a.target)
        deny = [re.compile(p, re.I) for p in DENY + a.deny]
        allow = [re.compile(p, re.I) for p in a.allow]
        manifest = read_manifest(a.manifest) if a.manifest else None
    except InvalidPackage as e:
        print(f"REFUSED: {e}")
        return 1
    except (OSError, ValueError, re.error, tarfile.TarError, zipfile.BadZipFile) as e:
        print(e, file=sys.stderr)
        return 2
    if not paths:
        print(f"REFUSED: {a.target} holds no files")
        return 1

    contents = {}
    warnings = []
    names = own_names(a.user_name)
    top = single_top(paths)
    if not a.no_content:
        try:
            for p, data in iter_contents(a.target, paths):
                hits, others = inspect_content(data, names)
                if hits:
                    contents[p] = hits
                if others and project_depth(p, top) <= 1 and not any(r.search(p) for r in allow):
                    warnings.append((p, others))
        except (OSError, tarfile.TarError, zipfile.BadZipFile) as e:
            print(f"cannot read the package contents: {e}", file=sys.stderr)
            return 2
    bad = audit(paths, deny, allow, manifest, int(a.max_size_mb * 1048576), contents)
    for p, others in sorted(warnings):
        print(f"WARN: {p}    (content: local user path with another user name ({', '.join(sorted(others))}); "
              "read it before publishing)")
    if bad:
        print(f"REFUSED: {len(bad)} of {len(paths)} files must not ship:")
        for p, hits in bad:
            print(f"  {p}    ({'; '.join(hits)})")
        return 1
    print(f"OK: {len(paths)} files, nothing on the deny list" + (", all in the manifest" if manifest else
                                                                  " (no --manifest: deny list only)")
          + ("" if a.no_content else ", contents clean")
          + (f"; {len(warnings)} warning(s) above" if warnings else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
