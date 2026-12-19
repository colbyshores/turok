# Render thread on New 3DS: not built (decision record, 2026-12-19)

**Decision (owner, 2026-12-19): document and move on. No render thread.**

- New 3DS only was the plan. The census below stopped before any code: the estimate (~650-910 lines) exceeds
  the ~500 limit, the resource-lifetime rules assume one frame in flight, and the modelled gain in heavy scenes
  is 0 ms (GPU-bound). The New 3DS numbers are scaled from Old 3DS timings; nothing was measured on a New 3DS.
- Tried before on Old 3DS: `docs/perf/RENDER_CORE2_RESULT_2026-12-15.md` on branch `exp/render-core2-audit`
  (worker behind `render_thread 1`, commit 14dd23d0): 27 % fewer frames, parked for a New 3DS revisit. This is
  that revisit.
- Reopen only with a New 3DS frame-stats log (`perf_readout`) showing CPU ms well above GPU ms in heavy scenes.
  The cheaper lever to study first is recording before `C3D_FrameBegin` (section 6); it touches the Old 3DS, so
  it is the owner's call.

Raw profile files: `run-data/render_thread_2026-12-19/profile/` (not committed).

---

# New 3DS render thread: census before code (2026-12-19)

Branch `exp/n3ds-render-thread` from `5cf43055` (feat/graphics-all), worktree `wt_rthread`. No code written.
Brief: move the draw submission to core 2 on the New 3DS, Old 3DS inline and unchanged, one copy of the
submission code, documented; stop and report without building if a stop rule trips.

## 0. Outcome: STOPPED at the census. Three stop rules trip; a fourth finding removes most of the prize.

| stop rule | verdict | why (section) |
|---|---|---|
| needs a second renderer copy or #ifdef forks through drawing code | **does not trip** | the same functions would run, only on another thread (§4) |
| more than about 500 lines | **trips** | ~650-850 lines of code before docs, about half of it inside the residency / ownership / retire machinery, not in one module (§5) |
| the shared-data list cannot be guarded cleanly | **trips** | 11 of the 27 rows (8-17 and 23) need the backend's resource rules or the frame glue rewritten for two frames in flight (texture eviction and frame hold, owner ledger, residency stamps, retire lists, in-place morph vertices, registry growth). The Old 3DS inline path runs those same rules, so either they change on the Old 3DS too, or they fork by mode (§3) |
| state hash cannot stay identical | **does not trip, with one caveat** | everything the pass writes is render-side. Exceptions: the sun probe answers one frame later (render-only `sun.m_Opacity`), and texture residency timing moves (it feeds only the exact section fast path). dettick should stay identical. Not proven: nothing was built (§3, rows 19 and 9) |
| (finding) the moved pass cannot overlap the GPU | **removes most of the gain** | citro3d has one command buffer, reset by `C3D_FrameBegin`, which waits for the GPU (`lib/citro3d/source/renderqueue.c:163-176`). The 9.24 ms record pass runs after that wait, while the GPU is idle. On core 2 it still runs while the GPU is idle. The game phase already overlaps the GPU today. So the thread wins only when game > GPU + submission. With the Old 3DS zones scaled to a New 3DS, the heavy scenes come out GPU-bound and the modelled gain is 0 (§2) |

The work that would let core 0 *and* the GPU both saturate is not a thread. It is recording the frame
before `C3D_FrameBegin`, so the record overlaps the GPU's previous frame. That is a single-thread reorder with
a second streaming VBO (+1.5 MB linear). It would help the Old 3DS as well, and it changes the Old 3DS, so it
needs the owner's decision (§6). A render thread is worth building only after that reorder, and only if the
New 3DS frame-stats log shows CPU-bound heavy scenes (§7).

## 1. The frame today (one core; file:line on 5cf43055)

