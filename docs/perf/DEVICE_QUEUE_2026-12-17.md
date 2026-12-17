# Old 3DS device queue, 2026-12-17: today's merges at 1x, the cost of 2x, and a trig profile

Measurement only. Nothing here changed shipping code. All builds were throwaway worktrees (harness overlay, zones
off); raw data, scripts and patches are in `run-data/o3ds_device_queue_2026-12-17/` (gitignored).

**Hardware and method.** Old 3DS appliance 192.168.4.167, guarded runner only (`tools/hw_cycle.sh`, `HARDWARE_ALLOWED`
present), runs strictly serial, 60 s per cycle, stereo, fake input 7 (scripted walk), fps 0 / tick 0, quiet log,
timing zones OFF (`HWI_ZONE_ON(z)` forced to 0), no census. 66 device cycles in all, every one FRESH, no crash. The only
watchdog lines are the expected ~3 s stalls of the census build's one-off benchmark frame and of the SD screenshot
write. Absolute frame times are zones-off: 4002 is ~36 ms here, not the ~40.5 ms of a zones-on run.

- **Paired comparisons (JOB 1):** the same present number in each arm, frames kept only when draw and vertex counts are
  equal (every pair was equal: the scripted route is deterministic at 1x), first 64 frames and every 512th frame
  (dump poll) dropped, 3 interleaved rounds, `sl_ana.py`.
- **Code alignment matched** with no-logic pads (asm `.space` in `.text.aaa_pad` / `.bss.aaa_bsspad`), so that the port
  text (`turokRomPath` onward), the replay (`replayRange`) and the port bss (`s_wb`, `sCmds`) sit at the same address
  mod 4096 in both arms (`dq_mkpadded.sh`). Limits: the replay can only be matched to +/-4 bytes (8-byte function
  alignment), the changed game files differ by construction, and game bss is matched only roughly.
- **Distribution comparisons (JOB 2):** at 2x the arms draw different things, so frames cannot be paired. Each arm runs
  the same scripted route; the tables compare per-frame distributions pooled over 3 rounds (2874 frames per arm).
- "Within 2 vblanks" = present-to-present time < 41.7 ms (the frame times are vsync-quantised at 16.7/33.3/50 ms).

## JOB 1: today's merges at drawdist 1: PASS

Arms: A = `f1608e89` (before today), B = `cd4d4ac3` (far band, still actors, ResetAge `CART_PEEKING()` check, menu
options; framecap30 off by default). Note there are five code commits in `f1608e89..cd4d4ac3`, not four:
`d4d934f4` (far band for actors under the split policy) precedes `e710533c`.

Paired deltas, B minus A, ms (mean of 3 round means; spread = max-min over rounds; se = standard error):

| scene | matching | tot | game | c3dcpu | frames <= 2 vblanks A -> B |
|---|---|---|---|---|---|
| 4002 | A padded to B | **+0.174** (spread 0.07, se 0.02) | +0.084 (se 0.005) | +0.128 (se 0.000) | 80.0% -> 79.4% |
| 4002 | B padded to A | **-0.029** (spread 0.12, se 0.04) | +0.125 (se 0.008) | -0.217 (se 0.005) | 81.8% -> 81.9% |
| 8491 | A padded to B | **+0.095** (spread 0.07, se 0.02) | -0.018 (se 0.007) | +0.127 (se 0.002) | 100% -> 100% |
| 4002 | natural (unmatched) | +0.348 | +0.101 | +0.273 | 81.7% -> 80.0% |
| 8491 | natural (unmatched) | +0.211 | +0.122 | +0.190 | 100% -> 100% |

Layout controls (the same A code, natural vs padded; no code change at all): 4002 tot -0.18, game -0.02, c3dcpu -0.14;
8491 tot -0.12, game -0.14, c3dcpu -0.06. Layout alone moves these buckets by 0.1-0.2 ms.

