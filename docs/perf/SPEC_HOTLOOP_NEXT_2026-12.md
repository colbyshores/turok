# Spec / TODO: hot-loop next steps (Old 3DS, Core 0 only)

**Status: item 1 milestones 1-2 DONE 2026-12-15** (census `611c54f`, production `0fc236c`, results in `docs/perf/NODECULL_2026-12.md`) — device A/B pending appliance power. Original: TODO / not started. Written 2026-12-15 on `audit/o3ds-sonnet` at `b417aaa` (the scene-walk
pass tip). This is a ranked work list for the next CPU pass, not a record of work done. Every number
below is quoted from the evidence already on this branch; nothing here has been implemented.

Read this alongside:
- `docs/perf/PROFILE_GAME_2026-12.md` — where the Old 3DS game-thread time actually goes (the measurements).
- `docs/perf/PMU_COUNTERS_2026-12.md` — ARM11 performance counters: the code is branch/dependent-load stall-bound, not cache-bound.
- `docs/perf/NEGATIVE_RESULTS_2026-12.md` — what already lost on device (N1..N15). Do not re-try these shapes.
- `docs/perf/HOTPATH_AUDIT_2026-12.md` — host callgrind ranking and the per-function line refs.
- `docs/perf/SPEC_CPU_BOTTLENECK_PASS2_2026-12.md` — the previous pass's rules (R1-R7) and pass rule; they still apply.
- `docs/perf/OCCLUSION_CENSUS_2026-12.md` — how much drawing is hidden behind geometry (the ceiling for item 1).
- `docs/merge-evidence/scene-walk-2026-12.md` — the just-merged pass (items 1-5) and why the appliance could not resolve it.

## 0. The frame, in one line

Heavy scene (warp 4002, 1x draw distance): the frame is **40.4 ms and CPU-bound** — the game thread is
24.8 ms and the GPU is busy only 16.4 ms, so the GPU waits on the CPU. Inside the game thread, the
animated-instance walk (`pInst`) is 14.2 ms and the static scenery walk (`env`) is 7.7 ms; both are
dominated by the **per-section replay** (`turokSectReplay`, `geometry.c:1579`), which runs ~135 times a
frame at ~43 us each. The single largest structural inefficiency in the data is that **63% of the
staged section records (85 of 135 in 4002) are thrown away as culled only after paying the full
replay** (`PROFILE_GAME` §3 pass 6). That is item 1.

The pass rule from the previous spec still governs everything: a change is kept only if (1) it is exact
(or a named, justified exception), (2) its own work counter drops, and (3) no timing bucket regresses
beyond noise (0.03-0.13 ms). A host profile only ranks; the Old 3DS decides.

---

## 1. TOP PRIORITY — cull section records before paying for their replay

**Target: up to ~2-3 ms of headroom in the heavy scene.** Evidence: 85 of 135 staged records per frame
in 4002 end culled (`PROFILE_GAME` §3, `SPEC_CPU_BOTTLENECK_PASS2` §1). Each culled record still pays
validation, the render/geometry state walk, the matrix copy and the record staging — only the decode and
material build are already spared by the deferred kind-3 slot. Upper bound from the numbers:
85 x (25-40 us) = **2-3.4 ms**, minus whatever the state carry-over costs.

**Two shapes to try, in order:**