```
core 0:  [game N+1: UpdateGAME = sim + draw build + STAGING (records into s_native_draws)]
         SendGraphicsTask -> scSendCommand -> osSpTaskStartGo -> turokGfxRun            (turok_gfx.c:100)
             tgfx_native_frame_open -> gfx_citro3d_start_frame                             (gfx_citro3d.cpp:1104)
                 [30 fps cap: C3D_FrameSync] C3D_FrameBegin(SYNCDRAW)  <-- waits GPU(N) + VBlank
                 tgfx_c3d_retire_drain  (frees spans/images retired before now)            (01_pool.inc:139)
                 sunProbeHarvest        (CPU reads the D24S8 stencil of frame N)           (gfx_citro3d.cpp:1076)
                 tgfx_c3d_native_frame_reset: owner release, s_tex_hold++, texpool frame
                     (LRU trim/evict), span reclaim, plan pool reset                       (09_retained_material.inc:270)
             tgfx_native_replay_all -> per record: apply state, lights, tgfx_draw_mesh_mvp
                 = RECORD into sCmds / sNatDraws / streaming VBO ("stage" zone 9.24 ms)    (07_stage_replay.inc:492-633)
         osViSwapBuffer (pacing, realstep)                                                 (os_shim.c:319)
             turokGfxEndFrame -> gfx_end_frame
                 gfx_citro3d_end_frame: per eye replayRange = EMIT GPU commands, stereo list
                     resubmit, bottom screen ("end" zone)                                  (gfx_citro3d.cpp:1320)
                 gfx_citro3d_finish_render: C3D_FrameEnd(0) -> GPU starts frame N+1        (gfx_citro3d.cpp:1464)
             tgfx_native_end_frame: rewind staging, fx end, owner flush (destroys handles) (05_frame.inc:277)
             turokHdFrame: finished HD reads become GPU images                              (turok_gfx.c:120)
             turokGfxStartFrame -> gfx_start_frame -> gfx_3ds_handle_events:
                 aptMainLoop (HOME/sleep/quit), input scan, 3D slider + stereo latch       (gfx_3ds.c:210)
GPU:     frame N+1 runs from C3D_FrameEnd through core 0's game N+2 phase.
```

Threads that exist: main (core 0), audio (core 1, 256 KB), HD pack reader (core 0, prio+1, runs only while
main blocks, `08_hdtex.inc:511`), linear-heap side thread (`linheap_3ds.c:238`), libctru's GSP event thread,
ndsp, the updater worker (when built).

## 2. What would move, how big it is, and what it could gain

The pass a render thread takes is everything from `C3D_FrameBegin` to `C3D_FrameEnd`: frame reset, record
(`stage`), emission (`end`), FrameEnd. It is citro3d code; the host cannot run it.

**Old 3DS device zones** (`hd_textures_device_2026-12-18/REPORT.md`, dd 2, HD on, stereo on, slider max,
timedemo, same 1024 logic frames; `stage` from the TF20 zone runs, `graphics_all_2026-12-18/REPORT.md` S4):

| scene | fps | game ms (stays on core 0) | replay ms (FrameBegin wait + frame reset + record) | end ms (emission + FrameEnd + tail) | GPU draw ms | moved CPU (replay - wait + end), est. | moved share of the frame |
|---|---|---|---|---|---|---|---|
| 2000 | 58.9 | 4.40 | 10.70 | 1.78 | 7.46 | ~6-8 (the replay bucket here is mostly the VBlank wait) | ~35-45% |
| 4002 | 25.1 | 21.09 | 12.76 | 5.94 | 11.57 | ~16-17 | ~40% |
| 4008 | 23.9 | 25.49 | 11.50 (stage 9.24 in the zone run) | 4.78 | 11.60 | ~14-15 | ~35% |
| 7999 | 31.6 | 16.11 | 10.52 | 4.93 | 10.98 | ~13-14 | ~42% |

