# Spec: second CPU-bottleneck pass (Old 3DS, Core 0 only)

Status: DRAFT for execution, 2026-12-13. Branch base: `audit/o3ds-sonnet` at `af6e85f` (tip `9c9d9c5` + the `audio_master_gain` commit).
Inputs: `docs/perf/PROFILE_GAME_2026-12.md` (the measurements), `docs/perf/NEGATIVE_RESULTS_2026-12.md` (what already lost),
the Opus design pass of 2026-12-13 (three candidates, summarised and corrected in section 3).

## 0. Scope and hard rules

**Goal.** Cut CPU time on the game thread in the heavy scene (warp 4002, fake input 7, 1x draw distance), where the frame is
40.5 ms and the GPU is busy only 16 ms. Success is measured on the Old 3DS, strictly serial runs, paired against a freshly measured parent of
the exact commit under test. A change is kept only under the pass rule in section 7.

**Core policy (owner, 2026-12-13).**
1. All work stays on Core 0 (the application core). Nothing in this spec moves game work to another core.
2. The audio engine (DSP voice backend, software mixer thread, 50% syscore share) and the operating system must not be disturbed.
3. A second-core pipeline of the replay and frame-end stage (about 15.4 ms) is a documented option for the NEW 3DS ONLY. It is NOT part of
   this spec. It is discussed in section 11 and is built only if the owner decides to after reading that section. On the Old 3DS core 1 has
   effectively no headroom (measured: a lowest-priority worker gets 0.2% of a core at the 30% share, 2.3% at 50%, 8.3% at 80%, and at 80% the OS starves:
   GPU bucket +6.7 ms, p99 +10 ms), so no variant of it may run there.

