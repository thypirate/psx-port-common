# Releasing a port

How every port makes, tests and publishes a release. The port's own `docs/RELEASING.md` has its values, its extra
steps and what differs from this guide; where the two differ, the port's file wins.

Names in `<...>` are keys of the port's `packaging/port.env` ([kit/README.md](../kit/README.md) lists them):
`<PRODUCT>` names the kit and the programs, `<ENV_PREFIX>` starts the port's variables and options, `<DISC_CUE>` is the
disc's file name. Commands run from the port's root.

A release is the **build kits** for Windows, Linux and macOS: the sources at one commit plus a launcher (Windows,
`<PRODUCT>.exe`) or script that builds the game on the player's computer from their own disc. The port's `release.yml`
assembles them, checks each on GitHub's runners and publishes the release; its `check-release.yml` then checks what was
published. Both call the reusable workflows of this repository (`kit-release.yml` and `kit-check-release.yml`), pinned
to the commit the port's `port-common/` submodule pins, and the port's `scripts/` run `port-common/kit/`. The port keeps
only its values in `packaging/port.env` and its own `packaging/kit/BUILD_FROM_DISC.txt` and `cmake_options.txt`. A
change to the pipeline itself goes to this repository first, then a `port-common` bump in the port.

**No prebuilt game is ever published.** A built game holds the game's code, translated to C and compiled, so it stays
on the machine it was built on. That includes the playtest zip `scripts/release_zip.sh` makes on the machine with the
disc and BIOS.

Some ports have no playtest zip (no `scripts/release_zip.sh`, `scripts/test_build.sh` or `.githooks/`). Skip those
parts there; the port's file says how to check the working build instead.

## Versions