1a. **Hierarchical / pre-replay cull.** Reject all the sections of a node, or of a whole actor, with one
parent bounds test *before* any per-section replay runs. This removes a whole loop of work at coarse
granularity — the "skip the work" shape that has won here (#13, #15, #21, #23), not a data-dependent
branch added inside a hot loop. The node-level bound is **not yet located** in the geometry blocks
(open question 5 in the pass-2 spec); finding it is the first task.

1b. **Reorder cheap cull ahead of expensive prep.** If a node bound is not available, at least move the
existing cheap per-section frustum test ahead of the state walk / matrix copy so a culled section stops
before the expensive prep, instead of after it.

**Exactness constraints (these are the hard part, and why this is not a micro-fix):**
- **Culled records carry display-list state forward.** A culled record still applies combine / render /
  geometry mode and prim / env colour to the stream, and the **last record of a batch applies its state**
  even when nothing is drawn. A skipped section's state effects must still be applied, or proven unread.
  This is the same blocker that deferred WP3 (the culled-record diet).
- **Actor `DoDraw` also runs game logic** (animation events, AI wake, head tracking). Only the section
  replays inside `DoDraw` may be skipped — never the whole actor draw.
- **WP5 (occlusion-based skip) already failed on false positives.** The occlusion census shows ~80% of
  actor+static section replays in 4002 are hidden behind geometry (`OCCLUSION_CENSUS`), which is a
  tempting bigger prize, but the prototype on `q/occlskip` had a **broken visibility predicate** (a
  centre ray is not a visibility proof; the region mesh is floor/wall only). A false positive hides
  visible geometry and changes pixels. The hierarchical *bounds* cull in 1a is the exact-safe variant:
  a parent AABB that contains the section bounds gives an image-identical reject without any raycast.
  Do not revive the raycast predicate without a device-verified conservative test.
- **WP1 (interval cull) regressed because it added branches** (N14: heavy scene +1.4 ms at 1x, ~+2 ms at
  2x). Any cull reorder here must not add data-dependent early-exit branches to the per-section loop.

**Own work counter:** staged section records per frame, and `tgfx_native_stage_state` calls; the culled
share (85/135 today) should fall. **Risk: high** (state carry-over, batch-final records). Needs a state
oracle for the carry-over before any device run.

---

## 2. Per-draw matrix work — mostly closed; only the GPU-side option remains

`turok_native_mtx_get_mp` (`tgfx_common.c:790`) recomputes modelview x projection for every staged draw:
~276 calls/frame, ~220 full 4x4 multiplies, ~9% of host instructions (`HOTPATH_AUDIT` finding #3).

**Already measured and closed — do not re-open the obvious designs:**
- A **pure cache keyed on matrix generation** cannot help: `perf/p4-50-mpcache` (evidence
  `docs/merge-evidence/p4-50-mpcache.md`) measured that almost every miss is a draw with a genuinely new
  modelview. The frame-wide upper bound for *any* pure cache is only 1.3% (8491) / 3.2% (4002) of the
  multiplies, and the existing `s_nat_mp_valid` flag already serves the runs of draws under one modelview.
- **Per-camera re-association does not apply**: the camera is already folded into P (P holds view x
  projection together), so there is no camera factor left to hoist.

**The only remaining design** is to move the composition to the PICA: upload the world matrix per draw and
the combined VP once, instead of multiplying MV x P on the CPU. This costs four more `dp4` per vertex,
changes rounding (two float24 transforms instead of one float32 product), and the CPU cull would still
need its own MP — so it needs a golden check *and* a hardware profile showing these 220 multiplies still
matter after the `turok_nmtx_mul` unroll (`719a137`). **Low priority; do not start without a device
profile that says the multiply floor is the bottleneck.**

---

## 3. Light / state capture per staged draw — verify base state first, then trim the residue

In heavy 4002, state + light capture is ~9.2 us of the ~20.5 us staging cost (`PROFILE_GAME` §3 pass 6,
`tCapt`). **Before designing anything, verify what is already in the audit base** — two prior items already
shrank this and both predate the profile tip `a33691b`:
- **CAP-ONCE (item 40, `4e84b52`)**: `turok_native_publish_lights` caches the light coefficients and only
  recomputes them when the modelview or light set changed (`tgfx_common.c:927`).
- **Light side pool (item 2B, `c8c985d`)**: the record carries a light-set *index* into a deduped pool, so
  consecutive records that share a light set reuse one entry instead of copying 8 light rows each
  (`turok_native_light_intern`, `tgfx_common.c:1260`). The staging record is already slimmed 312 -> 164 B.

So the "8 light-row copies per record" is **already avoided for consecutive identical sets** (the common
case). What is left per staged draw is: `turok_native_fill_state` (a ~14-field fog/depth/aspect copy,
`tgfx_common.c:1188`), a cache-hit `publish_lights`, and the intern's `memcmp` of the last pool entry
(8x3 float coeffs + colours + lookat) to decide reuse. **Investigate CAPTURE-LEAN**: can the intern compare
be made cheaper (a generation tag on the published set instead of a full memcmp), and can the state copy
skip fields a culled record never reads? **Risk: medium** — the coefficient-cache timing is load-bearing
(the comments are explicit that skipping a publish changes which draws get fresh coefficients), so any
change needs the CAP-ONCE oracle (`TENV_CAPONCE_CHECK`) plus goldens.

---

## 4. `turok_native_mesh_culled` — only designs that remove branches / dependent loads

~246 calls/frame, ~1.9 ms net (`PMU_COUNTERS` §2). The counters say it is **stall-bound**: 27-39% of
cycles in instruction-fetch stalls, 20-25% in data hazards, almost no cache misses (`PMU_COUNTERS` §3).
So the rule is: **only try designs that remove branches and dependent loads, never add them.**

Closed sub-shapes (do not re-try):
- **Interval cull (N14)**: removed arithmetic but added data-dependent early-exit branches and grew the
  hot function 824 -> 1312 bytes; +1.4 ms on device. Rejected.
- **Branchless float min/max (N15)**: impossible on this CPU. ARM11 is VFPv2 and VFPv2 has no
  `VMIN`/`VMAX` (ARMv8-A only); `__builtin_fminf`/`fmaxf` compile to **libm calls** at `-O2`. Any
  extremum fold is a compare-and-select (same cost as the branches it removes) or a call.
- **Bounds-by-reference**: already done in the scene-walk pass (item 1, `6eb3bcc`) — `tgfx_mesh_bounds`
  now returns `const float *` instead of two 12-byte copies, 246 calls/frame.

The corner loop is near the floor for this CPU. Only pursue this if a design removes branches outright
(e.g. fewer corners via the plane-extreme corner with no added per-corner branch); otherwise leave it.

---

## 5. Smaller safe items — each needs its own counter to drop first

Run the counter/census before building any of these; several are already partly done.

- **Coalesce `CCartCache__ResetAge`** (`cart.c:1363`): ~1432 calls/frame, ~2% host Ir (`HOTPATH_AUDIT` #12).
  Caution: N2 recorded that skipping a relink changes the LRU **order** (eviction takes the tail), which is
  observable — so any coalescing must be a skip-work **identity** on the list, not an order change. The #15
  change already removed three redundant `ResetAge` calls after the metadata triple; check what is left.
- **Avoid memset/memcmp of the 48-byte `turokRetKey`** (`geometry.c:1167`): ~1% host Ir (`HOTPATH_AUDIT` #11).
  Build the key field-by-field without the memset and compare words. Verify the key has no padding that
  matters. Low risk.
- **Reciprocal hoist in `turok_native_calculate_normal_dir`** (`tgfx_common.c:876`): 6 `vdiv` + 1 `vsqrt`
  per light, 287 calls/frame, ~2.3% Ir (`HOTPATH_AUDIT` #10). Hoisting one reciprocal changes rounding —
  **needs-golden-check**.
- **Code-size / I-cache layout / phase-batching**: only after CP15 counter evidence. The host model put ~56%
  of cycles in I-misses, but the on-device counters showed I-cache misses are negligible (1.3-7 per 1000
  cycles) — so the I-cache theory is **not supported on device**. Item 56 stays blocked / low priority.
  Do not do an `-Os` / function-ordering sweep without a device measurement.

---

## 6. Debug / diagnostic cleanup for a tidy build (hygiene, not speed)

Estimated ~0.05-0.15 ms total — do this for a clean release build, not for frame time. Each is a generic
gate-behind-a-flag or compile-out job:
- state-trace check that runs per replay,
- per-section census counters,
- textload per-call counter / frame-call / `%100` census,
- per-instance census tests,
- per-120-frame debug report formatting.

Any remaining diagnostic hooks not in that list are the same generic gate / compile-out work; confirm each
is `!PLATFORM_3DS` or flag-gated in the release build and compile it out.

---

## How to measure

- **Appliance only through `tools/hw_cycle.sh`** (through `tools/hw_guard.sh`, fail-closed). Do not contact
  the console any other way; do not commit the harness overlay.
- **Scenes:** warp **4002** is the heavy-combat proxy; **3996** and **8491** are light. Validate every run
  against its scene signature (4002/f7 ~40.5 ms, nd ~124; 8491/f7 ~22.8 ms, nd ~67; 3996/f7 ~24.6 ms,
  nd ~69) before reading a delta.
- **Determinism:** use dettick (`TUROK_TICK_FPS=0 TUROK_FPS=0`) for golden captures and state hashes — with
  a nonzero tick the interpolation alpha is a wall-clock function and the same command gives a different
  image every run, so a non-dettick "pixel-exact" claim is worthless.
- **Compare content-normalized and paired, never raw wall-clock.** The scripted input is wall-clock driven,
  so each run ends in a different part of the level and the arms traverse different scenery; raw
  `frames/60 s` is dominated by scene density. Use paired frames with identical draws, and a
  content-normalized metric (e.g. `perDraw = mean(game)/mean(ndraws)`), interleaving base/head pairs so
  appliance drift hits both arms equally (`scene-walk-2026-12.md` shows how raw counts misled).
- **Resolution limit:** a single **1 ms** change is about the appliance's resolution. Changes below ~0.1 ms
  are below the noise floor and cannot be confirmed on device at sane cycle counts — decide those on the
  host counter plus goldens, and do not chase them on hardware.
