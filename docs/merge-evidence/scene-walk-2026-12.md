# Scene-walk pass (branch `exp/scene-walk-opt`, base 317400b) — per-item evidence

Owner question for every item here: does it remove work from the frame on the Old 3DS appliance
(192.168.4.167, warp 4002, drawdist 1, stereo, uncapped timedemo input) without changing a pixel?

Oracle used throughout:
- **Correctness**: `tools/golden_capture.sh` scenes captured deterministically (`TUROK_TICK_FPS=0
  TUROK_FPS=0` — with a nonzero tick the interpolation alpha is a wall-clock function and the same
  command gives a different image every run; that nondeterminism was reproduced on the parent before
  being fixed, so a non-dettick "pixel-exact" claim is worthless). Nine scenes: w0, w2000, w6000,
  w8000, pause, map, sun, particles, pflame, compared as ImageMagick pixel-sha256 against a freshly
  built parent at 317400b.
- **Device**: `tools/hw_cycle.sh` only, through `tools/hw_guard.sh`.

## Item 1 — mesh AABB by reference (kept); branch-free corner fold (impossible)
`tgfx_mesh_bounds` now returns `const float *` to the mesh's own `mn`/`mx` instead of two 12-byte
copies, 246 calls a frame. Pixel-identical on all nine scenes.
The branch-free corner fold that was supposed to ride with it is recorded as **N15** in
`docs/perf/NEGATIVE_RESULTS_2026-12.md`: VFPv2 has no `VMIN`/`VMAX` (ARMv8-A only — the assembler
rejects them for every `-mfpu` on `-march=armv6k`), and `__builtin_fminf` expands to **libm calls**
at `-O2 -fno-math-errno` with arm-none-eabi 15.2. There is no branchless float extremum on this CPU.

## Item 2 — DoDraw node-matrix NaN canary is now opt-in (`NAN_CANARY=1`, default off)
What it cost, per drawn node per frame: 16 elements x 3 float compares (`_v!=_v`, `>1e8f`, `<-1e8f`)
plus two global stores (`g_turok_cur_obj_type`, `g_turok_cur_node`), which nothing else reads.
Evidence it never fires:
- Old 3DS harness boot log, baseline cycle (123 s, warp 4002, input 7): **0** `[CANARY]` lines
  (`grep -c CANARY` over `boot_cycle1.log`, `hw_ring.c1.log`, `hw_blk.c1.log`).
- Host census build (counter on the check and on the fire path), 400 frames: 800 node checks,
  **0** fires. Same build counted 800 `CalculateOrientationMatrix` calls and 56 B7 second-matrix
  calls, so the census was running in a real drawn scene, not a blank one.
- Canary compiled IN (`-DTUROK_NAN_CANARY`), all nine deterministic golden scenes at their own capture
  frames: **0** `[CANARY]` lines in each (w0, w2000, w6000, w8000, pause, map, sun, particles, pflame),
  and the nine pixel-sha256 are **identical** to the canary-off build — the sanitize-to-identity path
  is never taken, so removing it cannot move a pixel.
- Re-check recipe (this is the thing to re-run before trusting any matrix-path change):
  `TUROK_VERIFY_BUILD=1 VERIFY_CFLAGS=-DTUROK_NAN_CANARY GFX=egl TUROK_OUT=... bash tools/build_port.sh release`,
  then capture the golden scenes and grep the run log for `[CANARY]`. Zero lines = the canary is
  still provably inert, so leaving it off costs nothing.
Trade accepted: with the canary off, a NaN node matrix reaches `G_MTX_MUL` and poisons the shared
modelview for the rest of the frame instead of being sanitized to identity. That is what the
original N64 build does, and no scene in the harness or the golden set produces one.

## Item 3 — the anim-rect admission test is hoisted above the anim/no-anim split (kept); the B7 second matrix call is irreducible (not changed)
`CScene__DrawInstances` opened BOTH arms of `if (pInst->m_asCurrent.m_pceAnim)` with the identical
expression `(CBoundsRect__IsOverlapping(&pInst->m_BoundsRect, &anim_bounds_rect) || pInst->m_pBoss) &&
CScene__IsActive(pThis, pInst)`. Both halves are pure field reads (romstruc.h:201, scene.c:131), the arms
are mutually exclusive, and each evaluates the test unconditionally — so hoisting it evaluates it exactly
once per instance, as before, and leaves one inlined copy instead of two. scene.c `.text` 38,006 -> 37,974
bytes (-32). Worth doing specifically in this loop because instruction-fetch stalls are 27-39% of cycles
(PMU_COUNTERS_2026-12.md), i.e. this loop competes for I-cache. Pixel-identical on all nine scenes.

**B7 (romstruc.c:9173) was examined and left alone.** A research pass described the second
`CGameObjectInstance__CalculateOrientationMatrix` on an interpolated logic tick as "only needs
m_BoundsRect; it rebuilds the full matrix + 8 view corners". That is not reducible: the bounds rect IS
how the function produces `m_BoundsRect` — it transforms the eight model-space box corners by
`mfBoundsOrient` and calls `CBoundsRect__EncloseVectors` on them (romstruc.c:3247-3252). Skipping the
corner transform skips the answer. The only dead output is the caller's `vLiveCorners[8]`, which the
function fills and the caller never reads — 96 bytes of stores, not worth splitting a 170-line matrix
routine over. Census: 56 second calls per 400 host frames. Left as designed.

