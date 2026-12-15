# Hot-loop next steps — results (2026-12-15, `exp/hotloop-next`)

Companion to `SPEC_HOTLOOP_NEXT_2026-12.md`. Base: `611c54f` + `0fc236c` + `5e5cbe3`.
Scope executed: spec items 3, 5, 6 (items 1 milestones 1–2 and 2/4 were already closed).
**Device timing was NOT measured** — the Old 3DS appliance was assigned to another agent
for the duration. Every claim below is a work-counter, disassembly, or byte-exactness
result; none is a device speed claim.

## Method (host)
- Host build: `GFX=egl TUROK_OUT=<dir> bash tools/build_port.sh release`.
- Golden gate: nine dettick scenes (`w0,w2000,w6000,w8000,pause,map,sun,particles,pflame`)
  via `tools/golden_capture.sh`, compared by `convert -format '%#'` signature against a
  fresh parent capture (the committed manifest is stale-Fast3D-era; always re-capture parent).
- ARM gate: `make -f Makefile.3ds BUILD=<dir>`; warning set diffed against parent
  (235 warnings, build-path normalized); `arm-none-eabi-objdump`/`size` for codegen deltas.
- Callgrind: works ONLY on direct invocation (`valgrind ... turok`, not through `env`) and
  WITHOUT `--separate-threads=yes` (empty dumps otherwise). Total Ir across a run is
  audio-thread wall-clock noise; per-function Ir is deterministic and is what is quoted.
- **x87 caveat:** the host `-m32` build computes float on the x87 stack (extended
  precision). Float-rounding A/Bs on the host UNDERSTATE device divergence; true-float32
  checks (SSE or `-ffloat-store` synthetics) are the device-representative ones.

## Item 5 — smaller safe items

