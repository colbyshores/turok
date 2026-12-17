# Negative results (not committed to the product code)

## N1 LoadTexture unchanged-texture fast path (host-ranked 15% at 8491)
Host callgrind put CTextureLoader__LoadTexture at 15% self (63k Ir/frame, dominated by the decode's per-byte FNV hash).
That is a HOST BACKEND ARTIFACT: on host 887 of 1008 calls decode (the GL backend evicts and `invalidates` 29k times),
whereas on the Old 3DS the identity cache hits 98.6% (txidc hit/calls: 8491 15257/15475, 4002 12800/12941, 3996
4344/4440, 4002/f0 9812/10247), so decodes are rare. The remaining overhead is the view construction on calls that do not
decode; the engine's own statics already skip ~24% of calls (totalLT vs txidc calls), so a fast path would save ~2
calls/frame. Built, identity-gated (dettick DIV2/3, 16/16 goldens, state hash 0/348 on 5 warps x 2 inputs) and then
abandoned: no device-relevant gain. LESSON: a host-profile ranking is only valid for engine-level code that does not
depend on the GL backend's residency behaviour; check the device counter (txidc, vboretain, ...) before building.

## N2 CCartCache__ResetAge relink reduction (host-ranked 9.4% at 4002)
~1000 ResetAge calls/frame (GetData 693, RequestBlock 306), ~36 Ir each; the head case already early-outs (PERF 23). The
remaining cost is genuine move-to-front relinks. Skipping a relink for entries near the head would change the LRU
ORDER, and eviction takes the list TAIL (cart.c ~1403-1412), so the order is observable as which entry is replaced:
not identity-preserving. Not built. Possible safe variant (not done): reduce the NUMBER of distinct-entry touches per
frame at the callers (e.g. DrawPart's GetData per node), which needs per-caller proof that the age and order effect is
unobservable.

## N3 #14 instance-collision candidate narrowing (not built; ranked below threshold)
CCollide__InstanceCollision is 5.0k Ir/frame exclusive at 8491 (2.2% of the host model, ~0.07 ms at 268 MHz upper bound)
and CCollide__RegionCollision/Collision3 are dominated by region traversal, not the instance list. The full-list scan
cost is bounded by the collision-list size (high-water 26 of 1024 on the tested warps). Even a perfect index cannot
reach the 0.1 ms device threshold; correctness risk (hit ordering, redirections) is not justified.

## N4 turok_nmtx_mul / MV x P per draw (host-ranked 11-13% at 4002)
~230 multiplies/frame (turok_native_mtx_get_mp ~148 + walk_matrix ~83). The multiply is already unrolled and bit-identical
to the rolled loop; an MV x P cache was tried on the Old 3DS earlier and failed (spec "already tried"); any algebraic
shortcut (pre-multiplying by P once per node) changes the float evaluation order and so the staged bytes. Not built.

## N5 #16 actor-model bounds decode cache (Qwen draft 962daab -> 63ecb18; REVERTED)
Host: exact (verifier 246597 compares, 0 mismatches, self-test trips) but host callgrind showed the per-call cost UP
(+5.3% Ir/call: the hit path still reopens the indexed set to get the block address for validation, costing about what the
decode cost). DEVICE (paired, c13 -> c16, identical draws): 1x game +0.05/+0.18/+0.03/+0.15 ms, cpu +0.28/+0.41/+0.06/+0.44
(8491f7/4002f7/3996f7/4002f0); 2x game +0.20/+0.28/+0.18, cpu +0.42/+0.81/+0.20. Every row worse. The stage/env rows
also rose (+0.16..+0.48) although #16 does not touch them: the build adds a 17 KB .bss table, i.e. the layout shift seen
in the f12 control. Reverted (history kept: 63ecb18 + its probe fix 91ac198, reverted). Lesson: caching a decode that
costs ~40 cheap instructions loses to the validation needed to trust it.

## N6 #04 geometry part-directory cache (Qwen draft e950689 -> 101c384; REVERTED)
Host: exact (verifier 12/12 runs 0 mismatches, self-test trips) but host callgrind model +3% (4002) and a 22 KB direct-mapped
table with ~18% misses (4126/22850 at 8491; every miss = original walk + resolve). DEVICE (paired c16 -> c04, identical
draws): 1x game +0.21/+0.39/+0.34/+0.32 ms and cpu +0.73/+0.94/+0.63/+0.36 (8491f7/4002f7/3996f7/4002f0); 2x 8491f7 game
+0.17 cpu +0.42. Every row worse; the stage/env rows are flat (-0.03..-0.13), so the loss is in the code itself, not
layout. Reverted. DeepSeek review notes kept for any later attempt: direct-mapped ping-pong, resolve after the draw,
key on partIndex not nPart. Lesson (with N5): directory/decode caches over cart data lose on the ARM11 because the
validation re-reads as many words as the walk it replaces; only a design that skips the walk entirely (per-geometry
pre-decoded arrays created at decompression time) could win, and that needs a cart-cache lifetime hook.

## Findings triaged as PRE-EXISTING (not introduced by this branch; recorded, not changed)
- MiniMax#2 paused animation events: base SendAnimEvents evaluates the same non-empty window [frame, frame+frame_increment) on every
  paused logic tick (frame_increment stays positive; Advance returns before moving the frame). #17 only skips EMPTY windows.
  Latent port bug at 8dae0df; fix would be `if (GetApp()->m_bPause) return` in SendAnimEvents (needs a gameplay check: boss pause
  functions, cutscene events). Candidate for the owner.
- MiniMax#4 NULL origin region in CastYeThyRay: base treats a NULL current region as a zero-collision (clear) ray as well;
  B4 only rejects corrupt corner pointers (its scope). Fix would reject NULL as not-visible but changes AI sight at region-less actors.
- MiniMax#6 a copied player turok.cfg with `drawdist 2` boots a New 3DS at 2x (visual only; gameplay stock). Documented; the
  New 3DS 2x ceiling is unmeasured.
- MiniMax#1 (#02 relocation fallback restores the tick's lists): the BASE render-only path rebuilt into the lists and then
  restored the saved tick lists too (scene.c 8dae0df:2700-2725), so a section evicted between tick and present left the same
  stale pointers before this branch. #02 does not widen it (a relocated section sends it to exactly that old path), and the
  section re-request ages keep sections resident in practice (host: fallbacks=0 over all warps). Same class as DeepSeek F3.

## N7 #12 animated-instance side list (Qwen builder; census-only commit a8a6531 -> cherry-picked)
Census (12 runs, 6 warps x inputs 7/12, per-present means): the first cheap test (m_pceObjectInfo != NULL) skips 0.0% of slots in every run
(init% = 100: 10-288 slots walked, all initialized), while has_anim is only 2-43 of them. A side list keyed on the initialized flag
would contain every slot and add an indirection; keying on the animation predicate is ruled out by the item (membership must stay a
conservative superset: initialized actors whose animation has not started, or whose tick transition has not run, still go through the
overlap/active checks). The per-slot cost is touching a large CGameObjectInstance struct, which the full walk and an index both pay.
No implementation possible with equal behaviour that removes struct touches => documented negative; census (host-only, env
TUROK_INSTSCAN_CENSUS) kept for future use. No device run (no code path changed on device).

## N8 #28 particle texture-preparation reuse (not built; crossfade + native-handle fixes kept)
Host callgrind attributes 13.5% of DrawGAME to CParticle__Draw at 8491 (0.2% at 4002), but 4.0M of that is CTextureLoader__LoadTexture's decode hash:
the same GL-backend artifact as N1 (host: 887/1008 calls decode; Old 3DS identity cache hit rate 98.6%: txidc 15257/15475 at 8491). The rest
(CParticle__Calc.., stage) is 0.2M Ir/frame. With ~1 particle draw per frame on the device scenes there is nothing to reuse that a
validated cache would beat (N5/N6 lesson). Reuse cache not built; the two correctness parts of the item are implemented (see the #28 commit).

## N9 #21 reuse grid-directory/section views across consumers (measured; not built)
Host callgrind (16 KB I1/D1, 300-frame deltas, warp 4002): CScene__GetGridSections is called 446x per 300 frames (1.5/present: one collision-list
query + one environment query, plus the #01 band's at 2x), inclusive 354k Ir total = ~1.2k Ir per frame = 0.07% of the frame model (~0.005 ms at 268 MHz
upper bound); its D1 misses are 8.5k per 300 frames. The directory parse the item would deduplicate is five CUnindexedSet constructions of tiny
float arrays that are resident. Even a perfect reuse is two orders of magnitude below the 0.1 ms device threshold, and the cached views would need the
same validation work as #16/#04 (N5/N6). Documented as not worth building; the #02/#13 changes already removed the larger collision-side parse (render-only
rebuilds, per-section static scans).

## N10 #15 reuse validated actor metadata across repeated cart requests (measured; not built)
Host callgrind (300-frame deltas): CCartCache__RequestBlock is 3.0% of DrawGAME at 4002 (78k model cycles = 0.29 ms @268 MHz) and 5.0% at 8491 (0.33 ms) INCLUSIVE of
every caller; CGameObjectInstance__Draw's three back-to-back requests (anims index, object index, object info) are 9.8k Ir/frame at 4002 (96.7 calls) and 1.9k at 8491 (19 calls),
i.e. ~0.04 ms at 4002. The hit path is a hash lookup + age touch + notify call, ~100 Ir. The only exact reuse is to skip the lookup when the validated triple is unchanged, which
needs the same entry/generation validation as #16/#04 (both lost on device: +0.17..+0.44 ms) plus the PORT-only ResetAge-on-hit that exists to keep the three entries from being
evicted by each other (crash_dump_00000042 fix, cart.c ~1920): any shortcut must keep that touch ordering. Upper bound of the whole item ~0.04-0.05 ms, below the 0.1 ms device threshold. Not built.

## N11 #20 fewer submissions for contiguous immutable far scenery (census says no; not prototyped)
Census over consecutive staged MESH draws (scratch instrument at the staging point, 20k-60k draws per run, drawdist 1 and the #01 split at 2x), comparing the full
TGfxMaterial, the captured fog/combiner/depth state + light entry, and the captured modelview*projection:
| scene | dd | draws | mean run: same material | same material+state | same material+state+MODELVIEW |
| 8491 | 1x | 20001 | 1.41 | 1.14 | 1.00 |
| 8491 | 2x | 40001 | 1.90 | 1.52 | 1.00 |
| 4002 | 1x | 20001 | 1.14 | 1.03 | 1.01 |
| 4002 | 2x | 60001 | 1.18 | 1.09 | 1.01 |
| 3996 | 1x | 20001 | 1.10 | 1.04 | 1.00 |
| 3996 | 2x | 40001 | 1.10 | 1.06 | 1.00 |
Every static section is drawn with its OWN modelview (instance transform), so runs sharing material, state AND transform are 1.00-1.01 draws long: there is nothing contiguous to merge
without combining different transforms into one mesh (pre-transforming vertices, which the item itself marks as a separate precision-verified prototype with build spikes and extra
memory). The spec's rule 'proceed only if the census predicts meaningful run lengths' is not met. Not prototyped.

## N1/N8 RECHECK under the owner's pass rule (counter must drop, no regression): LoadTexture early-out + particle texture-set memo => KEPT as '#28 texture-prep reuse'
Reversal of the earlier "not built" verdict: the old rejections judged the 15% host LoadTexture share (a GL-backend artifact) and the missing frame-time gain. The rule is the work counter:
LoadTexture calls answered by the unchanged-texture early-out, and per-particle RequestTextureSet+GetTextureInfo calls skipped by the memo (host, 600 frames): warp 7999 early-outs 25683, memo hits 22350 of 22768
(98%); warp 6000 2164 and 2156 of 2260; warp 8491 198 / 201 of 448; 4002 461 / 38; 3996 120 / 41. Exactness: dettick DIV2/3 identical on 0/8491/4002/6000/7999, 16/16 goldens, tick-state 0/348 on 7999 and 6000.
Design is skip-work (no validation cache): the existing static 'current texture' state decides, plus tgfx_tex_alive and the same age touch the full path performs.

## N10 RECHECK (#15 reopened under the counter rule): implemented as a skip-work identity, not a validation cache => KEPT
The three back-to-back RequestBlock calls in CGameObjectInstance__Draw each leave their entry touched THIS frame (a hit ages it through the port's ResetAge-on-hit; a miss inserts at the head stamped
frame_number) in the order anims, object index, object info; the three CCacheEntry__ResetAge calls that follow repeat the same touch sequence, which re-links the same entries to the head in the same order:
an identity on the list and the ages. They are skipped. Counter (host, 500 presents): ResetAge calls skipped 9555 (8491), 42309 (4002), 58785 (3996), 63570 (7999) = ~19-127 per present.
Oracle TUROK_RESETAGE_VERIFY runs the three calls anyway and aborts if the head three or their ages change: 12 scenarios (6 warps x inputs 7/12) 1267-21324 compares, 0 mismatches, and it trips with a foreign
entry made head (self-test). dettick DIV2/3 identical, 16/16 goldens, ARM + alignment + hwi PASS.

## N9 RECHECK (#21 reopened under the counter rule): grid-directory view reuse implemented as skip-work => KEPT
CScene__GetGridSections re-constructed five CUnindexedSet views over the level-owned, immutable grid directory on EVERY query (collision query + environment query per present, +1 for the #01 band at 2x). The parsed view
is now kept while the cache entry data pointer and the scene are unchanged (reset from CScene__Construct; rebuilt on a pointer change; CCacheEntry__GetData still called so the entry is aged as before).
Counter (host, 600 presents): 1766-1787 view hits per run with 1-4 rebuilds => 8830-8935 CUnindexedSet constructions avoided per run (~15 per present); level transition/respawn run: 3566 hits / 4 misses.
Oracle TUROK_GRIDVIEW_VERIFY re-parses on every hit and compares counts + the six pointers: 13 scenarios, 0 mismatches; trips (exit 1) when the cached view is perturbed (self-test). dettick DIV2/3 identical,
16/16 goldens, collscan + grouprej oracles ALL PASS, test_scene_caps PASS, ARM + alignment + hwi PASS.

## N3 RECHECK (#14 instance-collision narrowing, counter = collision-list entries reaching the rectangle test per query): counter CAN drop, but no cheap exact design => NOT BUILT, with numbers
Census (scratch instrument at the narrow phase, 900 presents, fake input 7): entries reaching the rectangle test per query ~12 (8491: 81,921 over 6,711 queries), ~20 (4002: 278,529 / 13,727), ~45 (3996: 114,689 / 2,570); the share that
actually overlaps the movement rectangle is 1.8% / 4.7% / 0.8% (so >95% of the scan is a rejected rectangle test). 15 queries per present at 4002. An exact narrowing needs a spatial index over the immobile entries
(footprint including the radius, merged back into list order with all moving entries, per the spec), rebuilt every tick because the collision list is rebuilt every tick (#13 keeps it cheap but it is new each tick): the build
touches every entry once (same pointer-chasing misses as ONE scan), and the queries it would save are ~15 scans of ~12-45 entries = 180-675 entry visits per present. Net saving <= ~0.05 ms upper bound with real risk
(hit tie-breaking, redirection iterations, moving actors that change position mid-tick). The counter could be lowered, but not by a design that is exact AND cheaper than the scan it replaces on this list size; recorded as not built.

## #23 retained-replay victim search: REOPENED under the counter rule and KEPT (skip-work, exact)
Earlier census said ~1.6 mean probes per capture and "not taken". The distribution tells a different story where it matters: at drawdist 2 the 256-slot world-retain pool saturates: warp 8491 5633 captures mean 7.4 probes with 115 full 256-slot scans;
warp 7999 4609 captures mean 35.5 probes with 606 full scans (drawdist 1: 0 full scans, mean ~1.1). A full scan finds nothing (every slot owned and not idle) and then falls back to the next-in-turn slot, and every later capture of the same frame repeats it.
Skip-work: remember the frame at which a scan found no candidate; within that frame a slot's idleness (last_frame + 2 < now) cannot change, a chosen slot is stamped last_frame = now, and a slot becomes free only at the vol: release which clears the flag, so the scan is
skipped and the same fallback slot taken. Counter (host, 900 presents, 2x): scans skipped 595 at 7999 (102 at 8491), probes performed 11208 / 15661. TUROK_RETSCAN_VERIFY scans anyway: 697 compares, 0 mismatches; self-test (freeing a slot before a skipped scan) trips, exit 1.
dettick DIV2/3 identical, 16/16 goldens, split-2x tick-hash 0/348 differing on 8491 and 7999, drawdist-2 canonical stage hash identical (0/597, 0/591), ARM + alignment + hwi PASS.

## #17 VIEWPORT-DEDUP (old plan item 17, rejected +0.1 ms on d37242a): ALREADY IMPLEMENTED BETTER in this tree (37 DIRECT-CMD step 3, e21552d) => nothing to port
The old item proposed skipping C3D_SetViewport/C3D_SetScissor (4 float conversions each, ~12 GPU command words per draw) when the rectangle is unchanged. The current replayRange already does it: it keeps the cmd whose viewport/scissor citro3d's record
holds (vpCmd) and, for a native draw with an equal viewport (viewportSame), only re-marks C3DCTX_F_VIEWPORT|C3DCTX_F_SCISSOR so the direct emitter writes the SAME two blocks from the existing record without recomputing it; applyViewport runs only when the
rectangle changes. Re-sending the blocks per draw is by design (the context flush is per draw and cheap: two table-driven stores); skipping the words entirely would need the GPU register state proven unchanged across a draw
(the depth-clear and HUD paths rewrite it), which is the stale-viewport risk the old brief warned about. Counter that could still drop: ~12 words x draws (≈1.5k words/frame of ~14-20k, 7-10%). Not built: the exact variant has no cheap proof of 'unchanged' across the stage-time native draw, the compute part is already gone.

## N12 #08 group reject of whole grid sections (Qwen draft + lead integration bab83d3): REVERTED under the owner's rule (counter dropped, but timing is WORSE beyond noise)
Counter (host census, 600 presents): near pass rejected 0-41% of sections = 9-33% of per-instance tests avoided; #01 far band at 2x rejected 20-65% of far grids (120-640 tests/frame, ~3900 at warp 7999).
Exactness was clean (oracle 130,552 statics checked at 1x and 930,752 at 2x, 0 mismatches; dettick, goldens, split gate).
DEVICE (paired frames with identical draws, it05 -> it08, only #08 differs; the matrix was run strictly serially):
  1x : 8491/f7 cpu +0.37 (se .12) game +0.17 env +0.09 | 4002/f7 cpu +0.60 game +0.32 env +0.36 | 3996/f7 cpu +0.36 game +0.26 env +0.11 | 4002/f0 cpu -0.03 game +0.13
  2x : 8491/f7 cpu +0.51 game +0.33 env +0.25 | 4002/f7 cpu +1.05 game +0.52 env +0.60 | 3996/f7 cpu +0.37 game +0.25 env +0.25 | 4002/f0 cpu -0.40 game -0.26 env -0.43
Seven of eight rows regress by 0.13-0.52 ms in the game bucket and by up to 0.60 ms in env (the code region it changed); only the standing 4002/f0 scene at 2x improved. The aggregate-bounds table adds a lookup + 6 plane tests per section on cold section data,
and a section of statics is cheap to reject one static at a time (the avoided tests are 4 float compares each on bounds the loop is about to touch anyway), so the group test costs more than it saves except in sparse far corridors. A real regression, not noise or layout
(game/env rows move together on every scene that touches the code; stage, which #08 does not touch, is flat: +0.00..+0.10). Reverted (history kept: bab83d3 + this revert; census tools removed with it).

## DEVICE VERDICTS (paired frames with identical draws, strictly serial runs, parent = previous cumulative ref; Old 3DS; 'se' = standard error of the paired mean)
#05 (bc_558b9c6 -> it05, 1x): 4002 cpu +0.13 game -0.00 stage +0.02 env -0.14 | 8491 cpu +0.12 game -0.10 stage +0.01 env -0.06 => PASS (counter: 958 B matrix copy per actor draw, op 72->8 B; no regression beyond noise).
#28 texture-prep reuse (it08 -> it28): 1x cpu -0.18/-0.05/-0.25/-0.20 (8491/4002/3996/4002f0), game -0.00/+0.14/-0.03/-0.05; 2x cpu -0.22/-0.13/-0.17/-0.08, game -0.09/+0.09/-0.02/-0.01 => PASS (counter: 25.7k LoadTexture early-outs, 98% particle memo hits at warp 7999).
#15 (it28 -> it15): 1x game +0.02/-0.06/-0.06/-0.03, cpu +0.07/-0.12/-0.07/+0.05; 2x game +0.01/+0.05/-0.09/-0.02 => PASS (19-127 ResetAge relinks avoided per present; no row worse beyond noise).
#21 (it24b -> it21): 1x game -0.06/-0.26/-0.09/-0.21, stage -0.02/-0.27/-0.04/-0.16, env -0.02/-0.24/-0.05/-0.10; 2x game -0.16/-0.25/-0.19/-0.18, env -0.18/-0.34/-0.14/-0.12 (cpu -0.41 at 4002, +0.05..+0.23 elsewhere within ~2 se) => PASS: the counter (~15 CUnindexedSet constructions avoided per present) also moves the device: game -0.06..-0.26 ms. N9's earlier 'not worth building' (0.07% host) is SUPERSEDED.
#23 (it21 -> it23): 1x cpu -0.39/-0.33/-0.29/-0.49, stage -0.05..-0.08; 2x cpu -2.35 at 8491 (game -1.50, env -1.40, the scene where the retain pool saturates: 115 full 256-slot scans), -0.48/-0.22/-0.40 elsewhere, stage -0.21/-0.43/-0.22/-0.29 => PASS, the largest single win of the program at drawdist 2 on 8491.
#08 (it05 -> it08): REVERTED, see N12. #24 follow-up (it15 -> it24b): stage +0.05/+0.10/+0.05/+0.02 1x, +0.09/+0.15/+0.08 2x: layout controls pending (l24p1/p2/p3).

## #28 texture-prep reuse on the particle-heavy scene (warp 7999, it08 -> it28, paired frames, strictly serial)
1x: cpu -0.49 (se .11) game -0.25 stage +0.03 env -0.09 | 2x: cpu -0.41 (se .09) game -0.49 stage +0.13 env -0.24 => PASS: the code region it changes (game, env) improves by 0.25-0.49 ms on the scene where the memo hits 98% (22350/22768),
which the four standard scenes could not show. (stage +0.03/+0.13 is not code #28 touches: layout, see the #24 controls.)

## FINAL STACK (cum2 = 4d3433f, no #08; before the MiniMax pass-3 fixes and #24's second follow-up) vs the pre-session head bb0d051, paired frames, 1x then 2x
1x: 8491 cpu +0.77 game +0.06 stage +0.25 env -0.05 | 4002 cpu +1.10 game +0.20 stage +0.44 env -0.09 | 3996 cpu +0.72 game +0.11 stage +0.25 env -0.04 | 4002/f0 cpu +0.81 game +0.06 stage +0.45 env +0.00
2x: 8491 cpu -1.05 (game -1.12, env -1.16) stage +0.26 | 4002 cpu +1.00 game +0.06 stage +0.36 env -0.39 | 3996 cpu +0.31 game -0.09 stage +0.23 env -0.32 | 4002/f0 cpu +0.34 game -0.07 stage +0.36 env +0.03
Reading: game/env improved or flat (#21, #23, #05, #15, #28), but cpu is HIGHER at 1x by 0.7-1.1 ms and the whole excess sits in stage (+0.25..+0.45) plus the #30 audio default (config: core-1 share 30 -> 50, which changes
how much of the OS time the app gets: cpu +0.2..+0.3 expected). Stage is code #24 touched; the no-logic layout control (parent + unused code at the same place) is FLAT (4002 stage +0.03, 8491 +0.00), so #24's inlined first-use allocation
and growth paths cost stage. First follow-up 35f0a42 cut the growth path out of line (stage +0.53 -> +0.10 at 4002); second follow-up 39876f5 moves the remaining first-use malloc+memset out of line too. Re-measured by it24c.

## #30 audio core-1 share 30 -> 50: the cpu cost is isolated and explained (same HEAD, only audio_core1_pct differs; paired frames, serial)
8491/f7: cpu +0.38 (se .12) game -0.03 stage +0.01 env -0.05 GPU +0.70 (se .03) | 4002/f7: cpu +0.38 game +0.02 stage +0.02 env -0.10 GPU +0.73. The whole step is the GPU/frame-wait bucket (the OS gets less of the system core, so the GPU submission/wait side
of the frame loses ~0.7 ms of slack); game/stage/env are unchanged. In exchange (same runs): 4002/f7 audio rt 69.8% -> 99.9%, underruns 11 -> 0, mix 19.7 -> 10.5 ms per window; 8491/f7 rt 83.8% -> 99.9%, mix 16.7 -> 10.6 ms.
Frame totals: 8491 22.5 -> 22.9 ms, 4002 40.5 -> 40.6 ms (p50 identical). Decision: KEEP 50 (audible dropouts at 30% vs +0.4 ms total frame time), disclosed.
The earlier "cpu +0.2..+0.3 from #30" reading in cum1 is the same effect.

## N13 #24 light-pool reserve only for new sets (bfa5e5f + follow-ups 35f0a42, 39876f5): REVERTED (exact, counter dropped, but a real stage cost with no real-game evidence for the case it fixes)
Counter/exactness: dettick DIV2/3 identical, 16/16 goldens; with the host pool capped at 6 entries (TUROK_LIGHTPOOL_CAP) the staged-frame count equals the uncapped run and 14187 (4002) / 8201 (8491) refusals are counted where the old
preflight would also have refused repeated-light draws and depth clears. Device (strictly serial, paired frames, identical draws): first commit stage +0.53 (4002) / +0.23 (8491) vs the pre-session head; no-logic code-padding controls (parent + unused code at the same spot, three sizes)
were flat: stage +0.00..+0.03 (cpu -0.20..+0.18, se ~0.1) => the rise is #24's own code, not placement. Follow-up 1 (growth/refusal out of line) cut it to +0.10, follow-up 2 (first-use allocation out of line) to +0.15/+0.23/+0.15/+0.18 (8491/4002/3996/4002f0).
The clean comparison: the same HEAD built WITHOUT #24 (no24) vs with it (it24c), 1x: stage +0.08/+0.13/+0.06/+0.08, cpu +0.20/-0.08/-0.10/-0.08, game +0.02/-0.07/-0.01/-0.04 (2x: no24 stage +0.05/+0.04/+0.05/-0.00 vs base2): a consistent +0.06..+0.13 ms in stage for a path with zero refusals in any
scripted scene (the pool never reaches its ceiling in retail data; the cap was needed to exercise it). Under the pass rule (no timing regression beyond noise) it fails; REVERTED (history kept). The goal it served is not lost: if a real-play
log ever shows [lightpool] refusals, raise TGFX_LIGHT_POOL_MAX or reserve earlier instead of paying a per-stage branch.
Whole stack without #24 vs the pre-session head (no24, 1x): game +0.02/+0.19/+0.12/-0.00, stage +0.07/+0.10/+0.09/+0.10, env -0.07/-0.17/-0.04/+0.01, gpu +0.73/+0.82/+0.66/+0.82 (the audio share default), cpu +0.39/+0.86/+0.74/+0.36;
2x: 8491 cpu -1.28 (game -1.08, env -1.15), 4002 +0.93, 3996 +0.25, 4002f0 +0.03. The residual +0.07..+0.10 ms stage is not attributable to #24 (it is gone from the item list); per-item stage numbers: #28 +0.0..+0.14, #05 ~0, #21 -0.02..-0.27, #23 -0.05..-0.08.

## FINAL WHOLE-BRANCH DEVICE TABLE: pre-session head bb0d051 (base2) -> final tip cf01aa8 (cum3), paired frames, 1000 per scene, runs strictly serial (Old 3DS, stereo, uncapped timedemo input, 60 s)
Signatures valid (8491 tot 22.6/22.8, nd 69/67; 4002 40.4/40.5, nd 125/123; 3996 24.7/24.8; 4002 standing 29.4/30.9).
Paired deltas (se in parentheses), 1x:  8491/f7 cpu +0.55 (.12) game +0.01 stage +0.08 env -0.07 | 4002/f7 cpu +0.65 (.12) game +0.17 stage +0.08 env -0.16 | 3996/f7 cpu +0.57 (.11) game +0.12 stage +0.09 env -0.05 | 4002/f0 cpu +0.39 (.10) game +0.01 stage +0.11 env +0.00
2x:  8491/f7 cpu -1.06 (.18) game -1.08 stage +0.04 env -1.16 | 4002/f7 cpu +0.73 (.12) game +0.24 stage +0.04 env -0.09 | 3996/f7 cpu +0.31 (.08) game +0.03 stage +0.05 env -0.28 | 4002/f0 cpu +0.05 (.07) game +0.08 stage +0.01 env +0.09
GPU bucket (ms) base2 -> cum3: 1x 6.9->7.4, 15.9->16.5, 8.6->9.2, 9.4->10.6; 2x 8.1->8.9, 21.2->21.8, 11.4->12.0, 11.0->11.7 (+0.5..+1.2): the audio-share default.
Distributions: p50/p95/p99 within 0.5 ms of baseline everywhere except 2x 8491 p99 66.4 -> 51.5 ms (the #23 win); frames over 33.3 ms: 196->227, 779->819, 256->309, 361->421 (1x) i.e. +5.1%, +15.8%, +16.6%, +20.7% (range +5..+21%; this line originally read +3..+16%, corrected in the 2026-12-15 audit), the same direction as the GPU-bucket step.
ISOLATION: the same HEAD with audio_core1_pct 30 (a30) vs the baseline: 8491 tot 22.5 vs 22.6 (game -0.2, stage +0.1, gpu -0.1), 4002 tot 40.5 vs 40.4: i.e. WITHOUT the audio default the branch is neutral at drawdist 1 (game/env slightly better, stage +0.1) and the +0.4..+0.65 ms cpu seen above is the
OS keeping less of the system core (GPU wait +0.5..+0.7). At drawdist 2 on 8491 the branch is 1.06 ms faster in cpu (p99 -15 ms) despite paying that audio cost.
FINAL SOAK (tip cf01aa8, 10 cycles, warp 8491 input 7, 60 s each): 10/10 FRESH, SOAK_OK, 0 crash/abort/assert lines; [listcap] collision high 29/1024, events 0/64, anim 10/128, every firstDrop=0; [transp] high 14/64, overflow 0, farDrops 0;
audio at the 50% share: rt 99.9-100%, starve 0, mix 10.2 ms/window; linFreeKB 25284, texOOM 0, regFail 0.

## N14 WP1 interval pre-decision for the section frustum cull (Qwen draft + lead fixes, branch q/icull commit 8d7ae3e): REJECTED on device, NOT merged
Design (spec `SPEC_CPU_BOTTLENECK_PASS2_2026-12.md` section 4): one interval per plane over the box instead of the 8-corner loop; survives => culled, every live plane has a corner inside => kept, otherwise fall back to the old loop (kept as a cold noinline oracle).
Exact on the host: dettick DIV 2/3 identical on warps 0/8491/4002/6000, 16/16 goldens, tests, collscan oracle, ARM + alignment gate PASS; a randomised test with a boundary suite (519,497 cases, 0 mismatches, sabotaged build fails with 2,773) and an independent 6 M-case stress (0 mismatches, 5.7% fallback). A DeepSeek adversarial review found one REAL soundness bug (mn + mx overflowed to inf, an inf centre "proved" every corner outside: mn = mx = 1.75e38 returned culled where the loop returns kept); fixed by an input envelope (|box|, |mp| <= 1e18 else fall back) and the counterexample re-verified.
Device, paired against a freshly measured parent af6e85f (candidate minus parent, ms, se 0.01-0.06):
- 1x:  8491 cpu +1.16 game +0.74 stage +0.60 env +0.36 | 4002 cpu +1.81 game +1.41 stage +1.42 env +1.27 | 3996 cpu +0.71 game +0.75 stage +0.63 env +0.31 | 4002/f0 cpu +1.12 game +1.06 stage +0.87 env +0.39
- 2x:  8491 cpu +1.63 game +1.66 stage +1.40 env +1.27 | 4002 cpu +2.29 game +1.87 stage +2.17 env +2.35 | 3996 cpu +0.89 game +1.35 stage +1.37 env +1.18 | 4002/f0 cpu +1.07 game +1.65 stage +1.39 env +0.79
Every pair worse; the heavy scene +1.4 ms at 1x and about +2 ms at 2x. Not marginal, so the no-logic padding control was not run.
Why (counter-based, see `PMU_COUNTERS_2026-12.md`): the cull and replay code runs at 3.5-5 cycles per instruction with 27-39% of cycles in instruction-fetch stalls and almost no cache misses, i.e. it is bound by branches and dependent loads, not by instruction count. The candidate removes instructions (8 corners x 4 dot products) but ADDS data-dependent branches (a five-plane loop with an early return per plane, three outcomes, fallback). The hot function also grew from 824 to 1,312 bytes (0x338 -> 0x520). Estimated saving was 0.3-1 ms; measured cost +1.4 ms.
Lesson: on this CPU, count BRANCHES and DEPENDENT LOADS, not instructions. A design that replaces a predictable fixed-trip loop with data-dependent early exits loses even when it does less arithmetic. Same family as #04, #16, #24, #08.
Not tried: a variant that adds no branches (for example a branch-free bound on the already-computed `ex`/`ey` margins in front of the unchanged loop, or fewer corners via the plane-extreme corner only). Worth a design only if it removes branches.


## N15 branch-free corner fold for the section frustum cull (item 1 of the scene-walk pass): IMPOSSIBLE ON THIS CPU, not attempted on device
N14 closed with "not tried: fewer corners via the plane-extreme corner only ... worth a design only if it removes branches". That design is the obvious one. Each plane asks whether EVERY one of the eight corners is outside it, and each per-corner test is a monotone predicate of that corner's own value, so a plane depends only on the EXTREMUM of its eight values: XN on min(cx+cw), XP on max(cx-cw), YN/YP likewise, NEAR on max(cz+cw*(1+GB)). Eight corners x five vmin/vmax, five compares at the end, zero per-corner branches and zero FPSCR transfers — exactly the shape N14 asked for, and it keeps every dot product term-for-term, so it is float-exact rather than conservative.
It does not compile. **ARM11 MPCore is VFPv2 and VFPv2 has no VMIN/VMAX.** `vmin.f32`/`vmax.f32` are ARMv8-A additions: `arm-none-eabi-gcc -march=armv6k -c` rejects `selected processor does not support 'vmax.f32 ...' in ARM mode` for EVERY `-mfpu` value it accepts on armv6k (vfp, vfpv2, vfpv3, vfpv3-d16, vfpv4, neon-fp-armv8, fpv5-d16) — the gate is the architecture, not the FPU selection, so no flag makes the instruction legal here.
And the C spelling is a trap worth recording: `__builtin_fminf`/`__builtin_fmaxf` at `-O2 -fno-math-errno` with this toolchain (arm-none-eabi 15.2) do NOT inline to a compare-and-select either — they become **calls into libm**. Disassembly of the folded `turok_native_mesh_culled` showed five `bl fminf`/`bl fmaxf` per corner, i.e. 40 calls per staged draw where the loop it replaces had 40 `vcmp`+`vmrs`. Anyone reaching for a branchless min/max on this target must check the disassembly, not the instruction count.
The hand-written alternative is a wash: `vcmpe.f32 a,b` + `vmovsm` + predicated `vmovblt.f32 a,b` is three instructions and one FPSCR transfer per fold — the same three instructions and the same one transfer the existing `vcmp`+`vmrs`+predicated-`orr` already costs per corner per plane — and the fold additionally loses the loop's early exit and adds five final compares. An integer-domain fold (map each finite float to its order-preserving int, integer min/max) is ~6 ARM ops per value against the existing 2, and needs a `vmov r,s` per value to get there.
Left in place by this attempt, because it is a real win on its own: `tgfx_mesh_bounds` now hands back the mesh's own `mn`/`mx` by `const float *` instead of two 12-byte copies (246 calls a frame), which also drops two 12-byte stack buffers out of the hot caller. Verified pixel-identical on all nine deterministic golden scenes (TICK_FPS=0 FPS=0) against a freshly built parent.
Lesson: on ARM11, "make it branchless" has a hard floor — the ISA cannot express a branchless float min/max at all, so any fold to an extremum is either a compare-and-select (same cost as the branches it removes) or a libm call. N14's instruction still stands, but the cheapest reading of it is that the corner loop is already near the floor for this CPU.

## N16 game-thread item 3: AnimSpeedScaler anim-type lookup only for the player and bosses (3eb715e2): REVERTED (exact, below threshold)
Non-player/boss objects skipped `GetAnimType` and kept its one lasting effect, the object-info LRU touch (the lookup
always hits: requested earlier the same frame, undiscardable). Host oracle: original lookup run after the touch on
1.19 M skipped calls, whole cache list and ages unchanged; dettick DIV2/3 identical, 16/16 goldens. Old 3DS (warp
4002, zones off, 3 interleaved rounds, two matched code alignments): game -0.092 / -0.065 ms, tot -0.008 / -0.077,
c3dcpu -0.008. About 2 us per call, not the zones-on profile's ~6. Below ~0.15 ms: reverted (8f03f4c5).
Details: `docs/perf/GAME_THREAD_PASS_2026-12.md`.

## N17 game-thread item 2: orientation matrix + bounds replay while the inputs are unchanged (058b7d97): REVERTED (exact, below threshold)
128-slot side table keyed by every input of the plain build; a hit writes all outputs (caller matrix/corners, clamped
position, the Mtx in the current even_odd slot, bounds, object-info touch). Host output oracle: 1.4 M calls, 0.65 M
replayable, 0 mismatches over six warps at tick div 1/2/3; dettick DIV2/3 identical, 16/16 goldens. Old 3DS: with only
.text matched, game -0.20 / -0.22 ms; with .text AND .bss matched (the table shifts later statics by 3072 mod 4096),
game -0.124 vs its parent and -0.114 vs master 6f6ed1bb, tot -0.06 / -0.08. ~6 us per hit (21 hits/frame), not the
profile's ~27 us per call (zone cost). Below ~0.15 ms: reverted (96620897). LESSON: a static table of tens of KB
moves every later static; match .bss as well as .text before believing a 0.1 ms game delta.

## N18 game-thread item 1: actor-level skip before the pose when every section will cull: NOT EXACT; the exact part-level form (cfg nodecull) REGRESSES
Host census (temporary): the world AABB of an enemy's bound corners, tested with the stage planes and the union
pre-cull's 3x margin, said "wholly outside" for actors that then DREW sections: 109 of 429 box-culled draws at 4002,
24/122 at 3996, 71/472 at 8491 (leapers drew 34 records with the box outside; humans, robots, aliens likewise). The
object-info bounds do not contain the posed mesh, so a pre-pose skip drops visible geometry. Not built. The exact
post-pose form is the existing `nodecull` lever (default 0): host dettick DIV2/3 identical, 16/16 goldens, exits
123 -> 18/frame at 4002 but eager light publishes 328 -> 400/frame; Old 3DS, same binary with the default baked 0
vs 1: game +0.651 ms, tot +0.533, frames <= 2 vblanks 78.3% -> 75.2% (3 rounds, spread 0.02). Keep nodecull off.

## N19 trig lookup table (1024-entry interpolated sin/cos): NOT BUILT (estimate far below the 0.5 ms trigger)
Device census (zones off, Old 3DS): the game calls `sinf` 119.5 and `cosf` 111.3 times per present at warp 4002
(58.6 / 54.7 at 8491). `acos` is already the game's own 4K table, `sqrt` is the inline `vsqrt.f32`, and the game
calls no atan2/asin/tan. Micro-benchmark: newlib `sinf` 459 ns, `cosf` 458 ns, a 1024-entry lerp table 296 / 327 ns
(~1.5x, not the 5-10x a desktop CPU gives: the VFP11 floor-and-interpolate is one dependent chain of ~80 cycles).
All sin/cos together cost 0.106 ms per frame at 4002, so the table saves 0.034-0.056 ms; free trig would save 0.11 ms.
About 85-90% of the calls feed game state (orientation, AI steering, ground rotation), so a table would also change
the tick hashes and desync the attract demo for nothing. Not worth porting. Details and per-site table:
`docs/perf/DEVICE_QUEUE_2026-12-17.md` (JOB 3).