The wait inside `replay` is not split out in these runs. "est." takes it as 1-2 ms in the CPU-bound heavy
scenes, and most of the bucket at 2000. c3dcpu (FrameBegin return to FrameEnd) in the older B2 run at 2000:
p50 6.4 ms, p90 17 ms.

**The timing model.** Let G = game (core 0), C = the moved CPU pass, P = GPU draw.
- Today: the GPU of frame N runs during game N+1, and FrameBegin(N+1) waits for it. Then C runs while the GPU
  idles, so T_now = max(G, P) + C.
- With a render thread, core 2 runs wait, then C, then FrameEnd. The GPU still cannot start N+1 before
  FrameEnd(N+1), and C still cannot start before the GPU finishes N (one command buffer). So
  T_thread = max(G + handoff, P + C).
- Gain = T_now - T_thread:
  - C when G >= P + C;
  - G - P when P <= G <= P + C;
  - **0 when G <= P.**

**Old 3DS, if it had a core 2** (it does not; illustration only): 4008: max(25.5, 11.6) + 14.5 = 40.0 ms ->
max(25.5, 26.1) = 26.1 ms. That is a real win, because the Old 3DS is CPU-bound.

**New 3DS: no device data exists.**
- Assumptions:
  - CPU work scales by s = 2.0-2.7x. 804 vs 268 MHz plus L2, but the measured fetch-stall share (27-39%)
    and FCRAM contention do not scale with the clock.
  - The GPU does not scale (same PICA200 clock), so P is unchanged. The rows above already include stereo.
- At s = 2.5:
  - 4008: G 10.2, C 5.8, P 11.6. T_now = 11.6 + 5.8 = 17.4 = T_thread. **Gain 0.**
  - 4002: G 8.4, C 6.6, P 11.6. **Gain 0.**
  - 7999: G 6.4, C 5.4, P 11.0. **Gain 0.**
- At s = 2.0: 4008 G 12.7, C 7.3. T_now 19.6 -> T_thread 18.9. Gain 0.7 ms, and both are still past the 16.7 ms
  VBlank, so the frame rate does not move.
- At s = 1.5: 4008 gain 5.4 ms (26.1 -> 20.7), but both are still in the 30 fps slot.
- With VBlank quantization, the thread changes the frame rate only where it pulls a frame across 16.7 or
  33.3 ms.
- This agrees with the owner's report that on the New 3DS the GPU and memory share of the frame is larger.

**Latency.** +1 frame of input-to-photon in every mode where the thread overlaps anything. Frame N's record
runs during game N+1 instead of before it. 16.7 ms at 60 fps, 33.3 ms at 30.

**Host model** (callgrind ARM11 cache model, `TUROK_FAR_SPLIT=1`, the PROFILE.md method): §8. It measures
what the host can measure: the game window that stays on core 0, and the portable half of the submission
window. The 3DS record and emission (`tgfx_draw_mesh_mvp`, `replayRange`) are citro3d code and are not in it.

## 3. Shared data: every piece touched by both the moved pass and code outside it

"Outside" = core 0's game + staging of frame N+1, the frame glue around the present, other threads.
"Make safe" says what a correct render thread would need. **Old 3DS impact** says whether that fix also
changes the inline path.

