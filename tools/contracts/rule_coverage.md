# Rule coverage: CLAUDE.md (= AGENTS.md) rules -> the gate that enforces each

Every rule or standing convention in CLAUDE.md that a machine can check, and what checks it. "check.sh" means
`tools/check.sh` runs it (cheap set unless marked `--full`). "review-only" says why no gate exists. Written
2026-12-18 with the ARM11 gates (`tools/gates_vfp.py`, `tools/check_conventions.py`); keep it current when a
gate or a rule is added.

## §9c ARM11 / Old 3DS rules

| rule | enforced by | how to run | notes |
|---|---|---|---|
| R1 FPSCR FZ+DN per float thread | **review-only** (listed) | `tools/gates_vfp.py build_3ds` prints every `threadCreate` site and whether the worker reads/sets FPSCR | Whether a thread does float math, and that the libctru entry path set FZ/DN, needs reading + a device read-back; the list makes a new thread visible. Today: `audioThreadMain` (reads FPSCR at entry), `ls_side_main` (linheap probe, no float math), `hd_worker` (texture-pack reader, `08_hdtex.inc`: 0 VFP instructions in `hd_worker`/`hd_load`/`hd_skip`, calls only libc file I/O and the LightLock/LightSemaphore API, no malloc/free since the read pool; checked 2026-12-18), `diag_testthread` (`TUROK_DIAG_APPINIT` only) |
| R2 no float->int in hot loops | `gates_vfp` (check.sh), ratchet | same | `vcvt*.s32/u32` + `__aeabi_f2iz`-family + `lroundf`... in hot functions |
| R2/R3/R4/R6/R11 for the graphics code (effects, texture packs, texture decode) | `check_fx_arm_ops` (check.sh) **as well as** `gates_vfp` | `tools/check_fx_arm_ops.sh build_3ds --table` | Kept beside `gates_vfp` (2026-12-18 graphics-all merge): on the 44 per-frame effect functions both agree exactly (f2i+f2iz = R2, cmpb = R3, idiv = R11, libm = R6; all 0 except the pinned sun probe). `check_fx_arm_ops` additionally judges the 24 **per-texture** first-use functions (`08_hdtex.inc` lookups, `textload.c` decode + hash + identity cache), which are not in the hot corpus, and it fails on any libm call there, which `gates_vfp` only prints |
| R3 no float compare driving control flow in hot loops | `gates_vfp`, ratchet | same | `vmrs APSR_nzcv`; gameplay predicates are baselined/pinned, not "fixed" |
| R4 no `double` in the 3DS build | `gates_vfp`, ratchet, **every function** | same; `--r4-split` for the ELF | plus the ELF `.f64` census row (828 = ours + lib/citro3d + toolchain). The self-updater's prebuilt portlibs (libcurl/mbedtls, linked only with `TUROK_UPDATER`) are split onto their own census row `F64 updater-portlibs` (10 at 9a69d9c: `Curl_pgrsUpdate` 5, `dprintf_formatf` 4, `Curl_getinfo` 1; worker thread only), so the 828 keeps its meaning with or without the updater |
| R5 integer loop counters | `gates_vfp`, ratchet (source screen of hot bodies) | same | |
| R6 libm transcendentals | `gates_vfp`, **information only** | same (`R6 info` line) | owner ruling 2026-12-18: no trig LUT mandate; counts printed |
| R7 hoist reciprocals, no tabled vdiv/vsqrt | **review-only** (count printed) | `R7 info` line | a vdiv may be the right code; judging needs the loop |
| R8 fixed-point domains don't promote | **review-only** | | needs intent (which values are fixed-point) |
| R9 stay within 32 VFP registers | **review-only** | | spill counting by hand from `objdump`; no stable threshold |
| R10 build flags | `gates_vfp` (hard fail) | same | every compile + link from `make -n`; `-O2`; no fast-math/Ofast/single-precision-constant |
| R11 no runtime idiv in hot loops | `gates_vfp`, ratchet | same | `__aeabi_*div*` calls (constant divisors never appear) |
| T1 solve, don't search | **review-only** | | "has a closed form" is not decidable from code |
| T2 no float loop condition (any temperature) | `gates_vfp`, ratchet, **every function** | same | natural-loop latch/header test fed by `vmrs` |
| third-party code (9c Scope) | `gates_vfp` | same | `lib/` (citro3d) is not in the judged set; `third_party/` (the 3ds-updater submodule) is compiled + disassembled so the R1 list shows its worker (`thread_entry` calls Turok's `updater_host_thread_init`, which ORs FZ+DN into FPSCR), but its functions are never gated or baselined and its compile warnings are not in the W census; one note line prints its counts (0 everywhere at 9a69d9c). Our seam `port/src/updater_3ds_host.cpp` is judged like any port TU; `turokUpdaterFrame` is a hot-corpus entry with status `conditional` (present only when the updater is compiled in) |
| exemption grammar `@vfp-exempt` | `gates_vfp` (hard fail on malformed/unknown rule/no reason/future date/unattached) | same; `--burndown` lists unused pins | |
| hot-path definition (top 15 / >=256 / `@hotpath`) | `tools/contracts/hotpath_corpus.json` + `tools/hotpath_corpus.py <profile>` | | refresh from each new capture; corpus > 45 days old is noted |
| P1 lifecycle (aptMainLoop, suspend) | **review-only** | | behaviour on HOME/lid; device evidence (P6) |
| P2 Citro3D ownership | **review-only** | | |
| P3 GPU completion / cache / pacing | **review-only** | | |
| P4 workers and shutdown | **review-only** (R1 site list helps) | | |
| P5 RomFS/SD/streaming error paths | **review-only** | | |
| P6 evidence | **review-only** | | it is the evidence standard itself |
| "a green .3dsx is not a perf pass" | **review-only** | | hardware capture required |

## §2 golden rules

| rule | enforced by | how to run | notes |
|---|---|---|---|
| keep `src/PR/tengine` logic unmodified; divergence behind `PLATFORM_PORT`/`PLATFORM_3DS`, ideally in `port/` | `check_conventions` C1 (3DS-only forks in the game tree, ratchet per file: 95 sites / 19 files) | `tools/check_conventions.py [--list]` | `PLATFORM_PORT` blocks are the sanctioned seam and are not counted |
| PC OpenGL ground truth first | `check.sh --full`: golden, dettick, selftest, deathtest, farvis | `tools/check.sh --full --base-bin BASE` | |
| one depth space | fixtures `test_pica_depth_map.py`, `test_c3d_band_viewport.py` (check.sh) | | |
| endian swaps centralised | `check_conventions` C3 (byte-swap primitives per file, ratchet: 28 sites / 8 files) | same | **finding:** `port/src/turok_swap.c` named in §2/§9 does not exist; the swap layer is `ORDERBYTES` (cart.h), `platform.h`, `turok_align.h`, and five game files still hold legacy `__builtin_bswap*` sites (attract.c, cart.c, scene.c, tengine.c, onscrn.h). A new site in a new file fails. Raw big-endian reads without any swap are NOT detectable by text scan (gap) |
| ARM11 misaligned loads | `check_unaligned_stores` (check.sh) | `tools/check_unaligned_stores.sh build_3ds` | plus `tools/build_port.sh ubsan` (manual) |
| 3DS: `__stacksize__` = 2 MB | `check_conventions` C7 (hard fail if absent or < 2 MB) | same | |
| 3DS: `svcGetSystemTick` not wall clock | `check_conventions` C6 (osGetTime/gettimeofday sites, ratchet: 18 / 5 files) | same | |
| 3DS: VFS init name must not collide with libctru `fsInit` | **review-only** (link would fail or shadow) | | the hosted-libc shadow class is caught at boot, not by a gate |
| 3DS: GPU buffers from `linearAlloc` | **review-only** | | allocation intent |
| full power-cycle between HW tests | **review-only** (procedure) | | |

## §9 conventions, §9b harness, §8 release

| rule | enforced by | how to run | notes |
|---|---|---|---|
| platform gates are `PLATFORM_PORT` / `PLATFORM_3DS` | `check_conventions` C2 (conditionals on `__3DS__`, `__linux__`, `_WIN32`, ... ratchet: 11 sites / 4 files, all in port/ platform plumbing) | same | |
| never `#ifdef`-fork game logic when a port/ accessor will do | `check_conventions` C1 (count only) | same | whether an accessor "would do" is review |
| single ROM read seam (`romPiRead`, romdata.c) | `check_conventions` C4 (references to `romPiRead` / `turokRomPath` / the ROM file name outside romdata.c, ratchet: 8 / 3 files) | same | |
| fix Fast3D decode once in gfx_pc.cpp | obsolete (Fast3D removed); `check_no_fast3d` (check.sh) holds "no rasteriser in the 3DS ELF" | `tools/check_no_fast3d.sh build_3ds/turok.elf` | |
| no GBI emission from game TUs | `gbi_census` (check.sh) | `tools/gbi_census.sh` | |
| clean build after a `-D` change | **review-only** (procedure); `tools/build_port.sh` compiles fresh | | |
| harness markers minimal, `TUROK_HW_HARNESS` only in `turok_hwinstr.h` | `check_hwi_sites` (check.sh) | `tools/check_hwi_sites.sh` | |
| harness never ships (`TUROK_HW_HARNESS`, `TUROK_AUTOQUIT`, `VERIFY_CFLAGS`, `CMDDUMP`, `TEXPOOL_STRESS`, `TUROK_DEV=1`) | `Makefile.3ds` `release` `$(error ...)` | `make -f Makefile.3ds release` | |
| never merge `hw-soak` into master | **review-only** (branch protection on the fork) | | |
| `DoApplicationJump` never | `check_conventions` C5 (baseline 0, any site fails) | same | |
| release contains `voicepack/voices.pak` | `Makefile.3ds release` via `tools/release_voicepack.sh` (fails without it) | | |
| CIA Title ID `000400000F705300`, archive item `turok3ds-port` | **review-only** (Makefile defaults) | | a gate could grep the Makefile defaults; not added (changes are rare and deliberate) |
| comment/getenv/cfg-key debt | `pristine_census` (check.sh) | `tools/pristine_census.sh` | |
| float->int overflow on the host | `fcast` (check.sh `--full`) | `tools/fcast_census.sh` | |
| "no behaviour change" proof for cleanups | `tools/verify_identical.sh` (manual) | | |
| 3DS warnings 232 / `.f64` 828 | `gates_vfp` census rows W (15 compile warnings per TU; the link's 217 per-object enum notes make 232) and F64 (828, the linked ELF) | `tools/gates_vfp.py build_3ds` | |
| `pkill -x turok`, never `-f`; `|| true` under `set -e` | **review-only** (shell procedure) | | |
| vault: findings written to `10-projects/turok/findings/` | **review-only** | `tools/check-vault.sh` checks the MCP is reachable | |

## Gaps (cheap checks not added, for the owner)

* Raw big-endian reads (a struct field from a cart block used without `ORDERBYTES`/`turok_rd_*`): needs type
  information; the host golden/dettick runs catch the effects, not the cause.
* `linearAlloc` for GPU-visible buffers: an allocation-site census of `C3D_*`/`GX_*` buffer arguments would need
  data flow.
* R8/R9: a VFP spill census (`vstr/vldr [sp]` per hot function) is possible from the same objects; it was not
  added because there is no agreed threshold, and a count without one is noise.
* P1-P6 have no static proxy worth gating; they stay device evidence.
* `check_conventions` has no scripted self-test; its negative check was run by hand (a `__linux__` conditional,
  a `__builtin_bswap32` and a `PLATFORM_3DS` fork appended to `fx.c` each failed, see
  run-data/arm11_gates_2026-12-18/REPORT.md).
