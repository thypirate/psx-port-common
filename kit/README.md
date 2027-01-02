# kit/: the release-kit pipeline, shared by every port

One copy of what every port used to carry in `scripts/` and `packaging/kit/`. A port keeps only its game's values,
in `packaging/port.env`, and thin wrappers in `scripts/` (so the commands in its docs and its `.githooks/pre-push`
stay the same). Every script here finds the port two folders up (`<port>/port-common/kit/`).

| File | What it does |
|---|---|
| `package_source_kit.sh` | assembles a build kit (sources at a commit + player scripts), with its gates |
| `build_setup_host.sh` | builds the Windows setup launcher `<PRODUCT>.exe` (no game C, OpenBIOS only) |
| `build_kit_cache.sh` | prebuilt emitters + framework compiler cache for the Windows kit |
| `build_translate_pack.py` | builds the translation pack from a Windows kit (see "Translation pack") |
| `attach_translate_pack.py` | attaches a tested pack to a published release and names it in the notes |
| `translate_game.py` | the player's side of that pack: disc in, finished game out |
| `pack_launcher.py` | makes the pack's `recomplauncher.json` from the kit's, for RecompLauncher |
| `standin_names.txt` | the framework functions that translated code calls; the pack's stand-in game calls them too |
| `check_release_assets.sh` | checks a folder of release assets (local `dist/`, or a published release) |
| `check_release_assets.py` | applies shared path checks to both staged trees and archives, then verifies release checksums and layout in assets mode |
| `check_kit_options.py` | drift test: the cmake options of every build path against the player scripts |
| `package_windows.sh`, `release_zip.sh`, `test_build.sh` | the local playtest zip and the pre-push test build (ports with a `scripts/` wrapper for them) |
| `templates/*.in` | `Build_From_Disc.cmd`, `build_from_disc.sh`, `play.sh`, written into the kit root with the port's values |
| `port_env.sh` | reads `packaging/port.env`; writes templates |

