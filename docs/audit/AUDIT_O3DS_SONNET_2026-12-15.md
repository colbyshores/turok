# Independent commit audit: `audit/o3ds-sonnet` (2026-12-15)

- **Scope:** `master...audit/o3ds-sonnet` at `fb52145`: 89 commits, 59 files, +5,417 / -210.
- **Method:** full read of the engine and port diffs, then each "this is an exact identity" claim was
  checked against the live source. A PC release build was made from scratch
  (`tools/build_port.sh`, 0 warnings). `scene.c` was compiled with the exact shipping 3DS flags and
  compared against master's object. The branch fixture tests were run. No hardware was contacted
  (`tools/hw_guard.sh` forbids it for agents) and `hw_cycle.sh` was only read.
- **Reverted items** (#04, #08, #16, #24, #27, ndsp master gain) are absent from the net diff, so what
  remains was reviewed.

## 1. Executive summary

No CRITICAL or HIGH defects, no memory-safety bugs and no data races were found. Every skip-work
"identity" claim that could be checked against source held up. The weaknesses are one process problem
(the harness commit), one measured code-size cost (host diagnostics compiled into the 3DS hot path),
one incomplete fix, two documentation errors, and a device result showing no gain at the 1x Old 3DS
configuration.

**Verdict: APPROVED WITH WARNINGS.**

## 2. Findings

### F1 - MEDIUM - Harness code on a non-`hw-soak` branch; `tools/check_hwi_sites.sh` fails
- **Where:** commit `317400b`. Raw `TUROK_HW_HARNESS` at `port/src/config.c:677`,
  `turok_gfx.c:132`, `turok_main.c:296,313`, `sys_3ds.c:288,333,372,409,418`; all of
  `port/src/hw_harness.c`, `tools/hw_cycle.sh`, `tools/hw_guard.sh`, and the `hw-3dsx` target.
- **Problem:** CLAUDE.md section 9b says harness files are never copied into `master`. The repo's own
  gate allows `TUROK_HW_HARNESS` only in `turok_hwinstr.h`. Counts outside the header, master vs this
  branch: raw uses 1 -> 16, hook names (`plat3dsHw*`, `plat3dsTick`) 0 -> 22. The gate exits 1. Master
  already has one raw use (`config.c:585`), so master's gate is red too; this branch widens it.
- **Mitigation:** the code is correctly gated and `release` hard-errors on `TUROK_HW_HARNESS` and
  `TUROK_AUTOQUIT`, so the shipped binary is not at risk. The risk is the layout rule and the red gate.
- **Fix:** move `317400b` and its dependents onto `hw-soak`, or make an explicit owner decision to
  accept it. Do not raise the gate's ceiling.
- **Also:** `port/src/input.c:139` is the one ungated behaviour change in that commit (it re-reads
  `g_cfg_fakeinput` every poll). Trivial cost, but not harness-only.

### F2 - LOW (measured) - Host-only diagnostics compiled into the Old 3DS build and inlined into hot functions
`scene.c`, 3DS flags, `-O2`, master -> branch:

| Item | Master | Branch |
|---|---|---|
| `.text` | 25.6 KB | 38.0 KB |
| BSS | 6.9 KB | 35.3 KB |
| `CScene__DrawInstances` | 424 B | 964 B |
| `CScene__Draw` | 1,552 B | 3,956 B |
| `CScene__BuildInstanceCollisionList` | 1,280 B | 3,960 B |
| `CScene__DrawEnvironment` | 1,264 B | 3,024 B |
| `.f64` VFP instructions | 8 | 36 |

- About 20 KB of the BSS is oracle/verify buffers that can never be used on 3DS (no `getenv`).
- `IS_CENSUS` (`scene.c:3412`) puts about 8 global load-and-branch sites inside the
  `CScene__DrawInstances` loop. The branch's own PMU note puts 27-39% of cycles in instruction-fetch
  stalls, and the author hoisted a test in that same loop to save 32 bytes of text.
- Other censuses are excluded from 3DS (`#if !defined(PLATFORM_3DS)` on retscan, gridview, resetage and
  the oplist census); the `scene.c` ones are not.
- R4 (no `double` in the 3DS build): all 28 new `.f64` instructions are in `instscan_census_atexit`
  (`scene.c:3379`), which cannot run on the device.
- **Fix:** gate the census/oracle blocks out of 3DS and keep only the counters read on device.

### F3 - LOW - "Frozen" is tested inconsistently across the animation-freeze guards
- `CGameObjectInstance__Advance` freezes on `m_bPause || m_bTraining` (`romstruc.c:3825`). The swoosh
  guards (`fx.c:615,745`) and the interpolation guard (`romstruc.c:9339`) use both flags. The #17 event
  guards in `AnimEventDue` (`romstruc.c:4699`) and `SendAnimEvents` (`romstruc.c:4731`) test only
  `m_bPause`.
- **Scenario:** during the training overlay actors are frozen but logic ticks continue with a positive
  `frame_increment`, so the window `[frame, frame+inc)` keeps matching the same event and it re-fires
  every tick: the bug the pause guard was added to stop.
- Incomplete fix of a base bug, not a regression; training mode only. The simple-instance Advance
  (`romstruc.c:1593`) is pause-only, so the morph guard at `romstruc.c:1769` is correct.
- **Fix:** use `m_bPause || m_bTraining` in both event guards.

### F4 - LOW - Stale comment contradicts the code in `CScene__DrawSky`
`scene.c:5208` says the sky is built from the VISUAL corners and clipped to the VISUAL far plane. The
code at `scene.c:5395` always uses the gameplay corners and `view_volume`, and the later comment says
exactly that. **Fix:** replace the first comment.

### F5 - LOW - A device result is misreported in the evidence doc
`docs/perf/NEGATIVE_RESULTS_2026-12.md:199` says frames over 33.3 ms are "+3..+16%" at 1x. Its own
numbers (196->227, 779->819, 256->309, 361->421) are +5.1%, +15.8%, +16.6%, +20.7%. **Fix:** correct the
range.

### Informational
- The New 3DS 2x draw-distance ceiling is unmeasured (the code comment in `turok_drawdist_max` admits it).
- PC runs the coupled far-clip policy by default and the 3DS always runs the split policy; the split
  path is host-testable only with `TUROK_FAR_SPLIT=1`, which weakens "PC is ground truth".
- `CScene__GetGridSections` now does a runtime `0x7fffffff / nXs` (`__aeabi_idiv`, 2 calls, about 1.5
  per present). Negligible; comparing against a constant would avoid it.

## 3. Cross-commit integration

No defect found in the interactions between the skip-work changes.
- **Shared scratch buffer.** #02 (collision-list snapshot), #09 (uncapped grid query), #13 (collision
  candidate table), #21 (grid-view cache) and the #01 band all share the single-instance result buffer
  of `CScene__GetGridSections`. Every consumer finishes with a result before the next query, so the
  `realloc` in `CScene__GridQueryReserve` cannot invalidate a live result.
