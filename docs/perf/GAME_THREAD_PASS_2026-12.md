# Game-thread work-skip pass: items 1-3 of the Old 3DS game-thread profile (2026-12-16/17)

Source: the owner-approved profile `10-projects/turok/findings/o3ds-game-thread-profile-2026-12.md` (vault) and
`run-data/o3ds_game_profile_2026-12-16/`. Branch `opt/stage-lean`. Raw device data, scripts and oracle tallies:
`run-data/o3ds_game_items_2026-12-16/` (gitignored; README.txt there).

**Outcome: nothing kept.** Items 3 and 2 were built exact and verified, then measured on the Old 3DS below the
~0.15 ms keep threshold and reverted (history kept: `3eb715e2`/`8f03f4c5`, `058b7d97`/`96620897`). Item 1 as
specified is not exact (census below); its exact part-level form, the existing `nodecull` lever, is a measured
regression. The branch tree equals master `5ccb597d`; only this page and the negative-results entries N16-N18 differ.

## Method (device)

- Old 3DS appliance through `tools/hw_cycle.sh` (guarded), warp 4002, fake input 7, fps 0 / tick 0 / realstep 0,
  drawdist 1, stereo, 60 s per cycle, harness zones OFF (absolute timing). Rounds interleaved and strictly serial.
  39 cycles, all FRESH, 0 crash lines. Scene signature: zones-off tot 36.0-36.4 ms, nd 123-126 (the profile's
  zones-off base was 35.95).
- Pairing by present number with equal draws and verts (100% of pairs); the harness SD poll frame is dropped.
- **Alignment control.** A change in one file moves every later symbol. Each candidate got no-logic padding
  (`.text` at the start of the next object, and `.bss` where it added static data) so every symbol outside the
  changed files sits at the parent's address mod 4096; a second pair of arms adds 16 bytes before `scene.c` in both
  base and candidate. This mattered: item 2 measured game -0.20..-0.22 ms with only `.text` matched and
  -0.11..-0.12 ms once its 44 KB table's `.bss` shift was matched too.
- `replay` in the ring is task start to swap entry and includes waiting for the previous frame's GPU work, so a
  game-thread saving partly reappears there when the frame is GPU-bound; `tot` is the number that counts.
