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
cmake/stage_shaders.cmake stages shaders/ where a port's game reads them, the port's own files winning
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

## License

MIT, see [LICENSE](LICENSE). The ports that use this repository carry their own licences; the PSXRecomp framework
they build on is under the PolyForm Noncommercial License 1.0.0.
