"""Build a translation pack: a Windows download that holds the program as compiled parts, without any game code.

  python build_translate_pack.py --kit DIR --out DIR [--work DIR] [--jobs N] [--no-zip]

--kit: an extracted Windows build kit (package_source_kit.sh, with its kit-cache). It holds no disc data and no
generated game C, and this script refuses one that does. Everything in the pack is built from that kit in a folder
where the game never existed, so no part can hold translated game code: neither an object nor a precompiled result.

How it works. The kit is configured as a player's build, with stand-in files instead of the game C
(as in build_kit_cache.sh), and every object except the stand-ins is compiled. They are LLVM bitcode (ThinLTO). Then a
stand-in for the game, written here, calls the framework functions that translated code calls (standin_names.txt) and
the program is linked once with a ThinLTO cache. That cache ships: on the player's PC the linker reuses every result
that does not depend on the game. A result that does depend on it has another key there and is made again, so a wrong
list only costs time. translate_game.py does the player's side.

Writes --out/<PRODUCT>-<VERSION>-translate/ and, unless --no-zip, <PRODUCT>-v<VERSION>-windows-x64-translate.zip with
its .sha256. Run tools/audit_pack.py on it with the port's disc before it leaves the PC.

Windows only. Needs the portable cmake-clang toolchain that the kit uses. Shared by the ports (psx-port-common, MIT).
"""
import argparse
import ast
import ctypes
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import pack_launcher

STUBS = {  # the names that configure looks for in generated C; no code (see build_kit_cache.sh, write_stubs)
    "{stem}_dispatch.c": '/* stand-in: no game code; #include "psx_static_calls.h"; PSX_NATIVE_TAIL_GAME_V1 */\n'
                         "int psx_game_text_native_ok(unsigned a);\nint psx_game_text_native_ok_full(unsigned a);\n"
                         "unsigned psx_game_source_page_crc32(unsigned p);\n",
    "{stem}_full_0.c": "/* stand-in: no game code; psx_native_span.h; psx-direct-memory-v1 */\n"}
GAME_FUNCTIONS = ("psx_dispatch_game_compiled", "psx_game_is_function_entry", "psx_game_native_tail_enter",
                  "psx_game_text_native_ok", "psx_game_text_native_ok_full", "psx_game_address_in_text")
EMITTED_HEADERS = ("psx_runtime.h", "psx_static_calls.h", "psx_native_span.h")
C_HEADERS = ("assert ctype errno fenv float inttypes limits locale math setjmp signal stdarg stdbool stddef stdint "
             "stdio stdlib string time wchar intrin immintrin windows").split()
# What the translation itself reads, from the kit's root and from psxrecomp/.
PROJECT = ("game.toml", "seeds", "symbols.toml", "psx_symbols.h", "disc_probe.json", "catalog_identity.json", "VERSION",
           "build-recompiler")
FRAMEWORK = ("psxrecomp_cli.py", "bios", "LICENSE", "THIRD_PARTY_ATTRIBUTION.md", "recompiler/seeds",
             "runtime/include", "generated/OpenBIOS_dispatch.c", "generated/OpenBIOS_full.c")
SETUP_FILES = ("assets", "bios", "mods", "game.toml", "game_options.toml", "psx_game_version.txt")
SKIP = shutil.ignore_patterns("__pycache__", "*.pyc", "tests", "test_*", "ci", "duckstation")


def die(text):
    sys.exit(f"build_translate_pack: error: {text}")


