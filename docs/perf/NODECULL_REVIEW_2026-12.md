# Node pre-cull — adversarial review findings and fixes (2026-12-15)

Follows `NODECULL_2026-12.md` (census `611c54f`, production `0fc236c`, verdict `5e5cbe3`).
An adversarial review of `0fc236c` found two blockers and five real risks that the pixel goldens
and the census could not see, because both of them only measure **what a frame looks like** and
only over **one gfx task per frame on the host**. This document records what each finding was,
what the fix is, and what was re-measured. Branch `exp/hotloop-next`, on top of `9f328bb`.

Bottom line: **every blocker and risk is fixed and the state oracle now agrees bit-for-bit between
the arms on seven warps, with and without forced batch breaks.** The lever stays default-off.
Device A/B is still pending (appliance assigned elsewhere), and one coverage gap is honest and
unavoidable on a scripted run: no scene in the warp sweep contains a kind-2 slot at all (§4).

## 1. Findings and fixes

| # | Finding | Fix |
|---|---|---|
| **B1** | `turokPartCullPass` applied `current_combine_mode` / `s_turokSecPrim` / `s_turokSecEnv` **inside** the `kind == 1 \|\| kind == 3` guard, but `turokSectReplay` restores them for **every** kind, kind-2 (transparent/intersect) included. A kind-2 slot in a wholly-culled part left the mirrors stale for the next inheriting stage site. | Moved the three assignments out of the kind guard, so pass 2 mirrors `turokSectReplay`'s order exactly: textured block → combine/prim/env → kind-1/3 block → `s_dl_ac_thresh`. |
| **B2** | Batch-final state. A culled staged record is skipped at replay **unless it is the last record of the batch**, in which case its fog / geom-fog / draw-fog / cycle / depth-state / aspect outlive the batch (`tgfx_common.c` `tgfx_native_replay`). The pre-cull removes those records entirely, so a wholly-culled part that ends a gfx task would leave the *previous* record's state behind. The census's `0/616` was one batch per frame on the host — it measured the case that never happens there, not the case that can. | Structural, not empirical: `tgfx_native_stage_state_tail()` remembers, **outside the staged list**, the state the last removed record would have carried (`s_tail_pos` = staged count when produced). `tgfx_native_replay_all` applies it **iff** a batch ends exactly at `s_tail_pos`, and consumes it, so a following empty batch cannot apply it twice. The stream is untouched — record indices, stagehash and census counts stay comparable between arms. Its existence condition mirrors `turok_native_stage_impl`'s own capacity conditions, so "the baseline staged nothing" and "no tail" coincide. Rewind and frame-end clear it. The state half of a record is now one function (`turok_native_apply_state`) shared by the replay and the tail, so the two cannot disagree about what "apply a record's state" means. |
| **M1** | The cull pass skipped the slot validation `turokSectReplay` does (mesh handle match, mesh content hash, texture content hash, texture liveness, and the kind-3 hoisted cull re-test), arguing a changed mesh is out of view anyway — a guess about the next frame, not a check of this one. | Pass 1 now runs the same checks, in the same shape, and falls back all-or-nothing on any mismatch. They are table lookups. |
| **M2** | Skipped records skipped `turok_native_publish_lights()`, whose coefficient cache is keyed to the moment of the publish (`tgfx_common.c`: "what MUST stay here is the coefficient cache and its timing"). Goldens and the census do not measure light coefficients at all. | Pass 2 calls `turok_native_publish_lights()` for kind-1/3 sections; the retain pre-cull calls it once (publish is cap-once and nothing between the baseline's consecutive stages dirties the cache). The oracle confirms it: `s_pub_gen` and the coefficient hash are identical between arms (`gen=27987`, `c=d1b85be9e662b918`). |
| **M3** | The cull pass skipped `CTextureLoader__InvalidateTextureCache()` for kind-1/2 textured slots; only kind-3 has a documented reason (a deferred replay decodes nothing, so it cannot stale the cache). Kind-2's skip happens **after** the texture load, so the baseline did drop the cache. | Pass 2 reproduces the shipped condition verbatim: `if (s->kind != 3 \|\| turokSecInvalLegacy())`. Oracle: `inval=37985` identical in both arms. |
| **M4** | The all-or-nothing fallback mutated as it walked: a part that bailed on its 5th section had already moved the tracker mirrors, the LRU age, the loader stamps and `s_dl_ac_thresh` for the first four, and the normal loop then ran over them again. | Split into two passes. Pass 1 only reads and bails having touched nothing; pass 2 applies the side effects in the baseline's order. The key's `ac` bit is simulated per section (pass 1 walks the same `s_dl_ac_thresh` chain `CGeometry__DrawSection` rebuilds per section). |
| **M5** | `tgfx_native_union_culled` claimed a NEAR-only cull with no mesh to run the shipped `tgfx_mesh_near_state` confirmation on, and with no margin of its own on the near plane. | The union now passes a near margin in the same 2⁻¹³-of-\|MVP\| form as `ex`/`ey`, scaled by **3**. The factor is derived, not picked: two float evaluations must be bridged (the union corner value and the section corner value), each within `eps·S(box)` of the exact linear form, and the section box is inside the union box, so `max_section g < (2 − k)·eps·S_union` — strictly negative only for `k > 2`. `k = 3` is the smallest integer that closes the implication strictly. The shipped per-mesh path passes `0.0f`, which is bit-identical to the old `>= 0.0f` (`-0.0 == 0.0` compares equal for every value). Census revalidation after the change: `viol part/node = 0/0`, `contain = 0` on all seven warps. |

### Two further defects found while verifying the fix

* **The review-fix tree did not build for 3DS.** The gate referenced `s_ret_mode`, which is
  declared under `#if !defined(PLATFORM_3DS)`, from inside a `#ifdef PLATFORM_PORT` block that the
  device build compiles — `error: 's_ret_mode' undeclared`. Fixed with a `turokRetainCheckOn()`
  accessor (host: initialise-and-test; device: constant 0), which also closes a second, quieter
  bug: the lazy init lives in `CGeometry__RetainReplay`, so a `DrawPart` before the first retain
  replay read `-1` and let the lever through while the retain path was being checked.
* **The batch-final tail's forward declarations landed inside the host-only stagehash block**, so
  the device build compiled `tgfx_native_end_frame` against undeclared `s_tail_valid` and an
  implicit (non-static) `turok_native_apply_state`. The tail is a shipped path, not a diagnostic;
  the declarations moved out of the guard.

### Minor items

* Spec references corrected from "item 2" to "item 1" (`tgfx_common.c`, `geometry.c`, `config.c`).
* `turokNodeCullOn()` default-off cost documented and kept runtime-switchable on purpose (a
  cross-binary device A/B moves texture-handle positions and heap layout, which fakes differences
  in exactly the state this lever changes). The isolation/oracle checks only run once the lever is
  already on, so the default path pays one cached load and two compares.
* `TUROK_NODECULL` is now read by **value**, not presence: `=0` and empty both mean OFF. The first
  version tested the pointer, so `TUROK_NODECULL=0` turned the lever ON — silently making an "OFF"
  arm an "ON" arm in any A/B that spelled the knob out.
* Isolation probes and the lever are mutually exclusive, by gate not by convention:
  `TUROK_NATIVE_RANGE` / `TUROK_NATIVE_ONLYMESH` bisect a frame by **record index**, and a lever
  that removes records moves every index after the removal, so the probe would bisect a different
  stream in each arm. `TUROK_SECT_CHECK=1` / `TUROK_RETAIN_CHECK=1` would silently lose coverage
  (the cull pass never reaches `DrawSection`) or rewind records that were never staged.
* Doc accounting, stated plainly: at 4002 the census reports `culled/frame 86.3` but only
  `skippable 76.6/frame`. The ~10/frame difference is individually-culled sections inside parts
  that are **partially** visible — the lever does not touch them, and they are not a leak.

## 2. The state oracle (what was missing before)

`TUROK_NCSTATE=1` (host, `geometry.c` + `tgfx_common.c`) prints one fingerprint per frame folding
in what the renderer is **left holding**, not what it drew: the engine tracker mirrors
(`current_render_mode`, `current_combine_mode`, `s_native_staged_rm`, geom mode, `s_dl_ac_thresh`,
`s_turokSecPrim/Env`), the per-batch backend state snapshot at every batch end, the light
coefficient cache **including its dirty/valid flags and intern generation**, the cart-cache LRU
touch order sampled at every site this lever can change, and the texture-cache invalidation count.
`TUROK_NCSTATE=2` adds the per-component detail so a divergence names its cause.

Deliberately **not** in the hash: the staged record count and the stagehash. The lever removes
culled records by design; what must not differ is what the backend is left holding.

`TUROK_NCBREAK=1` closes the gfx task after every `DrawPart`. The host otherwise runs one gfx task
per frame, so a batch never ends mid-world and the B2 tail would never fire. With it, every
wholly-culled part is batch-final and the tail is exercised thousands of times per frame. It
reorders draws (pixels differ from a normal run by design) — it is an instrument for the state
oracle, and both arms get it identically.

## 3. Verification (all re-run on the final tree)

```sh
# host + device builds
GFX=egl TUROK_OUT=/tmp/tb_cand bash tools/build_port.sh release
make -f Makefile.3ds BUILD=/tmp/b3ds_cand -j8            # clean, for the warning gate

# nine dettick goldens, three arms (parent fb52145, candidate OFF, candidate ON)
SC=w0,w2000,w6000,w8000,pause,map,sun,particles,pflame
tools/golden_capture.sh --no-build --bin $PARENT --out $G0 --only $SC
TUROK_NODECULL=0 tools/golden_capture.sh --no-build --bin $CAND --out $G1 --only $SC
TUROK_NODECULL=1 tools/golden_capture.sh --no-build --bin $CAND --out $G2 --only $SC

# state oracle A/B, plain and with forced batch breaks, seven warps
for w in 0 2000 3996 4002 6000 8000 8491; do for nc in 0 1; do for brk in 0 1; do
  TUROK_NCSTATE=1 TUROK_NCBREAK=$brk TUROK_NODECULL=$nc TUROK_FPS=0 TUROK_TICK_FPS=0 \
  TUROK_TICK_DIV=2 TUROK_WARP=$w TUROK_FAKEINPUT=7 TUROK_MAX_FRAMES=250 $CAND 2>log
done; done; done

# census revalidation of the union implication under the new near margin
TUROK_NODECENSUS=1 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 TUROK_WARP=4002 \
  TUROK_FAKEINPUT=7 TUROK_MAX_FRAMES=600 $CAND 2>&1 | grep '^\[nodecensus\]'
```

Results:

* **Goldens: 9/9 byte-identical** (sha256 of the stored PNG) parent vs candidate OFF vs candidate
  ON, and the nine scenes have nine distinct hashes, so the comparison is not nine blank frames.
  Parent sha256 (first 16): w0 `844fabeacdffa016`, w2000 `aea670f08040754f`, w6000
  `2ed7efbc3d1bd0c0`, w8000 `dd93910da2f01288`, pause `b33e7219d9544084`, map
  `4d7e5fa1e5feee94`, sun `6c14e61049a6bd3b`, particles `5b9a3d818d783566`, pflame
  `defd3430d48fc705`.
* **State oracle: identical on 7/7 warps, plain and with `NCBREAK`.** Frame-hash streams hash the
  same over 247 frames each. Detail line at 4002 (ON vs OFF) — every field equal except the
  lever's own counters:
  `h=bacef9d60943ebea` both; `bh=66f6a35d517d3bd7` (per-batch backend state) both;
  `lh=f39e16df91e737f7`, `L[gen=27987 lightn=21 dirty=0 valid=0 nl=2 c=d1b85be9e662b918]` both;
  `lru=eebf1ae0e8340d8c` both; `inval=37985` both; `trk=15/1a/504240/30205/0`, `pe=0/ff` both.
* **B2 tail is live, not just correct**: with `NCBREAK` at 4002 over 296 frames, **7145 tails
  applied of 8756 recorded**, and the batch-state hash still matches the OFF arm. Without
  `NCBREAK`, 41 recorded / 0 applied — which is exactly why the goldens could not have caught B2.
* **Non-vacuity**: census at 4002, lever ON: staged/frame 156.4 → 89.7, culled/frame 86.3 → 19.5.
  The cull pass handled 7114 wholly-culled parts in 296 frames. The arms stage materially
  different streams while the pixels and the state fingerprints match.
* **Census revalidation with the k=3 near margin**: `viol part/node = 0/0`, `contain = 0` on all
  seven warps (0, 2000, 3996, 4002, 6000, 8000, 8491). The stricter margin cost no cull.
* **Existing oracles still clean with the lever ON**: `TUROK_SECT_CHECK=1` → `mismatch=0`
  (24 588 section calls, so the oracle kept its coverage); `TUROK_RETAIN_CHECK=1` → `mismatch=0`
  (4096 calls); `TUROK_CAPONCE_CHECK=1` → no `[caponce]` mismatch.
* **Gates verified**: with `TUROK_NATIVE_RANGE=0,50` or `TUROK_NATIVE_ONLYMESH=17` armed, the cull
  pass reports `parts=0` (disabled) vs `parts=1864` unarmed. `TUROK_NODECULL=0` → `parts=0`.
* **ARM**: clean `make -f Makefile.3ds` build, rc=0, **235 warnings, text-identical to parent**
  (path-normalised diff empty). `turok.3dsx` md5 `0b46c50939738d561a3b9c166989a2a9`,
  sha256 `dc55742ab489985fc4363f0cccbc6001bb004799bbcb239df39dfdec8857760c`. Code size:
  `geometry.c.o` .text 19 397 → 21 074, `tgfx_common.c.o` 18 522 → 19 724.
* Host binaries: parent md5 `a286dcf0de0d4c55e1e6a3d58a97fa8c`, candidate md5
  `77bd5ac451d479461ddffe908edfd5ed` (different binaries — which is why the state oracle is a
  same-binary A/B, not a cross-binary one).

## 4b. The prize was double-counted — the lever cannot skip a draw

This is the finding that changes the verdict, and it came from re-reading what the census's own
counters mean, not from a new run.

`viol part` is incremented at `geometry.c:1751-1757` when the **union** box says a part is culled
but some section's **per-mesh** verdict is *not* culled. The census reported **`viol part/node =
0/0` on all seven warps**, and `contain = 0` says every section box sits inside its part's union
box. Those two together are a proof, not an observation:

> If the union box is wholly outside a frustum plane, and every section box is inside the union box,
> then every section box is wholly outside that plane too — so the shipped per-mesh test already
> culled it. (The union's k=3 margin only makes it *more* conservative, i.e. a subset.)

**Therefore every one of the 76.6 skippable staged records per frame was already individually
culled by the shipped per-mesh cull.** The union pre-cull cannot skip a single section that the
shipped cull would have drawn. Its entire benefit is the *wrapper* around already-culled sections —
`CGeometry__DrawSection` entry, `turok_native_mesh_culled`, the staging bookkeeping,
`publish_lights`, the texture-cache invalidate, the LRU touch — while its cost is building and
testing a union AABB for **every** part, visible ones included. The census's
"76.6 staged records/frame skippable" counted records, not draws, and `0fc236c` read it as draws.

Host measurement agrees. Interleaved wall-clock, warp 4002, 400 dettick frames, identical GPU work
(byte-identical PNGs), so the delta is CPU-side:

```
rep1 OFF 1.372  ON 1.410   rep2 OFF 1.407  ON 1.406   rep3 OFF 1.413  ON 1.417
mean OFF 1.397  ON 1.411 ms/frame   delta +1.0%
```

Callgrind self-cost over 150 frames (warp 4002), render cluster only — audio-thread rows swing by
tens of millions between runs and are wall-clock noise, excluded per the standing method:

| removed by the lever | self Ir | added by the lever | self Ir |
|---|---|---|---|
| `CGeometry__DrawSection` | −19.76 M | `tgfx_native_union_culled` | +17.52 M |
| `turokSectReplay` | −17.95 M | `CGeometry__DrawPart` (cull pass) | +12.13 M |
| `turok_native_stage_impl` | −11.20 M | `turok_native_box_outside` | +11.09 M |
| `turok_native_stage_state` | −9.01 M | `turokPartUnion` | +5.37 M |
| `turok_native_mesh_culled` | −4.70 M | `tgfx_native_stage_state_tail` | +1.15 M |
| `publish_lights` / `pretest` / `stage_state_pre` / `light_intern` | −6.85 M | misc (GetAddress, mesh_bounds, cull_planes, NodeCullOn, retain) | +4.19 M |
| **≈ −69.5 M** | | **≈ +51.5 M** (incl. ~0.7 M host-only diagnostics) | |

Net ≈ −18 M self Ir over 150 frames, i.e. **~−1.5% of the draw path — against a wall-clock delta of
+1.0%.** Both readings are "roughly neutral", and neither supports "materially faster". Note also
that the actual rasterization entry (`tgfx_draw_mesh_mvp`) moves **+0.01%** between arms, which is
the same conclusion from a different angle: no draws disappear.

**Consequence.** The review fixes did not break a working speedup; the speedup was never there. The
correctness work (B1/B2/M1–M5) moved bookkeeping *back into* the cull pass — per-section hash
validation, `publish_lights`, the invalidate, the tail — which is exactly the work the lever was
supposed to skip, and it was work the unsound version was not allowed to skip. An exact version of
this lever has a much smaller ceiling than `0fc236c` claimed.

**Recommendation: park it.** Keep `nodecull` default-off and do not spend a device cycle on it unless
the cheap follow-ups below change the arithmetic. If item 1 is revisited, the two variants that
address the actual cost are:

1. **Amortize the union.** Only build and test a union for parts with ≥ N sections (N≈4 at 4002,
   where the wrapper saved per part exceeds the union built per part). Parts below N are handled by
   the shipped per-mesh test at zero added cost. This is a pure skip-work gate and cannot change
   output, since the lever changes no draws.
2. **Attack the wrapper instead of the part.** The prize is the per-section wrapper around
   already-culled sections, so making `CGeometry__DrawSection`'s already-culled path cheaper helps
   *every* culled section — including the ~10/frame inside partially-visible parts that the union
   can never reach — and costs nothing per part.

## 4. What is NOT proven

* **Device A/B: not run, and now probably not worth running first.** The Old 3DS appliance was
  assigned to another agent for the duration. The prize figure carried over from `0fc236c`
  (~1.5–2.5 ms/frame at 4002) rested on reading "76.6 skippable staged records/frame" as draws;
  §4b shows they are records the shipped per-mesh cull already removed. ARM11 could still rank this
  differently than x86 — the wrapper is pointer-chasing and cache-bound, where the union test is
  VFP float work — so a device A/B is the only thing that could still rescue the lever. Absent one,
  the host evidence says neutral-to-negative.
* **kind-2 coverage is zero on every scene available to a scripted run.** A kind-2 slot exists only
  where `draw_transparent_geometry` / `draw_intersect_geometry` are forced FALSE, which only
  `trex.c` and `humvee.c` do. A 24-warp sweep reported `kind2=0/0` everywhere — not zero in
  wholly-culled parts, zero **at all**, i.e. `turokSectReplay` never replayed a kind-2 slot in
  these scenes. B1 is therefore fixed by construction (pass 2 and `turokSectReplay` now apply the
  same writes in the same order for every kind) but **not** covered by a runtime A/B. Closing it
  needs a scene with a TRex or Humvee in view, or a synthetic harness that forces the flags.
* **The tail's mid-part pool-exhaustion corner.** If the draw pool filled *inside* a part, the
  baseline's last record would be an earlier one than the tail records. The tail mirrors the same
  capacity conditions as a real stage, so "nothing staged" and "no tail" agree; the disagreeing
  case needs the pool to exhaust exactly inside a wholly-culled part, which no run here reached.
* **The near-plane margin is a bound, not a measurement of tightness.** `eps = 2⁻¹³` is ~1000× the
  true f32 dot-product error, so the implication is comfortably conservative; the census confirms
  it empirically (viol=0) but a float-boundary case has not been constructed.

## 5. Device A/B, when the appliance is free

The lever is a **runtime** knob in one binary — cfg key `nodecull` (and the bake knob
`TUROK_HW_NODECULL`) — so the device A/B is the same-binary comparison the state oracle uses, not
two binaries. Two arms, one build: `nodecull 0` and `nodecull 1` in `sdmc:/3ds/turok/turok.cfg`,
or two bakes of the same tree. Cross-binary A/B is not sound here: any code change moves
texture-handle positions and heap layout, which fakes differences in precisely the state this
lever touches (the same reason `TUROK_P1DEFER` is a runtime knob). Validate each arm against its
scene signature (4002/f7 ≈ 40.5 ms, nd ≈ 124) before reading a delta, and compare
content-normalized paired frames, never raw wall-clock.
