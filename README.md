# psx-port-common

Code shared by the PlayStation recompiled ports (Syphon Filter 1, 2 and 3, Porsche Challenge and the ports that
follow). Each port includes this repository as a git submodule at `port-common/`.

It holds only port-original code. There is no game code, no disc data, no BIOS and nothing derived from a game
here, and there never will be: each port builds its game from the player's own disc.

## Contents

```
shaders/                  the post-effect presets the ports ship
  polish.pfx              Polish (default): light sharpening, a little local contrast and colour, on 3D pixels only
  polish_all.pfx          the same on every pixel (for original geometry, where there is no 3D mask)
  vivid.pfx               Vivid: richer colour and a little more contrast
  cinematic.pfx           Cinematic: a gentle film-style tone curve and split toning
  crisp.pfx               Crisp: stronger sharpening for high resolutions
  polish.glsl             the shader polish.pfx runs (polish_all.glsl: polish_all.pfx's)
  looks.glsl              the shader of the colour presets (vivid, cinematic, crisp)
cmake/port_setup.cmake    the launcher, setup launcher, kit cache and config steps every port's CMakeLists.txt needs
cmake/stage_shaders.cmake stages shaders/ where a port's game reads them, the port's own files winning
sf-engine/                Syphon Filter engine enhancements shared by the SF1, SF2 and SF3 ports (C, MIT)
  sf_character_geometry.* characters drawn with sub-pixel geometry correction, without holes (SF1, SF2, SF3)
  sf_widescreen.*         the renderer's screen-edge tests widened by the wide view's margin (SF1, SF2, SF3)
  sf_near_clip.*          world polygons passing behind the camera drawn instead of dropped (SF1, SF2)
  sf_mouse_aim.*          relative mouse aim (SF2, SF3)
  sf_right_stick_camera.* right-stick orbit of the follow camera (SF2, SF3)
  sf_smooth_scene.h       Smooth Motion scene functions that are the same in SF1 and SF2 only (a header, see below)
  sf_camera_collision.h   camera wall-collision helpers shared by the SF1, SF2 and SF3 ports
  manifests/              mod manifest templates of those modules (and distant characters), defaults.toml
cmake/sf_engine.cmake     adds sf-engine modules to a port's executable
smooth-motion/            Smooth Motion (60 fps in-betweens): the part of the ports' scene files that is the same in every game
  scene_tags.h            source tags, vertex cache, packet bindings, subdivision sources
  scene_frame.h           GP0 packets, drawn positions, frame maps, motion field, spinning parts, colours, depth, marks
  scene_line.h            GP0 lines, for a port without a line function of its own (SF1, SF2, SF3)
  scene_pair.h            pairing two frames, the camera's motion, late triangles, screen fades: functions that call the
                          port's own
menu/                     menu looks: a port's own drawing of the in-game menu, save states and launcher (C++, MIT; fonts SIL OFL)
  look_syphon_filter.cpp  metal frame, scope and boxed pages (SF1, SF2, SF3)
  look_porsche_challenge.cpp  outlined title, night-blue band, pills joined by lines (Porsche Challenge)
  look_spider_man.cpp     a wheel with hooked arms, the value in its middle (Spider-Man)
  look_circuit_breakers.cpp   an arena floor where every setting is a disc (Circuit Breakers)
  look_duke_nukem.cpp    hazard green, radiation signs and a riveted wall (Duke Nukem: Land of the Babes)
  look_road_rash.cpp      flames, a rev counter and an orange box around the value (Road Rash 3D)
  menu_look.*             what every look shares: the common pages' rows, drawing only what changed, line wrapping
  look_<look>_style.*     a look's colours, sizes, fonts and shared shapes
  look_<look>_states.cpp, look_<look>_launcher.cpp  its save states screen and its launcher
  menu_states.*, menu_launcher.h  helpers for those two
  menu_canvas.*           paints a low-resolution picture: shapes, curves, glows, text, noise; no graphics API
  menu_state.*            what a look shows, read from recomp-ui's menu
  fonts/                  Michroma, Kanit, Krona One, Oxanium, Selawik, Courier Prime and Yanone Kaffeesatz (SIL Open Font License 1.1, <font>-OFL.txt)
cmake/menu.cmake          adds a look and its fonts to a port's executable
tests/menu_preview.sh     draws every screen of every look without a game; checks that the texts fit and the clicks land
tools/sf_manifests.py     writes a port's manifests from the templates and its values; --check fails on drift
tools/audit_exe.py        release check: the built exe holds no run of bytes from the player's disc or a retail BIOS
tools/audit_release.py    package path and content checks, pinned from the ps1-recomp skill
tools/smoke_boot.py       headless, muted boot test over the debug server (pinned copy of the ps1-recomp skill's)
tools/game_session.py     one muted, headless game over the debug server, for the ports' savestate-library scripts
tools/smooth_gate.py      Smooth Motion identity gate: two builds draw the same pictures and make the same guest state
tools/check_skills_sync.py  fails when a pinned copy differs from the skill's script
kit/                      the release-kit pipeline: kit packaging, setup launcher, kit cache, release checks, player
                          script templates, local playtest zip (kit/README.md); each port keeps packaging/port.env
docs/RELEASING.md         how every port makes, tests and publishes a release
docs/BEETLE_ON_WINDOWS.md  the Beetle PSX reference: build and run it on Windows
.github/workflows/kit-release.yml        reusable workflow: build, verify and publish a port's build kits
.github/workflows/kit-check-release.yml  reusable workflow: check a port's published release
```

