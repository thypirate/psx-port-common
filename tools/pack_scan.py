"""What to look for in the files of a translation pack. Standard library only.

audit_pack.py uses it on the PC that has the disc, kit/check_release_assets.py on any machine, without a disc.

Shared by the ports (psx-port-common, MIT). It holds no game data.
"""
import io
import re
import zipfile

FEW_NAMES = 5      # a C file that names fewer functions of the game is a note or a hook, not a translation
USER_FOLDER = re.compile(rb"[A-Za-z]:[\\/]{1,2}Users[\\/]{1,2}([A-Za-z0-9._~-]+)|/(?:home|Users)/([A-Za-z0-9._-]+)/", re.I)
# Example names in documents and libraries, and the accounts of build servers.
PUBLIC_USERS = {b"public", b"default", b"runneradmin", b"runner", b"user", b"username", b"you", b"me", b"name", b"yourname"}
# A path of three names or more in a compiled file: where somebody built it. Two names also turn up in random bytes.
_SLASH, _NAME = rb"(?:\\\\|[\\/])", rb"[A-Za-z0-9_.~$@+-][A-Za-z0-9_.~$@+ -]*"
BUILD_PATH = re.compile(rb"[A-Za-z]:" + (_SLASH + _NAME) * 3)
GITHUB_ROOT = "d:/a/"  # the work folder of GitHub's Windows runners


def members(data, name, depth=0):
    """(name, bytes) of a file, and of every file inside it when it is a zip."""
    yield name, data
    if depth < 3 and data[:4] == b"PK\3\4":
        try:
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                for info in z.infolist():
                    if not info.is_dir():
                        yield from members(z.read(info), f"{name}!{info.filename}", depth + 1)
        except (zipfile.BadZipFile, NotImplementedError, RuntimeError) as exc:
            raise ValueError(f"{name}: cannot be unpacked: {exc}")


def pack_files(path):
    if path.is_dir():
        for f in sorted(path.rglob("*")):
            if f.is_symlink():
                raise ValueError(f"link in the pack: {f}")
            if f.is_file():
                yield from members(f.read_bytes(), f.relative_to(path).as_posix())
    else:
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                if not info.is_dir():
                    yield from members(z.read(info), info.filename, 1)


def text_range(text, name):
    """(first, past the last) address of the game's code, from the text of its game.toml."""
    low, size = (re.search(rf'^{key}\s*=\s*"?(0x[0-9A-Fa-f]+|\d+)', text, re.M) for key in ("load_address", "text_size"))
    if not low or not size:
        raise ValueError(f"{name}: no load_address and text_size")
    return int(low[1], 0), int(low[1], 0) + int(size[1], 0)


def game_names(name, data, low, high):
    """Translated functions of the game that a compiled file or a C file names."""
    if not (b"\0" in data[:4096] or name.lower().endswith((".c", ".h", ".ll", ".s", ".obj", ".o", ".a"))):
        return []  # notes, seeds and settings may name an address
    found = sorted({m[0].decode() for m in re.finditer(rb"func_([0-9A-F]{8})(?![0-9A-Fa-f])", data)
                    if low <= int(m[1], 16) < high})
    return found if b"\0" in data[:4096] or len(found) >= FEW_NAMES else []


def private_names(data, extra):
    out = set()
    for view in (data, data[::2] if b"s\0e\0r\0s\0" in data else b"", data[1::2] if b"s\0e\0r\0s\0" in data else b""):
        out |= {m[0].decode() for m in USER_FOLDER.finditer(view) if (m[1] or m[2]).lower() not in PUBLIC_USERS and (m[1] or m[2]).strip(b".")}
        out |= {"--private text" for t in extra if t.lower() in view.lower()}
    return sorted(out)


def build_paths(data):
    """Folders that a compiled file names and that are not on a GitHub runner: it was built on somebody's PC."""
    if b"\0" not in data[:4096]:
        return []
    found = set()
    for view in (data, data.replace(b"\0", b"") if b":\0\\\0" in data or b":\0/\0" in data else b""):
        for m in BUILD_PATH.finditer(view):
            path = re.sub(r"[\\/]+", "/", m[0].decode("ascii"))
            if not path.lower().startswith(GITHUB_ROOT):
                found.add("/".join(path.split("/")[:3]))
    return sorted(found)
