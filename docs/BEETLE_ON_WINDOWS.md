# The Beetle PSX reference on Windows

`psx-beetle` (Beetle PSX standalone with the framework's hook patches) runs the same disc as a port's native build,
with the same JSON debug protocol. The port's `CLAUDE.md` has the values: the disc, its debug ports and what was
checked. Commands run from the port's root, in Git Bash.

## The source copy

Each port has its own patched Beetle copy in `analysis/oracle/beetle-psx-src` (gitignored). Do not build into another
port's copy. It is `libretro/beetle-psx-libretro` at `5759277b` plus the framework's 7 `psxrecomp/docs/beetle_*.patch`
hooks, applied in the order of `psxrecomp/docs/beetle-linux.md` (wtrace, sio_trace, cdcmd_trace, rtrace_irq,
guest_cycles, cdc_dma_peek, spu_event; any other order fails).

`psxrecomp/beetle-psx` is a junction to it (`beetle-psx` is ignored by the framework's `.gitignore`). In a new checkout
or worktree make it in PowerShell:

```powershell
New-Item -ItemType Junction -Path psxrecomp/beetle-psx -Target <repo>/analysis/oracle/beetle-psx-src
```

Remove that junction with `rmdir` before you delete the checkout around it, or the delete goes through it.

## Build

```bash
source ~/.local/share/retcomm/toolchains/cmake-clang-v1/latest/env.sh
# The library: once, and after a change in the Beetle copy. The .dll it makes is an ar archive.
(cd analysis/oracle/beetle-psx-src && mingw32-make platform=mingw_x86_64 STATIC_LINKING=1 HAVE_LIGHTREC=0 -j16 &&
  cp mednafen_psx_libretro.dll libmednafen_psx.a)
cmake -S psxrecomp/runtime -B psxrecomp/runtime/build-win-beetle -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPSX_DEBUG_TOOLS=ON -DPSX_EXECUTION_PROFILE=ENHANCED -DBUILD_TESTING=OFF -DPSX_RECOMP_UI=OFF
cmake --build psxrecomp/runtime/build-win-beetle --target psx-beetle
```

## Run

```bash
psxrecomp/runtime/build-win-beetle/psx-beetle.exe analysis/oracle/bios/scph5501.bin --disc "disc/<DISC_CUE>" --port <port>
```

- Beetle picks its BIOS by filename: copy SCPH-1001 as `analysis/oracle/bios/scph5501.bin`, or it boots OpenBIOS
  without a message.
- Without a window: `SDL_VIDEODRIVER=dummy` **and** `SDL_RENDER_DRIVER=software`; without the second it fails at start
  (`SDL_CreateRenderer failed`) and exits.
- Muted: `SDL_AUDIO_DRIVER=dummy` (SDL3) and `SDL_AUDIODRIVER=dummy` (SDL2). Block pads with the variables of the port's
  `CLAUDE.md`.
- It reports its frame in `ping` (no `frame` command) and runs at real-time pace. It has `read_ram`, `screenshot`
  (`path`), `press`/`set_input`, `get_registers` and the `wtrace_*` traces. Its screenshot is the displayed area with
  overscan, not the native VRAM frame.
- It ignores `quit`, so stop the process you started.
- Pass absolute paths when another program launches it: a relative exe path failed from a Git Bash launch.
- Do not share input between the two processes in lockstep, and do not fall back to another emulator.
