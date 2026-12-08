# Handoff: Turok native-renderer port — state of work and what remains

Audience: the next agent picking up this project cold. Read `AGENTS.md`
and `CLAUDE.md` first; this document adds the current state, the rules
learned the hard way, and the exact remaining roadmap. The deep texture
spec is `docs/TEXTURE_CACHE_WARMING_ROADMAP.md` on this branch.

## 1. What this project is

A port of *Turok: Dinosaur Hunter* (N64, 1997) to PC and Nintendo 3DS
from the original Iguana/Acclaim engine source. The renderer is a
**state-driven native renderer**: the game builds an ordered native draw
stream, replayed by an OpenGL backend on PC and a Citro3D/PICA200
backend on 3DS. The old F3DEX/GBI display-list interpreter (Fast3D) is
**removed and must not be reimplemented** — it is a phase-1 parity
reference only. Vanilla ROM assets are always the fallback; the user
supplies their own ROM. No game data is in either repo.

## 2. Repositories and branches (verified 2026-12)

| Place | State |
|---|---|
| `colbyshores/turok-3ds` (origin, **PRIVATE**) | Main development repo. `master` = native-renderer tree. `hw-soak` = protected hardware-test harness branch (never merge into `master`, never copy its files into `master`; see `AGENTS.md`). |
| `colbyshores/turok-port` (upstream remote, PUBLIC) | `master` mirrors turok-3ds master; `legacy-port` is the preserved snapshot of the former GBI/Fast3D port. Ask before deleting it. |
| `feat/texture-cache-warming` (origin, private) | Current work branch, off `master` 9729115. 4 commits ahead: spec `27fc641`, M1 `fd6df36`, M2a `30e0ede`, M2 `0275446`. |
| Local worktrees | Main tree `/mnt/nas/Development/turok` on `exp/native-drawstate` at `665ad42` — **has the user's uncommitted work in `control.c`/`tmove.c` and compacted `CLAUDE.md`/`AGENTS.md`; do not touch, stash, or commit it.** Roadmap worktree: `/tmp/kilo/wt_texture`. |

Merged history that matters: `07ea72f` merged `exp/proven-fixes` into
`master` with the harness stripped (`make hw-3dsx` does not exist on
`master`); `9729115` rewrote the README for the native renderer and is
byte-identical on both repos' masters.

## 3. Rules (each was paid for; do not relearn them)