- "<= 2 vblanks" = frames with tot < 41.7 ms (the profile's cut).

## Item 3: AnimSpeedScaler looks up the anim type only for the player and the two bosses (DROPPED)

Change (`3eb715e2`): non-player/boss objects skip `GetAnimType` and make the one lasting effect of the lookup
directly, a `CCacheEntry__ResetAge` of object info. Both callers request object info earlier in the same frame
and an entry used this frame cannot be discarded (`(age + 1) < frame_number`), so the lookup always hits; the
touch keeps the cache's recently-used order, and so its discard order, unchanged (not merely "only the order").

Exactness: host oracle ran the original lookup after every skipped call and compared the whole cache list and
ages: 1.19 M skipped calls, warps 0/3996/4002/6000/8491, tick div 2 and 3, 0 mismatches. dettick DIV 2 and 3 on
5 warps identical; 16/16 goldens identical; no new 3DS warnings.

| comparison (3 rounds) | tot | game | c3dcpu | <= 2 vblanks |
|---|---|---|---|---|
| i3 vs base | -0.008 (spread 0.20) | -0.092 (0.03) | -0.008 | 80.8% -> 80.9% |
| i3 vs base, +16 | -0.077 (0.11) | -0.065 (0.00) | -0.008 | 80.3% -> 80.7% |

Real but small: about 2 us per call on the device, not the profile's ~6 (zone overhead inflated small calls).

## Item 2: replay an instance's orientation matrix and bounds while its inputs are unchanged (DROPPED)

Change (`058b7d97`): a 128-slot side table (kept out of the struct: `ai.c` derives a handedness from
`sizeof(CGameObjectInstance)`) keyed by every input of the plain build (pre-clamp position, scale, both
quaternions, yaw, melt scale, mode, cheat flags, is-player, is-device, object-info ROM address). A hit writes
everything the build writes: caller matrix and corners, clamped position, the Mtx in the current even_odd slot
(copied, so either slot is right), bounds rect, and the object-info cache touch. Not FollowView, not the gallery,
not an instance with an orientation callback.

Exactness: host oracle rebuilt every replayable call and compared all outputs bitwise: 1.4 M calls, 0.65 M
replayable, warps 0/2000/3996/4002/6000/8491, tick div 1, 2 and 3, 0 mismatches. Hit rate at div 1, warp 4002:
75% (same with 4096 slots, so no slot collisions). dettick DIV 2/3 identical; 16/16 goldens identical.

| comparison (3 rounds each) | tot | game | c3dcpu | <= 2 vblanks |
|---|---|---|---|---|
| i23 vs i3, .text matched | -0.059 (0.21) | -0.204 (0.03) | +0.045 | 81.1% -> 81.4% |
| i23 vs i3, .text matched, +16 | -0.129 (0.10) | -0.222 (0.02) | +0.025 | 81.2% -> 81.6% |
| i23 vs i3, .text and .bss matched | -0.061 (0.23) | -0.124 (0.02) | +0.010 | 80.8% -> 81.2% |
| item 2 vs master 6f6ed1bb, .text and .bss matched | -0.082 (0.14) | -0.114 (0.04) | -0.008 | 80.7% -> 81.2% |
| item 2 vs master 6f6ed1bb, natural layout | -0.122 (0.09) | -0.086 (0.03) | -0.120 | 80.9% -> 81.3% |

The natural build's c3dcpu -0.12 is layout, not the item (it vanishes when matched). With 21 hits per frame the
matched saving is ~6 us per hit: the profile's ~27 us per call included about 2.5 us of zone cost per zone
and two child zones.

## Item 1: skip actors whose every section culls at stage time (NOT EXACT as specified; exact form regresses)

**Census (host, temporary, removed).** Around each enemy `DoDraw`: the world AABB of the actor's bound corners
(`vTCorners`) tested against the projection with the same planes and the union pre-cull's 3x margin, against the
outcome (no record staged and at least one culled-section exit). Tick div 2, 3000 presents:

| warp | enemy draws | all sections culled | bounds box says culled | both | box culled but sections DRAWN |
|---|---|---|---|---|---|
| 4002 | 17408 | 4403 | 429 | 320 | **109** |
| 3996 | 6400 | 988 | 122 | 98 | **24** |
| 8491 | 19968 | 6529 | 472 | 401 | **71** |

The object-info bounds do not contain the posed geometry: a leaper (type 9) drew 34 records with its box wholly
outside, humans (type 2), robots, aliens likewise (leap and attack animations move the mesh off the instance's
box). Skipping on the box would drop visible sections, so an exact skip needs the pose. The box also caught only
~10% of the wholly-culled actors. On the device the stage test adds the stereo X test, which the host cannot
exercise, so the device share would differ, but the containment failure does not depend on it.

**The exact post-pose form already exists**: `nodecull` (part-level union of the posed section boxes, two-pass
side-effect replay, reviewed in `NODECULL_REVIEW_2026-12.md`, default 0, never device-measured). Host gates with
it on: dettick DIV 2/3 identical on 5 warps, 16/16 goldens; culled-section exits 123 -> 18 per frame at 4002, but
eager light publishes 328 -> 400 per frame. Device, same binary with the cfg default baked 0 vs 1 (identical
layout), 3 rounds:

| | tot | game | c3dcpu | <= 2 vblanks |
|---|---|---|---|---|
| nodecull 1 vs 0 | **+0.533** (0.02) | **+0.651** (0.01) | +0.008 | 78.3% -> 75.2% |

A regression; the union walk and the eager publishes cost more than the section replays they remove.
Not done: the drawdist 2 measurement (nothing to measure), item 4 (the per-section key is rebuilt from the live
`s_dl_ac_thresh` per section by design, so hoisting it is not trivial; at ~2 us per small call it would not
clear the threshold either).

## Combined arm and soak

No item was kept, so the branch equals master and there is no combined build to soak. The combined A/B above
(item 2 vs master `6f6ed1bb`) is the last measurement of a candidate; master `5ccb597d` (far still actors) was not
measured here.

## Lesson

The profile's per-call costs came from a zones-on arm; for calls of a few microseconds the zone cost (about 2.5 us
per zone plus cold-cache residual) dominates, so the estimates for small items (3: 0.2-0.25 ms, 2: 0.6-0.7 ms)
were 3-5x too high. Measure a cheap item's per-call cost zones-off (or by a count x A/B) before building it.