| # | data / operation | touched by the moved pass | touched outside it | owner today | how it would be made safe | Old 3DS impact |
|---|---|---|---|---|---|---|
| 1 | staged records `s_native_draws` (realloc on growth) | read by `replay_all` | written by staging (core 0) | main | double buffer, swapped at the handoff (ownership transfer) | none if the 2nd set is allocated only when threaded |
| 2 | light side pool `s_lightpool`, dynamic vertex pool `s_dynpool` | read at replay (by offset) | written by staging | main | same double buffer | as 1 |
| 3 | batch tail `s_tail`/`s_tail_rec`, watermark, `s_replay_screen`, bottom users/owner, scene-copy extent, sun-probe NDC, frame clear `s_fc` | read at replay / end | written by staging | main | move into the per-frame packet | none (layout change only) |
| 4 | per-task replay batches (m_Task + m_LineTask; the tail is per batch) | replays each batch | staging between the batches | main | the packet keeps the batch watermarks; core 2 replays them in order | none |
| 5 | `g_turok_warp_zoom` | read in end_frame (eye transform) | written by camera.c:1129 | main | capture into the packet | none |
| 6 | stereo level/active, eye shear cfg | read in end_frame and replay (stereo X cull) | latched in handle_events, read by the stage cull | main | capture into the packet | none |
| 7 | render cfg toggles (`renderstub`, `c3ddiet`, fx_*, `g_turok_fx_*` params) | read per draw | written by the menu, fx sources | main | capture per frame, or accept a one-frame word race (benign) | none |
| 8 | **texture registry `s_textures` (realloc on growth, 03_textures.inc:254, :362)** | read per draw (bind, `ok`, uv scale) | create/hydrate/evict/release by the texture loader, onscrn, HD frame | main | a join before any growth (a quiesce hook at each realloc), or preallocate when threaded | quiesce: none. Preallocation: memory, threaded only |
| 9 | **texture residency: LRU stamps (`tgfx_resid_use` at record, 09_retained_material.inc:263), MIN_AGE 2, frame counter `s_texpool_frame`, eviction in `c3d_texpool_admit` (build) and `c3d_texpool_frame` (frame reset)** | stamps at record; runs the frame reset/trim | build-phase admit evicts LRU images; build stamps C3D_TEXPOOL_NEXT | main | the stamps race. Eviction must assume two frames in flight (MIN_AGE 3 when threaded). The frame reset moves to the join point or becomes thread-private. **Changes the residency rules.** | yes: the reset moves on Old too, or MIN_AGE/reset placement forks by mode |
| 10 | **frame texture hold `s_tex_hold` + `c3d_tex_free_image` (01_pool.inc:296: free now unless held THIS generation)** | holds at record | eviction/release in build frees immediately | main | "held" must cover generations N and N-1, or an image the GPU/core 2 still reads is freed under them | rule change on both, or a mode fork |
| 11 | **owner ledger `s_ownrefs` (realloc, 02_ownership.inc:127): `tgfx_owner_adopt_as` at record (c3d_tex_hold)** | adopts at record | owner_begin/end/adopt in geometry.c, textload.c, onscrn.c; flush at end of frame | main | no lock today. Lock every ledger call, or move the frame adopt to stage time (changes the "release queued at reset, refs drop at the following flush" timing) | yes |
| 12 | residency ledger records (`tgfx_resid.c:45` realloc on track) | `tgfx_resid_use` writes | track/untrack/trim on create/evict | main | the same join-before-growth hook; the stamps as in 9 | as 9 |
| 13 | **retire lists `s_retire` (spans) and `s_tex_retired` (images)** | drained after FrameBegin | pushed by build: mesh update/release, eviction, `c3d_ret_shed` | main | epoch split. The drain may free only what was retired before this frame's handoff, because an item retired during build N+1 may be named by frame N's records. Swap the lists at the handoff. | none if the swap is a no-op inline |
| 14 | **mesh registry `s_meshes` (realloc 04_meshes.inc:26), `exp` spans, bounds** | read at record (expansion source, span, bounds) | create in build (sections, shadow, map, heat, sunlight copies) | main | join before growth (as 8) | as 8 |
| 15 | **morph destinations: `tgfx_mesh_update_verts` memcpy into `verts` IN PLACE (04_meshes.inc:132), geometry.c:3654** | the record expands `verts` into the streaming VBO | core 0 rewrites them for N+1 while core 2 expands them for N: torn, mixed-frame vertices | main | a second `verts` per morph mesh (threaded only), or capture the morph verts into the dyn pool at stage | memory only when threaded, but a second write path |
| 16 | `tgfx_mesh_release` linearFrees `verts`/`idx` immediately (04_meshes.inc:146) | the record reads them | owner flush / heat retire release them | main | route through the retire list when threaded | mode branch in release |
| 17 | heat-warp mesh retire age (`s_fxh_retire_age >= 2`, 09_fxheat.inc:820) | heat records read the meshes | the fx code ages and releases them | main | the age must count frames in flight (3 when threaded) | parameter |
| 18 | plan pool / retained materials (per frame, reset at frame reset) | written at record | none outside | main -> core 2 | moves with the pass | none |
| 19 | sun probe `sSunProbe` (gfx_citro3d.cpp:1030-1101) | records, submits, harvests | `gfx_citro3d_sun_probe_take` from sun.c during build (`c3d_ctx_gpu_idle` + harvest) | main | hand the result back in the packet; it then lands one frame later | none in result; `sun.m_Opacity` lags +1 frame |
| 20 | bottom screen keep/holds/lit (gfx_citro3d.cpp:1013-1019, :1417-1433) | end_frame reads keep, writes holds/lit | map.c:1786 `tgfx_bottom_keep` reads holds; handle_events reads lit (backlight) | main | keep travels in the packet; holds/lit come back at the join | none |
| 21 | streaming VBO `sVbo` (1.5 MB), `sCmds`, `sNatDraws`, citro3d context + command buffer | all of them | none outside (core 0 calls no C3D_* during build) | main -> core 2 | move with the pass. The single cmdBuf is why it cannot overlap the GPU (§2) | none |
| 22 | texture uploads (CPU tile + `C3D_TexFlush` = GSPGPU_FlushDataCache; no GX queue) | none | build, HD frame | main | safe: no command-queue use on core 0 | none |
| 23 | **APT: `aptMainLoop` in handle_events; citro3d's own APT hook (`lib/citro3d/source/base.c:36`) waits the render queue on suspend and marks the whole context dirty on restore** | core 2 owns the context | main thread runs aptMainLoop and the hooks | main | core 2 must be idle around aptMainLoop: join, then handle_events, then handoff. That reorders handle_events before the submission. The quit path joins before `gfx_3ds_close`. | order changes on the Old 3DS unless forked by mode |
| 24 | pacing: VBlank wait + 30 fps cap (`C3D_FrameSync`, gfx_citro3d.cpp:1143); realstep and the fps cap measure presents on core 0 (os_shim.c:319-) | the wait moves to core 2 | realstep/cap still timestamp core 0's swap | main | core 0's swap interval becomes the join cadence; average rate is the same | none |
| 25 | HD pack: `turokHdFrame` makes GPU images at end of frame; the reader runs on core 0 only while main blocks | none directly (images used next frame) | registry/ledger as 8/11 | main + reader | covered by 8/11. Pop-in timing changes: main blocks at the join instead of in FrameBegin | none |
| 26 | instrumentation: HWI zones (`stage`, `eyeL`, `eyeR`) are one global ring; watchdog `g_turok_phase`; `turokGfxRenderFrame` counter (read by `c3d_ret_shed` and diagnostics) | written on core 2 | written/read on core 0, audio watchdog | main | per-thread zone ring or zones off on core 2; phase per thread; the counter in the packet | none |
| 27 | audio (core 1), updater worker | none | none | own threads | no interaction; the updater and HD shutdown must join before C3D_Fini, as today | none |

