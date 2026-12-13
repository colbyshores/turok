# Occlusion census: how much drawing goes to things hidden behind level geometry (2026-12-13)

Owner question: does the game draw actors and scenery that are behind the player's view, or hidden behind geometry? Answer from the code (verified): it culls against the view
(actors and scenery get a rect test and a 6-plane view-volume test; model sections get a per-section frustum test at stage time) and it does **no occlusion culling at all**:
nothing in `scene.c` or the draw path uses portals, visibility sets or a hidden-surface test. An enemy behind a wall is drawn in full and the depth test discards the pixels.
This census puts a number on that waste. HOST-ONLY (scratch tree `/tmp/kilo/occl`, branch `q/occl`, not merged), built by a Qwen agent, lead-verified.

## Method
For every animated actor that reaches `CGameObjectInstance__SetVisible` (passed the view-volume test) and every scenery survivor in `CScene__DrawEnvironment`, cast the game's own region
line-of-sight ray (`CAnimInstanceHdr__Collision3` with raycast flags, terrain/region geometry only, other actors ignored) from the eye (the frustum apex) to the thing's centre, on a
throwaway copy of the player's `CAnimInstanceHdr` with a private `CCollisionInfo2` (nothing real is written). Source region = the player's region (first-person camera, so the eye is at the player's head).
"Single ray" = the centre ray is blocked. "Conservative" = the centre ray AND at least 4 of the 8 bounds-corner rays are blocked. Section-weighted = `CGeometry__DrawSection` calls diffed around the draw.
896 frames per warp, fake input 7, `TICK_DIV=2`.

## Results (single ray; conservative is identical except where noted)
| warp | actors/frame (in frustum) | actors occluded | actor sections occluded | statics/frame | static sections occluded | rays/frame | ray cost host / ARM11 est. | occluded share of ALL actor+static section replays |
|---|---|---|---|---|---|---|---|---|
| 4002 (heavy combat) | 4.63 | 91.8% | 80.1% | 31.5 | 81.8% | 303 | 0.21 us / ~8.6 us | **80.8%** |
| 8491 | 1.04 | 38.8% | 43.6% | 28.1 | 93.3% | 223 | 0.41 / ~16 | 56.9% |
| 3996 | 4.94 | 63.0% | 48.1% | 11.9 | 97.9% | 133 | 0.51 / ~20 | 55.7% |
| 7999 | 7.87 | 53.5% | 36.0% | 60.7 | 96.2% (86.1% conservative) | 506 | 0.57 / ~23 | 40.3% |
| 0 (open) | 0.23 | 0% | 0% | 14.5 | n/a (0.7 sections) | 74 | 0.35 / ~14 | 16.0% |
| 6000 (open) | 1.52 | 6.4% | 0% | 0.95 | n/a | 11 | 0.41 / ~16 | 0.4% |
The ARM11 cost is host x 40 (an ESTIMATE; the performance counters show the ARM11 is stall-bound, so the real figure could be 7-15 us per ray).

## What it means
- **In enclosed scenes a large share of the section replays is hidden work:** about 80% in the heavy combat scene, 40-57% in three others, near zero in open scenes (strongly scene-dependent).
- Each section replay costs about 26-43 us on the device (profile passes 4-6). 4002 has ~166 section draws a frame; ~93 occluded would be roughly **2.5-3.3 ms of the 40.5 ms frame**, minus about 36 rays x 8-23 us = 0.3-0.8 ms. A net saving of roughly 2 ms in the heavy scene is the optimistic arithmetic, **not measured on a device.**
- The break-even ray cost is about 40-90 us at 4002 for the single-ray variant; the estimate (8-23 us) is 4-10x below it. The conservative 9-ray variant (303 rays a frame) costs about as much as it saves and does not pay.
- This is the "skip the work" shape that has won (#13, #15, #21, #23), at coarse granularity (a whole actor's or static's sections, not a data-dependent branch per section), which is the opposite of what N14 got wrong.

## Validity and limits (read before trusting the numbers)
- **Exactness of the census itself:** tick-state hash identical to the parent with the census off (warps 0 and 4002, DIV 2; re-run by the lead) and census-on equals census-off (298 lines); the ARM objects of `scene.c`/`romstruc.c` are byte-identical to the parent.
- **A ray to the centre is not a visibility proof.** The region mesh is the walkable floor and wall mesh: decorative static meshes and foliage are not in it, which biases towards UNDER-counting hidden things; a low or see-through collision wall would bias towards OVER-counting. The debug dump showed the blocking wall 130-150 units in front of the camera and the target 900-1060 units away (never an eye-inside-a-wall artefact), but no visual check on a device was possible. **Unverified.**
- **Skipping must not skip state.** Culled records already carry display-list state forward (combine/render/geometry mode, prim and env colour); an occluded section would have to apply the same state or be proven not to be read (the same blocker as the "culled-record diet", WP3). The actor draw function also runs game logic (animation events, AI wake, head tracking), so only the section replays inside `DoDraw` can be skipped, never the whole draw.
- One run per scene on the host, scripted input. Occlusion depends strongly on where the player stands.

## Oracle for a future implementation (can fail)
Occluded things are hidden by definition, so skipping them must leave **every rendered pixel unchanged**: the 16 golden frames and the tick-state hash must stay identical. Any false positive that hides something visible shows up as a golden-frame difference. A false negative only loses savings. Add a host mode that draws the skipped sections anyway and compares frames.
