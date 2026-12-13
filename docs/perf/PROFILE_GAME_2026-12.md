# Where the Old 3DS CPU time goes: on-device zone profile of the game thread (2026-12-13)

Branch `audit/o3ds-sonnet`, tip `a33691b` (voice backend default). Old 3DS, 1x draw distance, stereo, uncapped
timedemo input, strictly serial runs, one 60 s run per scene, 1024 frames per run. The instrumentation is a scratch
tree (`/tmp/kilo/wt_prof`, harness overlay plus extra `HWI_ZONE` markers, NOT committed: 116+ marker lines exceed
`check_hwi_sites.sh`'s ceiling of 96 on purpose). Everything below is a mean over 1024 consecutive frames.

## 1. The frame is CPU-bound, and where

`game` is the span from the end of the previous present to the start of the graphics task (everything the game
thread does before replay). `replay` + `end` are the renderer front-end and `C3D_FrameEnd`. The `gpu` column
(`C3D_GetDrawingTime`) is the PICA200 busy time and overlaps those.

| ms / frame | 4002 (heavy, 118 draws) | 3996 (69 draws) | 8491 (67 draws) |
|---|---|---|---|
| total frame | 40.4 | 24.6 | 22.7 |
| `game` | 24.8 | 12.1 | 10.9 |
| `replay` | 11.9 | n/a | n/a |
| `end` | 3.5 | n/a | n/a |
| GPU busy (overlapped) | 16.4 | 9.2 | 7.4 |

GPU busy is under half the frame everywhere, so the GPU is idle waiting for the CPU. Timer overhead of the
instrumentation: prof (zones in `CScene__Draw`) 40.4 / 24.6 / 22.7 ms vs 40.5 / 25.4 / 22.9 ms uninstrumented, i.e.
nil. prof2 and prof3 (per-instance timers, 2 tick reads per instance per zone) add about 0.4 ms in 4002 and about 1.0 ms
in 3996, so absolute numbers in those two passes are slightly inflated; the ranking is not.

## 2. Inside `game`: the zones cover it (4002: 95.6 % inside `CScene__Draw`)

| zone (ms / frame) | 4002 | 3996 | 8491 | what it is |
|---|---|---|---|---|
| `pDraw` (whole `CScene__Draw`) | 23.74 | 10.97 | 9.88 | the scene walk + all draws |
| **`pInst`** | **14.20** | **7.67** | 3.44 | animated instances: `CScene__DrawInstances` |
| **`env`** | **7.72** | 2.02 | 2.85 | static scenery walk: `CScene__DrawEnvironment` |
| `pColl` | 0.41 | 0.30 | 0.13 | collision-list build |
| `pEvt` | 0.31 | 0.01 | 0.19 | static-instance events |
| `pSelf` | 0.33 | 0.56 | 0.34 | player pre-draw and draw |
| `pTrans` | 0.12 | 0.05 | **1.96** | transparent instances (8491 is a transparent scene) |
| `pPadv` / `pPart` | 0.13 / 0.06 | 0 / 0.03 | 0.22 / 0.24 | particle advance / draw |
| `simT` (player move) | 0.42 | 0.39 | 0.31 | `CTMove__UpdateTurokInstance` |
| flags, pool, sky, fx, pickups, camera | ~0 | ~0 | ~0 | |
| outside any zone | 0.64 | | | |

What I called "unattributed game time" (about 13 ms) was never in logic ticks, collision, particles or effects. It is
inside the per-instance draw path and the scenery walk.

## 3. Inside `pInst` (the largest block): prof2, prof3

Per-instance draw (`CGameObjectInstance__Draw`, `romstruc.c` ~8856). ms / frame:

| zone | 4002 | 3996 | 8491 |
|---|---|---|---|
| `pInst` | 14.39 | 8.59 | 3.50 |
| `dDoDraw` (node walk + node draw) | **6.90** | **4.05** | 3.04 |
| `ai` (nested) | 1.66 | 0.56 | 0.63 |
| `adv` (nested) | 2.05 | 0.82 | 0.55 |
| `dOrient` (orientation matrix) | 1.05 | 0.96 | 0.12 |
| `dReq` (3 cart-cache requests) | 0.30 | 0.27 | 0.01 |
| `dPre`, `dEvt`, `dShadow`, `dGeom`, `dPost`, `dOob` | 0.37 | 0.15 | 0.11 |
| unzoned loop overhead | ~2.0 | ~1.7 | ~0.5 |

`DoDraw` split (prof3), 4002 / 3996:

| | 4002 | 3996 |
|---|---|---|
| `DoDraw` total | 7.17 | 4.26 |
| pose walk (`DoDrawWalk`, pass 1: sample + blend + matrices) | 1.06 | 0.65 |
| compact replay | 5.96 | 3.48 |
| of which `CGeometry__DrawPart` per node | **5.36** | **3.06** |
| nodes drawn per frame | 79 | 52 |
| `DrawPart` per node | 68 us | 59 us |

**So the animated-actor cost is not skeleton math. It is the per-node draw: `CGeometry__DrawPart` is 5.4 ms
(about 68 us per node) in the heavy scene, 13 % of the whole frame.** The pose pass is only 1.1 ms.

*Correction (pass 4).* The first version of this section said the cost was the directory walk at the top of
`DrawPart` (the chain of `CIndexedSet__ConstructFromRawData` calls). The numbers say otherwise: the existing `drawp`
zone (all of `DrawPart`) is 8.4 ms and the `drawsect` zone nested inside it (`CGeometry__DrawSection`, once per
section) is 7.6 ms, so the directory walk is only **0.85 ms (4002) / 0.42 ms (3996)**. The cost is the per-section
draw, split by pass 4:

| `CGeometry__DrawSection`, ms / frame | 4002 | 3996 |
|---|---|---|
| `drawp` (whole `DrawPart`, all callers) | 8.42 | 3.57 |
| `drawsect` (the section draw inside it) | 7.57 | 3.14 |
| directory walk (`drawp` - `drawsect`) | 0.85 | 0.42 |
| section-slot **fast replay hit** (`sFast`) | **4.43** (137 per frame, 32 us each) | 2.00 (76, 26 us) |
| slow path (`sSlow`, miss: decode + material) | 1.82 (29 per frame, 63 us each) | 0.58 (10, 57 us) |
| wrapper + slot capture | 1.32 | 0.56 |
| sections per frame / nodes per frame | 166 / 76 | 86 / 52 |

Most sections (83 % in 4002, 88 % in 3996) already hit the fast replay slot, and the fast replay still costs 26-32
microseconds each: it re-validates the cached record (cache-entry residency, mesh hash, texture hash and liveness),
copies the draw state, walks the render and geometry mode, and stages a record (`tgfx_native_stage_state`, which
captures the matrix and the lights). Pass 5 splits that replay (per replay; the timers inflate the totals, the frame
reads 41.9 ms against 40.5 ms uninstrumented):

| one section fast replay | 4002 (139 per frame) | 3996 (76 per frame) |
|---|---|---|
| whole replay (`sFast`) | 5.95 ms = 42.9 us | 2.77 ms = 36.3 us |
| validation checks (`rChk`: residency, mesh hash, texture hash and liveness) | 0.90 ms = 6.5 us | 0.28 ms = 3.7 us |
| render / geometry state walk (`rWalk`) | 0.59 ms = 4.3 us | 0.26 ms = 3.4 us |
| **staging the draw record** (`rStg`: `tgfx_native_stage_state`) | **2.85 ms = 20.5 us** | **1.39 ms = 18.3 us** |
| other (timer cost and the code around the replay) | 1.61 ms = 11.6 us | 0.83 ms = 10.9 us |

Staging is the biggest piece in both scenes. Pass 6 splits it (per staged record; the nested timers now cost about
2 ms a frame, the frame reads 42.6 ms against 40.5 uninstrumented, so every figure below includes roughly 3 us of
timer cost per zone):

| staging one record | 4002 | 3996 |
|---|---|---|
| staging total (`rStg`) | 3.82 ms = 28.2 us | 1.97 ms = 25.6 us |
| modelview x projection copy (`tMp`) | 0.78 ms = 5.7 us | 0.33 ms = 4.3 us |
| frustum cull test on the mesh bounds (`tCull`) | 1.32 ms = 9.8 us | 0.66 ms = 8.6 us |
| state + light capture, drawn records only (`tCapt`) | 1.25 ms = 9.2 us | 0.67 ms = 8.6 us |
| rest | 0.47 ms = 3.5 us | 0.31 ms = 4.1 us |
| records staged as CULLED per frame (of 135 / 77 replays) | **85** | **36** |

**No single item dominates the replay. It is many small steps (validate, walk the state, copy the matrix, test the
cull, capture the state and lights), each 4-10 us, paid for every one of 135 section replays per frame.** And **63 %
of the staged records in the heavy scene (85 of 135) end up culled**: a section is replayed in full only to produce a
record that is never drawn. That is the only large structural inefficiency visible in the data, and it is a stage-
level (per-section) decision, so it is not something a micro-fix to one function removes.

## 4. Inside `env` (second largest): Qwen env report plus existing CP15 evidence

The scenery walk is stall-bound, not instruction-bound: Old 3DS CP15 counters (`docs/merge-evidence/p4-51-envcull.md`)
measured 3.1 M cycles for 0.78 M instructions at warp 8491. About 97 % of tested statics are rejected, yet each
rejected static touches three of the five cache lines of a ~152 byte `CGameStaticInstance` (bounds at offsets 120-143,
type at 1, flags at 144), against a 16 KB data cache. See section 6 for the fix shape.

## 5. The three Qwen research reports, cross-checked against the measurements

Qwen (litellm, three read-only agents) were each told to rank hot spots and to flag guesses as "unverified". Verdicts
after checking the claims in code and against the zone numbers:

| claim | verdict |
|---|---|
| instance path: `DoDraw` node walk dominates | CONFIRMED (7.2 of 14.4 ms), but the cost is `DrawPart`, not sampling or quaternion blends (pose pass 1.1 ms) |
| `hash.c:208` `% 1889` is a software divide per cart request, 4-5 per actor | TRUE in the code (3DS uses 1889 buckets, `cart.h:31`; the "31" in the env report is the non-port default), but the whole `dReq` zone is 0.3 ms, so a power-of-two table saves a fraction of that |
| orientation matrix built twice per actor on interpolated ticks (`romstruc.c` ~9147 and ~9173) | TRUE in the code; `dOrient` total is 1.05 ms, so the saving is at most about 0.5 ms |
| `AI_PerformHeadTracking` per present (sqrt, sin, cos, acos) | REFUTED as a bottleneck: `dGeom`, which contains it, is 0.03 ms |
| per-node NaN canary in `DoDraw` | plausible, small: it is inside the 1.06 ms pose pass |
| `CInstanceHdr__GetGroundRotation` double `acos`, `Collision3` fan-out, `BuildInstanceCollisionList`, simple-pool and particle collision | these live in `ai`/`adv`/`pColl`/`pPadv` = 1.7 + 2.1 + 0.4 + 0.1 ms in 4002; real but at most a few tenths of a ms each |
| env: 97 % of tested statics rejected, 3 of 5 cache lines cold per reject | CONSISTENT with the stall-bound CP15 data; the side-table idea is untested on device |
| env: double RequestBlock per grid per present | plausible, partly addressed by #21 (kept) |

## 6. Candidate fixes, marked MEASURED vs HYPOTHESIS

Nothing below has been implemented from this pass. Hard-learned rule on this CPU: caches that must re-validate cart
data lost on device (#04, #16, #24 rejected, #08 rejected); work that is SKIPPED and loop-invariant hoists won.

1. **The fast section replay (`turokSectReplay`, `geometry.c`; target 4.4 ms of 7.6 in 4002; measured cost, fix not yet
   chosen).** 137 replays per frame at 32 us each. Not the directory walk (only 0.85 ms; hoisting it would be a small
   win). Pass 5 (in progress) splits the replay into validation, state walk and staging to say which part to skip.
1b. **Cull before replaying (target: up to roughly 85 of 135 replays per frame in 4002; hypothesis, no prototype).**
   63 % of staged section records are culled at stage time. The deferred placeholder (`kind 3`, item 1 of the earlier
   work) already spares them the decode and the material build, but each still pays the replay's validation, state
   walk, matrix copy and record staging. A hierarchical cull (reject all the sections of a node, or of an actor, with one
   bounds test before any per-section replay) would skip the per-section work for them. Image-identical if the
   parent bound contains the section bounds, but NOT state-hash-identical: culled records carry the DL state forward
   (combine/render/geometry mode, prim/env colour), so the state effects of a skipped section still have to be
   applied (or proven unread). Upper bound from the numbers: about 85 x (25-40 us) = 2-3.4 ms in 4002, minus whatever
   the state carry-over costs. Needs the node-level bounds (not yet located in the geometry blocks) and an oracle for
   the carry-over state.
2. **Scenery admission side table (target part of 7.7 ms in `env`; hypothesis).** Per-section 20-byte records holding
   only the rejection fields so the 152-byte struct is read only for survivors. Same family as #13 (kept) and unlike #08
   (group reject, rejected). Risk: the table must be built at section decompression, outside the hot path.
3. **Second `CalculateOrientationMatrix` (about 0.5 ms upper bound, hypothesis).** Compute only the bounds on the
   logic-pose build.
4. **Small items, each at most a few tenths of a ms:** power-of-two hash buckets, double-`acos` ground rotation,
   per-node canary behind a build flag, `Collision3` direct dispatch.
5. **Raise the ceiling instead of lowering the cost:** the 118 draws of 4002 come from about 100 live actors. Nothing
   measured says the engine can run them at 30 fps on this CPU without reducing per-node cost by a large factor.

## 7. Honest limits

* One run per scene per pass; A/A noise earlier in this branch was 0.03-0.13 ms. The ranking is far outside that.
* prof2/prof3 timers inflate 3996 by about 1 ms; the ranking, not the absolute figure, is what to read.
* The profile gives time per zone, not per function. Instruction-level cost inside `DrawPart` (cache misses against
  dependency stalls) was not measured; CP15 counters on the actor draw path would settle whether it is fetch-bound
  like `env`.
* Scripted scenes: 4002 is the heavy-combat proxy, 3996/8491 are light. New 3DS is not measured.
* 8491 is dominated by `pTrans` (2.0 ms) and `env`, not actors, so a fix to the actor path does little there.
