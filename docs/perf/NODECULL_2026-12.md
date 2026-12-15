# Node/part union pre-cull — census verdict + implementation (2026-12-15)

> ⚠ **SUPERSEDED ON EXACTNESS — read `NODECULL_REVIEW_2026-12.md` with this.** The "Verdict:
> material and exact" below is the *census* verdict, and the census only measured what a frame
> looks like and only one gfx task per frame on the host. An adversarial review of `0fc236c` found
> two blockers (kind-2 tracker mirrors, batch-final state) and five real risks (slot validation,
> light-publish timing, texture-cache invalidation, mutating fallback, near-plane margin) that
> neither the goldens nor the census could see. All are fixed; the state oracle now agrees
> bit-for-bit between the arms on seven warps with and without forced batch breaks. The census
> numbers on this page are still the numbers — the *claim* attached to them was too strong.

SPEC_HOTLOOP_NEXT_2026-12 item 1, milestones 1-2. Branch `exp/hotloop-next`:
census `611c54f`, production `0fc236c`, on base `fb52145`.

## Milestone 1 — census (TUROK_NODECENSUS, host-only, env-gated)

The census re-walks the geometry directory per DrawPart, computes the part/node union AABB
from live mesh bounds, tests it with THE ONE shipped predicate (`tgfx_native_union_culled`:
same planes, margins, MP cache, sectcull gates), and verifies exactness per section
(containment + per-section implication). Detttick runs (FPS=0 TICK_FPS=0 TICK_DIV=2,
fakeinput7, 617 frames):

| warp | staged/f | culled/f | skippable records/f (share) | calls under fully-part/f | viol | contain | batch-final culled | walk-mirror diffs |
|---|---|---|---|---|---|---|---|---|
| 4002 | 156.1 | 85.5 | 75.8 (48.6%) | 70.2 | 0 | 0 | 0/616 | 0 |
| 3996 | 74.7 | 27.6 | 22.2 (29.7%) | 19.3 | 0 | 0 | 0/616 | 0 |
| 8491 | 78.1 | 31.4 | 30.3 (38.8%) | 24.9 | 0 | 0 | 0/616 | 0 |
| 0    | 27.0 | 8.9  | 6.2 (23.1%) | 4.5  | 0 | 0 | 0/616 | 0 |
| 2000 | 19.5 | 3.5  | 2.9 (15.2%) | 0.6  | 0 | 0 | 0/616 | 0 |
| 6000 | 86.4 | 55.8 | 21.4 (24.7%) | 20.4 | 0 | 0 | 0/616 | 0 |
| 8000 | 19.7 | 1.6  | 1.2 (6.1%)  | 0.9  | 0 | 0 | 0/616 | 0 |

Culled records split mostly to actor instances (4002: 37986 act / 13325 static / 1414 simple).
Culled-inside-retain-capture is small (13-239 per 617 frames) — those are never skipped.

**Verdict: material and exact.** 25-49% of section replays in heavy scenes run under a wholly-
culled part; the union verdict implied per-section cull for every section inside it on every
warp (viol=0, contain=0). State carry-over risk measured zero: the batch-final staged record
was never a culled record (0/616 batches in all seven warps), and the walk-mirror proxy never
saw a frame-final mirror differ.

## Milestone 2 — production pre-cull (cfg `nodecull`, default 0)

- `tgfx_native_union_culled` (tgfx_common.c): the shipped section predicate on an object-space
  AABB; the census accessor delegates to it (one test, one place).
- `CGeometry__DrawPart` entry: union test; if wholly outside, `turokPartCullPass` runs the
  replay's observable side effects per section (texture-set ResetAge in LRU order, loader stamp,
  engine tracker mirrors, s_dl_ac_thresh, slot liveness) and skips the hash checks and the
  stage (cull test, fill_state, publish_lights). All-or-nothing per part: any uncached or
  key-mismatched section falls the whole part back to the normal loop. Never during a
  WORLD-RETAIN capture or an fx mode.
- Retain replay: union of the captured meshes; when wholly outside, the stage loop is skipped
  (the ResetAge loop, matrix emit and post-loop tracker restore already match the baseline).
- Mesh bounds are read live, so morphed meshes (bounds recomputed in place by
  tgfx_mesh_update_verts) are reflected the same frame; no stale cache exists to invalidate.
- Device A/B lever: cfg key `nodecull` + bake knob `TUROK_HW_NODECULL` (Makefile.3ds +
  hw_cycle.sh passthrough), applied in turokApplyHarnessOverrides.

Host verification (EGL):
- Goldens (w0 w2000 w6000 w8000 pause map sun particles pflame), parent `fb52145` vs candidate
  OFF vs candidate ON: **all 9 pixel-sha256 identical in both arms**.
- Non-vacuity: census at 4002 with nodecull ON — staged/frame 156.1 -> 90.4, culled/frame
  85.5 -> 19.8; ~40.5k of the predicted 46.8k skippable records left the staged stream (the
  residual is all-or-nothing fallbacks on parts with uncached sections + retain captures).
  The arms stage materially different record streams while the pixels match.

## Milestone 3 — device A/B: BLOCKED on appliance availability

Both arms built with identical workload knobs (harness, AUTOQUIT=60, warp 4002, fakeinput 7,
tick 0, drawdist 1, quietlog; candidate adds TUROK_HW_NODECULL=1):
base md5 eebd8356a7c3ef560fef4dd7d9dc8d85, cand md5 9dc08ab5d47f8547c3dae7eedea0835b.
`tools/hw_cycle.sh` preflight: console ARP-dead at 192.168.4.167 (powered off), UNREACHABLE
after the built-in 300 s wait. The console must be powered on and in netload autoboot before
the A/B can run; per the spec the pass stops here and reports. Expected prize from the census
and the profiled ~25-40 us/replay: ~1.5-2.5 ms/frame CPU at 4002, less at lighter warps; the
Old 3DS decides.

**Update 2026-12-15:** the appliance came back and the safe-items device A/B ran (6 interleaved
cycles, warp 4002 — see `HOTLOOP_NEXT_RESULTS_2026-12.md` §"Device A/B"). The nodecull lever was
**deliberately left default-off for that pass** (candidate built without `TUROK_HW_NODECULL`, cfg
default 0) — no cycles were spent on nodecull ON. Milestone 3 remains open and unmeasured on
device; it is now the only remaining lever on this pass with a predicted effect above the
appliance's ~1 ms resolution, so it is the recommended next device experiment if item 1 is
approved for that.
