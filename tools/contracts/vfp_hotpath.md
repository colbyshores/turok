# VFP hot-path contract (Turok 3DS) — what `tools/gates_vfp.py` enforces

Target: Old 3DS, ARM11 MPCore, VFP11 / VFPv2, devkitARM `-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -O2`.
The rules and their IDs are CLAUDE.md §9c (adopted from T2K `AGENTS.md`); this file says how each is checked.
Ported from T2K `tools/runner/gates_vfp.py` / `audit_r11_idiv.py` (also in mdk-sdl and Forsaken), with one
change of method: those read the C++ source; this gate reads the **disassembly of the real 3DS objects**, so
what it judges is what the ARM11 runs. Nothing here imports or points at the sibling repos.

## How it reads the build

1. `make -s -B -f Makefile.3ds BUILD=<dir> -n <dir>/turok.elf` lists every compile command (all 271) and the link.
2. **R10** is checked on those commands: every compile and the link carry `-march=armv6k -mtune=mpcore
   -mfloat-abi=hard -mtp=soft`, every C/C++ compile carries `-O2`, none carries `-ffast-math`, `-Ofast`,
   `-fsingle-precision-constant`, `-funsafe-math-optimizations` or a soft float ABI.
3. Each of our TUs (`src/`, `port/`, `turoksnd/`; vendored `lib/` is out of scope) is recompiled with its exact
   command plus `-g` into `<dir>/vfpgate/`, keyed by a hash of the command and the TU's quoted-include closure,
   so an unchanged TU is reused (warm run ~4-5 s, cold ~12 s). `-g` does not change the code (checked:
   `objdump -d` of the `-g` and the plain `tgfx_common.c.o` are identical).
4. `arm-none-eabi-objdump -d -r -C -l` of each object. With `-ffunction-sections` every function is its own
   section; `-l` names the innermost **source** function of every instruction, so code a static helper inlined
   into its caller is counted, pinned and baselined as the helper's (`TU::helper`).
5. Loops are the natural loops of each section's control-flow graph (an edge to a dominator). A backward branch
   alone is not a loop: GCC branches back from out-of-line blocks and to shared exit blocks.

## The rules, mechanically

| rule | what is counted (per function, one unit per instruction or call) | where | gated |
|---|---|---|---|
| R2 | `vcvt`/`vcvtr` `.s32`/`.u32` from `.f32`/`.f64`; calls to `__aeabi_f2iz/f2uiz/d2iz/d2uiz/...`, `lroundf`, `lrintf`, ... | hot | ratchet |
| R3 | `vmrs APSR_nzcv, fpscr` (a `vcmp` result moved to the ARM flags: a branch or a conditional instruction follows) | hot | ratchet |
| R4 | any `.f64` instruction; calls to the soft-double helpers (`__aeabi_d*`, `f2d`, `d2f`, `i2d`, ...) and to double libm (`acos`, `fmod`, `floor`, ...) | **every function** | ratchet |
| R5 | source screen of the hot function's body: `for (float x ...` or a `for (x = ...` whose `x` is declared float/double | hot | ratchet |
| R11 | calls to `__aeabi_idiv/uidiv/idivmod/uidivmod/ldivmod/uldivmod` (a constant divisor is a multiply and never appears) | hot | ratchet |
| T2 | a conditional branch fed by `vmrs APSR_nzcv` that is a loop's condition: the latch's back edge, or the exit test of the header/latch block (a `break` mid-body is not the condition) | **every function** | ratchet |
| R6 | calls to libm (`sinf`, `cosf`, `atan2f`, `fmodf`, `floorf`, `sqrtf` when not inlined, ...) | hot + whole-build total | **information only** |
| R7 | `vdiv` / `vsqrt` | hot | information only |
| R10 | build flags (above) | every command | hard fail |
| R1 | `threadCreate(worker, ...)` sites and whether the worker's body reads/sets FPSCR | all | listed, review-only |
| W | compiler warnings per TU from the `-g` compiles (15 today: `c3d_ctx_3ds.c` 9, the C-only `-Wno-*` options on the one C++ TU 6). The link adds one "uses 32-bit enums" note per object (217 today, deliberate `-fno-short-enums`): 15 + 217 = the 232 of the build log | our TUs | ratchet |
| F64 | `.f64` lines in the linked `BUILD/turok.elf` (`objdump -d turok.elf \| grep -c '\.f64'`, 828 today: ours 571, toolchain 257, see `--r4-split`) | ELF | ratchet (skipped without an ELF) |

