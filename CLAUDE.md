# CLAUDE.md — Turok: Dinosaur Hunter (N64) → PC + 3DS Port

## Documentation Vault (Obsidian, via `port-docs` MCP)

Durable reverse-engineering findings, architecture decisions, and reusable
porting patterns for this project live in a shared Obsidian vault, not only
in this repo — the same vault backs Wave Race 64, Perfect Dark, Turok,
Forsaken, and Banjo-Kazooie, so knowledge earned on one port doesn't have to
be re-earned on the next. Reach it through the `port-docs` MCP server
(already configured globally — no per-repo setup needed).

- This project's slug in the vault: `turok` — write findings to
  `10-projects/turok/findings/<topic>.md`.
- **Before** answering an architecture, tooling, or troubleshooting question,
  check `30-architecture/patterns/` and `50-tooling/` in the vault first —
  those are cross-project by design and may already have the answer
  (searchable via the MCP's `search_notes`/`list_directory` tools).
- Read the vault's own root `CLAUDE.md` for the full operating rules,
  required note types (Finding / Pattern / Runbook / ADR / Tooling /
  Incident), and the "documentation flywheel" checklist to run after
  meaningful technical work.
- Never write secrets, tokens, or copyrighted ROM/ISO/asset binaries into
  the vault — reference paths and offsets, not the binary data.

---

> ## ⚠️ WORKING DIRECTIVE (from the user, standing): KEEP GOING. DO NOT STOP TO ASK.
> This is an autonomous, long-running port effort. When a crash is fixed, immediately diagnose and fix the
> next one. Do NOT pause to ask "should I continue?", "want me to keep going?", or to summarize-and-wait —
> just make good engineering decisions and keep working until genuinely blocked on something only the user
> can answer (a real product decision), or the milestone is actually done. Bank progress in this file + memory
> as you go (so context compaction loses nothing), but banking is not a reason to stop. Default = continue.

> ## ⚠️ MODEL ORCHESTRATION DIRECTIVE (from the user, standing, 2026-07-05):
> **"Use Fable to plan and orchestrate, do not use Fable to execute. Execution should be done with Opus
> subagents; upon completion Fable should do an adversary review and then either return to user or instruct
> subagents further."**
> Operationally: when the session model is Fable, Fable's own tool use is limited to planning, reading what's
> needed to orchestrate, launching Agent/Workflow subagents with `model: "opus"` for ALL execution (code edits,
> builds, test loops, long investigations), adversarially reviewing the subagents' diffs/results, and
> committing/reporting. Rationale: don't burn Fable-tier tokens on execution loops. Give each concurrent
> subagent its OWN build dir (`TUROK_OUT=/tmp/<unique>`), never let two agents edit the same file in parallel,
> and pass them the documented harness gotchas (§11: `pkill -x turok` never `-f`, `|| true` under `set -e`,
> software-GL for headless when the desktop GPU is wedged, build via `tools/build_port.sh`).

> Engineering rosetta stone for porting *Turok: Dinosaur Hunter* to PC (ground-truth)
> and the Nintendo 3DS, following the proven pattern established by the sibling
> **Banjo-Kazooie**, **Perfect Dark**, and **Forsaken** ports in `/mnt/nas/Development/`.
>
> Read this first. Every non-obvious decision here was paid for by a real session in a
> sibling project — reuse the lessons verbatim instead of re-discovering them.

---

## 0. TL;DR — what makes Turok different

Banjo-Kazooie and Perfect Dark are **decompilations**. Turok is not: the 2018 leak is the **original C
source** of the shipping engine, so nothing is decompiled or byte-matched. The port's job is:

1. Build the original source off-IRIX (modern GCC, little-endian hosts; the host build is `-m32`).
2. Shim libultra (`os*`, threads, PI/DMA, VI/AI) in `port/src/os_shim.c`.
3. Render through the **native renderer**: the engine emits an ordered native draw stream through the HAL
   in `port/include/turok_gfx.h`, replayed by an OpenGL backend on PC and a Citro3D/PICA200 backend on 3DS.
   The F3DEX display-list interpreter (Fast3D `gfx_pc.cpp`) and the GBI are gone (`docs/GBI_FREE_SPEC.md`).
4. Load assets from the cartridge data through one DMA seam (`port/src/romdata.c`), RNC-decompressing
   with the in-tree `unpack.c`.
5. Fix endianness (assets are big-endian) and ARM alignment (`port/include/turok_align.h`).

**PC is the ground truth.** It iterates far faster than the 3DS and runs the same game code and draw
stream, so a bug found on PC reproduces on 3DS; the 3DS adds only backend, memory and alignment issues.

---

## 1. What the leak contains

The leak is the SGI/IRIX development tree Acclaim/Iguana used. What matters:

| Path | What it is |
|------|-----------|
| **`src/PR/tengine/`** | **The Turok engine** (~80 `.c`, ~85 `.h`). The whole game. |
| `turoksnd/` | Turok's audio toolchain and the custom sequence player (`csp*`) |
| `lib/ultralib/` | The portable libultra headers/source the build compiles against (vendored) |
| `baserom.us.v12.z64` | Retail US v1.2 ROM (user-supplied, gitignored): asset source, bundled in the CIA |
| `src/PR/cartdata.dat` | The tree's own 6.49 MB cartridge asset blob (user-supplied, gitignored) |

`src/PR/tengine/` by subsystem: boot/core (`boot.c`, `tengine.c`, `sched.c`, `memory.c`), rendering
(`gdl.c`, `dlists.c`, `geometry.c`, `scene.c`, `romstruc.c`, `particle.c`, `fx.c`, `sun.c`), game/AI
(`ai*.c`, `boss.c`, `trex.c`, `mantis.c`, `humvee.c`, `longhunt.c`, `campaign.c`, `pickup.c`, `warp.c`),
player/camera (`camera.c`, `*cam.c`, `tmove.c`, `control.c`, `tcontrol.c`), collision (`*coll.c`,
`collinfo.c`, `unicol.c`, `hash.c`), assets/IO (`cart.c`, `romstruc.c`, `unpack.c`, `textload.c`,
`loadsave.c`, `persist.c`, `anim.c`, `mattable.c`), audio (`audio.c`, `audiomgr.c`, `audheap.c`), frontend
(`frontend.c`, `onscrn.c`, `pause.c`, `options.c`, `attract.c`, `cheats.c`).

### Hard facts from the source and ROM

- **Original microcode**: `gspF3DEX_NoN` (F3DEX 1.x, no near clipping). It matters only for reading the
  original display-list code; the port does not interpret display lists.
- **Compression**: RNC ProPack methods 1 and 2; the decompressor is in-tree (`unpack.c`, `pp.h`,
  `huffman.c`) and compiles natively.
- **ROM header**: byte order `0x80371240` (`.z64`), entry `0x80000400`, game code `NTUE` (US), version
  `0x02`, title `TUROK_DINOSAUR_HUNTE`.
- **Assets are located at run time, never by compiled-in offsets.** A tree of `CIndexedSet` blocks (a
  `blockCount` header plus big-endian offsets relative to the block) hangs off one symbol,
  `_staticSegmentRomStart` (`scene.c`, `tengine.c`); `cart.c` reads `offsets[index]` from the loaded block.
  `cartdir.h` holds only logical indices. The retail ROM's root set is at ROM `0x1F00` (11 items) and
  `src/PR/cartdata.dat` has the same shape, so the source's structs read either (Path A: `cartdata.dat`,
  a matched pair with the v49 code; Path B: the retail ROM). `romdata.c` is the seam for both.