The `.pfx` format and the shader header are described in the framework's `docs/POST_EFFECTS.md` (PSXRecomp).
Each preset names itself with a `# name:` line; the in-game launcher lists every `shaders/*.pfx` by that name.

## Using it in a port

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/stage_shaders.cmake")
psx_port_stage_shaders(psx-runtime)
```

The game reads `shaders/` in its game root: the folder the runtime finds by walking up from the `game.toml` next to
the exe to the first folder with `.gitignore`, `.git` or `CMakeLists.txt`. In a git checkout and in a build kit that
is the port's own root, not the build folder. After each build of the target:

- in a git checkout, `<port>/shaders/` gets a copy of every shared file the port does not track there. The copies are
  untracked: list `/shaders/*` in the port's `.gitignore`. A port keeps a file in its own `shaders/` (committed with
  `git add -f`) only when its code differs: that file replaces the shared one (per-game tuning), and a new name adds
  a preset for that game only;
- `<exe dir>/shaders/` gets the shared presets with the port's own `shaders/` copied over them, for packages that
  ship the build folder as the game.

A build kit must hold the merged set in its own `shaders/` (the kit is the game root there). The kit packaging
script copies the shared files into the kit's `shaders/` where the port has no file of that name. In a folder that is
not a git checkout the build step only adds missing files, so a kit's set is never overwritten.

The same steps as a script, for packaging:

```sh
cmake -DPSX_SHADERS_DEST=<dir> -DPSX_PORT_SHADERS=<port>/shaders -P port-common/cmake/stage_shaders.cmake
cmake -DPSX_GAME_ROOT=<port> -P port-common/cmake/stage_shaders.cmake
```

## Syphon Filter engine modules

Each module in `sf-engine/` takes a table of one game's values: hook sites (address and the instruction word
expected there), registers, struct offsets, RAM addresses, option and test-variable names. The tables and their
evidence notes live in the ports (`src/sfN_<module>.c`), never here; a port's file is its table and one call:

```c
#include "mod_plugins.h"
#include "sf_widescreen.h"
static const sf_widescreen_config k_cfg = { .id = "sfN.widescreen", /* ... */ };
PSX_MOD_CONSTRUCTOR(sfN_register_widescreen) { sf_widescreen_register(&k_cfg); }
```

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/sf_engine.cmake")
psx_port_add_sf_engine(psx-runtime character_geometry widescreen)
```