Bisect at 4002 (every arm padded to A's natural layout; deltas vs A):

| commit | tot | game | c3dcpu |
|---|---|---|---|
| d4d934f4 far band (actors) | +0.053 | +0.019 | +0.011 |
| e710533c far band (pickups, particles) | +0.093 | +0.058 | -0.042 |
| b0830670 drawdist menu | +0.117 | +0.062 | +0.051 |
| 6f6ed1bb fps cap | -0.148 | -0.019 | -0.188 |
| 5ccb597d still actors (= B code) | -0.029 | +0.125 | -0.217 |
| step 6f6ed1bb -> 5ccb597d (same layout class) | +0.118 (se 0.05) | **+0.145** (se 0.009) | -0.027 |

**Verdict: PASS.** No matched comparison shows a total frame-time cost above the ~0.15 ms noise band except the 4002
"A padded to B" arm (+0.17), and that one is carried by c3dcpu +0.13, which flips to -0.22 when the padding is applied
the other way round: a layout effect, not code (citro3d's CPU time cannot see the game commits). The 6f6ed1bb/5ccb597d
arms are the two whose replay sits 4 bytes off A (8-byte function alignment), which is the likely source of their shared
c3dcpu -0.19..-0.22 and `end` -0.2. The share of frames within 2 vblanks is unchanged (4002 ~80-82%, 8491 100%).

One residual signal is consistent: the **game thread at 4002 is +0.08..+0.15 ms after 5ccb597d** (still actors) under
both matchings, with se < 0.01. At drawdist 1 the still-actor path returns at `FarStillBegin` (no visual far clip), so
the only per-call work that is live at 1x is the `CART_PEEKING()` test added to every `CCacheEntry__ResetAge` (a global
load and branch on every cache-entry access) plus the `StartFrame` refactor of `AnimReceived`. It is below the pass
threshold and at the edge of the layout band (game moved 0.14 ms at 8491 from layout alone), so it is reported, not
bisected further. If it ever matters: count ResetAge calls per frame and price the test, or test `g_cartPeekOnly`
only inside the PEEK caller.

## JOB 2: the cost of 2x on the Old 3DS

Arms (all at drawdist 2.0; harness define `TUROK_HW_DRAWDIST=2`, which on f1608e89 also sets the old dev ceiling
`drawdistmax`, so A really renders at 2x: 4002 draws 124 -> 191 per frame):
A2 = f1608e89; B2 = cd4d4ac3; B2s = cd4d4ac3 with still actors off (throwaway `FarStillBegin` early return: the
e710533c-equivalent, i.e. far band without still actors, keeping the menu and fps-cap commits, which are inert here).
B at 1x and B at 1.5x for reference. Counters: far-band ACTORS entering the draw path per frame (fb), still actors
drawn per frame (still). The far band also draws pickups and particles (e710533c); those are not in fb.

| scene | arm | mean frame | fps | <= 2 vblanks | p95 | game | c3dcpu | draws | fb/frame | still/frame |
|---|---|---|---|---|---|---|---|---|---|---|
| 4002 | B 1x | 36.40 | 27.5 | 79.4% | 50.6 | 21.59 | 5.46 | 126 | 0 | 0 |
| 4002 | B 1.5x | 44.35 | 22.5 | 38.0% | 66.5 | 28.36 | 7.92 | 202 | 1.89 | 0.40 |
| 4002 | A2 (old code 2x) | 44.73 | 22.4 | 42.1% | 67.6 | 27.98 | 7.20 | 191 | 0 | 0 |
| 4002 | B2s (far band only) | 46.24 | 21.6 | 41.4% | 68.6 | 28.75 | 8.56 | 220 | 1.99 | 0 |
| 4002 | B2 (as merged) | 48.44 | 20.6 | 31.9% | 81.8 | 30.16 | 9.26 | 239 | 1.84 | 1.42 |
| 8491 | B 1x | 21.49 | 46.5 | 100% | 34.0 | 10.02 | 3.56 | 73 | 0 | 0 |
| 8491 | B 1.5x | 26.88 | 37.2 | 100% | 34.0 | 13.01 | 4.21 | 98 | 0.24 | 0.26 |
| 8491 | A2 (old code 2x) | 28.42 | 35.2 | 99.3% | 34.0 | 14.39 | 4.66 | 121 | 0 | 0 |
| 8491 | B2s (far band only) | 30.06 | 33.3 | 97.0% | 34.4 | 16.06 | 5.55 | 141 | 0.25 | 0 |
| 8491 | B2 (as merged) | 32.31 | 31.0 | 88.3% | 50.0 | 18.15 | 6.39 | 165 | 0.25 | 0.77 |

Per-round mean frame times agree within 0.2 ms (see `analysis/dq_j2_dist.txt`, `analysis/dq_j2b15_dist.txt`).

Deltas at 2x (distributions over the same route, not paired):

| scene | far band (B2s - A2) | still actors (B2 - B2s) | both (B2 - A2) |
|---|---|---|---|
| 4002 | tot +1.51, game +0.77, c3dcpu +1.36, +29 draws | tot +2.20, game +1.41, c3dcpu +0.70, +19 draws for 1.42 still/frame | tot +3.71 |
| 8491 | tot +1.64, game +1.67, c3dcpu +0.89, +20 draws | tot +2.25, game +2.09, c3dcpu +0.84, +24 draws for 0.77 still/frame | tot +3.89 |

A still actor costs ~1.0 ms (4002) to ~2.7 ms (8491) of game thread per drawn actor, i.e. a full actor draw plus the
instance save/restore. **Screenshot** (render frame 600, 8491 at 2x, left eye, `shots/`): with still actors on and off
the frames differ only in a 12x15-pixel patch, max channel difference 24/255: the still actor is a dark figure deep in
the fog, barely visible even at 3x brightness (`shots/dq_shot_zoom_pair.png`). At that frame it was costing ~2 ms.

**Recommendation for the Old 3DS slider.** Keep the default at 1x. 2.0 is not usable in a heavy scene (4002: 20.6 fps,
32% of frames within 2 vblanks, against 27.5 fps / 79% at 1x) and is marginal in a light one (8491: 31 fps, 88% within
2 vblanks). Recommend an **Old 3DS ceiling of 1.5x**: it holds 30 fps in the light scene (8491: 37 fps, 100% within
2 vblanks) but still drops the heavy scene to 22.5 fps (38%), so it is a "light scenes only" setting. If 2.0 stays on
the Old 3DS, turn still actors off there: they are the larger of the two new costs (+2.2 ms in both scenes) for an
almost invisible result; without them 8491 at 2x holds 33 fps / 97%.

## JOB 3: trig profile: a lookup table does not clear 0.5 ms

**(a) Census.** A throwaway build wrapped every game call of `sin`/`cos`/`sqrt` (defs.h maps these to sinf/cosf/sqrtf),
the direct `cosf` and `fmodf` calls, and the game's `acos` with a per-call-site counter (file:line, static slot per
site, 371 sites), dumped every 256 presents; rates are taken between present 512 and the last dump (1024-2560
presents). Linked math (ELF): `sinf`, `cosf`, `fmodf` from newlib libm; `acos` is the GAME's own 4K lookup table
(graphu64.c); `sqrt` is inline `vsqrt.f32` (-fno-math-errno is set); **no double math is linked (R4 holds)**;
the game calls no atan2/asin/tan at all.

| calls per present | sin | cos | acos (game table) | fmodf | sqrt (vsqrt) |
|---|---|---|---|---|---|
| 4002 (heavy) | 119.5 | 111.3 | 38.5 | 7.4 | 328.1 |
| 8491 | 58.6 | 54.7 | 22.9 | 1.7 | 139.2 |
| 0 (quiet) | 18.8 | 17.8 | 4.8 | 0.0 | 18.1 |

By file at 4002: romstruc.c sin/cos 54.5/55.5, ai.c 23.7/23.7, graphu64.c 20.9/13.7, audio.c 10.4/10.4, tmove.c 5,
camera.c 4/4 (sqrt: graphu64.c 217, unicol.c 66, audio.c 21, ai.c 19).

**(b) Device micro-benchmark** (same build, main thread at present 400, 100k iterations over fixed 1024-entry input
arrays, best of 5, svcGetSystemTick; identical to 0.1% across the three runs). ns per iteration, including the
~33.6 ns loop (load + dependent add); an empty non-inlined call costs 56.6 (so ~23 ns of call overhead):

| function | ns | | function | ns |
|---|---|---|---|---|
| sinf, x in [-pi, pi) | 458.7 | | 1024-LUT sin (inline, floor + lerp) | 296.4 |
| cosf | 458.1 | | 1024-LUT cos | 326.6 |
| sinf, x in [-20, 20) | 503.4 | | 1024-LUT sin, wide | 295.9 |
| sinf + cosf | 943.9 | | LUT sin + cos | 448.9 |
| fmodf(x, 2pi) | 467.9 | | LUT sin, non-inlined | 323.1 |
| atan2f | 999.2 | | LUT atan2 (octant fold + div) | 672.2 |
| acosf (libm) | 748.6 | | acos (game 4K table) | 355.1 |
| sqrtf (vsqrt) | 160.9 | | LUT max abs error | 4.7e-6 |

The table is only ~1.5x faster than newlib's sinf on the VFP11: its body is one dependent chain
(vmul, vcvt, vcvt, vcmpe + vmrs, vmov, vcvt, vsub, vmla) of ~80 cycles.

**(c) Estimate** = sum(calls x (libm - LUT)) per present, sin and cos only (acos is already a table, sqrt is hardware):

| scene | all sin/cos time now | saving, separate LUT calls | saving, paired sincos | 
|---|---|---|---|
| 4002 | 0.106 ms | 0.034 ms | 0.056 ms |
| 8491 | 0.052 ms | 0.017 ms | 0.028 ms |
| 0 | 0.017 ms | 0.005 ms | 0.009 ms |

Even if sin/cos cost nothing the heaviest scene would gain 0.11 ms. The benchmark is warm-cache; a cold-cache libm
call in the game is dearer, but the bound would have to be ~5x off to reach 0.5 ms, and the table would pay cache misses
too. **Verdict: well under 0.5 ms/frame; not worth porting (it would also desync the attract demo for nothing).** The
validating A/B was not run because the estimate is far below the 0.5 ms trigger.

Top call sites at 4002 (calls per present) and what they feed:

| site | function | calls | feeds |
|---|---|---|---|
| romstruc.c:3183 (sin+cos) | CGameObjectInstance__CalculateOrientationMatrix, BuildFromAxisAngle(m_RotY) | 35.6 + 35.6 | draw orientation, but its bounds corners set ANIM_INSTANCE_VISIBLE, which the next logic tick reads: **game state** |
| ai.c:8246/8247 (sin, cos), ai.c:8256 (acos) | AI_GetAngle | 17.0 x 3 | AI steering: **game state** |
| romstruc.c:8125 (sin+cos), :8123 (acos) | CInstanceHdr__GetGroundRotation | 15.0 x 3 | ground-tilt quaternion of instances: **game state** |
| graphu64.c:2087 (sin+cos) | CMtxF__PreMultRotateY (GetNodeBlendPos, AdvanceAccumulation, MoveToEndOfAbsoluteAnim) | 10.8 + 10.8 | node positions / root motion: **game state** |
| audio.c:1716/1717 (cos, sin) | SetSoundPosition | 10.4 + 10.4 | 3D sound pan only: **audio-only** |
| graphu64.c:1218 (fmodf) | NormalizeRotation | 7.4 | angle wrap: game state (not a table candidate) |
| ai.c:8316/8317 (sin, cos) | AI_GetAvoidanceAngle | 6.7 + 6.7 | **game state** |
| graphu64.c:669/670/680/681 (acos, sin) | CQuatern__BlendThreshold (slerp) | 2.4 each | animation blending: game state (node positions) |
| graphu64.c:2006/2007 | CMtxF__RotateY | 2.1 + 2.1 | mixed (matrix helper) |
| tmove.c:2481/2482 | player movement | 1.0 + 1.0 | **game state** |

About 85-90% of the sin/cos calls feed game state; only the audio pan (~9%) and the camera (~3.5%, which itself feeds visibility) are presentation-side.

**Sibling implementations (not copied):** Forsaken `forsaken_core/src/math/new3d.h` + `new3d.cpp`:
`fast_sinf(float)`, `fast_cosf(float)`, `fast_sincosf(float, float*, float*)` (static inline, 1024 entries over
[0, 2pi) + 1 guard, linear interpolation, `trig_table_init()`), the origin of the other two. T2K
`t2k_core/src/game/math_lut.h/.cpp`: `fastSin`, `fastCos`, `fastAtan2` (octant-folded atan table), init once at boot,
documents error growth with |rad|. mdk-sdl `mdk_core/src/util/math_lut.h/.cpp`: `fastSin`, `fastCos`, atan table
(`g_sinTable`, `g_cosTable`, `g_atanTable`). The benchmark's inline table mirrors Forsaken's `fast_sinf`.

## Reproduce

`run-data/o3ds_device_queue_2026-12-17/tools/`: `dq_mkarm.sh NAME COMMIT [pads]` (throwaway worktree + harness overlay +
zones off), `dq_mkpadded.sh NAME COMMIT REFARM` (auto-pads to REFARM's layout), `dq_patch_cnt.sh` (fb/still counters,
`DQ_STILLOFF=1` disables still actors), `dq_patch_trig.sh` + `dq_bench.c` (trig census + micro-benchmark),
`run_matrix.sh` (serial, interleaved, guarded), `sl_ana.py` (paired), `dq_dist.py` (distributions), `dq_trig*.py`.