- **`ORDERBYTES`** (`cart.h`) is a type-generic byte swap on little-endian hosts; every big-endian asset
  value a consumer reads goes through it. The `#ifdef WIN32` branches of `cart.c` are the dead MFC editor
  build, not the port's seam.

---

## 2. Strategy — one codebase, two targets

```
   src/PR/tengine/**   original game C, compiled identically for both targets
           │  native draw stream (turok_gfx.h HAL) · libultra calls · cart DMA
   port/               the only platform-specific layer
   ├─ tgfx_common.c    shared HAL: ownership, lights, matrices, culling, staging
   ├─ tgfx_gl.c        OpenGL backend (PC)      tgfx_c3d.c  Citro3D backend (3DS)
   ├─ os_shim.c        libultra shims           romdata.c   cart DMA seam
   └─ turok_amixer.c   software audio mixer     voice_3ds.c DSP voices (3DS)
```

**Golden rules (inherited from the sibling ports):**

- Keep `src/PR/tengine/**` game logic unmodified wherever possible. Platform divergence goes behind
  `#ifdef PLATFORM_PORT` / `#ifdef PLATFORM_3DS`, and ideally lives in `port/`.
- **PC first.** Headless capture (`TUROK_CAPTURE_FRAME`, `tools/golden_capture.sh`) is the parity oracle.
- **One depth space**: normalize in the HAL (`tgfx_common.c`), not per backend.
- **Endianness is the dominant bug class.** Swap structure (counts, offsets, headers) at the typed consumer
  with `ORDERBYTES`; leave pixel and audio payloads big-endian and convert at upload or decode time.
- **ARM11 (ARMv6K) faults on misaligned multi-word loads x86 tolerates.** Use the `turok_align.h`
  accessors; gate with `tools/build_port.sh ubsan` and `tools/check_unaligned_stores.sh`.
- **3DS specifics**: `__stacksize__` 2 MB; `svcGetSystemTick()` for time; GPU buffers from `linearAlloc`;
  full power-cycle between hardware tests.

---

## 3. Directory layout

```
turok/
├── CLAUDE.md (AGENTS.md is a symlink to it)
├── src/PR/tengine/**     original engine
├── lib/ultralib/         vendored portable libultra;  lib/citro3d/  vendored citro3d
├── port/
│   ├── include/          turok_gfx.h (native HAL), turok_port.h (force-include), turok_align.h,
│   │                     turok_env.h (env switch table), turok_voice.h, platform.h, …
│   ├── src/              tgfx_common.c, tgfx_gl.c, tgfx_c3d.c (+ their common/, gl/, c3d/ NN_*.inc slices),
│   │                     tgfx_frame.c, tgfx_resid.c, os_shim.c, romdata.c, turok_main.c, turok_gfx.c, config.c,
│   │                     turok_amixer.c, turok_audiobank.c, turok_adpcm.c, turok_voice.c,
│   │                     voice_3ds.c, voice_soft.c, audio.c / audio_3ds.c, input.c / input_3ds.c,
│   │                     sys_3ds.c, linheap_3ds.c, net3ds_log.c, gu/ (matrix helpers)
│   ├── fast3d/           window managers and API glue: gfx_sdl2.cpp, gfx_egl.cpp, gfx_osmesa.cpp,
│   │                     gfx_opengl.cpp, gfx_3ds.c, gfx_citro3d.cpp, shaders/gfx_citro3d.v.pica
│   └── tools/            memcpy_guard.c (debug builds)
├── tools/                build_port.sh, verify_identical.sh, golden_capture.sh, dettick_ab.sh,
│                         pristine_census.sh, check_unaligned_stores.sh, turok_rom.py, …
├── docs/                 CODE_CONVENTIONS.md, GBI_FREE_SPEC.md, perf/, merge-evidence/, gbi-free/
└── Makefile.3ds          3DS build (devkitARM + libctru + citro3d)
```

The `fast3d/` directory name is historical: it holds no interpreter any more.

---

## 4. The seams

| N64 mechanism | Original site | Host replacement |
|---------------|---------------|------------------|
| PI/DMA cart read | `cart.c`, `romstruc.c`, `boot.c` | `romdata.c` (`osPiStartDma` → `memcpy` from the loaded blob) |
| RNC decompression | `unpack.c`, `pp.h`, `huffman.c` | the in-tree source, compiled natively |
| RSP graphics task | `gdl.c`, `dlists.c`, `sched.c` | the native draw stream (`turok_gfx.h`), replayed by `tgfx_gl.c` / `tgfx_c3d.c` |
| RSP audio task | `audiomgr.c`, `audheap.c` | `turok_amixer.c` (classic-ABI Acmd interpreter); on 3DS the DSP voice engine (`voice_3ds.c`) |
| VI present | `osViSwapBuffer` | `os_shim.c` → `turok_gfx.c` → `tgfx_frame.c` |
| AI audio out | `osAiSetNextBuffer` | SDL queue (`audio.c`) / ndsp (`audio_3ds.c`), each on its own audio thread |
| Threads, scheduler | `tengine.c`, `sched.c` | cooperative shims in `os_shim.c`; `turok_main.c` drives one frame per iteration |
| Controller | `control.c`, `tcontrol.c`, `osContRead` | `input.c` (SDL) / `input_3ds.c` (HID) |

---

## 5. Milestones

| | Milestone | Status |
|---|---|---|
| M0 | Compiles (`PLATFORM_PORT`, 32-bit) | done |
| M1 | Boots headless | done |
| M2 | PC renders | done: native renderer, `GFX=egl` (headless GBM) and `GFX=sdl2` (windowed) |
| M3 | 3DS renders | done: Citro3D backend, stereo |
| M4 | Audio | done: music and SFX; DSP voices on 3DS |
| M5 | Levels load and play | done: the full campaign is playable on PC and 3DS |
| M6 | Rendering fidelity (fog, particles, sun, HUD) | in the native renderer; parity tracked by the golden captures |
| M7 | Old 3DS memory and performance | ongoing: 64 MB Old 3DS, stable 30 fps target (`docs/perf/`) |

The first public 3DS release was 2026-07-06 (see §8). Per-milestone history is in the vault
(`10-projects/turok/`).

---

## 6. ROM and asset tooling