1. **No bandaids, no per-scene tuning, no unproven fixes.** Decode the
   evidence first (Luma crash dumps, boot.log counters, host probes).
   If a change cannot be proven, revert it until the root cause is
   known. Wrong-path changes from this project's history were measured
   and discarded: residual-VBO caching (98% hits, no gain), LUT fog
   (rejected; fog is vertex fog), heap-pressure theory of the slowdown
   (disproven — ~48.9 MB linear free on the user's New 3DS).
2. **Every tested fix is its own commit**, heavily documented: rationale
   plus profiling data in the commit message and comments in the code.
   Another AI model reviews this work; leave a paper trail.
3. **Never push a crashing or unverified build to the user's console.**
   The user is a visual validator only. All scripted testing is yours,
   on the hardware appliance (below).
4. **`hw-soak` stays isolated and protected** (no force-push, no
   delete). It is `master` + harness, gated by `TUROK_HW_HARNESS`;
   `Makefile.3ds` release hard-errors if the gate is set.
5. Verdicts on hardware are **positive signals only**: `SOAK_OK` means a
   FRESH boot.log (md5 changed) plus a new `hw_done.txt` tick. `STALE`
   is not a pass. On `TIMEOUT`, do not raise the timeout — find what
   cannot happen. Judge HTTP fetches by body, not status (ATM serves
   missing files as 200/`file not found`). Full contract:
   `docs/gbi-free/HW_SOAK_HARNESS.md` on the `hw-soak` branch.
6. Never `DoApplicationJump` (wedges APT on Old 3DS); `exit(0)` is the
   chain-load handoff. Use `svcGetSystemTick`, never `osGetTime`, for
   timed deadlines on 3DS.

## 4. What is done (renderer state)

The native renderer is visually correct on hardware (user-confirmed: no
graphical bugs). Fixed and merged on `master`, each individually
committed with data on the proven-fixes line: stereo GPU crash
(command buffer sized `C3D_DEFAULT_CMDBUF_SIZE * 16`; the mid-replay
`FrameSplit` backstop removed — shipped scenes use 3.5–8.2% of the
segment), inverted textures, temple pop-in/black rectangle, white blob
shadows (`ZMODE_DEC` with the reference −0.0015 bias), blue fog banding
(vertex fog; fog applied to final combiner RGB), viewmodel/hand
clipping (near-depth band; a proven far-depth-clear replacement is
still an open item, see §6), shadow/blood decal z-fighting, plus perf
steps (bind and uniform dedup, retained-material dedup fixed from a
~927K-tick scan to ~187K, temple present 1500 ms → ~200 ms class on
Old 3DS). The gated `diagperf` diagnostic proved the New 3DS
clock/cache speedup **is** engaged on the user's console — remaining
slowness is not a missing flag.

**Open performance problem (no owner yet):** heavy slowdown remains in
enemy-dense areas. Best data: 194 `[diagperf]` windows (~23,000 frames)
from the user's console — typical p50 33 ms, heavy windows p50
83–107 ms / p95 132–150 ms. Appliance boss-arena sample: p50 149 ms
with renderer only ~25 ms replay + ~13 ms staging, instance advance
<1 ms/call. Conclusion so far: distributed simulation/AI/particles/
collision + music/texture first-use load spikes; there is **no single
confirmed hot function**. Do not guess one — profile per subsystem.

## 5. The texture series (current branch)

Spec: `docs/TEXTURE_CACHE_WARMING_ROADMAP.md` — read it in full. Model:
identity-keyed residency; GBI parity is the guide (the GBI build has no
first-use texture hitch and no New 3DS slowdown — that is the gap this
series closes). Layers already in tree: 256-entry identity decode ring
(`TUROK_TXIDC_N`, `textload.c:356+`), content-hash GPU registry
(`tgfx_c3d.c`), PD-rev4 owner ledger (`tgfx_common.c:380+`), Phase-5b
bake keyed on an input-identity FNV (`turokNativeTexKey`).

Done on this branch:

- **M1 pin (`fd6df36`)** — `texwarm 1` in `turok.cfg` additionally
  adopts every decoded texture under a level-lifetime owner
  (`tgfx_owner_adopt_as`), released at `CScene__RequestLevel` /
  `CScene__Destruct`. Appliance A/B (warp 0): identical counters to
  baseline (46 misses, 57 GPU creates, 0 TexInit failures) — safe,
  benefit by construction. Default off.
- **M2a byte meter (`30e0ede`)** — `tgfx_tex_bytes_live()` (turok_gfx.h;
  C3D: POT-padded RGBA8 + mip chain; GL: `w*h*4`). Read-only.
- **M2 global warm (`0275446`)** — `[texcensus]` at texture-sets header
  receipt (census = **1033 sets** globally); `CScene__WarmStep` walks
  the global index one set per drawn frame; `CTextureLoader__
  WarmAllTextures` decodes every (bitmap × palette) and pins it;
  stops at `texwarm_budget_kb` (default 8192, metered live).

**Measured M2 verdict (appliance, 90 s, log-body judged):** warp 0 warm
arm budget-stops at set 366 with 8,400,896 live bytes, 1523 decodes
front-loaded then flat, 0 TexInit failures. Warp 2000 warm arm is
**worse than baseline** (2003 misses and rising, ~133–150 ms presents
vs ~67 ms; baseline 33 misses) — global index order spends the budget
and opening seconds on sets the level never uses, and the pass is
still walking when gameplay starts. Census and budget mechanisms work;
global warm is not a benefit at default budget. **`texwarm` stays
default-off.** ~3 s watchdog stall flags during warm also show the
step must be time-boxed, not whole-set.

### Next: M2b — level-used enumeration (the blocking milestone)

Warm only what the level draws. Required work:

1. **Geometry-block parse for used sets.** No existing code enumerates
   used sets; build it from the chain that draw already uses: level
   grid sections (`CScene` grid-sections index) → static/simple
   instance lists → object indices → per-object geometry blocks →
   `CGameSection.m_nTextureSet` (taken in `CGameObject__...Take...`,
   `romstruc.c:5136`; object texture loader construction at
   `romstruc.c:5108`). Include the sky set (`CART_LEVEL_isSkyTextureSet`,
   loader built in `CScene__LevelIndexReceived`, scene.c:1205) and
   particle-effect sets (`particle.c:1554` `ConstructFromIndex` from
   the effect's `m_nTextureSet`). Dedup set indices.
2. **Time-boxed warm step.** Replace one-set-per-frame with a tick
   budget per frame (`plat3dsTick` delta, harness code already uses
   the pattern), so no warm step can produce the ~3 s stalls measured
   in M2. Warm (bitmap × palette) per set; particles only ever use
   palette 0 (`particle.c:2755`).
3. **Eviction-heavy acceptance scene.** All appliance tests so far are
   stationary warps (no eviction, tiny working sets: 33–46 misses).
   M2b's proof needs a traversal/level-transition run where cart
   blocks actually evict: expect `[txidc]` misses concentrated in the
   warm window, flat afterwards, and no `C3D_TexInit FAILED`. Use
   warps 0 and 2000 plus at least one transition; judge `[txidc]`,
   `[texwarm]`, `[texcensus]` and present intervals from boot.log.
4. Only after that A/B shows a real win, discuss flipping the
   `texwarm` default. Budget remains `texwarm_budget_kb` on
   `tgfx_tex_bytes_live()`.

### Then: M3 pack-ready lookup, M4 512×512

- **M3** — one lookup point in `turokNativeDecodeTexture` before the C
  decode, keyed on the input-identity FNV (same key as
  `TUROK_BAKE_DUMP` / `tools/bake_3ds.py`). Provider order: RomFS-baked
  pack → SD pack → vanilla decode. When the user builds the HD pack
  (target: iddqd-textures at 512×512), it is baked into the 3DSX RomFS.
  The Phase-5b bake (`tgfx_texbake`, `bake_textures`/`bake_swz` cfg) is
  the reference file-format implementation. Host gate:
  `tools/bake_check.py` must stay at 0 mismatches.
- **M4** — 512×512 replacements: the pack entry carries its own dims
  (today everything derives dims from `CROMTextureFormat`; the
  non-native tail of `LoadTexture` asserts ≤64×64). Thread provider
  dims into `tgfx_tex_create(w, h, …)` (already explicit), decide mip
  chain per texture (`nativemip`), and price at GPU bytes (512² RGBA8
  = 1 MiB, +33% with mips). Vanilla boot must be unaffected.

### Later, separately flagged (do not fold into texture work)

- MDK-style lighting/shadow/reflection model as `turok.cfg` flags with
  vanilla defaults (reference implementation in `/mnt/nas/Development/
  mdk-sdl`; its texture preload/pin work is commits `b767bb75`,
  `aa6ecd04`, stream worker `c95310c9` there).
- A texture streaming worker (MDK analogue) only if M2b's synchronous
  warm measurably misses budget.
- The distributed-simulation slowdown (§4) as its own profiling series.

## 6. Residual risks (deliberately untouched — no proven failure)

- Texture **handle generations**: a published handle can outlive its
  registry slot; the mitigation in tree is the `tgfx_tex_alive()` guard
  in `CTextureLoader__LoadTexture` (textload.c:707). Do not remove it.
- Owner ledger **adopt-on-alloc-failure** reports "leak" (safe side).
- Viewmodel near-depth band is a documented workaround pending a
  proven far-depth-clear replacement.
- The decode ring keys on the texture-set ROM **pointer** (stable per
  set); any SD/RomFS pack must key on the input FNV, never the pointer.

## 7. How to build and test

Host (fast iteration, GL backend):

```sh
cd /tmp/kilo/wt_texture          # feat/texture-cache-warming
TUROK_OUT=/tmp/tbx_tex GFX=egl bash tools/build_port.sh release
# in the run dir with baserom.us.v12.z64 + turok.cfg:
TUROK_NATIVE_OWNERTEST=1 TUROK_MAX_FRAMES=300 ./turok   # expect [ownertest] PASS
```

Do **not** use `make -f Makefile.port link` — it is a stale M1-era
target that fails on missing fast3d includes. `build_port.sh` is the
real host build (it force-recompiles; NFS timestamps defeat `make`).

Hardware appliance (Old 3DS, 192.168.4.167, netload autoboot; slider
state matters — mono vs stereo changed results historically):

```sh
# scratch tree ONLY (never push it): detached worktree at the branch tip,
# then cherry-pick the harness commits from hw-soak:
git worktree add --detach /tmp/kilo/wt_hwtest <branch-tip>
git -C /tmp/kilo/wt_hwtest cherry-pick d13b36a 0a07164 3863951 590c9b0 1068956
# resolve the three additive conflicts (sys_3ds.c, Makefile.3ds, config.c
# - keep BOTH sides), copy the [hwtime] block from exp/proven-fixes'
# port/src/sys_3ds.c, add TUROK_HW_TEXWARM/TUROK_HW_NOCENSUS bakes
# (Makefile HW_DEFS forward + config.c apply, scratch-only), and copy in
# turok.jpg + baserom.us.v12.z64 (untracked build assets).
TUROK_HW_WARP=0 TUROK_HW_TEXWARM=1 TUROK_HW_NOCENSUS=1 \
  tools/hw_cycle.sh --secs 90 --cycles 1   # in /tmp/kilo/wt_hwtest
# pull the log by body, not status:
python3 /mnt/nas/Development/netload_stub/tools/atmctl.py --ip 192.168.4.167 discover
curl -s http://192.168.4.167:8080/3ds/turok/boot.log
```

A/B protocol per milestone: same warp, `TUROK_HW_TEXWARM=0` vs `1`,
compare `[txidc]`, `[texwarm]`, `[texcensus]`, `C3D_TexInit FAILED`,
`[hwtime]` presents. Amend the (unpushed) milestone commit with the
profile data, or add it in a follow-up commit if already pushed.
User's console (New 3DS, ftpd-pro 192.168.4.90:5000, SD
`3ds/turok/turok.3dsx`) receives builds **only** when the user asks,
and never a harness build.

## 8. Pointers

- Durable knowledge: Obsidian vault via `port-docs` MCP, project slug
  `turok` (`10-projects/turok/findings/…`); harness runbook
  `20-runbooks/3ds-autonomous-hardware-profiling-loop.md`; read the
  vault's `30-architecture/patterns/` and `50-tooling/` before
  architecture/tooling answers.
- In-repo findings: `docs/gbi-free/findings/` (per-iteration evidence,
  esp. `phase5b-*` for the bake, `pd-revision-4-resource-ownership.md`
  for the ledger), `docs/3DS_PERFORMANCE.md`.
- Sister projects with solved analogues: `/mnt/nas/Development/mdk-sdl`
  (texture preload/pin, streaming, MDK lighting), Forsaken 3DS (FCRAM
  pressure work, commits 2026-02-11…2026-05-28).
