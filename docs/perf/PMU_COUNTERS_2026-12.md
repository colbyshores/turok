# ARM11 performance counters on the Old 3DS: what the CPU is actually doing (2026-12-13)

Work package WP0 of `docs/perf/SPEC_CPU_BOTTLENECK_PASS2_2026-12.md`. Old 3DS, 1x draw distance, warp 4002 (heavy) and 8491 (light), fake input 7, strictly
serial runs, 60 s each, 54 windows of one second after dropping the first 5. The harness is a scratch tree (`/tmp/kilo/pmu`, not on the branch): it brackets
four regions with counter reads and prints per-second means. **Every figure here is a median or mean over windows from ONE run per event pair.**

## 1. Method and validity (read this before trusting a number)

- **Mechanism:** `svcControlPerformanceCounter` (libctru `PERFCOUNTEROP_*`), the route documented in the vault note
  `50-tooling/3ds-arm11-cp15-performance-counters.md`. User-mode CP15 access is not available; the spec's first guess (`svcBackdoor`) is not needed and is not the default.
  The first version of the spec said the repo had no way to read the counters. That was wrong; the vault had it.
- **Two event counters per run plus a cycle counter**, so four runs cover eight events: A = instructions executed (`0x08`) + data-cache read miss (`0x0B`);
  B = instruction-cache miss (`0x00`) + instruction-fetch stall (`0x01`); C = data-hazard stall (`0x02`) + branch mispredict (`0x07`); D = data-cache write (`0x0C`) +
  write miss (`0x0D`). Event numbers are the libctru `PERFCOUNTEREVT_CORE_*` values.
- **Calibration check passed.** A 40,000-iteration dependent-add loop gives `ccnt=321358` against `ticks=322926` from `svcGetSystemTick` (268.11 MHz): **ratio 0.995**.
  (The first batch of runs did not log this line: the init messages were written before the debug flag was set and were dropped. The counters themselves were live in the windows. The fix buffers
  the init lines until the first window; run `A2` re-measured on warp 4002 and printed the ratio above. `readcost` and `[pmu] ready` printed too.)
- **Bracket cost is inside every figure.** One counter read costs **964 ticks** (three SVCs, read non-atomically a few microseconds apart). A bracket's delta contains about one read, so each per-call
  cycle count is about **1,000 cycles (3.7 us) too high**. For `turok_native_mesh_culled` (3,059 cycles measured) the real cost is about 2,100 cycles (7.8 us), which matches the earlier 6.8 us timer-based
  estimate. Ratios (instructions per cycle, stall shares) are slightly diluted the same way. Event counts per call are not affected.
- **Instrumentation overhead on the frame:** 42.3 ms instrumented against 40.5 ms uninstrumented (+1.8 ms, mostly the 246+110 reads per frame); `game` 26.7 against 24.6. The scene signature is right
  (nd 115 against 122; same scene, different draw split under the timers).
- **Limits:** one run per event pair; small regions (3,000 cycles) are indicative only; the scenery bracket is 4 calls a frame around a coarse loop.

## 2. Results, heavy scene (4002, 1x)

Per call except the scenery loop (per frame). "Instr/cycle" is the inverse of CPI. Stall shares are of the region's cycles. The two stall events can overlap, so do not add them blindly.

| region | calls per frame | cycles (incl. ~1,000 bracket) | cycles per instruction | D-read miss per 1k cycles | I-miss per 1k cycles | fetch stall | data-hazard stall | mispredicts per 1k cycles |
|---|---|---|---|---|---|---|---|---|
| scenery reject loop (per frame) | 4 | 130,055 (0.48 ms) | 4.8 | 3.11 | 1.3 | 10% | 10% | 1.16 |
| `turok_native_mesh_culled` | 246 | 3,059 | 4.0 | 1.80 | 5.2 | 29% | 20% | 1.76 |
| section replay, outcome staged as culled placeholder | 2 (median) | 10,922 | 3.6 | 1.92 | 7.0 | 27% | 21% | 1.74 |
| section replay, other outcomes ("visible") | 110 | 13,641 | 4.9 | 2.24 | 5.9 | 39% | 25% | 0.95 |

Light scene (8491), run A only: scenery loop 99,760 cycles per frame, CPI 3.6, D-miss 3.4 per 1k cycles; `mesh_culled` 2,644 cycles (141 calls), CPI 3.5; replays 11,000 cycles, CPI 3.6-3.9.