- `tools/turok_rom.py`: ROM header, cart directory walk, RNC block listing.
- `tools/build_voicepack.sh`: builds the 3DS DSP-ADPCM voice pack from the owner's ROM.
- The runtime reads the ROM from the repo root on PC and `sdmc:/3ds/turok/` or RomFS on 3DS.

---

## 7. Reference projects

Detail: vault note `10-projects/turok/reference-projects.md`. For a new N64 → PC/3DS port read
`30-architecture/n64-to-3ds-porting-playbook.md` first.

| Project | Path | Borrow this |
|---------|------|-------------|
| Banjo-Kazooie | `/mnt/nas/Development/banjo-kazooie` | the `port/` skeleton, milestone discipline |
| Perfect Dark | `/mnt/nas/Development/perfect_dark` | the 3DS Citro3D backend (stereo, rotation, viewport gotchas), n3dlink |
| Forsaken | `/mnt/nas/Development/forsaken` | backends side by side; ARM unaligned-access catalogue; ETC1 budgeting; `verify_identical.sh` |
| mdk-sdl, t2k | `/mnt/nas/Development/mdk-sdl`, `/mnt/nas/Development/t2k` | code standard; ARM11 rules (§9c) |
| N64Recomp | `/mnt/nas/Development/N64Recomp` | static-recompilation cross-check oracle only |

---

## 8. Build and run quick reference

```bash
GFX=egl TUROK_OUT=/tmp/<dir> tools/build_port.sh release   # PC, headless hardware GL (gates use this)
tools/build_port.sh                                       # PC, SDL2 window (GFX=sdl2 is the default)
tools/build_port.sh debug | ubsan                         # -O0 + SIGSEGV guard | alignment pre-flight
TUROK_MAX_FRAMES=600 /tmp/<dir>/turok                     # bounded run
TUROK_CAPTURE_FRAME=120 TUROK_CAPTURE_PATH=t.png TUROK_WARP=0 /tmp/<dir>/turok   # one frame to PNG
./play_level.sh                                           # play a level in a window
make -f Makefile.3ds -j$(nproc)                           # 3DS -> build_3ds/turok.3dsx
tools/verify_identical.sh [BASE]                          # proof a cleanup is object-identical
tools/check.sh --3ds-build build_3ds                      # the cheap gates, one PASS/FAIL line each
tools/check.sh --3ds-build build_3ds --full --base-bin B  # + golden, dettick, self-tests against binary B
```

devkitPro is at `/opt/devkitpro` (devkitARM, libctru, citro3d, picasso).

### ★ "PUSH TO PRODUCTION" = build + upload the 3DS CIA to archive.org (STANDING DIRECTIVE)

When the user says **"push to production"** (or "ship it" / "release" / "push the CIA to archive.org"), run
the archive.org release pipeline (the same flow as `../forsaken`). It builds a **self-contained CIA with the
retail ROM bundled** and uploads it to **`archive.org/details/turok3ds-port`**:

```bash
make -f Makefile.3ds release          # force-clean TUROK_DEV=0 build -> build_3ds/turok.cia (+ ROM-bundled .3dsx),
                                       #   prints the artifacts + SHA1. Verify these before uploading.
make -f Makefile.3ds archive-upload    # push turok.cia + turok.3dsx to archive.org/details/turok3ds-port
make -f Makefile.3ds archive           # release + archive-upload in one shot
```

- ★★ **Item id = `turok3ds-port`** (`IA_ITEM`, the Makefile default). **The old `turok3ds` item is
  DEPRECATED; the public release links `turok3ds-port`.** Only publish to `turok3ds-port`.
- Metadata mirrors the `forsaken3ds` item (mediatype=software, collection=open_source_software, creator
  "Colby Shores (3DS Port)", subject tags, description). Re-running replaces the files in place and keeps
  prior versions in the item history.
- Upload uses the **`ia` CLI** with the S3 keys in `~/.config/internetarchive/ia.ini`. The working binary is
  **`~/miniconda3/bin/ia`**; the `~/.local/bin/ia` shebang points at a python without the module. The
  Makefile defaults `IA` to the conda one; override `IA=<path>` if it moves.