- **#15** skips three `ResetAge` calls; no other cart request sits between the three requests and the
  skipped calls, so the skip is an identity. The **#28** particle memo is cleared at the top of the only
  caller's draw (`particle.c:1973`) and cannot leak across frames.
- **#23** skips the 256-slot scan only after a scan found no candidate. `RetainBegin` zeroes the slot
  and `RetainEnd` re-owns it on every path except `vol:`, which resets the flag. No other writer clears
  `owner`.
- **#13** depends on static `m_pEA` and `HASEVENTS` being write-once; grepping the setters confirms it.
  A later clear is harmless because the flags are re-tested per slot.
- **#06** sets `s_alpha_scene++` before the tick gate updates in the same function, so the first
  consumer after the swap sees fresh state.
- **Far-clip ordering.** `CCamera__Update` (`tengine.c:5479`) runs before `UpdateVisualFarClip`
  (`tengine.c:5569`), so the visual far lags by one tick. The projection and the visual frustum use the
  same lagged value, so they stay consistent.
- The one real inconsistency is F3.

## 4. Performance assessment

From the branch's own final device table (Old 3DS, 1000 paired frames per scene):
- **1x (the only setting Old 3DS allows):** CPU +0.39 to +0.65 ms, GPU bucket +0.5 to +1.2 ms, frames
  over 33.3 ms up 5% to 21%. The author attributes this to the deliberate audio core-share change
  (30% -> 50%); without it the branch is neutral at 1x.