Rows 8-17 and 23 are why "guarded cleanly" fails. They are not one module with hooks. They are changes inside
`01_pool.inc`, `03_textures.inc`, `04_meshes.inc`, `09_retained_material.inc`, `02_ownership.inc`,
`tgfx_resid.c`, `09_fxheat.inc` and the frame glue. Today these files encode **one frame in flight**:
- MIN_AGE 2;
- free immediately unless held this generation;
- drain everything at FrameBegin;
- release the frame owner at reset;
- heat age 2.

A render thread makes it **two**. Each rule then changes on the Old 3DS too, or forks by a runtime mode
inside resource code. The owner ruled out both ("Old 3DS must not be affected"; "not a separate
architecture").

Verification gap. The host builds the GL backend, not `c3d/*.inc` or `gfx_citro3d.cpp`. A host pthread behind
the same seam would exercise rows 1-7 only. It could not exercise the races in rows 8-17, so ThreadSanitizer
on the host would not see them. A GL worker thread would also need a shared EGL context: GL objects are
created during the build on the main thread. The only test of the real races is the device. Mandarine runs
guest threads time-sliced, so it is a weak race detector.

## 4. Why the "one copy" condition itself would hold

Nothing in the drawing code would fork. The moved pass is the existing functions (`turokGfxRun`'s
`frame_open` + `replay_all`, `gfx_end_frame`, `finish_render`), called from a worker instead of inline. The
inline path (Old 3DS, thread creation failed, `render_thread 0`) would call the same functions at the same
place. The conflict is not the drawing code. It is the resource-lifetime rules in §3.

## 5. Size estimate

| part | lines |
|---|---|
| module: thread on core 2 (stack ~32 KB: the deepest path is replay -> plan -> apply; prio main-1), LightEvent pair, packet, join, fallback, shutdown, APT join, R1 FPSCR check, cfg key, stats | 180-220 |
| staging double buffer (rows 1-4): pointer-swapped struct over ~15 statics across 04/05/07 | 80-120 |
| packet captures (rows 5-7, 19, 20, 26) | 50-70 |
| registry growth quiesce (rows 8, 12, 14, owner ledger): ~8 realloc sites | 30-40 |
| two-in-flight residency / hold / owner timing (rows 9-11) | 80-120 |
| retire epochs (row 13), mesh release (16), heat age (17) | 40-60 |
| morph vertices (row 15) | 40-70 |
| frame-glue reorder (row 23, 24) | 20-30 |
| menu row (New 3DS only) + cfg key + perf.log settings field | 30-40 |
| host pthread seam + shared EGL context + TSan stress | 100-140 |
| **total (code, before docs)** | **~650-910** |

## 6. What would actually saturate core 0 and the GPU (not built; needs an owner decision)

1. **R0: record before `C3D_FrameBegin`** (single thread, both consoles).
   - Today `turokGfxRun` waits for the GPU and then spends `stage` (9.24 ms Old 3DS) recording into
     `sCmds`/`sNatDraws`/the VBO while the GPU idles.
   - Only the emission (`end_frame`) needs the command buffer. If the record runs first and FrameBegin moves to
     the head of `end_frame`, the record overlaps the GPU's previous frame on the SAME core. T becomes about
     max(G + record, P) + emission instead of max(G, P) + record + emission.
   - Prerequisites:
     - a second streaming VBO (+1.5 MB linear), because the GPU reads the VBO of frame N-1 until FrameBegin;
     - the frame reset (texpool frame, owner release, plan pool) split. The plan pool reset goes before the
       record. The owner release, the drain and the eviction stay after FrameBegin, because the record of
       N+1 now coexists with the GPU's frame N.
     - The hold rule therefore needs two generations, as in §3 row 10. That is still a rule change, but on
       ONE thread: no races, and the host's single-thread gates (golden, dettick) cover it.
   - It changes the Old 3DS: memory, plus where the frame reset runs. So it is the owner's call.
   - Its gain is min(record, max(0, P - G)) per frame. That makes it a New 3DS win, where P > G is
     expected. It is a small one on the Old 3DS heavy scenes, where G > P. Not measured; it needs its own
     census.
2. **R1: then a render thread** (New 3DS only) that does record + emission on core 2. Only R0 makes the
   thread's record overlap the GPU. Even then it inherits every row of §3.
3. **R2: two citro3d command buffers** (vendored `lib/citro3d`): emission of N+1 while the GPU runs N.
   - Costs another x16 command buffer (~3 MB linear: `C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 16)`, gfx_3ds.c).
   - Makes the §3 rules three frames deep. Not recommended.

## 7. What would decide it on the owner's New 3DS (no build needed beyond the frame-stats log)

The perf_readout agent is adding `perf_readout 2` -> `sdmc:/3ds/turok/perf.log`: fps, worst frame, CPU ms,
GPU ms, frames > 33.3 ms, and the settings. Per scene the owner already plays (4002, 4008, 7999, 2000), stereo
as he plays it, dd 2:
- If **CPU ms (game) <= GPU ms**: the scene is GPU-bound. A render thread gains 0 there (§2). R0 also gains
  nothing on the GPU side; only fewer GPU draws help.
- If **CPU ms > GPU ms + submission ms** (submission = replay - wait + end, if the log splits it): a thread
  could gain up to the submission ms. Then R0 first, R1 second.
- The settings line should name the key exactly `render_thread` if this is ever built. It was not, so this
  branch adds no key and no menu row.

## 8. Host profile (callgrind ARM11 model, PROFILE.md method)

(see the table appended below; same build for every arm: `5cf43055`, `GFX=egl` release, HD pack beside the
binary, `TUROK_FAR_SPLIT=1`, dd 2, fx off, fake input 7, per frame = (700 - 300 presents) / 400)

| scene | game window, portable (stays on core 0) | PROFILE.md base `1d26cf56` | submission window: portable half (`replay_all` loop, `apply_state`, lights, `frame_open`) | submission window: host GL backend (not the 3DS) | staged records replayed / frame |
|---|---|---|---|---|---|
| 4002 | **16.02 ms** (Ir 916k, I1 16.3k, D1 9.6k) | 15.71 | **1.85 ms** (Ir 19.9k, I1 3.1k, D1 1.7k) | 199.9 ms (GL driver; meaningless for the ARM) | 139 (126 mesh, 6 dyn) |
| 8491 | **21.49 ms** (Ir 1405k, I1 18.4k, D1 12.7k) | 21.22 | **2.52 ms** (Ir 27.5k, I1 4.2k, D1 2.3k) | 236.6 ms | 206 (168 mesh, 12 dyn) |

Reading:
- The game window matches PROFILE.md within 2% (the newer tree adds the map/graphics-all work).
- The portable half of the moved pass is 1.9-2.5 ms in the model, 10-12% of the game window. Its per-record
  `apply_state` alone is 1.2-1.6 ms (I1 misses).
- The 3DS-specific part of the moved pass is the c3d record (`stage` 9.24 ms at 4008 on the Old 3DS) plus the
  emission (`end` 4.8-5.9 ms). That is citro3d code the host cannot run, so the "after" number on core 0 could
  only be the game window: 16.0 / 21.5 ms model, against today's game + submission.
- **Handoff overhead (not built, estimate):**
  - one LightEvent signal + one wait per frame: two kernel calls, a few us each;
  - a pointer swap of the staging set;
  - core 2's first read of ~35-50 KB of freshly written records (206 x 164 B + lights + dyn verts) through the
    shared L2: ~0.05-0.1 ms on the New 3DS.
  - The real overhead would be the join stall whenever core 2 is behind, and that stall is the whole of the
    GPU-bound case (§2).
- Files: `profile/ana_w4002.txt`, `profile/ana_w8491.txt`; scripts `profile/cg_rt.sh` (windows: `game` =
  UpdateGAME minus the nested SendGraphicsTask; `sub` = SendGraphicsTask) and `profile/sub_ana.py`. Raw
  callgrind outputs: `/tmp/claude-1000/s/013383912527/scratchpad/rt/cg/`.
- The osViSwapBuffer toggle collected nothing on the host EGL build. Its 3DS work (`gfx_citro3d_end_frame`,
  FrameEnd) is citro3d anyway.
