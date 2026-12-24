"""Mod manifests of the shared Syphon Filter engine modules, made from one template per module.

Each module in sf-engine/ has a manifest template, sf-engine/manifests/<module>.toml.in, and default values for its
placeholders in sf-engine/manifests/defaults.toml. A port lists the modules it ships, with its own values, in
mods/preloaded/sf_engine_manifests.toml:

    [game]
    n = 2                        # sf{{n}}, SF{{n}}_ in ids and test variable names
    game_id = "SCUS-00000"       # the disc's id
    author = "syphon-filter-N-recomp"

    [widescreen]                 # one table per module the port ships; keys override defaults.toml
    description = "..."

The generated manifests (mods/preloaded/packages/sf<n>.enhancement.<package>/1.0.0/manifest.toml) are committed in
the port. Usage (python3, or py -3 on Windows):

    python3 port-common/tools/sf_manifests.py --port .            write the manifests
    python3 port-common/tools/sf_manifests.py --port . --check    exit 1 when a committed manifest differs
    python3 port-common/tools/sf_manifests.py --port . --extract  write the values file from the committed
                                                                  manifests (to start, or after a hand edit)

Template syntax: {{key}} is replaced by the value's text as it is (inside a TOML string, the value is that string's
escaped content). A line holding only {{key}} is a block: the value's lines replace it, and an empty value removes the
line. Values may hold {{n}}, {{author}} and {{game_id}}. Line endings: written as the file already has them (LF for
a new file); --check ignores the difference.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

try:
    import tomllib
except ModuleNotFoundError:  # Python < 3.11
    sys.exit("sf_manifests.py needs Python 3.11 or newer (tomllib)")

HERE = Path(__file__).resolve().parent
TEMPLATES = HERE.parent / "sf-engine" / "manifests"
VALUES = Path("mods/preloaded/sf_engine_manifests.toml")
GAME_KEYS = ("n", "author", "game_id")
PLACEHOLDER = re.compile(r"\{\{([a-z_][a-z0-9_]*)\}\}")


def load_defaults() -> dict:
    with open(TEMPLATES / "defaults.toml", "rb") as f:
        return tomllib.load(f)


def modules() -> list[str]:
    return sorted(p.name[: -len(".toml.in")] for p in TEMPLATES.glob("*.toml.in"))


def template(module: str) -> str:
    return (TEMPLATES / f"{module}.toml.in").read_text(encoding="utf-8")


def module_values(module: str, game: dict, defaults: dict, overrides: dict) -> dict:
    vals = {"package": module}
    vals.update(defaults.get(module, {}))
    vals.update(overrides)
    vals.update({k: str(game[k]) for k in GAME_KEYS})
    # Values may name the game values ({{n}} in a test variable name).
    for k, v in list(vals.items()):
        if k not in GAME_KEYS:
            vals[k] = PLACEHOLDER.sub(lambda m: str(game[m.group(1)]) if m.group(1) in GAME_KEYS else m.group(0), str(v))
    return vals


def render(text: str, vals: dict, module: str) -> str:
    out = []
    for line in text.split("\n"):
        m = re.fullmatch(r"\{\{([a-z_][a-z0-9_]*)\}\}", line)
        if m:
            key = m.group(1)
            if key not in vals:
                raise SystemExit(f"{module}: no value for {{{{{key}}}}}")
            if vals[key] != "":
                out.extend(vals[key].split("\n"))
            continue

        def sub(mm: re.Match) -> str:
            if mm.group(1) not in vals:
                raise SystemExit(f"{module}: no value for {mm.group(0)}")
            return vals[mm.group(1)]

        out.append(PLACEHOLDER.sub(sub, line))
    return "\n".join(out)


def manifest_path(port: Path, vals: dict) -> Path:
    return port / "mods/preloaded/packages" / f"sf{vals['n']}.enhancement.{vals['package']}" / "1.0.0/manifest.toml"


def extract(text: str, actual: str, game: dict, module: str) -> dict:
    """The placeholder values that make `text` render as `actual` (game values known)."""
    pattern, names, pos = "", [], 0
    lines = text.split("\n")
    for i, line in enumerate(lines):
        nl = "\n" if i < len(lines) - 1 else ""
        m = re.fullmatch(r"\{\{([a-z_][a-z0-9_]*)\}\}", line)
        if m and m.group(1) not in GAME_KEYS:
            key = m.group(1)
            if key in names:
                pattern += f"(?P={key})"
            else:
                names.append(key)
                pattern += f"(?P<{key}>(?:[^\\n]*\\n)*?)"
            continue
        last = 0
        for mm in PLACEHOLDER.finditer(line):
            pattern += re.escape(line[last:mm.start()])
            key = mm.group(1)
            if key in GAME_KEYS:
                pattern += re.escape(str(game[key]))
            elif key in names:
                pattern += f"(?P={key})"
            else:
                names.append(key)
                pattern += f"(?P<{key}>[^\\n]*?)"
            last = mm.end()
        pattern += re.escape(line[last:]) + re.escape(nl)
    m = re.fullmatch(pattern, actual)
    if not m:
        raise SystemExit(f"{module}: the committed manifest does not fit the template")
    vals = {}
    for k in names:
        v = m.group(k)
        if text.find("{{" + k + "}}\n") >= 0 or re.search(r"(?m)^\{\{" + k + r"\}\}$", text):
            v = v[:-1] if v.endswith("\n") else v  # a block's value without the newline of its own line
        vals[k] = v
    return vals


def toml_str(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=Path, required=True, help="the port's root (holds mods/preloaded/)")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="fail when a committed manifest differs")
    mode.add_argument("--extract", action="store_true", help="write the values file from the committed manifests")
    ap.add_argument("--modules", nargs="*", help="--extract: modules to list (default: those with a manifest)")
    args = ap.parse_args()
    port = args.port
    defaults = load_defaults()
    values_file = port / VALUES

    if args.extract:
        with open(values_file, "rb") as f:
            game = tomllib.load(f)["game"]
        out = [
            "# Values of this port's manifests made from the shared Syphon Filter engine templates",
            "# (port-common/sf-engine/manifests). Each table is one module this port ships; its keys override the",
            "# template's defaults.toml. After a change here or in port-common, regenerate and commit the manifests:",
            "#   python3 port-common/tools/sf_manifests.py --port .          (--check: fail when one differs)",
            "",
            "[game]",
            f"n = {int(game['n'])}",
            f"game_id = {toml_str(str(game['game_id']))}",
            f"author = {toml_str(str(game['author']))}",
        ]
        for module in args.modules or modules():
            base = module_values(module, game, defaults, {})
            path = manifest_path(port, base)
            if not path.exists():
                # A package renamed in this port: find it by the template's plugin id instead.
                found = sorted((port / "mods/preloaded/packages").glob(f"sf{game['n']}.enhancement.*/1.0.0/manifest.toml"))
                path = next((p for p in found if _fits(module, p, game)), None)
                if path is None:
                    continue
            actual = path.read_text(encoding="utf-8").replace("\r\n", "\n")
            got = extract(template(module), actual, game, module)
            pkg = path.parent.parent.name.split(".enhancement.", 1)[1]
            if pkg != module:
                got["package"] = pkg
            out += ["", f"[{module}]"]
            for k, v in got.items():
                d = module_values(module, game, defaults, {}).get(k)
                if v != d:
                    # Keep {{n}} where the default has it, so a value names the game like the default does.
                    out.append(f"{k} = {toml_str(v)}")
        values_file.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
        print(f"wrote {values_file}")
        return 0

    with open(values_file, "rb") as f:
        cfg = tomllib.load(f)
    game = cfg["game"]
    drift = 0
    for module in modules():
        if module not in cfg:
            continue
        vals = module_values(module, game, defaults, cfg[module])
        text = render(template(module), vals, module)
        path = manifest_path(port, vals)
        old = path.read_bytes().decode("utf-8") if path.exists() else None
        if args.check:
            if old is None or old.replace("\r\n", "\n") != text:
                print(f"drift: {path.relative_to(port).as_posix()} differs from the template "
                      f"(run port-common/tools/sf_manifests.py --port .)")
                drift += 1
            continue
        eol = "\r\n" if old is not None and "\r\n" in old else "\n"
        new = text.replace("\n", eol)
        if old != new:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(new.encode("utf-8"))
            print(f"wrote {path.relative_to(port).as_posix()}")
    if args.check:
        print("manifests match the templates" if not drift else f"{drift} manifest(s) drifted")
    return 1 if drift else 0


def _fits(module: str, path: Path, game: dict) -> bool:
    try:
        extract(template(module), path.read_text(encoding="utf-8").replace("\r\n", "\n"), game, module)
        return True
    except SystemExit:
        return False


if __name__ == "__main__":
    sys.exit(main())