- **The retail ROM is DELIBERATELY bundled in the CIA** (the user's call: self-contained install). Do NOT
  strip it.
- **CIA Title ID = `000400000F705300`** (UniqueId `0xf7053`, Makefile `APP_UNIQUE_ID`), distinct from
  Forsaken's and from the devkitPro template default. Never change it without checking for collisions.
- ★ **Every release is 2.x** (owner, 2026-12-17: the native renderer replaced Fast3D). `RELEASE_VERSION` in
  `Makefile.3ds` (default `2.1.0`; release notes in `docs/RELEASE_NOTES.md`) becomes the CIA title version (★ makerom v0.19.0 drops the MINOR field: 2.1.0 installs as 2.0.0; only major and
  micro reach the CIA) and the archive.org `version` field (set it with `ia metadata`; `ia upload` does not); any other major
  is a build error. Tag with `tools/tag_release.sh v2.X.Y` (it refuses anything but `v2.*`); never create a `v1.*` or
  `v0.*` tag or lower the CIA version (FBI will not install a downgrade).
- ★ **Every release ships `voicepack/voices.pak`** (the DSP voice backend is the 3DS default and plays from it; without
  it the CPU mixer runs). `release` builds it via `tools/release_voicepack.sh` and fails without it. Test a release on
  the Old 3DS appliance BEFORE uploading it.
- Prereqs (gitignored, user-supplied): `baserom.us.v12.z64`, `turok.jpg`, `turok.ico`, `turok.wav`, and the
  `makerom`/`bannertool` binaries in `tools/3ds-cia/`.
- `release` refuses harness and verification flags (`TUROK_HW_HARNESS`, `TUROK_AUTOQUIT`, `VERIFY_CFLAGS`,
  `CMDDUMP`, `TEXPOOL_STRESS`) and any `TUROK_DEV` other than 0.

---

## 9. Conventions

- The code, comment and proof standard is `docs/CODE_CONVENTIONS.md`. `tools/pristine_census.sh` ratchets
  comment debt and `getenv` sites; `tools/verify_identical.sh` proves a no-behaviour-change commit.
- Platform gates: `PLATFORM_PORT` (any host), `PLATFORM_3DS` (3DS only). Prefer a `port/` accessor to an
  `#ifdef` fork of game logic.
- Environment switches are PC-only and go through the `turok_env.h` table; `turok.cfg` holds player settings,
  `turok.dev.cfg` developer keys.
- The single ROM read seam is `romdata.c`.
- Fix renderer state once in the HAL (`tgfx_common.c`); backends differ only in how they realize it.
- After any `-D` flag change, clean-build.
- The hardware soak harness lives only on the `hw-soak` branch; it never merges into `master`.

---

## 9c. ARM11 / Old 3DS platform rules (adopted from T2K)

Rule IDs (R1–R11, T1/T2, P1–P6) are T2K's, from `/mnt/nas/Development/t2k/AGENTS.md`
(rev 2026-10-14, amended 2026-10-19), so they can be cross-referenced; `mdk-sdl` and
`forsaken` carry the same contract in their own `AGENTS.md`. The C++ "C with classes" half of T2K
is deliberately NOT adopted: Turok is C (`src/PR/tengine/` + `port/`).

**The gate (2026-12-18).** `tools/gates_vfp.py` (ported from T2K's `gates_vfp.py`/`audit_r11_idiv.py`, self-contained
in this repo) enforces R2, R3, R4, R5, R10, R11 and T2 from the **real 3DS objects**, not the source: it lists every
compile from `make -f Makefile.3ds -n`, recompiles each TU with its exact command plus `-g` into `<build>/vfpgate/`
(cached), disassembles, attributes every instruction to its innermost source function (so inlined helpers count as
themselves) and finds natural loops. `tools/check.sh` runs it; `tools/test_gates_vfp.sh` proves it fails on each rule.
Contract and counting rules: `tools/contracts/vfp_hotpath.md`. Coverage of every CLAUDE.md rule (gate or why
review-only): `tools/contracts/rule_coverage.md`.
- Run: `tools/gates_vfp.py build_3ds` (`--list` hot functions, `--burndown` baseline + pins, `--r4-split` the ELF's
  `.f64` by owner). R2/R3/R5/R11 are judged on HOT functions; R4 and T2 on every function we compile.
- Hot corpus: `tools/contracts/hotpath_corpus.json` (`file`, `symbol`, `scope` body|loops, `why`, `source`, `status`
  active|pending). Refresh from a new capture with `tools/hotpath_corpus.py <profile>` (device zone table, callgrind,
  or TSV; `--write` adds what entered the top 15 or >= 256 calls/frame). Or annotate `/* @hotpath */`.
- Exemption: an inline pin in the grammar below, inside the function or directly in front of it. A pin that does not
  parse, names an unknown rule, has no reason or `measured` part, or a future date FAILS the gate.
- Ratchet: `tools/contracts/vfp_baseline.tsv` holds the legacy counts per (rule, function) plus the build census (3DS
  compile warnings per TU, the ELF's `.f64` count). Above a row or a new row FAILS; below prints "can tighten":
  `tools/gates_vfp.py build_3ds --bless`, review the diff, commit. Never bless away a new violation.
- Still **review + hardware**: R1 (the gate lists `threadCreate` sites and whether the worker touches FPSCR), R6 and
  R7 (counts printed, not gated), R8, R9, T1, P1-P6. Do not claim those "passed" from a build alone.

**Turok context.** The game logic is original N64 C full of float math that must stay behaviorally
identical; the 3DS build is devkitARM `-march=armv6k -mtune=mpcore -mfloat-abi=hard -O2`
(`Makefile.3ds`), and the audio thread runs on core 1 (`port/src/audio_3ds.c`). The Old 3DS
(ARM11 MPCore, VFP11/VFPv2, 16 KB L1I + 16 KB L1D, no hardware integer divider) is the target.
**Policy and hardware fact are different:** these rules are conservative regression rules for this
engine, not proof that every prohibited construct is slow. Record console, clock, cache settings and
stereoscopic mode for every measurement; a New-3DS-boosted run is not an Old-3DS pass.

### Hot path (T2K §2)

A function/loop body is HOT if it runs per frame AND is in the top 15 of a captured profile, OR runs
>= 256 times per frame, OR is annotated `/* @hotpath */`. **The hot set comes from a current profile,
never from memory**; a function that entered the top 15 since the last capture is newly in scope.
Init, level load, menus, asset decode/swap, parsing and teardown are COLD: do not "clean them up" to
satisfy hot-only rules. R2, R3 and R5-R9 and R11 are hot-only; R1, R4 (the whole-build `double`
ban), R10, T1/T2 and P1-P6 are not.

### MUST (build-blocking)

- **R1 — FPSCR FZ (bit 24) + DN (bit 25) on every float thread.** Applies hot or cold. libctru's
  `initThreadVars()` sets both on supported entry paths; verify the linked version and the actual
  thread entry, never assume (main-thread state is no evidence for a worker). Establish/read back at
  entry of every new float-touching thread and keep a rationale comment (decay can reach subnormals;
  FZ/DN are the chosen numerical mode; FPSCR is per-thread). Unexplained FPSCR asm is a finding. FZ/DN
  change numerics: never toggle mid-gameplay. Today the audio thread reads FPSCR back at entry
  (`audioThreadMain`, `audio_3ds.c`; libaudio's env/pitch BUILD math uses floats there); a new worker
  or a main-thread check must follow the same pattern.
- **R2 — No float->int conversion in a hot loop body** (casts, `lroundf`, float-derived array index).
  Hoist invariant conversions, keep integer domains integer. Not every `vcvt` is float->int; inspect
  generated code; never integerize a continuous quantity just to satisfy a scan.
- **R3 — No float comparison driving control flow in a hot loop** (`vcmp` + `vmrs`). New occurrences
  are restricted pending profiling and a fidelity review. Ported gameplay predicates (collision/hit
  windows, AI thresholds) are the protected set: pin them (`@vfp-exempt R3`), do not "fix" them.
- **R4 — No `double` anywhere in the 3DS build** (owner ruling 2026-12-10). Use `float` and
  `f`-suffixed literals; `(float)M_PI * k` not `(float)(M_PI * k)`. Beware macros that hide promotion
  (headers, Citro3D angle macros, `M_TAU`): recheck headers and generated code, a text scan clears
  nothing. The former "mechanics-gated `double`" exemption is withdrawn: bit-exact gameplay is not
  required and attract-demo desync is acceptable.
- **R5 — Loop counters and indices MUST be integer.**
- **R6 — libm transcendentals in hot paths: measured guidance, not build-blocking** (owner ruling
  2026-12-18: no trig LUTs). Prefer no `sinf`/`cosf`/`atan2f`/`fmodf`/... call in a hot path unless a
  profile shows it is cheap enough or a pin records the measured reason; the gate prints a per-function
  libm count as information. This newlib's `sinf`/`cosf` compute in double (44-45 `.f64` each). Do not
  use `__builtin_floorf` for range reduction (VFPv2 has no float floor; it lowers to `bl floorf`;
  inspect on a new toolchain).
- **R10 — Build flags follow the devkitPro baseline and are verified.** `ARCH := -march=armv6k
  -mtune=mpcore -mfloat-abi=hard -mtp=soft` MUST reach compile AND link (check effective commands, not
  just the `ARCH` line). Keep `-mtp=soft` (thread-pointer helper, unrelated to the float ABI). Do not
  add `-ffast-math`/`-Ofast`, and do not add `-fsingle-precision-constant` globally: the tree was
  written against default double literals, so it silently changes ported float math. `Makefile.3ds`
  sets `-fno-math-errno` (`MATHFLAGS`, perf item 31: `sqrtf` lowers to `vsqrt.f32`); code must not
  depend on `errno` from math functions. `tools/gates_vfp.py` checks every compile and the link for
  the `ARCH` flags and `-O2` and fails on `-ffast-math`/`-Ofast`/`-fsingle-precision-constant`.
  Optimization level or flag changes need a clean build, disassembly of an affected function, and a
  hardware capture.

### Temperature-independent (apply in COLD paths too)

- **T1 — Solve, don't search.** Do not iterate toward a value with a closed form (linear/invertible in
  the unknown); iterative search hides its termination in a step size.
- **T2 — No float comparison in a LOOP CONDITION**, at any temperature. `while (x > lim) x -= step;`
  is a termination hazard; use an integer iteration count or solve it (T1). Narrower than R3.
- **Standing exemption — bounded normalisation.** Angle/hue wraps like `while (a > 180.0f) a -= 360.0f;`
  read as T1/T2 violations but run one or two iterations on near-range input, and a closed form
  (`fmod`) is not bit-identical to repeated subtraction. Pin `@vfp-exempt T1`/`T2`, do not rewrite.
  The rules are for code being WRITTEN, not a licence to rewrite ported math that already works.

### SHOULD

- **R7** — Hardware `vdiv`/`vsqrt` exist; hoist a reciprocal out of the loop rather than dividing per
  element. Do not table them; a Quake-style fast invsqrt is slower on VFPv2 (T2K cites Forsaken).
- **R8** — Fixed-point domains must not implicitly promote back to float mid-loop.
- **R9** — Stay inside the 32 single-precision VFP registers; doubles and long live ranges spill.
  Count generated loads/stores, not source variables.
- **R11 — No integer divide/modulo by a RUNTIME value in a hot loop.** The ARM11 has no integer divide
  instruction; runtime `/` and `%` call `__aeabi_idiv`/`__aeabi_idivmod` (plus spills). A
  compile-time-constant divisor is not automatically a finding. `((x % n) + n) % n` is two helper
  calls; where the value is proven within `-n <= v < 2n`, `if (v < 0) v += n; else if (v >= n) v -= n;`
  is an exact identity — prove the bound per site. RNG range reduction is the usual hot offender.
  T2K's `audit_r11_idiv.py` is a screen, not a proof; a hit is a candidate to confirm in a profile.

### Exemptions (T2K §5)

Inline only, this grammar, no paraphrases (a pin records a reviewed reason — pixels, hit tests,
rounding, asset bytes, measured trade-off — it is not a TODO; do not strip pins to "clean up"; do not
add hot-only pins to cold code):

```
/* @vfp-exempt R<id>[,R<id>...] — <reason>. measured <cost-or-n/a>. Verified <YYYY-MM-DD>. */
```

Do not rewrite an exempted gameplay predicate without a new measured Old-3DS capture showing a win
AND a fidelity verdict that the hit set is unchanged.

### Explicit non-rules (T2K §7)

Do not report: an integer loop counter driving float math in the body; mixed int/float in one
function when the hot loop stays in one domain; ordinary float math in COLD code as a hot-path finding;
float comparisons outside loops as R3/T2; hot-only findings in code meeting none of the three hot
criteria. Do not: measure New-clocked and call it Old; treat a green `.3dsx` as a perf pass (Old 3DS,
looked-at frame).

### Scope (adapted from T2K §8)

In scope: C compiled into the 3DS build — `src/PR/tengine/` game code and the 3DS/port TUs under
`port/` (what `Makefile.3ds` builds). Out of scope: PC-only backends and host tooling, `tools/`,
vendored third-party code.

### P1–P6 — 3DS platform requirements (T2K §11; correctness, applies cold too)

- **P1 Lifecycle.** Service `aptMainLoop()` regularly and exit when it returns false; never block it
  on a worker or replace it with an unconditional loop. Use `aptHook` for app-specific suspend/resume;
  do not advance gameplay by wall-clock time spent suspended (rebase the frame timer on resume).
  Release only successfully acquired resources, in dependency order; stop producers before destroying
  what they use. A startup failure must not jump into cleanup of uninitialized state.
- **P2 Citro3D ownership.** One documented owner of Citro3D state; workers prepare data but never
  mutate shared GPU state concurrently, and GPU calls do not move between threads casually. Draw only
  after a successful `C3D_FrameBegin`, pair each with one `C3D_FrameEnd`, select the intended target
  before issuing commands. Preserve both-eye targets/slider; gameplay advances once per simulation
  step, never once per eye.
- **P3 GPU completion / cache / pacing.** Keep submitted buffers and textures valid until the GPU is
  done; the completion boundary goes BEFORE CPU reuse (waiting later cannot repair an earlier
  overwrite). CPU-thread ownership, cache visibility and GPU completion are three separate
  obligations; a lock or flush is not a GPU fence. Citro3D waits in `C3D_FrameBegin` and
  `C3D_FrameEnd(0)` flushes linear memory — preserve unless an alternative is measured. No redundant
  VBlank waits, manual swaps, per-draw waits or cache flushes; measure CPU prep, GPU work and wait
  time separately (wait is not CPU math).
- **P4 Workers and shutdown.** Document ownership/lifetime of data shared between simulation,
  rendering, audio and I/O; use supported locks/events/atomics with an explicit handoff (`volatile` is
  not synchronization). Do not busy-spin for routine work or hold a shared lock across slow I/O or a GPU
  wait that the other side needs to make progress; keep queues within a stated memory budget. On
  shutdown signal workers, unblock their waits, and confirm completion (join joinable libctru threads)
  before freeing shared data. New float workers get R1. **Do not raise thread count, priority,
  affinity or stack size as an unmeasured performance fix.** Respect the stack you were given: no
  recursion or large locals on a worker without sizing against its actual `threadCreate` stack (audio
  thread: 256 KB, `audio_3ds.c`).
- **P5 RomFS/SD/streaming.** Check open/read/write/close results; tell a complete asset from a short
  read and a successful save from a failed write/close; missing assets, failed mounts and full storage
  need a defined error path, not an unbounded retry in the frame loop. Keep unpredictable blocking
  I/O, asset decode, directory scans and verbose logging out of frame-critical work unless a measured
  exception is documented. Preload small assets; stream large data with a bounded buffer. Loading
  changes must preserve asset bytes and current audio/gameplay behavior.
- **P6 Evidence.** Build/math change: clean build commands, tool versions, relevant disassembly, fidelity
  check, comparable hardware capture. Rendering/sync: busy-scene pacing, both-eye/slider, buffer reuse
  under load, clean teardown. Lifecycle/workers: HOME return, lid sleep/wake, repeated pause/resume,
  clean exit, no stuck waits or duplicate workers. Filesystem/streaming: missing/read-error handling,
  save failures, streaming under load. Record hardware, scene, clock/cache, build revision and stereo
  mode; if Old-3DS hardware was unavailable say so. A documentation-only change is not a perf pass.

---

## 10. Port edits to game source

Each edit to `src/PR/tengine/` is one commit whose message states the change and its proof
(`docs/CODE_CONVENTIONS.md` §4); findings go to the vault under `10-projects/turok/findings/`. The archived
edit log for 2026-07 to 2026-08 is the vault note `10-projects/turok/claude-project-memory.md`.

---

## 11. Build & debug recipe (READ THIS — `make` is unreliable here)

The repo is on an **NFS mount with unreliable timestamps**, so `make` skips rebuilds of changed files and
links **stale objects** (a `cart.h` edit silently won't take). Always build with the script, which compiles
every TU fresh to a **local** dir:

```bash
GFX=egl TUROK_OUT=/tmp/<dir> tools/build_port.sh   # -> /tmp/<dir>/turok   (release, -O1, headless GL)
tools/build_port.sh debug      # -O0 + memcpy/SIGSEGV guard linked in (for crash diagnosis)
TUROK_MAX_FRAMES=8 /tmp/<dir>/turok      # run headless, bounded
pkill -x turok                 # never `pkill -f` (it matches your own shell); add `|| true` under `set -e`
```

Before a commit, run `tools/check.sh` (needs a finished 3DS build, `--3ds-build DIR`): the census, the
ARM11 alignment, no-Fast3D, GBI and harness-marker gates and the `tools/test_*` fixtures. `--full
--base-bin <previous commit's GFX=egl binary>` adds the golden, dettick and self-test comparisons. It
exits non-zero if any gate fails; a gate that cannot run counts as a failure.

**Debugging methodology that WORKS here** (gdb can't unwind through the asm `memcpy`; 32-bit ASan aborts in
its own init and prints nothing):
- `port/src/romdata.c` logs every DMA `(dst, devAddr, nbytes)` and bounds-checks vs the cartdata buffer —
  catches bad cart reads (wrong size/offset = an endianness or parse bug).
- `port/tools/memcpy_guard.c` (linked in `debug`/`asan` builds via `-Wl,--wrap`) records the last
  memcpy/bcopy and installs a **SIGSEGV handler** that prints the fault address + last copy + a short
  backtrace. Then map frames with `addr2line -f -e /tmp/turok_build/turok 0x<addr>`.
- Pattern: run → read the SIGSEGV fault addr + backtrace → `addr2line` the game frame → inspect that source →
  fix (usually a missing `ORDERBYTES` on a big-endian asset value) → rebuild → repeat. Each cycle advances the
  boot one crash further.

### 11.1 ★ THE RALPH WIGGUM LOOP — autonomous 3DS boot bring-up (launch → trace → fix → repeat)

> *"I'm helping!"* — a deliberately dumb, persistent loop: keep launching, read where it died, fix that one
> thing, launch again. Each turn advances the boot exactly one hang/crash further. Run it AUTONOMOUSLY until
> the game reaches its loop / renders a frame / plays audio — don't stop to ask between iterations.

**The loop (one iteration):**
1. **Build** the change: `make -f Makefile.3ds` → `build_3ds/turok.3dsx` (the 3DS make is NOT NFS-stale like the
   PC one; it's fine. After a PC-shared file also `tools/build_port.sh` to confirm PC still builds.)
2. **Health-check Mandarine** (it WEDGES after ~5-10 rapid launches — the #1 time-sink): `pkill -9 AppRun || true`
   (the AppImage child is `AppRun.wrapped`, NOT matched by `pkill mandarine`; never `-f`, see the shell gotchas
   below), then a **~40 s cooldown** before relaunch. NEVER `rm -rf /tmp/.mount_mandar*` while one is
   live — it corrupts the AppImage mount and Mandarine then exits-on-launch (empty log) until a long recovery.
3. **Launch + trace.** Two channels, pick per need:
   - **boot.log (FAST, default):** gdbstub OFF (`~/.config/mandarine-emu/qt-config.ini use_gdbstub=false`),
     `DISPLAY=:1 ~/Desktop/citra/mandarine.AppImage build_3ds/turok.3dsx`, wait ~30 s, read
     `~/.local/share/mandarine-emu/sdmc/3ds/turok/boot.log`. **The LAST line = where it hung/crashed** (written by
     `plat3dsBootLog`, aka the `BL("…")` macro in turok_main.c, per-line fflush). To narrow, add more `BL("…")`
     trace points around the suspect span and rebuild. (Stage the ROM at `…/sdmc/3ds/turok/baserom.us.v12.z64`.)
   - **gdb (RELIABLE pin, slower):** gdbstub ON; poll `:24689`, then run `gdb-multiarch -batch` under `timeout`
     (a hung `continue` ⇒ rc 124, the last printed breakpoint = the hang boundary; `[New Thread N]` = a thread
     was created). Use when boot.log is too coarse or Mandarine's
     no-gdb path is being flaky. ★ GOTCHA: needs `use_gdbstub=true` AND `use_gdbstub\default=false` (a reboot
     resets `\default=true`, which makes Mandarine IGNORE the value → port never opens). NB gdb's `continue` runs
     ASYNC on Mandarine's stub and a guest data-abort is NOT forwarded as a signal — so gdb is good for HANGS, bad
     for CRASHES (use the log file below for crashes).
   - **★ THE MANDARINE LOG FILE (BEST for a CRASH — gives the faulting PC, no gdb):** with `log_filter=*:Trace`
     (qt-config.ini), Mandarine writes `~/.local/share/mandarine-emu/log/mandarine_log.txt`. A guest wild/NULL
     deref logs `HW.Memory <Error> ... unmapped ReadNN @ 0x<addr> at PC 0x<pc>` — `addr2line -e build_3ds/turok.elf
     0x<pc>` gives the function. Tells you the bad address class too: `@ 0xEA00xxxx`/garbage = a wild pointer
     (endianness/relocation); `@ 0x0000000C/0xE` = a NULL+offset struct-field deref (N64 null-tolerance — Mandarine
     RETURNS 0 and continues, so a one-shot is "tolerated", but on real HW it data-aborts → guard it). A repeated
     same-PC read = a SPIN. `: > mandarine_log.txt` before each run so the trace is fresh.
4. **Diagnose + fix the ONE thing**, then go to 1. The recurring 3DS hang/crash classes (fix-and-advance):
   - **hosted-libc shadow** — the game ships its own `memset`/`memcpy`/etc. (memory.c) that statically SHADOWS
     newlib's, and libctru calls it pre-`main` → hang. Gate the override out on `PLATFORM_3DS`. (THE pre-main fix,
     commit `e1a6b47`. Detect by intersecting game symbols vs BOTH `libctru.a` AND `libc.a`.)
   - **emulator-unsupported blocking call** — e.g. `ndspInit()` BLOCKS in Mandarine without `dspfirm.cdc` instead
     of returning an error → gate it behind a flag / skip (commit `27f2932`, `audio_3ds` cfg).
   - **ARM byte-alignment fault** (ARMv6K) — a `vldr`/`ldrd`/`ldm` on a misaligned byte-parsed buffer → the
     `turok_align.h` accessors (see the alignment sweep). A data-abort shows in the Luma crash dump / a gdb SIGSEGV.
   - **N64 null-tolerance / endianness** — same classes the PC boot hit; fix the same way (guards / `ORDERBYTES`).
5. **Audio verification (the "pipe the audio" tooling).** The classic-ABI synth+mixer is PC-validated; to hear/
   measure SFX+music, capture the game's synthesized PCM to a WAV and analyze it (no speakers needed):
   `TUROK_FPS=30 TUROK_FAKEINPUT=5 TUROK_AUDIO_WAV=/tmp/a.wav TUROK_MUSIC=1 <pc-build>` + frames = seconds×30
   (the headless audio recipe), then inspect peak / %-active / dominant frequency. On the **3DS** path (audio on by
   default, `audio_3ds 1`; it needs `dspfirm.cdc`), capture Mandarine's PulseAudio out (`parec`/`pacat`) to a WAV
   and analyze the same way. Use audio as a liveness signal too (silence vs. a tone vs. real SFX tells you how far
   the synth got).

**Stop conditions:** the game reaches `mainproc`/its frame loop, renders a non-black frame (capture the
Mandarine top-FB via `plat3dsCaptureTopFB` / a screenshot), or a genuine product decision / a wedged emulator
that needs a human (e.g. dumping `dspfirm.cdc`, a Mandarine restart). Otherwise: keep looping.

### 11.2 ★ TURN 3DS DEBUGGING ON / OFF (the checklist for "turn on debugging")

A shipped/play build has ALL diagnostics OFF (commit `6d480f2`). When the user says **"turn on debugging"**, flip
these ON (do all that fit the task; the boot traces + the crash log + gdbstub are the usual trio); **"turn off
debugging" / "clean build"** = revert them. Most are runtime flags (NO rebuild) — only #4 needs a rebuild.

1. **Boot/trace logging (`plat3dsBootLog` / the `BL("…")` lines + `svcOutputDebugString`).** Runtime, no rebuild.
   - ON: add a line `debug 1` to `sdmc:/3ds/turok/turok.dev.cfg` (developer keys; host:
     `~/.local/share/mandarine-emu/sdmc/3ds/turok/turok.dev.cfg`). Gates `g_cfg_debug` (config.c) →
     `plat3dsBootLog` (sys_3ds.c). OFF: drop the line (or `debug 0`).
   - **`debug 1` costs frame time on hardware; never profile or judge smoothness with it on.** Every line is an
     SD write (`fputs` + `fflush`), the boot self-tests run, and the periodic report lines (`[audio]` every 5 s,
     `[memw]` every 600 frames) land inside frames. The handle is closed (one ~237 ms SD transaction on the
     appliance card) only at exit, on a watchdog STALL, or by an explicit `plat3dsBootLogCommit()`; lines after
     the last commit can be missing if the process dies without exiting (the Luma crash dump records a fault).
   - Developer builds only. `make -f Makefile.3ds` builds with `TUROK_DEV=1`; `make -f Makefile.3ds release` builds
     with `TUROK_DEV=0` (and refuses `TUROK_DEV=1`), which compiles out the logger, the frame capture, the boot
     self-tests, the memory reports, `turok.dev.cfg` and every DEV key (`port/include/turok_dev.h`). A harness
     build keeps the logger and the capture in either mode, so the runner can still prove a `TUROK_DEV=0` build runs.
   - Read the trace at `sdmc:/3ds/turok/boot.log` (host: same path under `…/sdmc/…`). **Last line = where it hung/crashed.**
     `: > boot.log` (or `rm`) before a run for a fresh trace. Add more `BL("…")` points + rebuild to narrow.
2. **gdbstub (the gdb debugger — for HANGS).** Emulator setting in `~/.config/mandarine-emu/qt-config.ini`.
   - ON: `use_gdbstub=true` **AND** `use_gdbstub\default=false` (★ `\default=true` makes Mandarine IGNORE the value;
     a machine reboot resets it to `true`, so always set both). Port `24689`. OFF: `use_gdbstub=false`.
   - Run: poll `:24689`, then `gdb-multiarch -batch` under `timeout` with the breakpoints. gdb's `continue` is
     ASYNC on Mandarine + a guest fault is NOT forwarded as a signal → gdb is good for HANGS (breakpoints + the
     last-reached one), useless for CRASHES (use #3).
3. **The Mandarine crash LOG (the faulting PC, no gdb — BEST for a crash).** `log_filter=*:Trace` (qt-config.ini, on)
   → `~/.local/share/mandarine-emu/log/mandarine_log.txt`. `: > <log>` before a run; a guest wild/NULL deref logs
   `HW.Memory <Error> … unmapped ReadNN @ 0x<addr> at PC 0x<pc>` → `arm-none-eabi-addr2line -f -e build_3ds/turok.elf
   0x<pc>`. `@ 0xEA00…`/garbage = wild ptr; `@ 0x0000000C/E` = NULL+offset field (Mandarine returns 0/continues =
   "tolerated", but a real-HW abort); same-PC repeated = a spin.
4. **Diagnostic `__appInit` (pre-`main` thread/service probe — ONLY for a pre-main hang).** Needs a rebuild.
   - ON: add `-DTUROK_DIAG_APPINIT` to `Makefile.3ds` `DEFINES` + `make -f Makefile.3ds`. Strong `__appInit` mirroring
     libctru's order with clean gdb-breakpoint boundaries + a test-thread probe + `svcOutputDebugString` traces.
     OFF: drop the define (libctru's weak `__appInit` is the default).
5. **Audio / ndsp.** `audio_3ds` defaults to `1`: `ndspInit`, music and SFX through the DSP voice engine
   (`voice_3ds.c`). Retail hardware always has `dspfirm.cdc`; on an emulator without it `ndspInit` hangs, so put
   `audio_3ds 0` in `turok.dev.cfg` for a silent run.
6. **PC-side debugging (the ground-truth target — fastest iteration).** `tools/build_port.sh debug` (-O0 +
   memcpy/SIGSEGV guard), `tools/build_port.sh ubsan` (-fsanitize=alignment, the ARM-alignment pre-flight),
   `TUROK_WATCHDOG=1` (backtrace a freeze), `romdata.c` DMA logging. Headless audio: `TUROK_AUDIO_WAV=x.wav`.
   Host test switches (env table, `port/include/turok_env.h`): `TUROK_FAR_SPLIT=1` runs the 3DS far-clip split
   policy on the PC, so with `drawdist` above 1 in the `TUROK_CFG` file the far band, the far still actors and the
   split clip are exercised headlessly; `TUROK_SFXLOG=1`, `TUROK_SFX_ONLY=<id>`, `TUROK_SFX_FORCE=<id>` log, filter
   or substitute sound triggers (the banner capture, `banner/README.md`).

**Screenshot the running 3DS game (★ CORRECTED 2026-06-22 — the old "window is titled `turok`" was wrong for the
current build):** the current Mandarine titles its window **`Mandarine <hash>`** (e.g. `Mandarine 418c25c`), NOT
`turok` and NOT lowercase `mandarine`. Search `--name 'Mandarine'` and pick the LARGEST match: `for w in
$(DISPLAY=:1 xdotool search --name Mandarine); do eval "$(DISPLAY=:1 xdotool getwindowgeometry --shell $w)"; keep
max WIDTH*HEIGHT; done`, then `DISPLAY=:1 import -window <id> out.png`. The game render fills the TOP band; the rest
is black. Launch via a background run (`DISPLAY=:1 ~/Desktop/citra/mandarine.AppImage <ABS>/turok.3dsx`) — the
AppImage LAUNCHER process may report exit 1 while the REAL emulator (`AppRun.wrapped`) keeps running, so don't
trust the launcher's exit code; confirm with `ps aux | grep AppRun.wrapped` + the SD `boot.log`. Set the level via
`turok.dev.cfg` `warp <id>` (verified: 0=fire pit, 2000=foggy temple outdoor, 6000=Campaigner boss arena). The A-trace
`boot.log` lines (`A: CScene__Construct …`/`A: reset block done`) confirm the game booted + the warp loaded.

**★★ TWO shell gotchas that SILENTLY EAT these commands (each cost real time this session — "exit 1, no output"):
(1) the harness shell runs with `set -e`, so ANY non-zero step — a `pkill`/`grep`/`ls`/`xdotool search` that finds
NO match returns 1 and ABORTS the whole multi-line script before the later commands run. Guard every such command
with `|| true`. (2) `pkill -9 -f 'AppRun.wrapped'` is SUICIDAL: `-f` matches the FULL command line, and the bash
command you are typing CONTAINS the literal "AppRun.wrapped", so pkill kills your OWN shell → again "exit 1, no
output". Kill Mandarine with `pkill -9 AppRun` (process-NAME/comm match, NO `-f` — never matches your bash) or by
PID. (Same family as the documented `pkill -x turok` rule.) Foreground `sleep` works inside a bounded `for` loop
with `|| true`, but the harness may block/auto-background a bare long `sleep`.**

**Mandarine hygiene (applies whenever launching):** it WEDGES every ~5-10 rapid launches (a stuck D-state
`kworker/…events_unbound`); kill with `pkill -9 AppRun` (NOT `-f` — see the suicide gotcha) + a ~40-60 s cooldown,
or a reboot for a hard wedge. Never `rm -rf /tmp/.mount_mandar*` while one is live.

---

## ★★★ NETWORK TELEMETRY (`n3dlink`) — the diagnostic channel moves OFF the SD card (2026-08-05) ★★★

> **THE WIRE FORMAT IS A CONTRACT SHARED BY THREE REPOS** — this port, `../perfect_dark`, and the
> `netload_stub` host daemon. It is written down ONCE, in the Obsidian vault:
> **`20-runbooks/3ds-network-telemetry-contract-udp-log-blob-command.md`**. Do NOT change the packet
> layout, type ids or ports here alone; `port/src/net3ds_log.{c,h}` is intentionally byte-identical
> to Perfect Dark's copy, so a fix in one must be ported to the other. Two divergent copies of a wire
> implementation is precisely the drift the contract exists to prevent.

**WHY IT MATTERS HERE SPECIFICALLY.** `plat3dsBootLog` does `fopen`/`fputs`/`fflush`/`fclose` **per
line**, deliberately, so a data abort cannot lose the trail. On real hardware that is ~1-4 ms per
line. The sibling Perfect Dark port hit the consequences four separate times — a diagnostic build
running at ~6 fps and read as a *renderer* regression, a failed `fopen` costing 6.7 ms/frame and
blamed on a camera clamp, and (worst) a 288 KB screenshot write **between A/B capture arms that moved
the camera and invalidated two published comparisons**. That last one is not a performance problem;
it is the instrument changing what it measures.

**AS BUILT (`TUROK_NETLOG`, default 0):** `port/src/net3ds_log.{c,h}`, armed by `plat3dsNetLogInit()`,
which must run **after** `turokConfigLoad` (so the `debug 1` gate is known) and after libctru init.
**Nothing calls `plat3dsNetLogInit()` today**, so the sink has never been armed and every line goes to the
SD. Developer builds only: `TUROK_DEV=0` (the `release` target) does not link `net3ds_log.c`.
When armed, `plat3dsBootLog` sends the line as a UDP datagram and skips the SD; otherwise the old path
runs unchanged. Host from `sdmc:/3ds/turok/netlog.txt` (`ip` or `ip:port`), else broadcast.
★ It PRESERVES the property the per-line `fopen` exists for — the line has left the process before the
call returns — while removing the stall.

**★ THE RULES (each is a failure the sibling port already paid for):**
1. **Non-blocking socket, counted drops, no retries.** A blocking send is the SD stall relocated.
2. **★★★ ABSENCE MUST NOT READ AS ZERO.** Per-stream sequence numbers + a periodic `STAT` packet, so
   "the instrument is silent" and "the instrument measured nothing" stay distinguishable. Confusing
   those two is the most repeated diagnostic failure across both ports.
3. **The daemon is NEVER required** — nothing listening means datagrams drop and the game is fine.
4. **Cannot be armed before `main()`.** `socInit` needs the heap and `soc:U`; creating anything before
   the C runtime is up is a documented crash class on this platform (PD saw a prefetch abort with the
   loader's path string in `pc`). Early-boot traces stay on `svcOutputDebugString`.
5. **Keep it switchable off**, and after enabling it re-check that a known-good arm still reproduces —
   a network path is new run-to-run variance in a harness whose value is that arms are comparable.

**★ HONEST LIMITATION, and the upgrade path if this port ever needs it:** the send happens on the
CALLING thread (this port has no async log drain). A non-blocking `sendto` is microseconds, so it is a
large improvement — but if Turok ever logs per-draw the way PD does, adopt PD's staging-buffer +
low-priority drain thread as well. Batching is what makes that cheap; per-line datagrams are merely
cheaper.

**☒ `3dslink -s` / `link3dsConnectToHost` is NOT the transport** (fallback only): that socket exists
only when launched by `3dslink`, dies at any chain-load, and is a blocking TCP write on the calling
thread.

**★ FREE AND UNUSED: the Luma3DS Rosalina GDB stub** — Rosalina → Debugger Options → enable, then
`arm-none-eabi-gdb build_3ds/turok.elf -ex 'target remote <3ds-ip>:4003'`. Real breakpoints and
backtraces on hardware with no code change; far better than hand-decoding Luma dumps. Breakpoints, not
Ctrl-C (the stub cannot cleanly interrupt a running target).

**⚠ STATUS: BUILT AND LINK-VERIFIED (`TUROK_NETLOG=0` and `=1`) BUT NOT RUNTIME-VERIFIED** — the host
daemon does not exist yet, so no packet has ever been sent. Do not report it as working until a run
shows HELLO + STAT arriving.