## Item 4 — `nPart % nPartIndices` no longer divides on the hot path
`CGeometry__DrawPart` indexed `partIndices[nPart % nPartIndices]` with a runtime divisor, so GCC emitted
`bl __aeabi_idivmod` (software divide) in the straight-line path. `if (nPart < 0) return;` already
guarantees `nPart >= 0` at that point, and for `0 <= nPart < nPartIndices` the modulo is the identity, so
the index is now taken directly behind one `cmp`/`bls`, with the modulo kept as an out-of-line exact
fallback for `nPart >= nPartIndices` or a negative count — the result cannot differ from the divide's.
Census (host, dettick, warps 0/4002/6000/8000, 66,886 DrawPart calls): fast path 100%, slow path 0,
negative `nPart` 0, max `nPart` 1, max `nPartIndices` 12. Confirmed in the ARM build: the hot path is
`cmp r5, r7` + `bls <out-of-line>` and the `bl __aeabi_idivmod` moved to a cold tail block. Pixel-identical
on all nine scenes. Whole-ELF software-divide count is unchanged at 31 (the divide still exists, it is just
no longer on a path that runs) — the remaining 31 are elsewhere and were not in scope.

## Code-size ledger so far (ARM harness build, `.text` bytes, parent 317400b -> tip)
scene.c -32 (item 3) | romstruc.c -556 (item 2) | geometry.c +20 (item 4) | tgfx_common.c +24 (item 1)
| whole ELF text 895,852 -> 895,260 (-592).

## Item 5 — the culled-record stage hash: NO CHANGE, because it does not exist on the target
The candidate was the work still done for a record that is staged as `TGFX_STAGE_CULLED`: `stagehash_range`
already skips the material and the light set for those records, but still folds `d->mp` (16 floats) and
the `st_*` fog/depth/aspect state, so the idea was to fold neither.
It is not a device optimization at all. **Every caller of `stagehash_range` is host-only**:
`geometry.c:1279/1397` and `geometry.c:2455/2496` sit inside `#if !defined(PLATFORM_3DS)` and are the
retain *verification* scaffolding ("remember what the replay produced, drop it and let the slow path
run"), and `tgfx_common.c:1623` is the `TUROK_STAGEHASH` census, also `#if !defined(PLATFORM_3DS)`. The
3DS retain path never consults the hash. Confirmed in the linked binaries: `nm` on the ARM harness ELF
finds no `stagehash_range` and no `tgfx_native_stagehash_since` (dead-stripped by `-ffunction-sections`
plus `--gc-sections`), while `nm` on the host ELF finds both. The cost on the appliance is zero bytes and
zero cycles, so there is nothing to win and the arithmetic (16 of ~41 folded words per culled record) is
moot.
Corroboration that the host cannot even measure this: an instrumented host build counting retain hits,
misses and culled-vs-kept records stayed at `hit=0 miss=0 staged_culled=0 staged_kept=0` across warps
0/2000/6000/8000 at 220 frames — the counters sit on the host-only check path, which the capture modes
do not drive. Any change here would have been validated on device alone, in the one area whose own
comments already show subtle coupling (a kind-3 culled record's material is a placeholder for the
deferred path, `geometry.c:2328-2329`). Zero measured gain against unbounded risk: not attempted.


## Item 4 addendum — the `-mfpu=vfp -mtpcs-leaf-frame` half of the item: premise false, NOT added
The item asked for "explicit `-mfpu=vfp -mtpcs-leaf-frame` flags matching sibling ports". Checked against the
sibling ports on this machine, the premise does not hold, and the two flags are not the same kind of thing.

- **No sibling port passes them.** `Makefile.3ds:60` here is `ARCH := -march=armv6k -mtune=mpcore
  -mfloat-abi=hard -mtp=soft`; `/mnt/nas/Development/forsaken/Makefile.3ds:101` and
  `/mnt/nas/Development/perfect_dark/Makefile.3ds:567` carry that same line (PD with spacing). The only
  3DS makefile on this box with `-mtpcs-leaf-frame` is `music_visualizer/Makefile.3ds:65`, a different
  codebase that also drops `-mtp=soft`. Adding the flags would move this port *away* from the two ports
  whose harness contract this branch is ported from, not towards them.
- **`-mfpu=vfp` is a no-op here.** `-Q --help=target` for the current ARCH line reports `-mfpu= auto`, and
  `auto` already selects VFPv2 on armv6k with hard float. Recompiling `scene.c` with `-mfpu=vfp` added
  produced a **byte-identical object** (`cmp` clean). It documents nothing the toolchain does not already
  do, so it was not added.
- **`-mtpcs-leaf-frame` is not a no-op, and that is the reason to leave it out.** It changes codegen on
  every hot TU measured (instruction counts, `arm-none-eabi-objdump -d`): scene.c 8530 -> 8533,
  geometry.c 4376 -> 4425, romstruc.c 10144 -> 10149, tgfx_common.c 3976 -> 4005. It is an APCS leaf-frame
  hint, while this build has `-mapcs` and `-mtpcs-frame` disabled and compiles with
  `-fomit-frame-pointer`, so the hint asks for a frame layout the build then undoes. A codegen change with
  no measured benefit, no sibling precedent and a pixel-identity cost to re-verify is not a drive-by.

Decision: item 4 ships as the modulo change only. If anyone wants the flags later, they need a device
measurement and a fresh nine-scene golden run, not a flag sweep.