The modules call only the PSXRecomp runtime's public headers (`mod_plugins.h`, `cpu_state.h`, `gpu.h`, `pgxp.h`).
A game whose copy of a module is a different design keeps its own source in the port (SF1's mouse aim and right-stick
camera, SF3's near clip, each game's distant characters).

Their mod manifests come from `sf-engine/manifests/<module>.toml.in` with the port's values in
`mods/preloaded/sf_engine_manifests.toml`; the port commits the generated files:

```sh
python3 port-common/tools/sf_manifests.py --port .           # write mods/preloaded/packages/sfN.enhancement.*
python3 port-common/tools/sf_manifests.py --port . --check   # exit 1 when a committed manifest differs
```

## In-game menu looks

A look paints recomp-ui's in-game menu for one game or series; recomp-ui keeps the rows, the input, the pause and the
settings. A port adds it to its target and registers it before the runtime starts:

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/menu.cmake")
psx_port_add_menu_look(psx-runtime syphon_filter michroma)
```

```c
PSX_MOD_CONSTRUCTOR(sfN_register_game_menu) {
    recomp_ui_psx_menu_set_look(port_menu_look_syphon_filter(game_rows, game_row_count));
    (void)psx_menu_set_provider(recomp_ui_psx_menu_provider());
}
```

Colours, sizes and positions are the table in `look_<look>_style.h`, in 1280 x 720 units. The look also decides the
pages, their settings, names and help texts (`RecompUiPsxMenuRow`). `game_rows` are the port's own options for the page
"Game"; `src/sf1_game_menu.c` in the Syphon Filter 1 port is an example.

`tests/menu_preview.sh <recomp-ui> <psxrecomp> <out>` draws the screens as PNG files. All art is drawn by the code: no game art. The
menu needs a recomp-ui with `RECOMP_UI_PSX_MENU_HAS_LOOK`.

Two more screens have the same style in every look, each registered in the same constructor:

```c
psx_savestate_menu_set_painter(port_savestate_look_syphon_filter());   /* psx_savestate_menu.h, PSXRecomp */
recomp_launcher_set_look(port_launcher_look_syphon_filter());          /* common/launcher_look.h, recomp-ui */
```

The save states screen is painted whole, like the menu. The launcher keeps its own layout and sharp text: the look gives
it colours, the font with small capitals, the frame behind the page and the picture in the empty cover slot.

## Smooth Motion scene core

`smooth-motion/` holds the functions of a port's Smooth Motion scene file (`src/<port>_scene.c`) that are the same in
every port, with the state they share. They are headers of static functions, included by the scene file and never
compiled on their own: the functions run per triangle, and in the scene file's own translation unit the compiler
inlines them as if they were written there. No CMake step is needed.

```c
typedef struct { float x, y, z; } P3;
typedef struct { uint64_t tok; P3 p; /* ... */ } SrcV;           /* this game's records */
#define SCENE_TAG_CALL(v) ((void)0)                              /* this game's settings, each before its header */
#define SCENE_BIND_SLOT(addr) hash_addr(addr, BIND_SIZE)         /* ... */
#include "../port-common/smooth-motion/scene_tags.h"
/* this game's Deriv, Tri and Rec */
#define SCENE_NOTE_OVERWRITTEN() ((void)0)
#define SCENE_OTHER_COMMAND(w, left) unsupported(w)              /* ... */
#include "../port-common/smooth-motion/scene_frame.h"
/* new_tri, polygon, line, and later in the file: ClipV, s_out_tri, s_pv, s_fade, same_list, SCENE_SPIN_SKIP ... */
#include "../port-common/smooth-motion/scene_pair.h"
/* the functions scene_pair.h declares */
```

Each header names the record members it uses; a game adds its own. Hooks, addresses, options and functions that differ
between games stay in the port. `scene_frame.h` and `scene_pair.h` declare the ones they call (`new_tri`, `polygon`,
`pairable`, `otri_find`, `lerp_p` ...): a port defines each under that name, and one that is missing or has another
signature does not build. `scene_frame.h` also includes psxrecomp's `pgxp_weld.h` (psxrecomp ebcd306c or later), the GPU's
own rule for joining corners. `scene_line.h` is optional: it is a ready `line`, which draws a diagonal line in the in-between
on the pixels where the GL renderer draws it above 1x. A port includes it in place of its own `line`.

Where games differ inside a shared function by a line, that line is a `SCENE_*` macro or a one-line function the port
defines before the include; each header's comment lists its own. They are settled when the port is compiled, so a game
without the line gets the same machine code as if it were not there. Every port defines every one of them, also when it
does nothing: a new port then has to decide, and a missing one does not build. After a change, run
`tools/smooth_gate.py` in every port that includes them.

`sf-engine/sf_smooth_scene.h` is the same kind of header for the Syphon Filter 1 and 2 ports only: ten functions that
are the same in those two scene files (tagging world and object vertices, subdivided corners, GP0 polygons, the fit of
spinning parts, and others). It builds on `scene_pair.h`. The scene file includes it once, after the names listed in its
opening comment, and declares `polygon` and `sprite_bind` before that, where it first calls them:

```c
#include "../port-common/sf-engine/sf_smooth_scene.h"
```

It is not a module for `psx_port_add_sf_engine`. After a change, run `tools/smooth_gate.py` in SF1 and SF2.

## Tools

The tools take every game-specific value (paths, addresses, expected states) as arguments; nothing about a game is
written in them.

- `tools/audit_exe.py <exe> --disc <data track .bin> [--against bios/<file>] [--aot aot/overlays.json]`: every
  32-byte run of the exe is compared with the disc's data (and the unpacked game code, for a port whose code is
  packed, using the framework's own decoder from the port's `psxrecomp/`). A port's packaging script runs it with
  `python -I` and numpy 2. Exit 0 clean, 1 shared runs, 2 bad input. Runs that lie mostly inside a standard public
  table the tool computes itself (the CRC-32 table, which zlib-style libraries in the exe also hold) are set aside.
  The executable and selected Mode 2 Form 1 payload must each hold at least one full comparison window. Check
  the data track if the tool returns 2. Reads use bounded batches that overlap by one window minus one byte
  so a match can cross a batch boundary. Reported sector numbers refer to the original disc.
- `tools/audit_release.py` supplies the filename rules and archive readers for both kit checks. Update this copy
  from the skill with the same sync command as `smoke_boot.py`. See [kit validation](kit/README.md#validation).
- `tools/smoke_boot.py`: the source is the `ps1-recomp` skill (github.com/thypirate/psx-recomp-skills,
  `skills/ps1-recomp/scripts/smoke_boot.py`); this is a pinned copy, so a port runs it without a skills checkout.
  Each port has a small `scripts/smoke_boot.py` of its own that passes its game's values (runtime, disc, watch
  addresses, the state that proves the boot) and loads this one. Never edit the copy here: change the skill, then
  run `python -I tools/check_skills_sync.py <skills checkout> --update` and bump `port-common` in the ports.
  `tools/check_skills_sync.py <skills checkout>` exits 1 when the copy has drifted (CI runs it against the skills
  repository's `main`).
- `tools/game_session.py`: starts one muted, headless game with its own save folder, talks to it, takes screenshots and
  saves or loads states. The ports' `scripts/make_level_saves.py` and `make_track_saves.py` add their game's addresses
  and routes.
- `tools/smooth_gate.py`: proves that a change to a port's Smooth Motion code changes nothing. It loads savestates on
  two builds, plays the same button route one VBlank at a time, and compares every presented picture (in-betweens
  included), the runtime's ordered write fingerprints of every VBlank, and RAM. Both builds render at 4x (`--env
  PSX_INTERNAL_RESOLUTION=1x` for another scale), read back from the game. Exit 0 identical, 1 different, 2 incomplete.
  Each port has a `scripts/smooth_gate.toml` with its scenes; the script's docstring describes it.

## License

MIT, see [LICENSE](LICENSE). The ports that use this repository carry their own licences; the PSXRecomp framework
they build on is under the PolyForm Noncommercial License 1.0.0.