- **2x (New 3DS only):** one clear win, warp 8491, CPU -1.06 ms, p99 66 -> 51 ms.
- About 25 skip-work optimizations plus 12 KB of extra code and 28 KB of BSS in `scene.c` produced no
  measurable benefit at the Old 3DS target. Keeping them is the owner's call, but the evidence does not
  currently justify the added correctness surface.
- Credible cost: the extra instruction footprint from F2, on a CPU already stalled on instruction fetch.
- The #02 snapshot record adds work to every logic tick and pays off only on render-only presents,
  which an Old 3DS at 30/30 may never have.

## 5. Areas reviewed without findings

- `geometry.c`: retained-replay scan skip (#23), `DrawPart` divide removal.
- `particle.c` memo; `textload.c` `LoadTexture` early-out (matches the original decision exactly);
  `unicol.c` clear-before-guard.
- Collision candidate table, grid-view cache, `CScene__DrawEnvironment` scratch growth including the
  `CScene__EnvScratchReserve` failure paths and the scenery band's exactly-once admission test.
- #10 transparent-list overflow (draws immediately, never twice).
- `CastYeThyRay` B4 guard polarity (returns `!collisions`, so FALSE means not visible).
- `romstruc.c` compact op list (#05), animation sampler (#03) and per-state step interpolation (#07):
  no defect found; the verifiers were not run.
- `tgfx_c3d.c` retire-reserve invariant (#29), `tgfx_mesh_bounds` by reference, config finite-value
  validation, voice default change, `Makefile.3ds` release guards. `hw_harness.c` was skimmed; its
  buffers are bounded.

## 6. Final verdict

**APPROVED WITH WARNINGS.** No actionable CRITICAL, HIGH or MEDIUM correctness or safety defect. The one
MEDIUM (F1) is a branch-hygiene and policy issue; F2 to F5 are LOW.

Before merging to master: split the harness commit onto `hw-soak` (F1), gate the host-only census and
oracle code out of the 3DS build and re-measure (F2), make the training-mode guards consistent (F3), fix
the stale sky comment (F4) and the misreported range (F5).

## 7. Resolution (same day, branch `audit/o3ds-sonnet-review`)

| Finding | Status | Commit |
|---|---|---|
| F1 harness commit on a non-`hw-soak` branch | **OPEN: owner decision.** Moving `317400b` off this branch removes the hardware loop the branch's device results were measured with, so it was not done unasked. | none |
| F2 host-only diagnostics in the 3DS hot path | Fixed | `3cea0db` |
| F3 inconsistent freeze predicate in the #17 event guards | Fixed, fixture extended with a training case | `f71d1d3` |
| F4 stale `DrawSky` comment | Fixed | `acfec6f` |
| F5 misreported device range | Fixed | `4aaf406` |

**F2 result** (`scene.c`, shipping 3DS flags, master / audited tip / after fix):

| Item | Master | Audited tip | After fix |
|---|---|---|---|
| `.text` | 25,606 B | 37,958 B | 31,145 B |
| BSS | 6,880 B | 35,348 B | 16,248 B |
| `.f64` instructions | 8 | 36 | 8 |
| `CScene__DrawInstances` | 424 B | 964 B | 372 B |
| `CScene__Draw` | 1,552 B | 3,956 B | 2,264 B |
| `CScene__DrawTransparentInstances` | 460 B | 968 B | 536 B |
| `CScene__DrawEnvironment` | 1,264 B | 3,024 B | 2,648 B |

Exported symbols are identical, and the object no longer imports `atexit`, `exit` or `turok_farstats`.
The remaining growth over master is real features (collision-candidate table, snapshot, scenery band,
scratch growth).

**Verification:** PC release (sdl2) and headless (egl) builds link with 0 warnings. On warp 4002 for 300
frames with every oracle on: collscan oracle 32,030 compares / 0 mismatches, colllist oracle 41,216 /
0 (148 snapshot replays), instscan census prints. `tools/collscan_oracle_run.sh` on warps 8491 and 0:
PASS. All branch fixtures pass.

**Not verified at the time of this section:** nothing had been run on an Old 3DS. This is superseded by
section 8.

## 8. On-device verification (Old 3DS appliance 192.168.4.167, 2026-12-15)

**Method.** Harness 3dsx per arm, timedemo knobs from the runbook (`TUROK_HW_FPS=0 TICK=0 REALSTEP=0`,
`FAKEINPUT=7`, `QUIETLOG=1`), warp 4002 (the heavy scene), stereo, 60 s, through the guarded
`tools/hw_cycle.sh` only. 16 cycles (4 arms x 4 rounds), interleaved with the order rotated each round, all
FRESH, no crash/abort/stall lines. Per-frame deltas are paired by present number; all 64 pairs walked the
same path (ndraws and nverts equal frame for frame). The first run reproduced the branch's published profile
(total 40.45 ms vs 40.4, game 24.81 vs 24.8, replay 11.9, GPU 16.5).

Arms: **C0** `bb0d051` + harness cherry-pick (pre-session baseline); **A** `fb52145` (audited tip);
**B** `c273125` (tip with F2-F5); **B30** = B with the old 30% audio core-1 default (isolates the audio share).

Mean paired delta, ms/frame (all four rounds agree in sign unless noted):

| Comparison | total | game | env | stage | end | GPU bucket | c3d cpu |
|---|---|---|---|---|---|---|---|
| C0 -> A, audited tip (what the branch measured) | +0.46 | 0.00 (1/4) | +0.14 | +0.20 | +0.29 | +0.79 | +0.33 |
| **A -> B, the F2-F5 fixes** | **-0.49** | **-0.42** | **-0.47** | -0.14 | +0.09 | -0.02 (2/4) | -0.08 |
| **C0 -> B30, stack with audio isolated** | **-0.33** | **-0.43** | -0.20 | +0.05 | +0.17 | +0.01 (3/4) | +0.24 |
| B30 -> B, audio share 30% -> 50% only | +0.29 | +0.01 | -0.14 | +0.01 | +0.21 | +0.75 | +0.01 |
| C0 -> B, whole fixed tip as shipped | -0.04 (3/4) | -0.42 | -0.33 | +0.06 | +0.38 | +0.76 | +0.24 |

**What this shows**
1. **F2 helped on the device**: removing the host-only diagnostics from the 3DS hot path saved 0.42 ms of
   game-thread time and 0.49 ms of frame time in the heavy scene (all four pairs, spread 0.38-0.58).
2. **The earlier "no measurable benefit at 1x" result was an artifact of F2.** For the audited tip the
   game thread was exactly level with the baseline (0.00), matching the branch's own table. The
   optimization stack was removing real work, but the diagnostic code compiled into the same loops cost
   about as much. With F2 applied the stack is 0.43 ms (1.7% of the game thread) faster than the baseline
   with the audio default held equal, in all four rounds. Section 4's verdict on this point is withdrawn
   for the fixed tip.
3. **The frame total is still flat (-0.04 ms)** because the audio core-1 default (30% -> 50%) costs +0.75 ms
   in the GPU bucket and +0.2 ms in `end`, which cancels the game-thread gain. That trade was the owner's
   decision (#30); this measures its price at +0.29 ms of frame time on its own.

**Caveats.** One scene (warp 4002), one link order per arm, four rounds, drawdist 1x. The runbook measures
0.12-0.14 ms of layout noise from relinking identical code in a different object order, so the game-thread
effects (about 0.42 ms, roughly 3x that floor, reproduced against two baselines) are above it, while `end`
(+0.17) and `c3d cpu` (+0.24) are only 1.2-1.7x and should be read as suggestive. The F2 gain was measured,
not attributed per line (it shows up in `env`, consistent with the DrawEnvironment/DrawInstances paths).
A matched link-order shuffle (N >= 3 seeds) would settle the smaller effects. Not measured: other scenes
(8491 and 3996 in the branch's table), New 3DS, drawdist 2x.

Raw logs, driver and analyzer: `run-data/o3ds_audit_ab_2026-12-15/` (local, gitignored).

## 9. Rebase onto `exp/hotloop-next` (on-device re-check)

The F2–F5 commits were cherry-picked onto `exp/hotloop-next` (`c740148`) as branch `audit/o3ds-combined`.
One conflict, in `scene.c`: that branch's item 6 already gated the #12 instscan census with
`PLATFORM_PORT && !PLATFORM_3DS`; the F2 gate (`SCENE_HOST_DIAG`) covers the same two sites plus the
#02/#13 oracles and counters, so F2's version was kept.

Checks on the combined tree: all host fixtures pass (listcap, scene_caps, retire_alloc, swoosh_history,
pause_events, anim_interval, particle_crossfade, config_finite, diagperf); PC and headless-EGL builds link;
collscan oracle at warps 8491/0/4002 passes with 0 mismatches; both 3DS harness builds link.
`tools/check_hwi_sites.sh` still fails (F1, open).

Old 3DS, warp 4002, stereo, same knobs as section 8, 4 interleaved rounds of `exp/hotloop-next` (H) vs the
combined tip (C), all SOAK_OK/FRESH, same draw/vertex path frame for frame (ms/frame, mean of per-run means):

| | tot | game | end | gpu | env |
|---|---|---|---|---|---|
| H | 41.03 | 25.19 | 3.59 | 16.67 | 7.63 |
| C | 41.06 | 25.18 | 3.55 | 16.67 | 7.73 |

Neutral within the noise floor. The −0.42 ms game gain measured against `fb52145` is not additive on this
base: item 6 already removed the largest diagnostic (the instscan census), so F2 is now correctness/size
hygiene (oracle code and counters out of the device object) rather than a measurable win. Not measured: other scenes, New 3DS.

## 10. F1 resolved — harness split out; pre-merge verification

**F1.** Commit `317400b` (the hardware-soak harness) was removed from this branch's history
(`git rebase --onto 317400b^ 317400b`). Three later hot-loop commits had added bake knobs to the harness files
(`TUROK_HW_NODECULL` in `Makefile.3ds`, `config.c` and `tools/hw_cycle.sh`); those harness-only lines were dropped,
while the `g_cfg_nodecull` lever and its `nodecull` cfg key stay here. The harness lives on branch `hw/o3ds-soak`
(this branch + `317400b` + the nodecull knob lines), whose tree is byte-identical to the pre-split
`audit/o3ds-sonnet`. `tools/check_hwi_sites.sh` now PASSES on this branch (96/96 marker lines, `TUROK_HW_HARNESS`
only in `turok_hwinstr.h`).

**Verification of this branch** (identical code to what ran on the device; only the harness is absent):
host fixtures all pass; PC, headless-EGL and plain 3DS (`make -f Makefile.3ds`) builds link; collscan oracle,
6 warps x 2 input modes at 300 frames: ALL PASS, 0 mismatches.

**Old 3DS soak** (built from `hw/o3ds-soak`, stereo, `FPS=0 TICK=0 REALSTEP=0`, 600 s each, through the guarded
runner, `TUROK_HW_WAIT=900`): warps 4002, 8491, 3996 all `SOAK_OK`/FRESH (674-676 s wall), zero crash/abort/
watchdog/alloc-failure lines, no upward drift (the last quarter of `[hwtime]` samples is faster than the first, which
includes level load). Warps 8491 and 3996 second-half mean ~23.7 ms/frame, no frame over 101 ms. Warp 4002
second-half mean 51 ms in the sparse log samples with cart-streaming stalls (`blk` 140-200 ms, up to 330 ms total);
the ring's last 1024 presents average ~33 ms. A first attempt at 4002 ended `TIMEOUT` only because the runner's
default completion budget (600 s) is smaller than a 600 s run; the kept log showed the run had completed. Re-run with a
sized budget it passed. The 100-130 ms frame at every 512th present is the harness's own dump-poll `fopen`
(`hw_harness.c:200`) and is present in the hot-loop-only arm too.

Not verified: New 3DS, drawdist 2x, HOME/sleep/resume (P6), levels other than the three warps above.