The `VERSION` file at the port's root (one line, `X.Y.Z`, a [Semantic Version](https://semver.org)) is the only
version source. CMake hands it to the build (the runtime's `PSX_GAME_VERSION`), each kit carries it, and the scripts and
`release.yml` read it. The playtest zip's `VERSION.txt` adds the commit (first line `X.Y.Z+<commit>`). Between releases
it holds the last released version: nothing counts commits, and no tag or script works the version out.

A release sets it in one commit, `chore: release X.Y.Z`, that changes `VERSION` to `X.Y.Z` and renames the CHANGELOG's
`## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD` (with a new, empty `## [Unreleased]` above it). Pick X.Y.Z from what
changed since the last release:

| Changes since the last release | Bump | Example |
|---|---|---|
| fixes only (`fix: ...`) | patch | 0.2.0 → 0.2.1 |
| a new feature (`feat: ...`) | minor, patch back to 0 | 0.2.1 → 0.3.0 |
| a breaking change (`feat!: ...`, `BREAKING CHANGE:`) | major (minor while still 0.x) | 0.3.0 → 0.4.0, 1.2.3 → 2.0.0 |

Then run the release workflow (below). Without a version it uses `VERSION`, and it refuses to publish when the tag
`vX.Y.Z` exists already: the bump was forgotten, and publishing would replace the last release's kits.

## Test build after every push

Each push to `main` can build a playtest zip of it on the machine with the disc and BIOS. Enable it once per clone.
First run `git config --global core.hooksPath`.

If it prints nothing, Git has no global hook folder:

```bash
git config core.hooksPath .githooks
```

If it prints a folder, do not run that command: it switches the global hooks off for this clone, including any secret
check before a push. The global pre-push hook must call `.githooks/pre-push` itself. The maintainer's hook does so with:

```bash
git config secretcheck.chain .githooks
```

`.githooks/pre-push` then starts `scripts/test_build.sh` in the background, hidden and at below-normal priority, so
the push is not held up. The builder:

1. waits until the pushed commit is on `origin/main` (up to 15 minutes), and builds the newest `main` then, so
   several quick pushes share one build;
2. stops if a submodule commit `main` pins is not on GitHub (push the framework fork first): the kits are made from
   GitHub's copies, and the test build must match them;
3. checks the commit out cleanly in the worktree `build-testbuild-tree/` (gitignored, kept so later builds are
   incremental), with the submodules taken from this clone's checkouts and the disc and BIOS hard-linked in.
   Uncommitted work in your checkout never reaches a test build;
4. builds the recompiler, runs `generate` from the disc (and the BIOS, which its overlay pass reads through
   `PSXRECOMP_BIOS_ROM`) when anything `generate` may read changed, then `rebuild` with the kit's flavor and the
   version;
5. starts the new build once, muted, until its debug server answers (port `<TEST_DEBUG_PORT>`): a fresh build compiles
   the retail BIOS backend on its first start (cached afterwards), which takes longer than the smoke test waits;
6. runs `scripts/release_zip.sh --test-build`: smoke test (muted), package, audit, checksum. The zip is
   `build-testbuild-tree/dist/<PRODUCT>-vX.Y.Z-<commit>-windows-x64.zip`. Nothing is uploaded.

Progress and errors go to `dist/test-build.log` (the previous run's is `dist/test-build.log.1`). Skip one push with
`<ENV_PREFIX>_NO_TEST_BUILD=1 git push`; run it by hand with `scripts/test_build.sh`.

## 1. Prepare

- Commit everything the release should contain. `scripts/release_zip.sh` refuses uncommitted changes to tracked
  files, and untracked files in `src/`, `mods/`, `packaging/` and `shaders/`. A kit holds only what is committed.
- Push the framework fork first if `psxrecomp/` points at a new commit, and the launcher fork if `recomp-ui/` moved;
  then push `main`. The kits are made from what is on GitHub.
- Set the version: commit `chore: release X.Y.Z`, with `VERSION` changed to `X.Y.Z` and the CHANGELOG's
  `## [Unreleased]` renamed to `## [X.Y.Z] - YYYY-MM-DD` (see "Versions"). That section's text becomes the release
  notes.

## 2. Playtest

### The playtest zip

```bash
scripts/release_zip.sh            # dist/<PRODUCT>-vX.Y.Z-windows-x64.zip + .sha256, for this machine only
```

It builds, runs the boot smoke test (`--no-smoke` skips it), packages with `scripts/package_windows.sh`, and refuses
a zip that holds a disc image, memory card, save state, generated source or any BIOS other than the bundled OpenBIOS.

`package_windows.sh` also refuses an exe that links a recompiled retail BIOS. The framework links one whenever its
generated C sits in `psxrecomp/generated/`, as it does in a tree used for BIOS work: move those files aside or build
from a clean worktree. A player's own BIOS is recompiled on their machine at the first start.

It then runs `port-common/tools/audit_exe.py`: every 32-byte run of the exe is compared with the disc's data sectors
and the retail BIOS dumps in `bios/`, and any shared run stops the packaging with its exe offset and disc file. Runs
that any binary may share (fill, counting tables, digit strings) are ignored. It takes about a minute and needs numpy.
The disc image is the `.bin` beside `<DISC_CUE>` unless `<ENV_PREFIX>_DISC_BIN` names another.

Play the zip before publishing. `--allow-dirty` builds a zip from uncommitted work. `--publish` is refused: the zip is
never uploaded.

### The kit

The zip does not test the kit, and the release workflow has no disc: it checks each kit only with a stand-in. A kit
that nobody built from a real disc has not been tested (Syphon Filter 3's v0.9.0 kit failed on a player's machine that
way). So build and test it too:

```bash
V=X.Y.Z P=<PRODUCT>
# The setup launcher <PRODUCT>.exe (no game C, OpenBIOS only), from the tracked files:
scripts/build_setup_host.sh --out dist/setup-host --version $V
# Prebuilt emitters + framework compiler cache, built from a kit of this commit (needs a commit, like the kit):
scripts/package_source_kit.sh --platform windows-x64 --version $V --out-dir dist/prekit --no-setup-host
mkdir -p dist/prekit-x && unzip -q dist/prekit/$P-v$V-windows-x64-build-kit.zip -d dist/prekit-x
scripts/build_kit_cache.sh --kit dist/prekit-x/$P-$V --out dist/kit-cache
scripts/package_source_kit.sh --platform windows-x64 --version $V --setup-host dist/setup-host --kit-cache dist/kit-cache
# dist/<PRODUCT>-vX.Y.Z-windows-x64-build-kit.zip
```

`--allow-dirty` on both `package_source_kit.sh` calls packs the working copy instead of `HEAD` (through a temporary
index; nothing is committed), for testing the tooling itself. The submodule pins come from that working copy too, so
an uncommitted pin bump (a submodule checked out at the new commit, nothing staged) is packed and named in
`KIT_MANIFEST.txt`; each submodule is still archived at a commit, without its own uncommitted edits. Never publish
such a kit.

The Windows kit also ships `build-recompiler/` (the recompiler, prebuilt) and `kit-cache/ccache/` (the runtime,
launcher, shared cores, third-party libraries and OpenBIOS, already compiled with the kit's flags), so a player's
first build compiles little more than the game C. `build_kit_cache.sh` makes them from a kit made without them
(ccache keys on source bytes, and a kit's files are not the working copy's), with stub game and SCPH-1001 files that
hold no code and are never compiled, and rebuilds the objects from a second folder to prove they all hit.
`package_source_kit.sh --kit-cache` refuses them unless they match the version, the commit and the staged
framework sources. If the kit's sources ever drift from them, the player's build just compiles as before.

Unzip the kit into a fresh folder outside the repo, with no `PSXRECOMP_*` variables set, and build the way a player
does: double-click `<PRODUCT>.exe`, pick the disc and press Generate & rebuild; then, in another fresh folder,
`Build_From_Disc.cmd` with the disc and the BIOS named. Each build must boot and reach gameplay. The owner tests the
kit and OKs it before anything is published.

### The translation pack (Windows, optional)

Build the pack from the finished Windows kit in a folder outside every port (see [kit/README.md](../kit/README.md),
"Translation pack"). For a release:

1. Run the port's `release.yml` with `translate_pack=true`. The port needs that input and must pass it on to the
   shared workflow. GitHub then builds the pack as the artifact `translate-windows-x64`. The workflow never publishes
   it, because the audit needs the disc.
2. Download the artifact.
3. Audit it with the `audit_pack.py` command below, and keep its output in a file. The audit must end with "clean" and
   exit 0.
4. In a fresh folder, unzip the pack, start `<PRODUCT>.exe`, pick the disc and press Translate and play. The game must
   boot and reach gameplay.
5. Publish the kits from the same commit (section 3).
6. Attach that same zip to the release with `attach_translate_pack.py`. Never attach another build. The script refuses a
   pack without a clean audit of that very file, a pack from another commit, and a release that already has one. Without
   `--publish` it changes nothing and shows the new release notes.

```bash
gh workflow run release.yml --ref main -f publish=false -f translate_pack=true
gh run download <run> -n translate-windows-x64 -D <work>/out
# After the audit, the test and the release, in the port's folder:
python port-common/kit/attach_translate_pack.py <work>/out/$P-v$V-windows-x64-translate.zip \
  --audit-log <work>/audit.log --run <run>            # add --publish to attach it
```

For a test you can build it on your own PC. The release check refuses such a pack, because it names your folders:

```bash
mkdir -p <work>/kit && unzip -q dist/$P-v$V-windows-x64-build-kit.zip -d <work>/kit
python port-common/kit/build_translate_pack.py --kit <work>/kit/$P-$V --out <work>/out --work <work>/build
```

The audit, for both:

```bash
python -I port-common/tools/audit_pack.py <work>/out/$P-v$V-windows-x64-translate.zip --disc <track1.bin> \
  --toml game.toml --against <retail BIOS> --known <toolchain>/bin --known <toolchain>/lib/clang \
  --known <toolchain>/x86_64-w64-mingw32/lib --known <embedded Python zip> --known <openbios.bin> \
  > <work>/audit.log
```

### Setup launcher

The Windows kit's main build path is `<PRODUCT>.exe` at its root: the framework's setup host (the runtime with no
game C and only OpenBIOS, `-D<ENV_PREFIX>_SETUP_HOST=ON`), whose first-run wizard runs `generate` and `rebuild` with
the kit's flavor, then starts `build-release/<PRODUCT>_Recompiled.exe` and forwards there from then on. It holds none
of the game's code: `build_setup_host.sh` builds it from a copy of the tracked files, so `generated/` and a local
retail BIOS cannot reach it, and fails unless the configure log shows the setup-host path with OpenBIOS only;
`package_source_kit.sh` checks its `SETUP_HOST_BUILD.txt` again. `Build_From_Disc.cmd` is the alternative (it needs
Python 3.11+, or the Python the launcher's setup installed). `codegen_setup.c` only names the title and its folders;
the wizard is the framework's own.

The kit's build flavor is described in [kit/README.md](../kit/README.md), "Build flavor".

## 3. Publish

```bash
gh workflow run release.yml --ref main -f version=X.Y.Z -f publish=true -f prerelease=false
gh run watch                      # follow it
```

Run it on the ref the playtested commit is on (`main`, or a release branch) once it is pushed: the kits hold that
ref's sources and the release is created at the commit the workflow ran on. The version defaults to the `VERSION`
file's. The workflow builds a Windows, Linux and macOS kit, checks each on Linux x64, Windows x64 and macOS arm64
with a stand-in disc (the universal macOS kit is not run on Intel), then creates the release `vX.Y.Z` with the kits,
their `.sha256` files and the CHANGELOG section as notes, plus a table of the downloads. A full release is marked
"Latest"; `-f prerelease=true` makes a pre-release instead. Running it again for an existing release with
`-f version=X.Y.Z` replaces the kits and keeps the notes. Without `-f publish=true` it only builds and checks the kits
(Actions artifacts).

In a public repository a published release and its kits are visible to everyone at once. Before publishing, check that
the CHANGELOG section reads well as release notes.

If the macOS check never starts ("The job was not acquired by Runner of type hosted even after multiple attempts",
GitHub's macOS arm64 runners are often busy), nothing is published. Run it again later, or add
`-f skip_macos_verify=true`: the macOS kit is then built and published without its Mac test build, and the release
notes say so. The Windows and Linux kits are still checked.

Then run `check-release.yml` by hand: it does not start by itself, because a release that `release.yml` creates
with the workflow's own token triggers no other workflow.

```bash
gh workflow run check-release.yml --ref main -f tag=vX.Y.Z
gh run watch
```

It passes only when the release holds nothing but build kits and at most one translation pack next to the Windows kit.
Any other asset, such as a Windows zip with a built game, fails it. Each file must match its `.sha256`. None may hold
a built game, disc, BIOS, save, generated content, or a picture, sound or video that is not on the allow list. Every
kit needs `BUILD_FROM_DISC.txt`, `recomplauncher.json` and the port's `<KIT_REQUIRED_FILES>`. The Windows kit also
needs the setup launcher, and the Linux and macOS kits `play.sh` and `build_from_disc.sh`. A translation pack needs its
own `recomplauncher.json`. If the check fails, delete the bad asset with `gh release delete-asset vX.Y.Z FILE`. To run
the same checks offline, give `scripts/check_release_assets.sh DIR` a folder with the kits and their `.sha256` files.

## Releasing fixes without what came after them (release branch)

When `main` has moved past the commits a release should hold (for example fixes are ready but a newer `feat:` is
not), release from a branch instead.

1. Branch from the last commit to ship: `git worktree add -b release/X.Y.Z build-release-tree <commit>` (add
   `/build-release-tree/` to `.git/info/exclude` if the port's `.gitignore` does not have it). Work in the worktree
   **on the branch**, not on a detached HEAD, or the commits never reach the branch.
2. Cherry-pick the fixes from `main` (or squash them into one `fix:` commit listing the `main` commits; the
   version comes from `VERSION` alone, so the number of commits does not matter).
3. Set the version on the branch: a `chore: release X.Y.Z` commit with `VERSION` = `X.Y.Z` and the `## [X.Y.Z] -
   YYYY-MM-DD` CHANGELOG section (see "Versions"), and push the branch (`<ENV_PREFIX>_NO_TEST_BUILD=1`; the hook only
   builds `main`).
4. Playtest it like a test build, in the worktree: `scripts/release_zip.sh --root build-release-tree --build-dir
   <build dir>` once the worktree has `generated/` and a configured build; build and test its kit as in step 2.
5. Publish from the branch: `gh workflow run release.yml --ref release/X.Y.Z -f version=X.Y.Z -f publish=true
   -f prerelease=false`.
6. Bring the release into `main` as a `chore:` commit: `VERSION` = `X.Y.Z`, and the `[X.Y.Z]` CHANGELOG section
   in place of the `[Unreleased]` entries it covers (entries for what did not ship stay under `[Unreleased]`).
   Do not merge the branch.
7. Once the release workflow has passed, delete the branch (`git push origin --delete release/X.Y.Z`,
   `git branch -D release/X.Y.Z`) and the worktree (`git worktree remove build-release-tree`). The tag keeps the
   commits.