R6 is information only by the owner's ruling (2026-12-18): no trig LUT mandate. Read the counts against a
profile. Two facts to keep: VFPv2 has no float floor, so `floorf` is always `bl floorf`; and this newlib's
`sinf`/`cosf` contain 44-45 `.f64` instructions each (they compute in double), so a hot `sinf` is also hidden
double work (they are toolchain code, outside the R4 ratchet; see `--r4-split`).

Not mechanical (review + hardware): R1 beyond the site list, R7 decisions, R8, R9, T1, P1-P6.

## Hot set

HOT (CLAUDE.md §9c) = top 15 of a current profile, OR >= 256 runs/frame, OR `/* @hotpath */`.

* `tools/contracts/hotpath_corpus.json`: `{file, symbol, scope, why, source, status}` per function, built
  from real captures (sources listed in the file). `scope: body` = every instruction of the function (and of
  what is inlined into it) is hot; `scope: loops` = only its loop bodies (once-per-frame drivers such as
  `CScene__DrawEnvironment`, whose per-frame prologue is not the hot part). `status: pending` = on a branch not
  merged yet; the gate says when such a function appears (the 41 effects entries were activated when the
  effects branches merged, feat/graphics-all 2026-12-18).
* `/* @hotpath */` inside a function or directly in front of its definition: that function, scope body.
* An instruction is hot when its source function OR the function it was inlined into is hot.
* A function newly in the top 15 (or >= 256 calls/frame) of a new capture is in scope from that capture on:
  `tools/hotpath_corpus.py <profile>` lists the candidates (see its header).
* A corpus entry that is in neither the objects nor the source FAILS (stale); one that is defined but emits no
  code is a note. A corpus older than 45 days is a note.

## Exemptions (pins)

Exactly the §9c grammar, inside the function body or directly in front of the definition:

    /* @vfp-exempt R<id>[,R<id>...] — <reason>. measured <cost-or-n/a>. Verified <YYYY-MM-DD>. */

Rule ids R1-R11, T1, T2. The em dash is part of the grammar. The comment may wrap (`*` continuation lines are
fine). FAILS: a `@vfp-exempt` that does not parse (including `//` style), an unknown rule, a reason shorter
than a few words, no `measured` part, an invalid or future date, a pin attached to no function. A pin zeroes
those rules for its function (and for the code inlined from it). `--burndown` lists pins that suppress
nothing in the current build (burn-down candidates).

## Ratchet

`tools/contracts/vfp_baseline.tsv`: `rule  class  TU::function  count`, today's legacy counts. FAIL when a count
goes above its row or a (rule, function) has no row. A lower count passes and prints `can tighten`; run
`tools/gates_vfp.py <build> --bless` and commit the smaller file (review the diff: --bless also accepts new
rows, so never bless to make a failure go away). Do not "fix" ported gameplay predicates (collision, AI, hit
windows) to burn rows down: they are the protected set; pin them with a measured reason instead, or leave the
row.

## Commands

    tools/gates_vfp.py build_3ds                 the gate (tools/check.sh runs it)
    tools/gates_vfp.py build_3ds --list          every hot function with R2 R3 R5 R11 | R6 R7
    tools/gates_vfp.py build_3ds --burndown      baseline rows largest first, pins and what they suppress
    tools/gates_vfp.py build_3ds --r4-split      the ELF's `.f64` by owner: ours hot/cold, vendored, toolchain
    tools/gates_vfp.py build_3ds --bless         rewrite the baseline
    bash tools/test_gates_vfp.sh                 the self-test (injected violations must fail)