**Hard-won rules (each cost days; every agent brief repeats them).**
- R1. A host profile (callgrind) only ranks. The Old 3DS decides, in both directions.
- R2. Designs that SKIP work win here (#13, #15, #21, #23, #28, #51). Caches and tables that must RE-VALIDATE cart data lost on the ARM11
  (#04, #16, #24, group-reject #08): exact, cut their own counters, and were slower. A candidate must name which side it is on.
- R3. Added code or data in a hot function can move unrelated buckets 0.2-0.5 ms (layout, I-cache). Keep new cold paths out of line
  (`__attribute__((noinline))`), and run the no-logic padding control if a result is marginal.
- R4. Exactness gates are non-negotiable (section 6). A change that alters pixels or any state a later draw reads is named and justified, never silent.
- R5. Device runs are strictly serial. Verify a background job is alive before waiting on it. Validate every run against its scene signature
  (4002/f7: tot ~40.5 ms, nd ~124; 8491/f7: tot ~22.8, nd ~67; 3996/f7: tot ~24.6, nd ~69; 4002/f0: tot ~30).
- R6. A/A noise is 0.03-0.13 ms. Anything inside that is not a result.
- R7. Never merge `hw-soak`, never commit the harness overlay, never commit `voices.pak`, never use `vault_*` tools.

## 1. Where the time is (the evidence the work is built on)

Old 3DS, 1x, mean ms per frame over 1024 frames (full tables: `PROFILE_GAME_2026-12.md`).

| | 4002 (118 draws) | 3996 | 8491 |
|---|---|---|---|
| frame / game thread / GPU busy | 40.4 / 24.8 / 16.4 | 24.6 / 12.1 / 9.2 | 22.7 / 10.9 / 7.4 |
| `CScene__Draw` (95.6% of game in 4002) | 23.74 | 10.97 | 9.88 |
| animated instances (`pInst`) | 14.2 | 7.7 | 3.4 |
| static scenery walk (`env`) | 7.7 | 2.0 | 2.9 |
| node draw (`DoDraw`) = pose pass 1.06 + compact replay 5.96 | 7.17 | 4.26 | 3.04 |
| section draw (`drawsect`) | 7.57 | 3.14 | n/a |
| section fast replay (`sFast`): 139 per frame | 5.95 (43 us each) | 2.77 (36 us) | n/a |
| of which validation / state walk / staging | 0.90 / 0.59 / 2.85 | 0.28 / 0.26 / 1.39 | n/a |
| staging split: matrix copy / frustum cull / state+light capture | 0.78 / 1.32 / 1.25 | 0.33 / 0.66 / 0.67 | n/a |
| staged records culled per frame (of 135 / 77 replays) | **85 (63%)** | 36 (47%) | n/a |

Every sub-zone figure includes about 3 us of timer cost (two `svcGetSystemTick` reads). Treat sub-zone times as upper bounds; zone ranking is sound.

CP15 evidence already on file: the scenery walk at warp 8491 ran 3.1 M cycles for 0.78 M instructions (`docs/merge-evidence/p4-51-envcull.md`), so it is
fetch/dependency-stall bound (about 75% of its cycles are stalls). Whether the stall is D-cache miss, I-cache miss or pipeline dependency is NOT known.

## 2. Work packages

| WP | Title | Type | Owner agent | Branch / worktree | Gate to start |
|---|---|---|---|---|---|
| WP0 | ARM11 PMU counters (measure first) | instrumentation, harness only | Qwen A | `q/pmu` -> `/tmp/kilo/pmu` | none |
| WP1 | Interval pre-decision for `turok_native_mesh_culled` | exact skip-work | Qwen B | `q/icull` -> `/tmp/kilo/icull` | none (independent of WP0) |
| WP2 | Scenery reject: touch fewer cold lines | exact skip-work | Qwen C | `q/envline` -> `/tmp/kilo/envline` | WP0 result says env is D-cache bound; a host census first (step 2.3) |
| WP3 | Culled-record diet (mp copy / state fill) | exact-pixels, stage-hash change | NOT in this round | - | WP0 says where the culled records come from |
| WP4 | Adversarial verification | review | DeepSeek (litellm deepseek-v4.1-flash, variant high) | read-only | after each WP's host gates |
| WP5 | Orchestration, device A/B, final validation | - | lead (this session) | `audit/o3ds-sonnet` | - |

WP3 is deliberately deferred: the replay already skips decode and material build for culled sections (item 1, kind-3 deferred slots, `geometry.c`
`turokSectReplay`), and the remaining saving (`mp` copy and `st_*` fill of culled records, an estimated 0.4-0.6 ms) is small, changes the stage hash
by design, and is unsafe while a world-retain capture is in flight. WP0 decides whether it is worth reopening.

Worktrees are created with `git worktree add -b q/<name> /tmp/kilo/<name> audit/o3ds-sonnet`, then symlink
`baserom.us.v12.z64 src/PR/cartdata.dat turok.jpg turok.ico` from `/mnt/nas/Development/turok`. Qwen agents may not commit; the lead checks the diff and commits
for them with a labelled message. Exact file ownership below prevents overlap.

## 3. WP0: ARM11 performance counters (read-only measurement)

**Why first.** Candidates WP1 and WP2 are guesses about where the cycles go. A cycle/miss/stall split per region turns them into data, and answers two open
questions: (a) is the scenery walk bound by D-cache misses (then WP2 can pay) or by something else, (b) do the 85 culled records per frame come from terrain or from actors.

**Mechanism (verify before relying).** The ARM11 MPCore performance monitor lives in CP15 c15 and is privileged. User code on the 3DS cannot read it
directly; it needs a kernel-mode hop (the homebrew `svcBackdoor` entered with the SVC-level hack that Luma3DS leaves available, or Luma's own CP15 access).
The previous CP15 measurements in this repo (`p4-51-envcull.md`, `p4-53-colllist.md`) used such a mechanism, but I could not find the code that read it
(`grep` for `svcBackdoor|PMNC|CCNT` finds only unrelated hits in `romstruc.c`). So WP0's FIRST job is a feasibility probe, not the full instrument:

1. Probe: in a harness-only function, enter kernel mode with `svcBackdoor`, write PMNC (CP15 `c15, c12, 0`) to enable counters and reset them, read CCNT
   (`c12, 1`) twice around a known 10,000-iteration loop, and print the delta. If it faults or returns zero, STOP and report; do not guess further.
2. Event numbers: the MPCore events differ from ARM1136. Read them from the ARM11 MPCore TRM, do not assume. Candidates to confirm
   (from the design pass, **unverified**): 0x00 instruction-cache miss, 0x01 instruction-buffer stall, 0x02 data-dependency stall, 0x07 branch mispredict,
   0x08 instructions executed, 0x0B data-cache read miss. There are TWO event counters (PMN0, PMN1) plus CCNT, so each run measures CCNT and two events;
   three passes cover six events.

**Regions to bracket (counters only, no nested `HWI_ZONE`, to avoid the 3 us zone inflation):**
- R-env: the instance-test loop in `CScene__DrawEnvironment` (`scene.c`, the `for (cStatInst...)` loop that tests bounds, view volume and `CScene__IsActive`),
  up to but excluding `CGameStaticInstance__Draw`.
- R-replay: `turokSectReplay` (`geometry.c` ~1579), accumulated separately for pretest-culled and visible outcomes and by `g_tgfx_stage_owner` (world/actor/simple).
- R-cull: `turok_native_mesh_culled` alone (`tgfx_common.c`).

**Deliverables.** `/tmp/kilo/pmu` diff (harness overlay only; must not touch `port/src` product behaviour when the knob is off), a table per scene
(4002/f7, 3996/f7, 8491/f7): cycles, instructions, D-miss, I-miss, stalls per frame and per call for each region, plus the terrain/actor split of the culled replays
(use `g_tgfx_stage_owner`; if it does not distinguish them, count by the `CGameStaticInstance` versus `CGameObjectInstance` caller). State uncertainty explicitly.

**Acceptance.** The cycle counter is validated against `svcGetSystemTick` over the same region (agree within 5% after converting 268.11 MHz); a counter that
disagrees is reported as untrusted, not smoothed over. The instrumented build must not change the frame by more than 0.3 ms versus uninstrumented.

**Owner files (Qwen A):** new `port/src/hw_pmu.c`, `port/include/hw_pmu.h`, harness overlay hooks. May touch `scene.c`/`geometry.c`/`tgfx_common.c` ONLY to add
bracketing macros that compile to nothing unless `TUROK_HW_PMU` is defined. Must not be committed to `audit/o3ds-sonnet` (scratch tree only).

## 4. WP1: interval pre-decision for the frustum cull

**Where.** `port/src/tgfx_common.c`, `turok_native_mesh_culled` (the 8-corner loop, `SCULL_*` planes, `ex`/`ey` margins, guard band `TGFX_NEAR_GB`, near-state test).
Callers: `turok_native_stage_impl` (stage-time test) and `tgfx_native_pretest_culled` (hoisted test in `turokSectReplay`/`DrawSectionSlow`).

**Cost today.** 8 corners x ~35 float compares and 4 multiplies each, early exit when no plane survives. Measured 9.8 us per call in 4002 including ~3 us timer, i.e.
about 6.8 us real, x 135 calls = 0.9 ms per frame. 85 of the 135 calls end culled (63%).

**Design (the #51 pattern in clip space).** Each tested plane is a linear function of the corner position, so over the box its range is `[f(c) - r, f(c) + r]` with
`c` the box centre and `r = sum_i |coef_i| * half_extent_i`. Compute that interval once per plane.
- If the interval proves every corner outside one plane (`f_max + E < 0` for the plane's sign convention), the result is **culled**, matching the loop's
  "all eight corners outside the same plane" rule.
- If the interval proves, for every live plane, that at least one corner is inside (`f_min - E >= 0` side), the result is **not culled**.
- Otherwise run the existing loop UNCHANGED (the fallback is the oracle).
- `E` is a rounding bound derived from the magnitude sum `S` the code already computes for `ex`/`ey`: `E = k * 2^-22 * S` with `k` chosen conservatively (start at 8) and
  justified in a comment. The decision must be sound for IEEE single-precision round-to-nearest evaluation of the ORIGINAL expressions, term for term.
- The plane mask (stereo shear drops the X planes; `g_turok_warp_zoom < 1` drops all four side planes; the `arat/ao/asc/afb` aspect rule), the `g_cfg_sectcull == 2 && nv <= 24` rule, the
  `nv <= 0` rule, and the final `planes == SCULL_NEAR` -> `tgfx_mesh_near_state` rule are reproduced EXACTLY as they are now.
- NaN, infinite or inverted boxes (the p4-51 doc records a known inverted box at warp 8491) go to the fallback.

**Own work counter.** Corner evaluations per frame: 85 culled x 8 + 50 visible x (corners until a plane survives) today; after: about 1-2 interval evaluations per
call and a fallback fraction that must be near zero (p4-51 saw 0 per frame). Report fallbacks per frame; if more than 2% of calls fall back, the design is not paying.

**Exactness oracle.** `TUROK_ICULL_VERIFY` (host and ARM-harness): on every call compute both the new decision and the old loop, count `agree`, `disagree`,
`fallback`, and abort on any disagree. Self-test the oracle: a deliberately broken bound (`k = 0`, or a flipped inequality) MUST trip it on a synthetic boundary suite;
an oracle that never fails proves nothing. The suite places boxes within 1 ulp of each of the five planes, with each plane enabled and disabled by the mask rules, plus NaN, inf and inverted boxes.
Run the dual-run on x87-free SSE2 (`-msse2 -mfpmath=sse`, no `-ffast-math`, `-ffp-contract=off`) because the ARM11 VFP has no fused multiply-add, then on all warps 0, 8491, 4002, 3996, 6000, 8997 and the attract demo, at draw distance 1 and 2.

**Pass.** All of section 6, plus the own counter above, plus the device rule in section 7. Expected saving 0.3-0.5 ms (confidence medium; Opus noted the data cannot say how much of the
6.8 us is the cold mesh-bounds line instead of arithmetic: if WP0 shows the call is miss-bound, the saving shrinks).

**Owner files (Qwen B):** `port/src/tgfx_common.c` (only `turok_native_mesh_culled` and a new `static` helper), `tools/` for a new `test_icull.py` or C test.
Do not touch `geometry.c`, `scene.c`, or the stage hash code.

## 5. WP2: scenery reject touches fewer cold lines

**Where.** `src/PR/tengine/scene.c`, `CScene__DrawEnvironment`, the instance loop (about lines 4783-4830 in `audit/o3ds-sonnet`).
Order today: `CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &pInstance->m_Bounds)` (rect, 4 compares) -> `CViewVolume__IsOverlappingBounds(&view_volume, &m_Bounds)` ->
`CScene__IsActive(pThis, pInstance)` (reads `ih.m_bActiveFlags`, byte at offset 1) -> transparency test (`m_dwFlags`).

**Facts established while writing this spec.**
- `ASSERT` compiles to nothing in the 3DS build (`-DSHIP_IT`, `Makefile.3ds:71`; `defs.h` empties `ASSERT` under `SHIP_IT`), so the `ASSERT(pInstance->ih.m_Type == I_STATIC)` in the loop is free and
  touches no memory on device.
- `CGameStaticInstance` is about 152 bytes: header `ih` (type, active flags, pos, region, EA pointers), cache-entry pointers, `Mtx m_mOrientation`, `CGeometry m_Geometry`,
  then `CROMBounds m_Bounds` at about offset 120-143, `m_dwFlags` at about 144, `m_tgfxRetain`. Offsets must be measured, not trusted: WP2 step 2.1 prints them.
- With a 152-byte stride and 32-byte lines, the 24-byte bounds block alone spans 1 line half the time and 2 lines the other half (model: 1.5 lines on average) before any other field is touched.
  The active flag (offset 1) is on a DIFFERENT line from the bounds, so a reject that reads bounds then flags touches 2-3 distinct lines. That is the origin of the "3 of 5 lines" figure.

**Design.** In ORDER of rejection power, not source order, with every predicate before the decisive one proven free of side effects:
1. Step 2.1 (host, free): print `offsetof` for every field of `CGameStaticInstance` on the 3DS ABI (compile for ARM, `-fdump-` or a `_Static_assert` table) and the cache-line spans of
   `m_Bounds` and `ih.m_bActiveFlags` for strides 152 and each alignment (`mod 32`).
2. Step 2.3 (host census, one run per warp): per tested static, count which predicate rejects it first (rect, view volume, inactive), and the fraction of statics whose
   bounds read alone decides the outcome. Use the existing `TUROK_FARSTATS` hooks as a model. Census decides the order.
3. Candidate A: read `m_Bounds` once into a local copy (24 bytes, one burst) and run the rect test from registers/stack, so the view-volume test, if reached, reuses the same lines. Candidate B: if the census shows
   the active flag rejects a meaningful share, read it FIRST (offset 1, same line as `m_Type`, `m_nObjType`, `m_vPos`) and skip the bounds read for inactive statics.
   Candidate C: a one-instance-ahead prefetch (`pld [r, #152]`) if WP0 shows D-cache misses dominate. **Unverified** whether `PLD` does anything on the ARM11 MPCore (it may be a no-op); WP0's counters answer it by A/B.
4. No new table, no side array, no per-section record: that is the re-validation pattern that lost in #08 and #24.

**Exactness.** The decision is a pure function of fields that nothing writes inside the loop; reordering AND-terms of pure predicates cannot change the result. Prove it: host assert mode evaluates the original order and
the new order on every static every frame and aborts on any difference; self-test by swapping a predicate for a wrong one. Then stage-hash identity (`tools/stagehash_ab` equivalent, 4 warps, draw distance 1 and 2), 16 goldens, dettick DIV 2/3.
`CScene__IsActive` is a macro over `pThis->m_bPlayerActiveFlags`, which is written only by `CScene__SetUpActiveFlags` (called before the loop); confirm by grep that nothing in the loop writes it.

**Own work counter.** Distinct 32-byte lines touched per tested static (host model: instrument with a counting wrapper that records `addr >> 5` of every field read, deduplicated per static); target 3 -> at most 2.
Device-side check: WP0's R-env D-cache-miss count per frame must fall by the predicted amount.

**Expected saving.** Range 0 to 2 ms, confidence low (the data cannot yet split D-miss from I-miss from dependency stalls; WP0 decides). **WP2 does not start coding until step 2.1 and 2.3 are done and WP0's R-env counters are in.**

**Owner files (Qwen C):** `src/PR/tengine/scene.c` (only the instance test loop of `CScene__DrawEnvironment`, near pass; the far-band loop at about 4974 is a separate decision), `tools/` for the census and oracle.
Do not touch `romstruc.h` struct layout (the struct comes from the cart format; reordering fields of a cart-derived struct is forbidden).

## 6. Exactness and host gates (every candidate, before any device run)

All commands from the candidate's worktree; the parent host binary is `/tmp/kilo/out_aud2/turok` (tip `a33691b` build). Build the candidate with
`TUROK_OUT=/tmp/kilo/out_<name> GFX=egl tools/build_port.sh` (never plain `make`).

1. `tools/dettick_ab.sh` with `WARPS='0 8491 4002 6000'`, `DIV=2` and `DIV=3`, `PRESENTS=600`, `CAPTURE=<PRESENTS-DIV+1>` against the parent: identical state hashes.
2. `tools/golden_capture.sh --bin <candidate> --out <dir>`; `cmp` all 16 PNGs against `/tmp/kilo/audit_artifacts/gold_base`: 16/16 identical.
3. Stage-hash identity (the GBI-free canonical stage hash) at draw distance 1 and 2 on the four warps; a deliberate, named exception only for WP3 (not in this round).
4. The test scripts: `test_config_finite.sh`, `test_diagperf.sh`, `test_scene_caps.py`, `test_retire_alloc.py`, `check_hwi_sites.sh`, `test_realstep.sh`, `test_resid.sh`, `collscan_oracle_run.sh <bin>`, `anim_sampler_verify.sh` (VERIFY build).
5. Split-policy tick-hash gate: `TUROK_FAR_SPLIT=1`, configs `dd2.cfg` versus `dd1.cfg`, `TUROK_TICK_DIV=2 TUROK_STATEHASH=1`, warps 0/8491/4002/6000, inputs 7/12: 0 differing lines.
6. ARM release build: `PATH=/opt/devkitpro/tools/bin:/opt/devkitpro/devkitARM/bin:$PATH make -f Makefile.3ds BUILD=build_3ds_<name> -j8`, then `tools/check_unaligned_stores.sh build_3ds_<name>`.
7. The candidate's own oracle (WP1: `TUROK_ICULL_VERIFY`; WP2: the predicate-order assert mode), with its self-test shown to FAIL when sabotaged.

## 7. Device A/B and the pass rule

**Method.** A fresh parent label per candidate, measured on the same day with the identical harness:
`bash /tmp/kilo/ab/cand_matrix.sh <name>_base <parent-ref>` then `bash /tmp/kilo/ab/cand_matrix.sh <name> <candidate-ref>`; each runs 4 scenes at 1x and 2x
(labels `<name>_{1x,2x}_{8491_f7,4002_f7,3996_f7,4002_f0}`), serially, launched with `background_process`, then verified alive (`pgrep -fa 'hw_cycle|cand_matrix|arm.sh'`, excluding unrelated GUI processes) before waiting.
Pair frames with `python3 /tmp/turok_handoff/scripts/hw_pair.py /tmp/turok_hw_<base>/logs /tmp/turok_hw_<cand>/logs` and read distributions with `python3 /tmp/kilo/ab/ringstat.py`.
Validate each run's scene signature (R5) before reading any delta; a run that fails the signature is discarded and rerun.

**Pass rule (owner, unchanged).** (1) Exact behaviour, or a specific named correctness exception. (2) The item's OWN work counter drops. (3) No timing bucket regresses beyond noise (0.03-0.13 ms).
A flat frame time is acceptable if the work counter drops. For a performance item to be KEPT the paired `game` (or the bucket the item targets) must improve by at least 0.1 ms in at least the heavy scene, with
no bucket worse than noise; otherwise it is reverted, the history kept, and the result logged in `docs/perf/NEGATIVE_RESULTS_2026-12.md` with the numbers. A marginal result gets the no-logic padding control (R3) before the decision.

## 8. Adversarial verification (WP4)

After a candidate passes its host gates, a DeepSeek reviewer (litellm `deepseek-v4.1-flash`, variant `high`, read-only, small code windows, no repo-wide reads) is asked for COUNTEREXAMPLES, not approval:
the inputs, plane masks, FP edge cases (denormals, negative zero, huge `mp`), state-sharing assumptions and layout/code-size effects that could make the change inexact or slower. The lead verifies every finding in the code itself
before acting on it and records which findings were real. The reviewer never edits.

## 9. Orchestration and failure handling

- The lead creates worktrees, briefs agents with the sections of this spec that apply (R1-R7, the owner-file list, the exact oracle, the stop conditions), reads every diff, and commits for the agents.
- Agent stop conditions: WP0 stops if the PMU probe faults or the counter disagrees with `svcGetSystemTick` by more than 5%; WP1 stops if the fallback fraction exceeds 2% or the oracle ever disagrees;
  WP2 does not code until the census and WP0 counters exist.
- Background jobs: every device job is started with `background_process`, then verified alive; a watchdog cron (every 4-5 minutes) restarts a dead job and carries the analysis chain; a single wakeup is never the only safety net.
- Never run two device jobs at once; never run an agent that touches the device while a matrix is running. Only the lead touches the device.
- If a candidate is reverted, the commits and the revert stay in history and the negative result is documented the same day.

## 10. Deliverables

1. `docs/perf/PMU_COUNTERS_2026-12.md`: the WP0 tables and the terrain/actor split, with limits.
2. For each kept candidate: the commits on `audit/o3ds-sonnet`, the paired device tables (1x and 2x, four scenes), the own-counter evidence, the oracle output and its sabotage self-test.
3. For each rejected candidate: a `NEGATIVE_RESULTS_2026-12.md` entry with the numbers.
4. This spec updated with the outcomes; the vault note gets an addendum; the branch is pushed to `colbyshores/turok`.

## 11. Second-core option (for the owner to decide; NOT built under this spec)

**Idea.** Pipeline the replay thread (11.9 ms) and `C3D_FrameEnd` (3.5 ms) so that frame N replays while core 0 builds frame N+1.
Design-pass inference, **unverified**: 24.8 + 11.9 + 3.5 = 40.2 ms ~ the 40.5 ms frame, so these appear to run back to back on core 0 today.

**Target hardware: New 3DS only (core 2).** Never core 1 (audio engine, no headroom on the Old 3DS) and never the system core.
- Old 3DS effect: none. It must be compiled in but disabled at runtime on the Old 3DS (or not built there), with zero extra cost.
- New 3DS expected gain: up to about 15 ms of an Old-3DS-measured frame; the New 3DS runs at 804 MHz with L2, so the real gain is smaller and **cannot be measured with the equipment here**. The owner would validate by hand.
- Cost: double-buffer the staged records, dynamic vertex pool and light pool; fence texture eviction and `tgfx_owner_flush` at end of frame; one frame of added latency; a new class of race bugs; a second code path to maintain.
- Audio and OS: untouched if the worker runs on core 2 and never on core 1 or 3. Must be proven by running the audio soak on the New 3DS.
- Benefit to the owner's goal: it is the only change in this document that could push the fog distance further on the New 3DS, because it removes the replay stage from core 0's critical path.
- Decision: owner. This spec does not authorise building it. If the owner wants it, it becomes WP6 with its own spec, its own worktree and its own New 3DS test plan.

## 12. Open questions (unanswered by the data today)

1. Is the scenery walk bound by D-cache misses, I-cache misses or dependency stalls? (WP0)
2. Do the 63% culled section records come from terrain (statics) or from actors? (WP0, by caller)
3. Does `PLD` do anything on the ARM11 MPCore? (WP0 A/B)
4. How much of the 6.8 us `turok_native_mesh_culled` call is arithmetic and how much is the cold mesh-bounds line? (WP0 R-cull counters)
5. What is the real node-level bound available to cull actors before replaying their sections (the hierarchical cull of WP3)? Not located in the geometry blocks yet.

## 13. Outcomes (appended as work packages close)

### WP2, closed 2026-12-13: NO CHANGE SUPPORTED (Qwen census, lead-verified)
- Correction to section 5: `CGameStaticInstance` is **144** bytes on the ARM ABI (not 152); `m_Bounds` at offset 112 (24 bytes), `ih.m_bActiveFlags` at 1,
  `m_dwFlags` at 136. A rejected static reads the bounds only: **1.5** distinct 32-byte lines on average, 2.5-3.0 only when it reaches the flag read. The "3 of 5 lines" figure was wrong.
- Census (600 frames, f7, draw distance 1; host layout equals ARM layout): statics tested per frame 105.6 / 80.0 / 54.0 / 87.0 at warps 8491 / 4002 / 3996 / 0; rect-rejected 55.3 / 37.6 / 36.7 / 45.1;
  volume-rejected 16.3 / 21.4 / 7.2 / 16.6; inactive-rejected 0 / 10.3 / 0 / 0; survivors 34.0 / 10.7 / 10.0 / 25.3. Lines per tested static today 1.60-1.68.
- Order B (active flag first) rejects 57.5% of statics without touching the bounds line at 4002 but 0% at the other three warps, and costs +20..+27% lines per frame there. Order A (single 24-byte read) saves zero lines by construction.
- Upper bound: even removing ALL near-pass reject traffic at 4002 (131.9 lines per frame) is 0.010-0.074 ms for a 20-150 cycle miss penalty (unverified penalty). Below the 0.1 ms pass bar and below A/A noise. **Not built.**
- The ARM object of `CScene__DrawEnvironment` is byte-identical with the host-only census compiled out.
- What it does show: the scenery zone (`env`) is not mostly the reject loop. In 4002 about 4.1 ms of its time is the section draws of static scenery (`drawp` minus the actor part `dwPart`; instrumented pass, upper bound), i.e. the same
  per-section replay cost that actors pay. The common cost is the section replay, which makes WP0's terrain-versus-actor split of the culled records the key open question.

### WP0, closed 2026-12-13: counters work; the workload is branchy and stall-bound, not cache-bound
Full tables and caveats: `docs/perf/PMU_COUNTERS_2026-12.md`. Calibration ratio 0.995 (CCNT against the system timer). The code runs at 3.5-5 cycles per instruction; instruction-cache misses are negligible; data-read misses are 2-3 per
1,000 cycles; 27-39% of cycles in the replay and cull are instruction-fetch stalls and 20-25% data-hazard stalls. `turok_native_mesh_culled` is called 246 times a frame at about 2,100 real cycles (about 1.9 ms), more than the 135 staged
calls assumed earlier, which raises the ceiling for WP1. The terrain-versus-actor split of the culled records is NOT answered (the bracket classed only deferred placeholders as culled). Correction to section 3 above: the counter route is
`svcControlPerformanceCounter` (vault `50-tooling/3ds-arm11-cp15-performance-counters.md`), not `svcBackdoor`.

### WP1, closed 2026-12-13: REJECTED on device (see `NEGATIVE_RESULTS_2026-12.md` N14)
Exact on the host, adversarially reviewed (one real overflow bug found and fixed), but the paired device runs were worse in all 8 pairs: heavy scene +1.4 ms (1x) and about +2 ms (2x). The counters had said the code is branch- and dependent-load-bound; the candidate added data-dependent branches and grew the hot function from 824 to 1,312 bytes. Commit 8d7ae3e stays on `q/icull`, not merged. Rule for the next candidate: it must reduce branches and dependent loads, not only instructions.

## 14. WP5: skip the staging of occluded static scenery on a retain-replay hit (design by Opus 2026-12-13, lead-verified; DEFAULT OFF behind a dev cfg key)

**Why.** The occlusion census (`OCCLUSION_CENSUS_2026-12.md`) found 82-98% of the section draws of static scenery that passes the view-volume test are hidden behind level geometry in the enclosed scenes (4002, 8491, 3996, 7999). A retain-replay hit stages every section of the instance (about 20 us each on the device).
Unlike N14 this removes work (a whole loop, 20 us x nsect per hidden instance) instead of adding data-dependent branches inside a hot loop; the added branches are one test per hit, outside the section loop.

**The change (Opus verdict GO-WITH-CHANGES; I verified the light-cache logic in `tgfx_common.c:750-770,925-1005`).**
1. In `CGeometry__RetainReplay` (`geometry.c` ~1201), AFTER all hit validation passes (so no test is spent on a miss), compute `occl = (s->nsect >= 2) && occl_test(pThis)` when the dev key `occlstatic` is non-zero (default 0).
2. If `occl`: keep steps (1)-(4) of the hit path exactly (ResetAge of every cache entry, the pThis pointer assignments, the `TUROK_MATRIX` MODELVIEW|LOAD and `tgfx_load_n64mtx`, `g_tgfx_stage_owner = 0`), then REPLACE the section staging loop with ONE call to `turok_native_publish_lights()` placed AFTER `tgfx_load_n64mtx`.
   Reason: the matrix load dirties the light cache (`s_nat_mtx_dirty = 1`, `s_nat_pub_valid = 0`); the first staged section recomputes the coefficients from that modelview; a later POP or PROJECTION does not dirty it, so skipping the first stage would make the next draw compute lights from a different stack top. One publish leaves exactly the end state the loop left (sections 2..n hit the valid cache).
3. Keep step (6) exactly (render/combine mode, `s_native_staged_rm`, the render- and geometry-mode walks, prim/env, `CTextureLoader__InvalidateTextureCache`, and `s->last_frame`: without `last_frame` the slot goes idle and is reclaimed).
4. NEVER skip on the miss path (it does cart requests, decompression and texture work), when `s_ret_mode == 1` (`TUROK_RETAIN_CHECK`), when `fx_mode != FXMODE_NONE`, or while a world-retain capture is in flight.
5. The occlusion test is the real exactness risk, not the state handling. Start with the cheapest sound variant: ONE ray from the eye to the instance centre, on a throwaway copy of the player's `CAnimInstanceHdr` with a private `CCollisionInfo2` (never the shared `ci_raycast`, never the real player: a real write changes the tick hash), terrain/region geometry only. Eye position and eye region set ONCE per frame in `CScene__DrawEnvironment`. A cheaper region-graph walk (the one `sun.c` uses) and per-grid tests are follow-ups, not part of the first build. The 9-ray conservative variant costs about as much as it saves and is excluded.

**Exactness claims and what would make them fail.** The staged-record list gets shorter (later records get lower indices; replay is by list order, nothing reads an absolute index across instances), so the per-frame STAGEHASH changes BY DESIGN for skipped instances: compare it only with skipped ranges filtered out. Rendered pixels must NOT change: 16 goldens, dettick DIV 2/3 tick hashes, and on/off frame captures on warps 4002, 8491, 3996 and 7999 must be identical. A false-positive occlusion verdict (a visible instance judged hidden) is the main way it can fail; a false negative only loses savings.
Oracle (host): `TUROK_OCCL_CHECK=1`: for each occluded hit snapshot the light-cache state after step (4), run the single publish and snapshot it (A), restore, run the full staging loop and snapshot it (B), and abort if A and B differ in `s_nat_mtx_dirty`, `s_nat_pub_valid`, `s_nat_lit_coeff`, the lookat coefficients, or any `pub_*` field, or if the five render trackers differ. Also record each skipped record range `[n0, n1)` and report if one ends a batch (the open question: a culled record that ends a gfx task still applies its fog/depth/aspect setters, so skipping a batch-final record would leave the previous record's state as the leftover; the code cannot say whether a world static ever ends a batch, so a tripwire counts it).
The oracle must be shown to FAIL: sabotage by removing the publish (A must differ from B) and by calling it BEFORE `tgfx_load_n64mtx`.

**Own work counter:** staged section records per frame (and `tgfx_native_stage_state` calls), expected to fall by the occluded-static share (about 82-98% of the static sections in enclosed scenes; 0 in open scenes). Device pass rule as in section 7.

**What the implementing agents most likely get wrong (Opus):** (1) leaving out the compensating publish, calling it before `TUROK_MATRIX`, or dropping step (6) / `last_frame`; (2) skipping on the miss path or wrapping the whole `CGameStaticInstance__Draw` (loses `ResetAge`, the cart and texture side effects, the `tgfx_tex_alive` stamps and slot capture) or casting the ray before validation; (3) calling it exact from the 16 goldens and a single centre ray, caching the verdict per region (the eye moves inside a region), or reusing the player's real collision info.