The reusable workflows are in `.github/workflows/`: `kit-release.yml` (the port's `release.yml` calls it) and
`kit-check-release.yml` (the port's `check-release.yml`). Pin them to the commit the port's `port-common/` submodule
pins, so the workflow and the scripts it runs come from the same commit.

## Build flavor

The CMake options of every player build are in one file of the port, `packaging/kit/cmake_options.txt`. These all pass it
to `psxrecomp_cli.py rebuild --cmake-options-file`: `Build_From_Disc.cmd`, `build_from_disc.sh`, `build_kit_cache.sh`,
`test_build.sh`, the compile check in `kit-release.yml` and the setup launcher's wizard (`codegen_setup.c`'s
`rebuild_cmake_options_file`).

- `rebuild` applies the `windows:` lines on Windows only. Link-time optimisation (`windows: -DPSX_RUNTIME_IPO=ON`) is
  such a line: Linux builds with the player's own compiler, and no test builds the game code there.
- `-DPSX_MOD_DEVELOPER_CHANNEL=OFF` keeps the mod developer channel off, so mod features labelled
  `channel = "developer"` never reach players.
- `check_kit_options.py` fails when the effective options of one path drift from the others. Run it after a change to
  the file or to any of those paths.

## Validation

Packaging and release checks need Python 3.9 or later with its standard library. The Bash entry points select
an interpreter and pass the port settings. The kit checker uses the pinned `tools/audit_release.py` rules on
both the staged files and the finished archive. This catches a save or generated source even if the file was
added after staging. Keep game executables out of the kit. The setup launcher and specific OpenBIOS files
are expected. Links and duplicate normalized filenames are refused.

A kit holds no game pictures, sound or video. `package_source_kit.sh` leaves out the port's README screenshots, the
other games' screenshots in the framework's docs and the controller art of other consoles. The checker then refuses
every picture, sound or video file that is not listed by name in `MEDIA_ALLOW` (`check_release_assets.py`): the app
icon, the launcher's own art, and small test pictures and manual icons of the vendored code. Look at a new file before
you add it to the list. The README inside a kit shows its screenshot as a missing picture.

Run `bash scripts/check_release_assets.sh DIR` from the port. Give each kit one adjacent `.sha256` file with
one record naming exactly that archive. The checker hashes the archive itself, so a copied sidecar cannot
verify another kit. It also checks archive integrity and required files under one root. The release workflow
separately requires all three platforms. For a full content or manifest audit run
`python -I port-common/tools/audit_release.py --help` and supply the intended manifest and OpenBIOS exceptions.

Run `python -m unittest discover -s tests -v` from the Common checkout with Git Bash or Bash and NumPy 2.
The tests use temporary kits and synthetic disc sectors.

## Translation pack

A second Windows download, next to the build kit. It holds the program as compiled parts, a compiler and a Python, so
the player needs no tools and no network. It holds no game code: `translate_game.py` translates the player's own disc
and links the result with those parts. The instructions are the same as in a kit build; only the order of constants in
memory differs.

Measured on Road Rash 3D: the zip is 109 MB. From disc to game takes about a minute on a PC with 16 threads, and 80 to
95 seconds on 4 of them.

Two things keep game code out, and a release needs both:

1. **Where it is built.** `build_translate_pack.py` starts from an extracted kit, in a folder where the game never
   existed. It refuses a kit that holds disc data or generated C. This is the main protection.
2. **The audit.** `tools/audit_pack.py` looks for disc pieces, translated function names and private paths. It plants
   one example of each and must find all three. It cannot recognise translated code whose names were removed, because
   compiled C shares no bytes with the disc. So a clean audit does not make up for a pack built elsewhere.

The player sees one window: the kit's setup program, which finds `engine/pack.json` beside it. It asks only for the
disc, runs `translate_game.py` with progress, time left and Cancel, then starts the game. Later starts go straight to
the game. The kit's framework needs `host/psx_translate_pack.h` and its launcher needs `prepare_cancel`. An older
setup program does not know packs. Cancel, a closed window or a crash also end the compilers, and the next try
continues from the finished parts. The game, its saves and its settings are in `game/`.

RecompLauncher takes one Windows file from a release. Kit and pack score the same in its rule, so it may take either.
`pack_launcher.py` therefore gives the pack its own `recomplauncher.json`: the setup step is the setup program's
`--prepare`, the finished game and the saves are in `game/`, and `.chd` is not offered. The builder stops when the
kit's file says something that it cannot change.

`translate_game.py` exits with 0 (done), 1 (failed), 2 (wrong use or damaged pack), 3 (wrong disc) or 4 (not enough disk
space). `--json-progress` prints the progress for a screen. A stopped run continues where it was.

Limits today:

- Windows only. No `.chd` discs.
- One disc only. Syphon Filter 2 is not supported yet, and ports with an `aot/` folder are refused.
- The finished game names the pack's compiler by its full path, so the folder must not move after the build.
- A pack built on GitHub has only the OpenGL and Software renderers, because GitHub's runners have no Vulkan SDK.
- With the player's own BIOS, the first start takes about two minutes on 4 threads, as in a kit build.
- Not tested yet: another PC and a processor with slow cores.

`check_release_assets.py` accepts one pack beside the Windows kit of the same version. It refuses a pack with:

- files that are not exactly the ones listed in `engine/pack.json`;
- an unlisted program, folder or picture, or a save or disc file;
- translated function names, a user folder or a build folder outside GitHub's runners (`D:\a\`).

So a pack built on your own PC is for tests only. This check has no disc, so a release also needs the audit above.

## packaging/port.env

`KEY=VALUE` lines and `#` comments. The value is the rest of the line: no quotes, no expansion.

| Key | Required | Meaning (example: Syphon Filter) |
|---|---|---|
| `PRODUCT` | yes | kit and archive names; the setup launcher is `<PRODUCT>.exe`, the game `<PRODUCT>_Recompiled` (`SyphonFilter`) |
| `DISPLAY` | yes | the name the player scripts print: `== <DISPLAY> Recompiled <version>: build from ...` (`SyphonFilter`) |
| `GAME` | yes | the game's title in messages (`Syphon Filter`) |
| `ENV_PREFIX` | yes | `<ENV_PREFIX>_KIT_TOOLCHAIN`, `-D<ENV_PREFIX>_SETUP_HOST`, `<ENV_PREFIX>_STABLE_RELEASES`, `<ENV_PREFIX>_DISC_BIN`, `<ENV_PREFIX>_VERSION` (`SF1`) |
| `GAME_STEM` | yes | `generated/<GAME_STEM>_dispatch.c` (`SCUS_942.40`) |
| `DISC_SERIAL` | yes | the disc's serial (`SCUS-94240`) |
| `DISC_CUE` | yes | the disc's usual file name: examples, and `disc/` in local builds (`Syphon Filter (v1.1).cue`) |
| `DISC_PROMPT` | yes | "Drag your `<DISC_PROMPT>` .cue file here" (`Syphon Filter (USA)`) |
| `NOTES_DISC` | yes | release notes: "from **your own** `<NOTES_DISC>`." (`Syphon Filter (USA v1.1, SCUS-94240) disc dump`) |
| `DISC2_CUE` | no | a second disc: the scripts take Disc 2 and run `scripts/kit_discs.py` |
| `DISC_TRACKS_NOTE` | no | one more line in `Build_From_Disc.cmd`'s header (multi-track dumps) |
| `DISC_COPIED` | no | `1`: the scripts say the dump is copied into `disc/` |
| `PREPARE` | no | `1`: `build_from_disc.sh --prepare` (RecompLauncher's prepare step) |
| `KIT_SHADERS` | no | `1`: the kit root carries `port-common/shaders/` (the game reads them) |
| `KIT_REQUIRED_FILES` | no | more files every kit must hold (space-separated paths) |
| `REPO_NAME` | for local zips | the repository's name in the zip's `VERSION.txt` |
| `TEST_DEBUG_PORT` | for `test_build.sh` | the debug port of the test build's warm-up run |
| `LOCAL_BUILD_DIR` | no | the developer's Windows build (`build-win`) |
| `TEST_EXE_FORBIDDEN` | no | grep pattern a test build must not hold (`PSX_TEST_`) |
| `WINDOWS_EXTRA_FILES` | no | more files from the port for the local Windows zip |
| `AUDIT_ARGS` | no | more `audit_exe.py` arguments (paths relative to the port) |
| `PGXP_OPTION` | no | the CMake cache option that switches PGXP, for `VERSION.txt` (else "always") |
| `EXE_NAME`, `SETUP_EXE`, `BUNDLE_ID` | no | derived from `PRODUCT` unless set |

## Templates

`port_env.sh`'s `port_render` replaces `@KEY@` with the value (a key with no value stops the kit) and keeps or drops
the lines between `@IF KEY@` (or `@IF !KEY@`), `@ELSE@` and `@ENDIF@`, each on a line of its own (nesting allowed).
A key counts as set when its value is neither empty nor `0`. `check_kit_options.py` reads the templates the same way.