def say(text):
    print(f"[translate-pack] {text}", flush=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def run(cmd, log=None, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, encoding="utf-8", errors="replace", **kw)
    if log:
        with open(log, "a", encoding="utf-8") as f:
            f.write(r.stdout + r.stderr)
    if r.returncode:
        die(f"{Path(str(cmd[0])).name} failed (exit {r.returncode}):\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout


def read_env(path):
    rows = (line.split("=", 1) for line in path.read_text(encoding="utf-8").splitlines()
            if "=" in line and not line.lstrip().startswith("#"))
    return {k.strip(): v.strip() for k, v in rows}


def check_clean(tree, stem):
    """Refuse a tree that holds anything from a disc or a retail BIOS."""
    bad = [d for d in ("generated", "disc", "build-release", "saves") if (tree / d).exists()]
    for f in tree.rglob("*"):
        low = f.name.lower()
        if re.fullmatch(r"scph\w*_(full|dispatch).*\.c", low) or low.endswith((".cue", ".chd", ".iso", ".mcd", ".mcr")) \
                or low.startswith((stem.lower() + "_full", stem.lower() + "_dispatch")) or low == stem.lower():
            bad.append(f.relative_to(tree).as_posix())
    if bad:
        die("the kit holds game or BIOS data: " + ", ".join(bad[:10]))


def split_command(line):
    """The arguments of a Windows command line, by Windows' own rules."""
    count = ctypes.c_int()
    parse = ctypes.windll.shell32.CommandLineToArgvW
    parse.restype = ctypes.POINTER(ctypes.c_wchar_p)
    words = parse(ctypes.c_wchar_p(line), ctypes.byref(count))
    return [words[i] for i in range(count.value)]


class Ninja:
    """What the build file says about the program: link inputs, libraries, flags and the game C compile command."""
    def __init__(self, build, exe, tools):
        self.build, self.tools = build, tools
        text = (build / "build.ninja").read_text(encoding="utf-8").replace("$\n", "")
        m = re.search(r"^build " + re.escape(exe) + r"[^:\n]*: \S+ (.*?)\n((?:  .*\n)*)", text, re.M)
        if not m:
            die(f"build.ninja does not build {exe}")
        undo = lambda s: s.replace("$:", ":").replace("$ ", " ")  # noqa: E731
        head, _, tail = m.group(1).partition(" | ")
        values = dict(re.findall(r"^  (\w+) = (.*)$", m.group(2), re.M))
        self.inputs = [undo(x) for x in head.split()]
        self.depends = [undo(x) for x in tail.replace("||", " ").replace("|", " ").split()]
        self.libraries = undo(values["LINK_LIBRARIES"]).split()
        self.flags = undo(values["FLAGS"]).split() + undo(values["LINK_FLAGS"]).split()

    def game_command(self, source):
        rows = json.loads(run([self.tools / "ninja.exe", "-t", "compdb"], cwd=self.build))
        for row in rows:
            if row["file"].replace("\\", "/").endswith("/" + source) and " -c " in row["command"]:
                words = split_command(row["command"])
                start = next(i for i, w in enumerate(words) if re.search(r"clang(\.exe)?$", w))
                return words[start + 1:]
        die(f"no compile command for {source}")


def game_flags(words):
    """(flags without the include folders, include folders) of the game C compile command."""
    flags, folders, skip = [], [], False
    for w in words:
        if skip:
            skip = False
        elif w in ("-o", "-MT", "-MF", "-MQ", "-c"):
            skip = True
        elif w in ("-MD", "-MMD"):
            pass
        elif w.startswith("-I") or w.startswith("-isystem"):
            folders.append(Path(w[2:] if w.startswith("-I") else w[8:]))  # CMake writes the folder without a space
        else:
            flags.append(w)
    return flags, folders


def standin_source(names, kinds):
    functions = [n for n in names if kinds.get(n) in ("T", "t", "W", "w")]
    data = [n for n in names if n in kinds and n not in functions]
    missing = [n for n in names if n not in kinds and not n.startswith("psx_game_")]
    if missing:
        say("not in this framework version, left out: " + " ".join(missing))
    use = "".join(f" r += {n};\n" for n in data) + "".join(f" {n}(c, r, r, r);\n" for n in functions)
    return ("/* Stand-in for the game: our own text. It calls what translated code calls. */\n#include <stdint.h>\n"
            + "".join(f"extern void {n}();\n" for n in functions) + "".join(f"extern volatile char {n};\n" for n in data)
            + "int standin_use(void *c) { int r = 0;\n" + use + " return r; }\n"
            + "".join(f"__attribute__((noinline)) int {n}(void *c) {{ return standin_use(c); }}\n" for n in GAME_FUNCTIONS)
            + "const uint32_t *psx_game_source_page_crc32(uint32_t *a, uint32_t *b, uint32_t *c)"
              " { standin_use(a); (void)b; (void)c; return 0; }\n")


def dependencies(clang, args, probe, cwd):
    """Every header the probe reads, system headers included."""
    out = run([clang, *args, "-M", probe], cwd=cwd)
    return [Path(p.replace("\\ ", " ")) for p in re.split(r"(?<!\\)\s+", out.partition(": ")[2].replace("\\\n", " ").strip())
            if p]


def dll_closure(tools, names):
    found, todo = set(), list(names)
    while todo:
        name = todo.pop()
        if name in found:
            continue
        found.add(name)
        out = run([tools / "llvm-readobj.exe", "--coff-imports", tools / name])
        todo += [n for n in re.findall(r"^  Name: (\S+)$", out, re.M) if (tools / n).is_file()]
    return sorted(found)


def tool_closure(framework):
    """The framework's Python tools that its command line tool uses: imported, or started by file name."""
    found, todo = set(), [framework / "psxrecomp_cli.py"]
    while todo:
        names = set()
        for node in ast.walk(ast.parse(todo.pop().read_text(encoding="utf-8"))):
            if isinstance(node, ast.Import):
                names |= {n.name.split(".")[0] for n in node.names}
            elif isinstance(node, ast.ImportFrom) and node.module:
                names.add(node.module.split(".")[0])
            elif isinstance(node, ast.Constant) and isinstance(node.value, str) and re.fullmatch(r"[\w/]*\w+\.py", node.value):
                names.add(Path(node.value).stem)
        for tool in {framework / "tools" / (n + ".py") for n in names} - found:
            if tool.is_file():
                found.add(tool)
                todo.append(tool)
    return sorted(found)


def copy_compiler(toolchain, dest, headers, libraries):
    tools = toolchain / "bin"
    keep = {"clang.exe", "clang++.exe", "ld.lld.exe"} | {p.name for p in tools.glob("clang-[0-9]*.exe")}
    for name in dll_closure(tools, keep) + ["mingw32-common.cfg", "x86_64-w64-windows-gnu.cfg"]:
        (dest / "bin").mkdir(parents=True, exist_ok=True)
        shutil.copy2(tools / name, dest / "bin" / name)
    for path in sorted({*headers, *libraries}):
        target = dest / path.relative_to(toolchain)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
    shutil.copy2(toolchain / "LICENSE.TXT", dest / "LICENSE.TXT")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--kit", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--work", type=Path, help="work folder, kept (default: <out>/work, deleted at the end)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 4))
    ap.add_argument("--no-zip", action="store_true")
    ap.add_argument("--resume", action="store_true", help="development: go on with the parts compiled in --work")
    a = ap.parse_args()
    if os.name != "nt":
        die("the pack is built on Windows only")
    kit, out = a.kit.resolve(), a.out.resolve()
    work = (a.work or a.out / "work").resolve()
    for need in ("game.toml", "VERSION", "packaging/port.env", "packaging/kit/cmake_options.txt", "psxrecomp/psxrecomp_cli.py",
                 "build-recompiler/psxrecomp-game.exe"):
        if not (kit / need).is_file():
            die(f"{kit} is not a Windows kit with its kit cache: no {need}")
    env = read_env(kit / "packaging" / "port.env")
    product, stem = env["PRODUCT"], env["GAME_STEM"]
    exe = env.get("EXE_NAME") or product + "_Recompiled"
    version = (kit / "VERSION").read_text(encoding="utf-8").strip()
    check_clean(kit, stem)
    if (kit / "aot").exists():
        die("ports with an overlay recipe (aot/) are not supported yet")
    try:
        profile = pack_launcher.make((kit / "recomplauncher.json").read_text(encoding="utf-8"), product + ".exe", exe + ".exe")
    except (OSError, ValueError, KeyError) as error:
        die(f"no RecompLauncher file for the pack: {error}")

    src, log = work / "src", work / "build.log"
    build = src / "build-release"
    if not (a.resume and (build / "build.ninja").is_file()):
        if work.exists() and any(work.iterdir()):
            die(f"{work} is not empty")
        say(f"copying the kit ({product} {version})")
        shutil.copytree(kit, src)
        run([sys.executable, "-c", "import sys; from pathlib import Path; sys.path.insert(0, 'psxrecomp'); import psxrecomp_cli as c; "
             "c.regen_bios_profile(Path('.').resolve(), 'bios/OpenBIOS.toml', progress=c.ProgressReporter())"], log, cwd=src)
        (src / "generated").mkdir()
        for name, text in STUBS.items():
            (src / "generated" / name.format(stem=stem)).write_text(text, encoding="utf-8", newline="\n")

        say("configuring without game code")
        run([sys.executable, src / "psxrecomp" / "psxrecomp_cli.py", "rebuild", "--config", "game.toml", "--project-root",
                    ".", "--build-dir", "build-release", "--exe-basename", exe, "--no-pgo", "--no-toolchain-download", "--target",
                    "psx-runtime_mod_catalog_stage", "--no-product", "--cmake-options-file", "packaging/kit/cmake_options.txt",
                    "--cmake-options-platform", "windows", f"--cmake-extra=-DPSX_GAME_VERSION={version}"], log, cwd=src)
    sys.path.insert(0, str(src / "psxrecomp"))
    import psxrecomp_cli as cli
    text = log.read_text(encoding="utf-8")
    if "linking generated game C (full runtime)" not in text:
        die(f"configure did not take the game's path ({log})")
    linked = re.findall(r"BIOS backends linked: (\S+)", text)
    if linked[-1:] != ["OpenBIOS"]:
        die(f"configure linked BIOS backends {linked[-1:]}, expected OpenBIOS only")
    cache_text = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    compiler = Path(re.search(r"^CMAKE_C_COMPILER:\w+=(.+)$", cache_text, re.M).group(1))
    tools = compiler.parent
    toolchain = tools.parent
    ninja = Ninja(build, exe + ".exe", tools)
    standins = [i for i in ninja.inputs if "/generated/" + stem + "_" in i]
    if len(standins) != len(STUBS):
        die(f"expected {len(STUBS)} stand-in objects, found {standins}")

    say(f"compiling {len(ninja.inputs) - len(standins)} parts")
    wanted = [x for x in ninja.inputs + ninja.depends if x not in standins]
    (work / "targets.txt").write_text("\n".join(wanted), encoding="utf-8")
    for i in range(0, len(wanted), 100):
        run([tools / "ninja.exe", "-j", a.jobs, *wanted[i:i + 100]], log, cwd=build)
    run(["cmd", "/c", str(build / "CMakeFiles" / "psx-runtime.dir" / "post-build.bat")], log, cwd=build)

    root = out / f"{product}-{version}-translate"
    shutil.rmtree(root, ignore_errors=True)
    engine = root / "engine"
    (engine / "parts").mkdir(parents=True)

    # Link inputs, in the order of the real build: the game's objects keep their place.
    inputs, count = [], 0
    for item in ninja.inputs + ninja.libraries:
        if item in standins:
            inputs.append("@game-dispatch" if item.endswith("_dispatch.c.obj") else "@game-full")
            continue
        path = Path(item) if Path(item).is_absolute() else build / item
        if item.startswith("-"):
            inputs.append(item)
            continue
        if not path.is_file():
            die(f"link input not found: {item}")
        name = f"parts/{count:03d}-{path.name}"
        shutil.copyfile(path, engine / name)
        inputs.append(name)
        count += 1

    flags, folders = game_flags(ninja.game_command(f"generated/{stem}_full_0.c"))
    probe = work / "probe.c"
    probe.write_text("".join(f'#include "{h}"\n' for h in EMITTED_HEADERS), encoding="utf-8")
    compile_flags, system = list(flags), set()
    headers = dependencies(compiler, flags + [f"-I{f}" for f in folders], probe, build)
    used = {}
    for header in (h.resolve() for h in headers[1:]):
        home = next((i for i, f in enumerate(folders) if header.is_relative_to(f.resolve())), None)
        if home is None:
            if not header.is_relative_to(toolchain.resolve()):
                die(f"header outside the kit and the compiler: {header}")
            system.add(header)
            continue
        used.setdefault(home, []).append(header)
    for home in sorted(used):
        for header in used[home]:
            target = engine / "include" / str(home) / header.relative_to(folders[home].resolve())
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(header, target)
        compile_flags.append(f"-Iinclude/{home}")

    say("linking with the stand-in, to make the precompiled results")
    parts = [engine / i for i in inputs if i.startswith("parts/")]
    kinds = {}
    for line in run([tools / "llvm-nm.exe", "--defined-only", "-g", *[p for p in parts if p.suffix == ".obj"]]).splitlines():
        words = line.split()
        if len(words) == 3:
            kinds[words[2]] = words[1]
    standin = work / "standin.c"
    names = (HERE / "standin_names.txt").read_text(encoding="utf-8").split()
    standin.write_text(standin_source(names, kinds), encoding="utf-8")
    run([compiler, *compile_flags, "-Wno-everything", "-c", standin, "-o", work / "standin.obj"], log, cwd=engine)
    response = work / "standin.rsp"
    rows = [str(work / "standin.obj") if i == "@game-full" else i if i.startswith("-") else str(engine / i)
            for i in inputs if i != "@game-dispatch"]
    response.write_text("\n".join('"' + r.replace("\\", "/") + '"' for r in rows), encoding="utf-8")
    cache = engine / "cache"
    run([tools / "clang++.exe", *ninja.flags, f"-Wl,--thinlto-cache-dir={cache}", "-Wl,--verbose", "@" + str(response),
                 "-o", work / "standin.exe"], log, cwd=engine)
    for entry in cache.iterdir():  # the stand-in's own result, and the linker's time stamp
        if not entry.name.startswith("llvmcache-") or b"standin_use" in entry.read_bytes():
            entry.unlink()
    precompiled = len(list(cache.iterdir()))
    if precompiled < count // 2:
        die(f"only {precompiled} precompiled results for {count} parts")

    say("copying the compiler files that are needed")
    probe.write_text("".join(f"#include <{h}.h>\n" for h in C_HEADERS), encoding="utf-8")
    system |= {h.resolve() for h in dependencies(compiler, ["-O2"], probe, build)[1:]}
    (work / "dll.c").write_text("#include <stdio.h>\nint f(void) { return puts(\"\"); }\n", encoding="utf-8")
    run([compiler, "-shared", "-O2", "-v", "-Wl,--verbose", work / "dll.c", "-o", work / "dll.dll"], log)
    libraries = linker_files((log).read_text(encoding="utf-8"), toolchain.resolve())
    if not libraries:
        die("the linker named no library files")
    copy_compiler(toolchain.resolve(), root / "compiler", system, libraries)

    say("staging the game folder and the translator")
    stage = root / "product"
    stage.mkdir()
    for name in ("assets", "bios", "mods", "shaders"):
        if (build / name).is_dir():
            shutil.copytree(build / name, stage / name)
    for f in build.iterdir():
        if f.name in ("game.toml", "game_options.toml", "HOW_TO_RUN.txt", "psx_game_version.txt", exe + ".execution.json"):
            shutil.copyfile(f, stage / f.name)
    cli.stage_overlay_toolchain_for_product(src, stage, cli.ProgressReporter())
    (stage / "overlay_toolchain" / "compiler.txt").unlink()  # names this PC's compiler; the player's side writes it
    # One Python for both uses: the translator runs on it, and translate_game.py copies it into the finished game. The
    # embeddable Python takes its module folders from the ._pth file only, so each use has its own.
    bundled = stage / "overlay_toolchain" / "python"
    shutil.copytree(bundled, root / "python")
    for f in sorted(bundled.rglob("*"), reverse=True):
        if f.is_dir():
            f.rmdir()
        elif f.suffix != "._pth":
            f.unlink()
    for f in (root / "python").glob("*._pth"):
        f.write_text(f.read_text(encoding="utf-8").rstrip() + "\n../translate/psxrecomp\n../translate/psxrecomp/tools\n",
                     encoding="utf-8")
    project = root / "translate"
    project.mkdir()
    for base, names_, dest in ((src, PROJECT, project), (src / "psxrecomp", FRAMEWORK, project / "psxrecomp")):
        for name in names_:
            if (base / name).is_dir():
                shutil.copytree(base / name, dest / name, ignore=SKIP)
            elif (base / name).is_file():
                (dest / name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(base / name, dest / name)
    (project / "psxrecomp" / "tools").mkdir(parents=True)
    for tool in tool_closure(src / "psxrecomp"):
        shutil.copyfile(tool, project / "psxrecomp" / "tools" / tool.name)
    shutil.copyfile(HERE / "translate_game.py", root / "translate_game.py")
    # The setup program of the kit, with the files it reads: next to engine/pack.json it shows the translation screen.
    setup = kit / f"{product}.exe"
    if not setup.is_file():
        die(f"the kit has no setup program: {setup.name}")
    shutil.copyfile(setup, root / setup.name)
    for name in SETUP_FILES:
        if (kit / name).is_dir():
            shutil.copytree(kit / name, root / name, ignore=SKIP)
        elif (kit / name).is_file():
            shutil.copyfile(kit / name, root / name)
    for f in kit.iterdir():
        if f.name.startswith("LICENSE") or f.name == "VERSION":
            shutil.copyfile(f, root / f.name)
    (root / "recomplauncher.json").write_text(profile, encoding="utf-8", newline="\n")

    game = cli.load_sections(src / "game.toml")
    sizes = (game.get("prepare_disc") or {}).get("known_sizes") or [700 << 20]
    files = {f.relative_to(root).as_posix(): sha256(f) for f in sorted(root.rglob("*")) if f.is_file()}
    (engine / "pack.json").write_text(json.dumps({
        "format": 1, "product": product, "version": version, "exe": exe + ".exe", "disc_bytes": max(int(s) for s in sizes),
        "game": {"full_glob": f"{stem}_full_*.c", "dispatch": f"{stem}_dispatch.c"},
        "compile": compile_flags, "link": {"flags": ninja.flags, "inputs": inputs}, "precompiled": precompiled,
        "files": files}, indent=1), encoding="utf-8", newline="\n")
    size = sum(f.stat().st_size for f in root.rglob("*") if f.is_file())
    say(f"{root}: {len(files) + 1} files, {size / 1e6:.0f} MB, {count} parts, {precompiled} precompiled results")
    if not a.no_zip:
        target = out / f"{product}-v{version}-windows-x64-translate.zip"
        with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for f in sorted(root.rglob("*")):
                if f.is_file():
                    info = zipfile.ZipInfo(f"{root.name}/{f.relative_to(root).as_posix()}", (1980, 1, 1, 0, 0, 0))
                    info.compress_type = zipfile.ZIP_DEFLATED
                    z.writestr(info, f.read_bytes())
        target.with_name(target.name + ".sha256").write_text(f"{sha256(target)}  {target.name}\n", encoding="utf-8", newline="\n")
        say(f"{target}: {target.stat().st_size / 1e6:.0f} MB")
    if not a.work:
        shutil.rmtree(work, ignore_errors=True)


def linker_files(text, toolchain):
    """Library and start files that the linker read, from its --verbose output."""
    found = set()
    for word in re.findall(r"[A-Za-z]:[\\/][^\r\n\"*?<>|]*?\.(?:a|o|lib)\b", text):
        path = Path(word)
        if path.is_file() and path.resolve().is_relative_to(toolchain):
            found.add(path.resolve())
    return found


if __name__ == "__main__":
    main()