Frame-level arithmetic from the medians (upper bounds, each includes bracket cost):
- `mesh_culled`: 246 calls x 3,059 cycles = 0.75 M cycles = **2.8 ms per frame (about 1.9 ms after removing the bracket)**. This is larger than the 0.9 ms the earlier timer-based profile implied (that profile counted only the calls inside staging, 135 a frame).
- section replays: 110 x 13,641 cycles = **5.9 ms (about 4.2 ms net)**.
- scenery reject loop: 130,000 cycles = **0.48 ms**, which is about 6% of the 7.7 ms `env` zone. Confirms the census: the reject loop is not the scenery cost.

## 3. What the counters say

1. **The code runs at 3.5 to 5 cycles per instruction everywhere I measured, about 0.2 to 0.28 instructions per cycle.** The processor is stalled most of the time. This is the same picture the earlier CP15 run showed for the scenery walk (3.1 M cycles for 0.78 M instructions).
2. **Corrected 2026-12-26: it is largely an instruction-cache problem.** I-cache misses are 1.3 to 7 per 1,000 cycles. This line said that is about 0.5% of the cycles; at the 40 cycles or more a miss costs here it is 5 to 28%, which agrees with the fetch stalls in the table (10 to 39%).
3. **Data-cache read misses are modest** (about 2 to 3 per 1,000 cycles; 4 to 6 per call in `mesh_culled`). At an assumed 20 to 60 cycles per miss that is only 4% to 20% of the cycles. The penalty was not measured, so a D-cache bound cannot be ruled in or out at the top of that range, but it does not dominate.
4. **The stalls are fetch stalls (10% to 39%) and data-hazard stalls (10% to 25%).** Fetch stalls with almost no I-cache misses point at taken-branch and branch-redirect bubbles (the ARM11 resolves branches late and its predictor is small), call/return overhead, and instruction-queue starvation. Mispredicts are only 1 to 2 per 1,000 cycles, so most of the front-end stall is the cost of the branches themselves and not mispredicts.
5. **So the cost is a lot of short, branchy, dependent code, not cache thrash.** That is the kind of code where doing less work per call helps (fewer branches, fewer dependent loads), and where a lookup table that adds a branch or a dependent load can lose. It matches the history: the four reverted caches added branches and dependent loads, and the skip-work changes won.

## 4. The spec's open questions (section 12), answered where the data allows

1. **Is the scenery walk bound by D-cache, I-cache or stalls?** The reject loop is 0.48 ms of a 7.7 ms zone and is stall-bound with low miss rates, not miss-bound. Reordering its tests is closed (WP2). The other 7.2 ms of the zone is the static section draws, with the same profile as the replay.
2. **Do the culled records come from terrain or actors?** *Not answered.* The replay bracket classed only the deferred placeholder slots (kind 3) as "culled", and there are only about 2 of those per frame. The 85 records per frame that the earlier profile reported as staged-culled come from fast replays of ordinary slots whose stage-time test then culls them, and the bracket files those under "other". What the data does give: the section replays are split about 45% world (terrain) / 43% actor / 8% simple (per-window counts world 1,226 / actor 1,191 / simple 211 over about 24 frames), and on warp 8491 they are 207 / 3,002 / 212 (actor-heavy). A direct culled-at-stage split by owner needs a one-line change (classify by the stage verdict) and a rerun.
3. **Does `PLD` do anything on the ARM11?** Not tested; no reason to now that the loop is closed.
4. **How much of `mesh_culled` is cache misses?** About 4 to 6 data-read misses per call, which at 20 to 60 cycles is 80 to 360 of the ~2,100 real cycles (4% to 17%). The rest is instruction work and stalls, so cutting the arithmetic (WP1) should pay. This was the open risk for WP1; the counters make it less likely that the saving is eaten by a miss-bound floor.
5. **Node-level bound for culling actors before replay:** not located; untouched.

## 5. What this changes

- **WP1 (interval cull) looks more promising than the first estimate:** 246 calls a frame at about 2,100 real cycles is about 1.9 ms, so removing half of the instructions is worth up to roughly 1 ms, not the 0.3 to 0.5 ms first guessed. Still unproven until the paired device run.
- **WP3 (diet for culled records)** is still deferred; question 2 above has to be answered first (the one-line classification change).
- **Do not expect cache work to help.** Miss rates are low. Work that removes instructions and branches from per-section and per-node paths is what pays.