### B1 `476f6f2` retain key without memset, word-wise compare
`memset(k,0,40)` was dead (all 10 fields written); `memcmp(&k,&key,40)` replaced by a
branch-free word XOR compare (`turokRetKeySame`), with `_Static_assert` pinning
`sizeof(RetKey)==10*sizeof(DWORD)` (the spec's "48-byte" was wrong: 40 B, no padding).
Retain census (warp 4002, dettick, 150 frames): 14,336 calls (≈95/frame), hit 9,938.
ARM: `CGeometry__RetainReplay` 314→313 insns, `bl memset`+`bl memcmp` gone; geometry.c.o
.text 20,805→20,781 B. Goldens 9/9 identical.

### B3 `66e5c73` exact 256-entry LUT for the light dir/127 decode
Census: `turok_native_calculate_normal_dir` runs 148,191×/150 frames in warp 4002
(≈988/frame — 3.4× the spec's estimate), each call 6 `vdiv.f32` + 1 `vsqrt.f32`.
The dir/127 decode is a pure byte→float map; the LUT is bit-identical on both targets
(identical expression per entry; correctly-rounded single rounding; no `-ffast-math`
anywhere). ARM hot path: 6 vdiv → 3 vdiv (the 4th vdiv in the function is the one-time
init loop, placed out of line). Host callgrind Ir for the function neutral
(9,039,651 → 9,041,701) — the win is device-specific (VFP11 divide is iterative).
Goldens 9/9.

### B3-rejected reciprocal hoist (`v *= 1/s` for the normalize divides)
Host x87 harness: 0 differing coefficients in 600k+ samples (warps 0/4002/6000) — but
that is an x87 artifact: a true-float32 synthetic (SSE, and `-m32 -ffloat-store`) diverges
**27.1%** (162,590/600,000). The VFP computes in true float32, so the hoist would shift
~27% of light coefficients by 1 ulp on device while host goldens could not detect it.
Rejected on exactness; do not revisit without device pixel proof.

### B2 `26a1cb4` ResetAge head fast path inlined at call sites
Census: 1,145 / 3,130 / 399 calls/frame (warps 0/4002/6000); head-hits 37.4% / 35.3% /
34.8%. The age store + head test are inlined in the `CCacheEntry__ResetAge` macro; the
out-of-line call only runs for a real relink. Exact by construction (age store stays on
the head path — the discard policy reads `m_LastAccessed`; the function re-stores the same
`frame_number` on relink). ARM call sites show `str age; ldr head; cmp; beq` with the `bl`
only on the relink branch. Host Ir for `CCartCache__ResetAge` 10,905,128 → 9,514,790
(−12.7%). Goldens 9/9.

## Item 3 — light/state capture residue

### `53d01b1` generation-stamped light intern
Census: intern runs 442×/frame (warp 4002); publish cache hits 34,481/150 frames; the
gen-tag fast path fires on 35.2% / 41.5% / 65.8% of interns (warps 0/4002/6000), skipping
the ~84-byte three-part memcmp each time. Exact by construction (stamp bumped on every
republish; stamp match ⇒ memcmp would match; stamp mismatch ⇒ full memcmp still runs).
Invisible to oracles (stagehash hashes fields individually; entry 0 keeps stamp 0;
`s_pub_gen` starts at 1; rewind safe via monotonic gen). Host Ir for
`turok_native_light_intern` 3,355,991 → 2,679,869 (−20.1%). Goldens 9/9;
`TUROK_CAPONCE_CHECK=1` clean on warps 0/4002/6000.
**Note:** `TUROK_STAGEHASH` is NOT a cross-binary oracle (hashes pointer-valued fields —
parent vs candidate differ on every frame even in `canon` mode); cross-binary exactness
rests on goldens + CAP-ONCE.

## Item 6 — release-inert diagnostics gated out of the 3DS build (`bf4a296`)
- replay statetrace probe → `#if !defined(PLATFORM_3DS)` (getenv is NULL on 3DS; probe
  could never enable). ARM: `statetrace_enabled` bl 1 → 0.
- `turokStageTally()` → empty body under `PLATFORM_3DS`. ARM: bl count in geometry.c.o
  2 → 0.
- textload txidc census block → gated on `g_cfg_debug` (the same flag `plat3dsBootLog`
  already checks; `debug 1` in turok.cfg still gets the census).
- scene.c #12 instscan census → guard now `PLATFORM_PORT && !PLATFORM_3DS` (PLATFORM_3DS
  defines PLATFORM_PORT, so the census had been compiling into the device build).
  scene.c.o .text 37,958 → 36,303 B.
Goldens 9/9; ARM warnings identical (235/235).

## Device A/B — safe items on the Old 3DS (2026-12-15, 6 interleaved cycles, warp 4002)

Appliance back online. BASELINE = `fb52145` (audit/o3ds-sonnet, before the hot-loop pass);
CANDIDATE = `5b14701` (B1 retain-key, B3 light-dir LUT, B2 ResetAge, gen-tag intern, diagnostic
gates; nodecull lever compiled in but **default off** — `TUROK_HW_NODECULL` was NOT baked and the
cfg default is 0, so the candidate ran the normal replay path).

### Protocol
- Both arms clean-built with identical knobs, separate worktrees (`/tmp/kilo/hotloop_parent` @
  `fb52145`, `/tmp/kilo/hotloop` @ `5b14701`):
  `make -f Makefile.3ds BUILD=build_3ds_hw clean` then
  `TUROK_HW_HARNESS=1 TUROK_AUTOQUIT=60 make -f Makefile.3ds BUILD=build_3ds_hw -j$(nproc) TUROK_HW_WARP=4002 TUROK_HW_FAKEINPUT=7 TUROK_HW_FPS=0 TUROK_HW_TICK=0 TUROK_HW_DRAWDIST=1 TUROK_HW_NOCENSUS=1 TUROK_HW_QUIETLOG=1 hw-3dsx`
- Defines verified in the emitted compile commands (all 9 harness `-D`s × 110 TUs on both arms;
  zero `TUROK_HW_NODECULL` in either build log). Autoquit hook (`svcGetSystemTick` in
  sys_3ds.c.o) verified in both.
- Binaries: baseline md5 `2c0ac4aaa652d5f67ad1977c5aa7216a` (9,541,896 B),
  candidate md5 `6cc891922b1a5d2332776ff0ce4eb3b8` (9,540,804 B, −1,092 B). Saved at
  `/tmp/kilo/hotloop_dev_baseline/` / `_candidate/`.
- 3 interleaved pairs B,C,B,C,B,C via `tools/hw_cycle.sh --no-build --secs 60`, fresh
  `TUROK_HW_WORK` per cycle, arm binary staged + md5-verified before every cycle.
- All 6 cycles **FRESH / SOAK_OK**: warp 4002 reload present, identical start pose (`[campos] f=0`
  byte-identical across arms), clean self-quit, zero CRASH/abort/WATCHDOG lines, 0 log lines
  dropped. Logs + rings at `/tmp/kilo/hotloop_hw_<arm>_p<N>{.log,_ring.csv.log,_blk.csv.log}`.

### Scene signature (actual; ring = last 1024 frames of each 60 s walk)

| cycle | frames/60s | tot mean/med/p95 ms | game mean ms | ndraws mean/max |
|---|---|---|---|---|
| base_p1 | 1853 | 34.28 / 33.70 / 50.60 | 20.55 | 105.0 / 292 |
| cand_p1 | 1802 | 33.09 / 33.60 / 50.00 | 19.37 | 84.9 / 246 |
| base_p2 | 2032 | 30.16 / 33.10 / 50.10 | 16.52 | 85.0 / 328 |
| cand_p2 | 2020 | 30.61 / 33.20 / 50.00 | 17.30 | 87.1 / 331 |
| base_p3 | 1836 | 34.17 / 33.50 / 66.00 | 19.92 | 86.5 / 250 |
| cand_p3 | 1922 | 29.23 / 32.60 / 50.00 | 16.49 | 71.9 / 325 |

The spec signature (4002/f7 ~40.5 ms, nd ~124) is heavier than any run this session: the
fakeinput-7 walk is timing-dependent, so each run's ring window lands on a different segment of
the walk. Both arms sit in the same heavy-scene family and match each other cycle-to-cycle —
that arm-to-arm agreement (same scene, same workload) is the validity check that was used.

### Results (candidate − baseline, per pair)

| metric | pair1 | pair2 | pair3 | mean | same-arm spread |
|---|---|---|---|---|---|
| Δ frame-mean ms | −1.18 | +0.45 | −4.94 | −1.89 | 3.9–4.1 ms range |
| Δ frame-median ms | −0.10 | +0.10 | −0.90 | −0.30 | ~0.5 ms |
| Δ game-mean ms | −1.18 | +0.78 | −3.43 | −1.28 | 2.1–4.0 ms range |
| Δ game-ms-per-draw µs | +32.5 | +4.3 | −0.7 | +12 | 31–36 µs range |
| Δ replay bucket ms | +0.60 | −0.25 | −1.08 | −0.24 | — |
| Δ stage bucket ms | −0.37 | +0.30 | −0.76 | −0.28 | — |
| Δ end bucket ms | −0.60 | −0.07 | −0.42 | −0.36 | — |
| Δ env / gpu bucket ms | −0.24 / −1.08 | −0.23 / −0.25 | −1.37 / −0.14 | −0.61 / −0.49 | — |
| Δ frames/60s | −51 | −12 | +86 | +8 (+0.4%) | ±100 |

A multivariate per-frame regression (`tot ~ a + b·ndraws + c·nverts`) gave intercept deltas
+3.20 / +0.24 / −2.01 ms — the walk-path divergence makes the per-run slopes unstable (b ranged
2–142 µs/draw across runs), so it is reported as further evidence of noise dominance, not as a
discriminator. Matched-ndraws bin comparisons (same-pair, same draw-count bins) also flip sign:
+1.84 ms (p1), −0.62 ms (p2).

### Verdict
**Neutral within noise — no regression, no provable win.** Every delta flips sign across pairs
and sits inside the same-arm run-to-run spread (walk-path divergence dominates; the appliance's
usable resolution is ~1 ms/frame). The expected device effect of the safe items is sub-noise
(host Ir −12.7 % ResetAge, −20.1 % light intern, 6→3 vdiv light decode, memset/memcmp gone,
diagnostics compiled out); the device can neither confirm nor refute it, and **host work-counter
reduction remains the primary evidence** for these items. No clear regression appeared, so no
attribution bisect was run. The safe items stand on their exactness gates (goldens 9/9, CAP-ONCE,
disassembly) — the device A/B adds "does not regress on hardware".
**nodecull remains parked default-off and was NOT device-tested** (this A/B deliberately did not
spend cycles on nodecull ON).

### Next-step recommendation
- Do not spend more appliance time on sub-noise CPU items; the Old 3DS cannot resolve them and
  the walk-divergence noise floor (~4 ms on raw means) will keep eating anything under ~1 ms.
- If a device-verifiable win is wanted next, the only lever with a predicted effect above
  resolution is **nodecull ON** (census-predicted ~1.5–2.5 ms/frame at 4002): run its own paired
  A/B (cfg `nodecull 1` vs `0`, or per-arm `TUROK_HW_NODECULL=1` bake) when appliance time is
  approved for item 1 milestone 3.

## What remains blocked
- Item 1 milestone 3 (production cull) — needs its own device A/B with the nodecull lever ON;
  not run in this pass (lever left default-off by directive).
