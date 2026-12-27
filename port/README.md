# `port/` — the platform layer

Everything platform-specific lives here. `src/PR/tengine/` is the original engine, compiled for both
targets with only `PLATFORM_PORT` / `PLATFORM_3DS` gates; this directory supplies what the N64 hardware
and libultra used to.

```
port/
├── include/   the interfaces: turok_gfx.h (native draw HAL), turok_port.h (force-included into every
│              engine TU), turok_config.h (every setting), turok_host.h (main loop, libultra shim, cart
│              image), plat_3ds.h, turok_align.h (ARM-safe accessors), turok_env.h (PC environment
│              switches), turok_dev.h (what TUROK_DEV=0 compiles out), turok_log.h, turok_audio.h, input.h, ...
├── src/       the implementations (below)
├── fast3d/    window managers and GL loading: gfx_sdl2.cpp, gfx_egl.cpp,
│              gfx_opengl.cpp (PC); gfx_3ds.c, gfx_citro3d.cpp (3DS); shaders/ (PICA200 vertex
│              shaders). The name is historical: no display-list interpreter is left.
├── 3ds/       turok.rsf, the CIA metadata
└── tools/     memcpy_guard.c, linked into `tools/build_port.sh debug` and `asan` builds
```

`port/src/` by role:

| Role | Files |
|---|---|
| Boot and libultra | `turok_main.c` (entry, frame loop), `os_shim.c` (libultra `os*` shims, the 30 Hz logic tick), `turok_runtime.c` (the symbols the N64 linker `spec` provided), `sys_3ds.c`, `linheap_3ds.c`, `stderr_3ds.c`, `system.c` |
| Cartridge data | `romdata.c` (the single DMA seam), `turok_adpcm.c` (animation ADPCM decoder), `crc32.c` (what the packs' tables carry) |
| Rendering | `tgfx_common.c` + `common/` (shared HAL: matrices, lights, culling, staging), `effects/` (the graphics effects, one file each), `tgfx_gl.c` + `gl/` (OpenGL), `tgfx_c3d.c` + `c3d/` (Citro3D), `tgfx_frame.c`, `tgfx_resid.c`, `turok_gfx.c` (video seam, frame capture), `c3d_ctx_3ds.c`, `gu/` (matrix helpers) |
| Audio | `turok_amixer.c` (classic-ABI Acmd mixer), `turok_audiobank.c`, `turok_voice.c`, `voice_soft.c`, `voice_3ds.c` (DSP voices), `audio.c` / `audio_3ds.c` (output sinks and the audio thread) |
| Input and settings | `input.c` / `input_3ds.c`, `config.c` (`turok.cfg`, `turok.dev.cfg`), `turok_env.c` |
| Diagnostics | `turok_wavedump.c`, `turok_bannerdump.c` |

Naming: `turok_` marks glue written for this engine, a `_3ds` suffix marks the 3DS implementation of a
shared role, and plain names (`os_shim.c`, `romdata.c`, `audio.c`, `input.c`) follow the sibling ports.

## Build and check

The repository is on NFS, so the host build is a script that compiles every file fresh into a local
directory; never run a bare `make` for the host.

```sh
GFX=egl TUROK_OUT=/tmp/tb tools/build_port.sh release   # PC, headless hardware GL (what the gates use)
tools/build_port.sh                                     # PC, SDL2 window
make -f Makefile.3ds BUILD=/tmp/b3 -j"$(nproc)"          # 3DS (devkitARM, libctru, citro3d)
tools/check.sh --3ds-build /tmp/b3 --full --base-bin <previous binary> --bin /tmp/tb/turok
tools/verify_identical.sh <base ref>                    # prove a cleanup changes no object
```

Both builds glob `port/src/*.c` (the 3DS build leaves out the PC audio sink `audio.c`), so a new file needs no list edit. The project-wide rules
(endianness, ARM11 alignment, the Old 3DS hot-path rules, debugging) are in `CLAUDE.md` and
`docs/CODE_CONVENTIONS.md`.
