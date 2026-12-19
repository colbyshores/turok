#!/usr/bin/env python3
"""gates_vfp.py -- the CLAUDE.md 9c ARM11/VFP rules, enforced from the 3DS build's own objects.

    tools/gates_vfp.py [BUILD_DIR]            gate (default build_3ds, a finished `make -f Makefile.3ds BUILD=...`)
    tools/gates_vfp.py BUILD_DIR --list       also print every counted function (hot set + whole-build rules)
    tools/gates_vfp.py BUILD_DIR --burndown   the baseline rows and pins, largest first, and what can be retired
    tools/gates_vfp.py BUILD_DIR --bless      rewrite tools/contracts/vfp_baseline.tsv from this build (review the diff)
    tools/gates_vfp.py BUILD_DIR --json FILE  machine-readable result
    tools/gates_vfp.py BUILD_DIR --r4-split   where the ELF's `.f64` instructions come from (ours / vendored / toolchain)

Self-contained: needs python3 and devkitARM's arm-none-eabi-objdump (DEVKITARM, default /opt/devkitpro/devkitARM).
It disassembles every object of the build (`objdump -d -r -C`, -ffunction-sections so one section per function),
so it judges the code the 3DS runs, with the exact Makefile.3ds flags, not the source text. The contract it
enforces is tools/contracts/vfp_hotpath.md; the hot set is tools/contracts/hotpath_corpus.json plus every
function carrying `/* @hotpath */`.

Per function it counts (one unit per instruction or per call):
  R2   float -> int: vcvt/vcvtr .s32/.u32 from .f32/.f64, calls to __aeabi_f2iz/f2uiz/d2iz/d2uiz, lroundf, lrintf...
  R3   float compare feeding the ARM flags: `vmrs APSR_nzcv, fpscr` (each is a vcmp result driving a branch or a
       conditional instruction)
  R4   double: any `.f64` instruction, calls to the soft-double helpers (__aeabi_d*, f2d, d2f, i2d...) and to the
       double libm entry points (acos, sin, fmod, floor...)
  R5   float loop counter (source screen of the function body: `for (float x ...` or a for-init of a float local)
  R11  runtime integer divide/modulo: calls to __aeabi_idiv/uidiv/idivmod/uidivmod/ldivmod/uldivmod
  T2   float loop condition: a conditional branch whose flags come from `vmrs APSR_nzcv` and that is a loop's
       condition (the latch's back edge, or the exit test of the header/latch block); loops are the natural loops
       of the function's control-flow graph (an edge to a dominator), not merely backward branches
and, as INFORMATION only (never a failure, never baselined):
  R6   libm calls (sinf/cosf/atan2f/fmodf/floorf/...): the owner ruled trig LUTs unnecessary; counts are printed
       so a profile can be read against them. VFPv2 has no float floor, so floorf is always `bl floorf`.
  R7   vdiv/vsqrt in hot functions
Scope: R2/R3/R5/R11 on HOT functions only (corpus scope "body" = the whole function, "loops" = only the
instructions inside loop spans, for once-per-frame drivers whose hot part is a loop); R4 and T2 on EVERY
function we compile (src/, port/, turoksnd/; vendored lib/ and the toolchain libraries are reported apart).
R10 (build flags) is checked from `make -n` of every 3DS compile and the link.

Third-party code (CLAUDE.md 9c Scope: vendored third-party code is out of scope). lib/ (citro3d) is not compiled
into the judged set at all. third_party/ (the self-updater library, a git submodule) IS compiled and disassembled,
so the R1 screen still sees its worker's entry, but its functions are never gated or baselined (their counts are
printed on one note line). The prebuilt portlib archives the updater links (libcurl, mbedtls; THIRD_PARTY_ARCHIVES)
carry `.f64` code of their own: the ELF census splits them out, so `F64 turok.elf` keeps its documented meaning
(ours + lib/citro3d + toolchain, 828 on a build without the updater) and `F64 updater-portlibs` ratchets the
third-party part on its own row (libcurl's progress/printf/getinfo; worker thread only).

Exemptions: an inline pin in the exact 9c grammar,
    /* @vfp-exempt R<id>[,R<id>...] — <reason>. measured <cost-or-n/a>. Verified <YYYY-MM-DD>. */
inside a function body (or directly in front of its definition) removes those rules' counts for that function.
A pin that does not parse, has no reason, a future/invalid date, or attaches to no function FAILS the gate.

Ratchet: tools/contracts/vfp_baseline.tsv holds today's legacy counts per (rule, function). A count above its
row, or a (rule, function) with no row, FAILS. A count below its row passes and is listed as "can tighten"
(run --bless and commit the smaller baseline). Exit 0 + "gates_vfp: PASS" when clean, 1 = violation, 2 = tooling.
"""
from __future__ import annotations

import argparse
import datetime as _dt
import json
import os
import re
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONTRACTS = ROOT / "tools" / "contracts"
DEFAULT_CORPUS = CONTRACTS / "hotpath_corpus.json"
DEFAULT_BASELINE = CONTRACTS / "vfp_baseline.tsv"

GATED = ("R2", "R3", "R4", "R5", "R11", "T2")
HOT_ONLY = ("R2", "R3", "R5", "R11")
WHOLE_BUILD = ("R4", "T2")
INFO = ("R6", "R7")
PIN_RULES = re.compile(r"^(R(?:[1-9]|1[01])|T[12])$")

COND = r"(?:eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?"
BRANCH_RE = re.compile(r"^b" + COND + r"(?:\.[nw])?$")
F2I_RE = re.compile(r"^vcvtr?" + COND + r"\.[su]32\.f(?:32|64)$")
FLAGSET_RE = re.compile(r"^(?:(?:cmp|cmn|tst|teq)" + COND + r"|(?:add|sub|rsb|rsc|adc|sbc|and|orr|eor|bic|mov|mvn"
                        r"|lsl|lsr|asr|ror|mul|mla|umull|smull|umlal|smlal)s" + COND + r")(?:\.[nw])?$")
F2I_CALLS = {"__aeabi_f2iz", "__aeabi_f2uiz", "__aeabi_d2iz", "__aeabi_d2uiz", "__aeabi_f2lz", "__aeabi_f2ulz",
             "__aeabi_d2lz", "__aeabi_d2ulz", "__fixsfsi", "__fixunssfsi", "__fixdfsi", "__fixunsdfsi",
             "lroundf", "lrintf", "llroundf", "llrintf", "lround", "lrint", "llround", "llrint"}
DOUBLE_HELPERS = re.compile(r"^__aeabi_(?:d\w+|f2d|i2d|ui2d|l2d|ul2d)$|^__(?:add|sub|mul|div|neg)df3$|^__extendsfdf2$"
                            r"|^__truncdfsf2$|^__float(?:un)?sidf$|^__(?:eq|ne|lt|le|gt|ge|un)df2$")
LIBM_FLOAT = {"sinf", "cosf", "tanf", "asinf", "acosf", "atanf", "atan2f", "powf", "expf", "exp2f", "logf",
              "log2f", "log10f", "fmodf", "floorf", "ceilf", "roundf", "truncf", "sqrtf", "hypotf", "sinhf", "coshf",
              "tanhf", "cbrtf", "frexpf", "ldexpf", "modff", "nearbyintf", "rintf", "remainderf", "sincosf"}
LIBM_DOUBLE = {"sin", "cos", "tan", "asin", "acos", "atan", "atan2", "pow", "exp", "exp2", "log", "log2", "log10",
               "fmod", "floor", "ceil", "round", "trunc", "sqrt", "hypot", "sinh", "cosh", "tanh", "cbrt", "frexp",
               "ldexp", "modf", "nearbyint", "rint", "remainder", "sincos"}
IDIV_CALLS = {"__aeabi_idiv", "__aeabi_uidiv", "__aeabi_idivmod", "__aeabi_uidivmod", "__aeabi_ldivmod",
              "__aeabi_uldivmod", "__divsi3", "__udivsi3", "__modsi3", "__umodsi3", "__divdi3", "__udivdi3",
              "__moddi3", "__umoddi3"}
INSN_RE = re.compile(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]{8}|[0-9a-f]{4}(?: [0-9a-f]{4})?)\s+(\S+)\s*(.*)$")
RELOC_RE = re.compile(r"^\s*[0-9a-f]+:\s+(R_ARM_\w+)\s+(\S+)")
FUNC_RE = re.compile(r"^[0-9a-f]+ <(.+)>:$")
CLONE_RE = re.compile(r"\.(?:isra|part|constprop|cold|lto_priv|localalias)(?:\.\d+)?")

PIN_START = re.compile(r"(?:/\*|//)[ \t]*@vfp-exempt\b")
PIN_RE = re.compile(
    r"/\*[ \t]*@vfp-exempt[ \t]+(?P<rules>[A-Z]\d+(?:[ \t]*,[ \t]*[A-Z]\d+)*)[ \t]+—[ \t]+"
    r"(?P<reason>.+?)\.\s+(?:\*\s+)?measured[ \t]+(?P<measured>.+?)\.\s+(?:\*\s+)?"
    r"Verified[ \t]+(?P<date>\d{4}-\d{2}-\d{2})\.\s*\*/", re.S)
HOTPATH_RE = re.compile(r"/\*[ \t]*@hotpath[ \t]*\*/")
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "defined", "__attribute__", "__asm__", "asm",
            "__declspec", "alignas", "_Alignas", "__typeof__", "typeof", "decltype", "static_assert",
            "_Static_assert"}


def die(msg: str) -> None:
    print("gates_vfp: " + msg, file=sys.stderr)
    print("gates_vfp: FAIL (tooling)")
    sys.exit(2)


THIRD_PARTY_SRC = ("third_party/",)
THIRD_PARTY_ARCHIVES = ("libcurl.a", "libmbedtls.a", "libmbedx509.a", "libmbedcrypto.a")   # $(PORTLIBS)/lib


def third_party_names(od: str) -> set[str]:
    """Every function the updater's prebuilt portlib archives define (nm --defined-only)."""
    lib = Path(os.environ.get("DEVKITPRO", "/opt/devkitpro")) / "portlibs" / "3ds" / "lib"
    nm = Path(od).with_name("arm-none-eabi-nm")
    names: set[str] = set()
    for a in THIRD_PARTY_ARCHIVES:
        if (lib / a).is_file():
            out = subprocess.run([str(nm), "--defined-only", str(lib / a)], capture_output=True, text=True).stdout
            names |= {base_name(ln.split()[-1]) for ln in out.splitlines() if re.search(r" [tTwW] ", ln)}
    return names


def elf_f64_by_function(od: str, elf: Path) -> dict[str, int]:
    out = subprocess.run([od, "-d", "-C", str(elf)], capture_output=True, text=True).stdout
    per: dict[str, int] = defaultdict(int)
    fn = None
    for ln in out.splitlines():
        m = FUNC_RE.match(ln)
        if m:
            fn = base_name(m.group(1))
            continue
        m = INSN_RE.match(ln)
        if m and fn and ".f64" in m.group(2):
            per[fn] += 1
    return per


def objdump_path() -> str:
    dk = os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM")
    p = Path(dk) / "bin" / "arm-none-eabi-objdump"
    if p.is_file():
        return str(p)
    die("arm-none-eabi-objdump not found under %s (set DEVKITARM)" % dk)
    return ""


def base_name(sym: str) -> str:
    name = sym.split("(")[0]
    name = CLONE_RE.sub("", name)
    if "::" in name and not name.startswith("operator"):
        pass
    return name.strip()


# ------------------------------------------------------------------ disassembly


class Func:
    """One section (= one function symbol with -ffunction-sections). insns: (addr, mnemonic, operands,
    call target or None, owner) where owner is the innermost SOURCE function the instruction came from
    (objdump -l on a -g object names inlined functions), so code a static helper inlined into its caller
    is judged, pinned and baselined as the helper's."""
    __slots__ = ("src", "name", "insns", "spans")

    def __init__(self, src: str, name: str):
        self.src, self.name, self.insns, self.spans = src, name, [], []


LINEFN_RE = re.compile(r"^(\S[^:]*?)\(\):$")


def disassemble(od: str, obj: Path, src: str) -> list[Func]:
    out = subprocess.run([od, "-d", "-r", "-C", "-l", str(obj)], capture_output=True, text=True)
    if out.returncode != 0:
        die("objdump failed on %s: %s" % (obj, out.stderr.strip()[:200]))
    funcs: list[Func] = []
    cur = None
    owner = None
    for ln in out.stdout.splitlines():
        m = FUNC_RE.match(ln)
        if m:
            cur = Func(src, base_name(m.group(1)))
            owner = cur.name
            funcs.append(cur)
            continue
        if cur is None:
            continue
        m = LINEFN_RE.match(ln)
        if m:
            owner = base_name(m.group(1))
            continue
        r = RELOC_RE.match(ln)
        if r:
            if r.group(1) in ("R_ARM_CALL", "R_ARM_JUMP24", "R_ARM_PC24", "R_ARM_THM_CALL") and cur.insns:
                a, op, args, _, o = cur.insns[-1]
                cur.insns[-1] = (a, op, args, base_name(r.group(2)), o)
            continue
        m = INSN_RE.match(ln)
        if m and not m.group(2).startswith("."):
            args = re.split(r"\t@|\s;", m.group(3))[0].strip()
            cur.insns.append((int(m.group(1), 16), m.group(2), args, None, owner or cur.name))
    for f in funcs:
        f.spans = loops(f)
    return funcs


def is_exit(op: str, args: str) -> bool:
    return (op in ("pop", "ldm", "ldmia", "ldmfd") and "pc" in args) or (op == "bx" and args == "lr") \
        or (op.startswith("ldr") and args.startswith("pc,") and op in ("ldr",))


def loops(f: Func) -> tuple[set, set]:
    """Natural loops of the section's control-flow graph (back edge = an edge to a dominator). Returns
    (indices of instructions inside any loop, indices of conditional branches that are a loop's condition: the
    latch's back edge, or an exit test in the header or latch block). A backward branch is not enough: GCC also branches back from out-of-line blocks it moved
    past the function's end, and to shared exit blocks."""
    ins = f.insns
    n = len(ins)
    if not n:
        return set(), set()
    idx = {a: k for k, (a, *_r) in enumerate(ins)}

    def target(k):
        a, op, args, call, _ = ins[k]
        if call is not None:
            return None
        t = re.match(r"([0-9a-f]+)\b", args)
        return idx.get(int(t.group(1), 16)) if t else None
    leaders = {0}
    term = {}
    indirect = False
    for k, (a, op, args, call, _) in enumerate(ins):
        if BRANCH_RE.match(op):
            t = target(k)
            if t is not None:
                leaders.add(t)
            leaders.add(k + 1)
        elif is_exit(op, args) or (op.startswith(("ldr", "add", "mov")) and args.startswith("pc,")):
            leaders.add(k + 1)
            if args.startswith("pc,") and not is_exit(op, args):
                indirect = True
    leaders = sorted(x for x in leaders if x < n)
    bstart = {k: i for i, k in enumerate(leaders)}
    blk = [0] * n
    for i, k in enumerate(leaders):
        e = leaders[i + 1] if i + 1 < len(leaders) else n
        for j in range(k, e):
            blk[j] = i
    nb = len(leaders)
    succ = [set() for _ in range(nb)]
    for i, k in enumerate(leaders):
        last = (leaders[i + 1] if i + 1 < nb else n) - 1
        a, op, args, call, _ = ins[last]


        cond_branch = BRANCH_RE.match(op) and op not in ("b", "b.n", "b.w", "bal")
        if BRANCH_RE.match(op):
            t = target(last)
            if t is not None:
                succ[i].add(bstart[t])
            if cond_branch and last + 1 < n:
                succ[i].add(blk[last + 1])
        elif is_exit(op, args) or args.startswith("pc,"):
            if op not in ("pop", "ldm", "ldmia", "ldmfd", "bx", "ldr", "add", "mov") and last + 1 < n:
                succ[i].add(blk[last + 1])          # a conditional exit (popne {..., pc}) falls through
        elif last + 1 < n:
            succ[i].add(blk[last + 1])
    pred = [set() for _ in range(nb)]
    for i in range(nb):
        for j in succ[i]:
            pred[j].add(i)
    # unreachable blocks (jump-table cases, after an indirect jump) get a virtual edge from the entry
    seen, todo = {0}, [0]
    while todo:
        x = todo.pop()
        for y in succ[x]:
            if y not in seen:
                seen.add(y)
                todo.append(y)
    for i in range(1, nb):
        if i not in seen:
            pred[i].add(0)
    full = (1 << nb) - 1
    dom = [full] * nb
    dom[0] = 1
    changed = True
    while changed:
        changed = False
        for i in range(1, nb):
            d = full
            for p in pred[i]:
                d &= dom[p]
            d |= 1 << i
            if d != dom[i]:
                dom[i] = d
                changed = True
    inloop_b, exits = set(), set()
    bodies = []
    for t in range(nb):
        for h in succ[t]:
            if dom[t] >> h & 1:                       # back edge t -> h
                body, todo = {h, t}, [t]
                while todo:
                    x = todo.pop()
                    if x == h:
                        continue
                    for p in pred[x]:
                        if p not in body:
                            body.add(p)
                            todo.append(p)
                bodies.append((h, t, body))
                inloop_b |= body
    for h, t, body in bodies:
        for i in body:
            last = (leaders[i + 1] if i + 1 < nb else n) - 1
            op = ins[last][1]
            if BRANCH_RE.match(op) and op not in ("b", "b.n", "b.w", "bal"):
                # the loop CONDITION: the latch's back edge, or the header/latch block's own exit test
                # (a `break` in the middle of the body is not the loop's condition)
                if (i == t and h in succ[i]) or (i in (h, t) and any(j not in body for j in succ[i])):
                    exits.add(last)
    inloop = {k for k in range(n) if blk[k] in inloop_b}
    return inloop, exits


RULES_COUNTED = ("R2", "R3", "R4", "R11", "T2", "R6", "R7")


def count(f: Func, hot_scope) -> dict[str, dict[str, int]]:
    """Counts per owner function. hot_scope(name) -> None | "body" | "loops" for a function of this TU.
    An instruction is HOT when its owner or its section's function is hot ("loops": only inside a loop span)."""
    res: dict[str, dict[str, int]] = {}
    sec_scope = hot_scope(f.name)
    last_flag = None   # the last flag-setting instruction (linear walk; reset at every call)
    inloop, exits = f.spans
    for k, (a, op, args, call, own) in enumerate(f.insns):
        c = res.get(own)
        if c is None:
            c = res[own] = dict.fromkeys(RULES_COUNTED, 0)
        loop = None
        hot_here = False
        for sc in (hot_scope(own) if own != f.name else None, sec_scope):
            if sc == "body":
                hot_here = True
            elif sc == "loops":
                if loop is None:
                    loop = k in inloop
                hot_here = hot_here or loop
        if ".f64" in op:
            c["R4"] += 1
        if call:
            if DOUBLE_HELPERS.match(call) or call in LIBM_DOUBLE:
                c["R4"] += 1
            if call in LIBM_FLOAT or call in LIBM_DOUBLE:
                c["R6"] += 1 if hot_here else 0
            if hot_here:
                if call in F2I_CALLS:
                    c["R2"] += 1
                if call in IDIV_CALLS:
                    c["R11"] += 1
            last_flag = None
            continue
        if op.startswith("bl"):
            last_flag = None
            continue
        if hot_here:
            if F2I_RE.match(op):
                c["R2"] += 1
            if op.startswith("vmrs") and args.startswith("APSR_nzcv"):
                c["R3"] += 1
            if op.startswith(("vdiv", "vsqrt")):
                c["R7"] += 1
        if op.startswith("vmrs") and args.startswith("APSR_nzcv"):
            last_flag = "vmrs"
            continue
        if FLAGSET_RE.match(op):
            last_flag = op
            continue
        if k in exits and last_flag == "vmrs":
            c["T2"] += 1
    return res


def libm_total(funcs: list[Func]) -> int:
    return sum(1 for f in funcs for i in f.insns if i[3] and (i[3] in LIBM_FLOAT or i[3] in LIBM_DOUBLE))


# ------------------------------------------------------------------ the -g objects


def compile_commands(root: Path, build: str) -> dict[str, tuple[str, str]]:
    """src -> (compile command, its -o path) for every C/C++ TU Makefile.3ds builds, from `make -n`."""
    out = subprocess.run(["make", "-s", "-B", "-f", "Makefile.3ds", "BUILD=" + build, "-n", build + "/turok.elf"],
                         cwd=root, capture_output=True, text=True)
    cmds = {}
    for ln in out.stdout.splitlines():
        m = re.search(r"arm-none-eabi-g(?:cc|\+\+)\s.*\s-c\s+(\S+\.(?:c|cpp))\s+-o\s+(\S+)", ln)
        if m and not m.group(1).startswith("lib/"):
            cmds[m.group(1)] = (ln.strip(), m.group(2))
    return cmds


def build_g_objects(root: Path, cache: Path, cmds: dict, closures: dict, text: dict) -> tuple[dict, int]:
    """Recompile every TU with its exact Makefile.3ds command plus -g into CACHE (keyed by the command and the
    TU's source closure, so an unchanged TU is reused). -g does not change the generated code."""
    import hashlib
    cache.mkdir(parents=True, exist_ok=True)
    todo, objs = [], {}
    for src, (cmd, outp) in cmds.items():
        h = hashlib.sha1(cmd.replace(outp, "").encode())
        for r in closures.get(src, [src]):
            h.update(r.encode() + b"\0" + text.get(r, "").encode())
        o = cache / (src.replace("/", "__") + "." + h.hexdigest()[:16] + ".o")
        objs[src] = o
        if not o.exists():
            todo.append((src, cmd.replace(" -o " + outp, " -g -o " + str(o) + ".tmp"), o))

    def run(t):
        src, cmd, o = t
        r = subprocess.run(cmd, shell=True, cwd=root, capture_output=True, text=True)
        if r.returncode != 0:
            return src + ": " + (r.stderr.strip().splitlines() or ["?"])[-1]
        Path(str(o)[:-2] + ".err").write_text(r.stderr)      # the compiler's warnings, kept with the object
        os.replace(str(o) + ".tmp", o)
        return None
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        errs = [e for e in ex.map(run, todo) if e]
    if errs:
        die("compile failed: " + "; ".join(errs[:3]))
    keep = set(objs.values())
    for p in list(cache.glob("*.o")) + list(cache.glob("*.err")):
        if p.with_suffix(".o") not in keep:
            p.unlink()
    return objs, len(todo)


# ------------------------------------------------------------------ source index


def strip_code(text: str) -> str:
    """Comments, strings, char literals and preprocessor lines -> spaces (newlines and offsets kept)."""
    out = list(text)
    i, n = 0, len(text)

    def blank(a: int, b: int) -> None:
        for k in range(a, b):
            if out[k] != "\n":
                out[k] = " "
    line_start = True
    while i < n:
        ch = text[i]
        if line_start:
            j = i
            while j < n and text[j] in " \t":
                j += 1
            if j < n and text[j] == "#":
                k = j
                while k < n:
                    e = text.find("\n", k)
                    e = n if e < 0 else e
                    if e > 0 and text[e - 1] == "\\":
                        k = e + 1
                        continue
                    k = e
                    break
                blank(j, k)
                i = k
                continue
        line_start = False
        if text.startswith("/*", i):
            e = text.find("*/", i + 2)
            e = n if e < 0 else e + 2
            blank(i, e)
            i = e
            continue
        if text.startswith("//", i):
            e = text.find("\n", i)
            e = n if e < 0 else e
            blank(i, e)
            i = e
            continue
        if ch in "\"'":
            j = i + 1
            while j < n and text[j] != ch and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            blank(i, min(j + 1, n))
            i = j + 1
            continue
        if ch == "\n":
            line_start = True
        i += 1
    return "".join(out)


class Def:
    __slots__ = ("file", "name", "head", "body", "end")

    def __init__(self, file, name, head, body, end):
        self.file, self.name, self.head, self.body, self.end = file, name, head, body, end


def parse_defs(rel: str, text: str) -> list[Def]:
    s = strip_code(text)
    defs: list[Def] = []
    depth, boundary, i, n = 0, 0, 0, len(s)
    open_stack: list[tuple[int, str | None, int]] = []   # (open index, function name or None, header start)
    while i < n:
        ch = s[i]
        if ch == "{":
            if depth == 0:
                head = s[boundary:i]
                if re.search(r"\b(?:extern|namespace)\b[\s\w]*$", head) and "(" not in head:
                    boundary = i + 1          # extern "C" { / namespace x {: transparent
                    i += 1
                    continue
                name = None
                h = re.sub(r"__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)", " ", head)
                if "(" in h and not re.search(r"=\s*$", h.rstrip()) and "=" not in h.split("(")[0]:
                    for m in re.finditer(r"([A-Za-z_]\w*)\s*\(", h):
                        if m.group(1) not in KEYWORDS:
                            name = m.group(1)
                            break
                open_stack.append((i, name, boundary))
            depth += 1
        elif ch == "}":
            if depth == 0:            # the closing brace of a transparent extern "C" / namespace block
                boundary = i + 1
                i += 1
                continue
            depth -= 1
            if depth == 0:
                o, name, hs = open_stack.pop()
                if name:
                    defs.append(Def(rel, name, hs, o, i + 1))
                boundary = i + 1
        elif ch == ";" and depth == 0:
            boundary = i + 1
        i += 1
    return defs


INC_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]+"([^"]+)"', re.M)
INC_DIRS = ("port/include", "src/PR/tengine", "port/src", "port/fast3d", "port/fast3d/shaders", "turoksnd/abi")


def closure(root: Path, rel: str, cache: dict) -> list[str]:
    """The source file and every repo-local "quoted" include it pulls in (recursive; lib/ excluded)."""
    seen, todo = [], [rel]
    while todo:
        r = todo.pop()
        if r in seen:
            continue
        seen.append(r)
        p = root / r
        if r not in cache:
            try:
                cache[r] = p.read_text(errors="replace")
            except OSError:
                cache[r] = ""
        for inc in INC_RE.findall(cache[r]):
            for d in (str(Path(r).parent),) + INC_DIRS:
                cand = os.path.normpath(os.path.join(d, inc))
                if not cand.startswith(("lib/", "..")) and (root / cand).is_file():
                    todo.append(cand)
                    break
    return seen


# ------------------------------------------------------------------ pins and annotations


class Pin:
    __slots__ = ("file", "line", "rules", "reason", "measured", "date", "func", "used")

    def __init__(self, file, line, rules, reason, measured, date):
        self.file, self.line, self.rules, self.reason = file, line, rules, reason
        self.measured, self.date, self.func, self.used = measured, date, None, set()


def attach(defs: list[Def], stripped: str, pos: int, end: int) -> Def | None:
    for d in defs:
        if d.body < pos < d.end:
            return d
    nxt = [d for d in defs if d.head >= end or (d.head <= end <= d.body and d.head >= 0)]
    nxt = [d for d in nxt if d.body > end]
    if not nxt:
        return None
    d = min(nxt, key=lambda x: x.body)
    gap = stripped[end:d.head] if d.head >= end else ""
    if ";" in gap or "}" in gap or "{" in gap:
        return None
    return d


def scan_pins(rel: str, text: str, defs: list[Def], today: _dt.date, errors: list[str]) -> tuple[list[Pin], list[Def]]:
    pins, hot = [], []
    stripped = strip_code(text)
    for m in PIN_START.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        where = "%s:%d" % (rel, line)
        end = text.find("*/", m.start())
        chunk = text[m.start(): end + 2] if end >= 0 else text[m.start(): m.start() + 300]
        p = PIN_RE.fullmatch(chunk) if text.startswith("/*", m.start()) else None
        if p is None:
            errors.append("%s: @vfp-exempt does not parse (grammar: /* @vfp-exempt R<id>[,R<id>...] — <reason>. "
                          "measured <cost-or-n/a>. Verified <YYYY-MM-DD>. */)" % where)
            continue
        rules = [r.strip() for r in p.group("rules").split(",")]
        bad = [r for r in rules if not PIN_RULES.match(r)]
        reason = " ".join(p.group("reason").replace("*", " ").split())
        measured = " ".join(p.group("measured").split())
        try:
            date = _dt.date.fromisoformat(p.group("date"))
        except ValueError:
            date = None
        if bad:
            errors.append("%s: @vfp-exempt names unknown rule(s) %s" % (where, ",".join(bad)))
            continue
        if len(re.sub(r"[^A-Za-z]", "", reason)) < 8:
            errors.append("%s: @vfp-exempt has no reason" % where)
            continue
        if not measured:
            errors.append("%s: @vfp-exempt has no measured cost (write `measured n/a.` when there is none)" % where)
            continue
        if date is None or date > today:
            errors.append("%s: @vfp-exempt Verified date %s is invalid or in the future" % (where, p.group("date")))
            continue
        d = attach(defs, stripped, m.start(), m.start() + len(chunk))
        if d is None:
            errors.append("%s: @vfp-exempt is not inside or directly in front of a function definition" % where)
            continue
        pin = Pin(rel, line, set(rules), reason, measured, date)
        pin.func = d.name
        pins.append(pin)
    for m in HOTPATH_RE.finditer(text):
        d = attach(defs, stripped, m.start(), m.end())
        if d is None:
            errors.append("%s:%d: /* @hotpath */ is not inside or directly in front of a function definition"
                          % (rel, text.count("\n", 0, m.start()) + 1))
        else:
            hot.append(d)
    return pins, hot


R5_FOR_FLOAT = re.compile(r"\bfor\s*\(\s*(?:const\s+)?(?:float|double|f32|f64)\b")
R5_FOR_INIT = re.compile(r"\bfor\s*\(\s*([A-Za-z_]\w*)\s*[-+*/]?=")


FLOAT_DECL = re.compile(r"\b(?:float|double|f32|f64)\s+([^;{}()]*)")


def float_names(text: str) -> set[str]:
    """Names declared float/double in TEXT (locals and parameters): `float a, *b = x, c[4]` -> a, b, c."""
    names = set()
    for m in FLOAT_DECL.finditer(text):
        for piece in m.group(1).split(","):
            d = re.match(r"\s*\**\s*([A-Za-z_]\w*)", piece)
            if d:
                names.add(d.group(1))
    return names


def r5_count(body: str) -> int:
    n = len(R5_FOR_FLOAT.findall(body))
    inits = list(R5_FOR_INIT.finditer(body))
    if inits:
        fl = float_names(body)
        n += sum(1 for m in inits if m.group(1) in fl)
    return n


# ------------------------------------------------------------------ R10 / R1 / corpus


REQ_FLAGS = ("-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft")
BANNED_FLAGS = ("-ffast-math", "-Ofast", "-fsingle-precision-constant", "-funsafe-math-optimizations",
                "-mfloat-abi=soft", "-mfloat-abi=softfp")


def check_r10(root: Path, errors: list[str], notes: list[str], extra: list[str]) -> None:
    tmp = "/nonexistent/gates_vfp_r10"
    out = subprocess.run(["make", "-s", "-B", "-f", "Makefile.3ds", "BUILD=" + tmp] + extra + ["-n", tmp + "/turok.elf"],
                         cwd=root, capture_output=True, text=True)
    lines = [ln for ln in out.stdout.splitlines() if re.search(r"arm-none-eabi-g(?:cc|\+\+)\s", ln)]
    if not lines:
        errors.append("R10: `make -f Makefile.3ds -n` printed no compile command (%s)" % out.stderr.strip()[:160])
        return
    comp = [ln for ln in lines if " -c " in ln]
    link = [ln for ln in lines if " -c " not in ln]
    bad = 0
    for ln in lines:
        toks = ln.split()
        miss = [f for f in REQ_FLAGS if f not in toks]
        ban = [t for t in toks if t in BANNED_FLAGS]
        if ln in comp and "assembler" not in toks and "-O2" not in toks:
            miss.append("-O2")
        if miss or ban:
            bad += 1
            if bad <= 5:
                src = next((t for t in toks if t.endswith((".c", ".cpp"))), "link")
                errors.append("R10: %s: missing %s banned %s" % (src, miss, ban))
    if not link:
        errors.append("R10: no link command found in `make -n`")
    if not bad:
        notes.append("R10: %d compile + %d link commands carry %s -O2, none of %s"
                     % (len(comp), len(link), " ".join(REQ_FLAGS), "/".join(BANNED_FLAGS[:3])))


THREAD_RE = re.compile(r"\bthreadCreate\s*\(\s*([A-Za-z_]\w*)")


def r1_screen(srcs: dict[str, str], defs_by_file: dict[str, list[Def]]) -> list[str]:
    rows = []
    for rel, text in sorted(srcs.items()):
        s = strip_code(text)
        for m in THREAD_RE.finditer(s):
            worker = m.group(1)
            line = text.count("\n", 0, m.start()) + 1
            body = ""
            for d in defs_by_file.get(rel, []):
                if d.name == worker:
                    body = text[d.head:d.end]
                    break
            fpscr = bool(re.search(r"\bfpscr\b", body, re.I))
            rows.append("R1 review: %s:%d threadCreate(%s): entry %s" % (
                rel, line, worker, "reads/sets FPSCR + comment" if fpscr else
                "has NO FPSCR read-back/comment -- confirm it does no float math or add the R1 read-back"))
    return rows


def load_corpus(path: Path) -> dict:
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError) as e:
        die("corpus %s: %s" % (path, e))
    return {}


def load_baseline(path: Path) -> dict[tuple[str, str], int]:
    base = {}
    if not path.exists():
        return base
    for ln in path.read_text().splitlines():
        if not ln.strip() or ln.startswith("#"):
            continue
        parts = ln.split("\t")
        if len(parts) < 4:
            die("baseline %s: bad row %r" % (path, ln))
        base[(parts[0], parts[2])] = int(parts[3])
    return base


# ------------------------------------------------------------------ main


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("build", nargs="?", default="build_3ds")
    ap.add_argument("--obj-root", help="object tree (default BUILD/obj); paths below it mirror the source paths")
    ap.add_argument("--src-root", default=str(ROOT))
    ap.add_argument("--corpus", default=str(DEFAULT_CORPUS))
    ap.add_argument("--baseline", default=str(DEFAULT_BASELINE))
    ap.add_argument("--no-r10", action="store_true", help="skip the Makefile.3ds flag check (self-test trees)")
    ap.add_argument("--r10-make-var", action="append", default=[], help="VAR=VALUE for the R10 make -n (self-test)")
    ap.add_argument("--today", help="YYYY-MM-DD (self-test)")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--burndown", action="store_true")
    ap.add_argument("--bless", action="store_true")
    ap.add_argument("--r4-split", action="store_true")
    ap.add_argument("--json")
    a = ap.parse_args(argv)

    root = Path(a.src_root).resolve()
    build = Path(a.build) if Path(a.build).is_absolute() else (Path.cwd() / a.build)
    today = _dt.date.fromisoformat(a.today) if a.today else _dt.date.today()
    od = objdump_path()
    errors: list[str] = []
    notes: list[str] = []

    # sources: every TU + its repo-local "quoted" includes
    cache: dict[str, str] = {}
    tu_files: dict[str, list[str]] = {}
    if a.obj_root:
        obj_root = Path(a.obj_root)
        objs = [(p, str(p.relative_to(obj_root))[:-2]) for p in sorted(obj_root.rglob("*.o"))]
        for _, src in objs:
            tu_files[src] = closure(root, src, cache)
        ncompiled = 0
    else:
        cmds = compile_commands(root, str(build))
        if not cmds:
            die("`make -f Makefile.3ds -n` listed no compile command")
        for src in cmds:
            tu_files[src] = closure(root, src, cache)
        gobjs, ncompiled = build_g_objects(root, build / "vfpgate", cmds, tu_files, cache)
        objs = [(o, src) for src, o in sorted(gobjs.items())]
    objs_by_src = {src: o for o, src in objs}
    if not objs:
        die("no objects")
    with ThreadPoolExecutor(max_workers=min(16, (os.cpu_count() or 4))) as ex:
        funcs_lists = list(ex.map(lambda t: disassemble(od, t[0], t[1]), objs))
    funcs = [f for fl in funcs_lists for f in fl]
    srcs = {r: cache[r] for files in tu_files.values() for r in files if cache.get(r)}
    defs_by_file = {r: parse_defs(r, t) for r, t in srcs.items()}
    pins: list[Pin] = []
    hot_ann: list[Def] = []
    for r, t in sorted(srcs.items()):
        p, h = scan_pins(r, t, defs_by_file[r], today, errors)
        pins += p
        hot_ann += h

    def defs_for(src: str, name: str) -> list[Def]:
        return [d for r in tu_files.get(src, [src]) for d in defs_by_file.get(r, []) if d.name == name]

    # every function name present in the code of each TU: section symbols (clones merged) and inlined owners
    present_names = defaultdict(set)
    for f in funcs:
        present_names[f.name].add(f.src)
        for i in f.insns:
            present_names[i[4]].add(f.src)

    # ---- hot set
    corpus = load_corpus(Path(a.corpus))
    hot: dict[tuple[str, str], tuple[str, str]] = {}      # (src, name) -> (scope, why)
    corpus_rows = []
    for e in corpus.get("entries", []):
        sym, file, status = e["symbol"], e["file"], e.get("status", "active")
        scope = e.get("scope", "body")
        if scope not in ("body", "loops"):
            errors.append("corpus: %s %s has scope %r (body|loops)" % (file, sym, scope))
        hits = [(src, sym) for src in present_names.get(sym, ())
                if src == file or file in tu_files.get(src, [])]
        if hits:
            for k in hits:
                hot[k] = (scope, e.get("why", ""))
            if status == "pending":
                notes.append("corpus: pending %s::%s is now built -- flip it to active" % (file, sym))
            corpus_rows.append((file, sym, status, "built", len(hits)))
            continue
        in_src = any(d.name == sym for d in defs_by_file.get(file, []))
        if status == "pending":
            corpus_rows.append((file, sym, status, "not on this branch yet", 0))
        elif status == "conditional":       # compiled only with an optional component (e.g. TUROK_UPDATER)
            corpus_rows.append((file, sym, status, "not in this build (optional component off)", 0))
        elif in_src:
            notes.append("corpus: %s::%s is defined but generates no code in the 3DS build" % (file, sym))
            corpus_rows.append((file, sym, status, "no code", 0))
        else:
            errors.append("corpus: %s::%s is in neither the objects nor the source (stale entry: remove it or "
                          "mark it pending)" % (file, sym))
    for d in hot_ann:
        for src, files in tu_files.items():
            if d.file in files and src in present_names.get(d.name, ()):
                hot[(src, d.name)] = ("body", "/* @hotpath */ at %s" % d.file)
    try:
        captured = _dt.date.fromisoformat(corpus.get("captured", ""))
        age = (today - captured).days
        if age > 45:
            notes.append("corpus: captured %s is %d days old -- refresh it from a current profile "
                         "(tools/hotpath_corpus.py)" % (captured, age))
    except ValueError:
        errors.append("corpus: no valid \"captured\" date")

    # ---- counts, per (TU, owner function)
    pin_map: dict[tuple[str, str], list[Pin]] = defaultdict(list)
    for p in pins:
        pin_map[(p.file, p.func)].append(p)
    raw: dict[tuple[str, str], dict[str, int]] = defaultdict(lambda: dict.fromkeys(RULES_COUNTED, 0))
    for f in funcs:
        for own, c in count(f, lambda n, s=f.src: hot.get((s, n), (None,))[0]).items():
            acc = raw[(f.src, own)]
            for r, v in c.items():
                acc[r] += v
    results: dict[tuple[str, str], dict[str, int]] = {}   # key -> rule -> count (after pins)
    info: dict[tuple[str, str], dict[str, int]] = {}
    for k, c in raw.items():
        src, name = k
        dl = defs_for(src, name)
        c["R5"] = sum(r5_count(srcs[d.file][d.body:d.end]) for d in dl) if k in hot else 0
        for p in [p for d in dl for p in pin_map.get((d.file, d.name), [])]:
            for r in p.rules:
                if c.get(r):
                    p.used.add(r)
                    c[r] = 0
        info[k] = {"R6": c["R6"], "R7": c["R7"]}
        results[k] = {r: c[r] for r in GATED}
    r6all = libm_total(funcs)

    def key(k): return "%s::%s" % k
    # third-party TUs (third_party/): disassembled for the R1 screen, never gated or baselined
    tp = {k: v for k, v in results.items() if k[0].startswith(THIRD_PARTY_SRC)}
    if tp:
        notes.append("third-party (not gated, 9c Scope): %d functions in %s; R2 %d R3 %d R4 %d R11 %d T2 %d" % (
            len(tp), ", ".join(sorted({k[0] for k in tp})), *(sum(v[r] for v in tp.values())
                                                               for r in ("R2", "R3", "R4", "R11", "T2"))))
        for k in tp:
            del results[k]
    cur = {(r, key(k)): v[r] for k, v in results.items() for r in GATED if v[r]}
    # build census (CLAUDE.md: "3DS warnings stay 232, .f64 828"): compile warnings per TU from the -g compiles
    # (the link adds one "uses 32-bit enums" note per object on top: -fno-short-enums is deliberate), and the
    # linked ELF's total `.f64` count (ours + vendored + toolchain; --r4-split attributes it)
    wtotal = 0
    if not a.obj_root:
        for src, o in objs_by_src.items():
            if src.startswith(THIRD_PARTY_SRC):
                continue                    # third-party warnings are the library's (not ours to ratchet)
            e = Path(str(o)[:-2] + ".err")
            n = sum(1 for ln in (e.read_text(errors="replace").splitlines() if e.exists() else []) if "warning:" in ln)
            wtotal += n
            if n:
                cur[("W", src)] = n
        elf = build / "turok.elf"
        if elf.is_file():
            f64 = sum(1 for ln in subprocess.run([od, "-d", str(elf)], capture_output=True, text=True).stdout.splitlines()
                      if ".f64" in ln)          # the documented census: objdump -d turok.elf | grep -c '\.f64' 
            # the updater's prebuilt portlibs (third party) split out: functions they define that no TU of ours does
            tpn = third_party_names(od) - set(present_names)
            f64_tp = sum(n for fn, n in elf_f64_by_function(od, elf).items() if fn in tpn) if tpn else 0
            cur[("F64", "turok.elf")] = f64 - f64_tp
            if f64_tp:
                cur[("F64", "updater-portlibs")] = f64_tp
            notes.append("census: %d compile warnings in %d TUs; %d `.f64` instructions in %s (%d of them in the "
                         "updater's third-party portlibs %s, on their own row)"
                         % (wtotal, len(objs_by_src), f64, elf, f64_tp, "/".join(THIRD_PARTY_ARCHIVES)))
        else:
            notes.append("census: %d compile warnings; no %s, so the ELF `.f64` count was not checked" % (wtotal, elf))
    hotkeys = {key(k) for k in hot} | {key(k) for k, v in results.items() if any(v[r] for r in HOT_ONLY)}

    base_path = Path(a.baseline)
    if a.bless:
        rows = sorted(cur.items(), key=lambda kv: (kv[0][0], kv[0][1]))
        with open(base_path, "w") as fh:
            fh.write("# tools/contracts/vfp_baseline.tsv -- the legacy ratchet for tools/gates_vfp.py "
                     "(written by --bless; review the diff).\n"
                     "# rule\tclass\tfunction (TU::name)\tcount   class = hot|cold when blessed. A count may only go DOWN.\n")
            for (r, k), v in rows:
                cls = "census" if r in ("W", "F64") else "hot" if k in hotkeys else "cold"
                fh.write("%s\t%s\t%s\t%d\n" % (r, cls, k, v))
        print("gates_vfp: blessed %d rows into %s" % (len(rows), base_path))
    base = load_baseline(base_path)

    regress, tighten = [], []
    for (r, k), v in sorted(cur.items()):
        b = base.get((r, k))
        if b is None:
            regress.append("%s NEW      %s: %d (no baseline row)" % (r, k, v))
        elif v > b:
            regress.append("%s INCREASE %s: %d > baseline %d" % (r, k, v, b))
        elif v < b:
            tighten.append("%s %s: %d < baseline %d" % (r, k, v, b))
    for (r, k), b in sorted(base.items()):
        if (r, k) not in cur:
            tighten.append("%s %s: 0 < baseline %d (row can go)" % (r, k, b))

    # ---- R10, R1
    if not a.no_r10:
        check_r10(ROOT, errors, notes, a.r10_make_var)
    r1 = r1_screen(srcs, defs_by_file)

    # ---- report
    nhot = len(hot)
    tot = defaultdict(lambda: [0, 0])   # rule -> [hot, cold]
    for (r, k), v in cur.items():
        tot[r][0 if k in hotkeys else 1] += v
    print("gates_vfp: %d TUs (%d recompiled with -g), %d functions with code (%d hot: corpus %d entries, "
          "@hotpath %d), %d pins" % (len(objs), ncompiled, len(results), nhot, len(corpus.get("entries", [])),
                                     len(hot_ann), len(pins)))
    for r in GATED:
        scope = "hot only" if r in HOT_ONLY else "whole build"
        print("  %-4s %-11s units now: hot %5d  cold %5d   baseline rows %d"
              % (r, scope, tot[r][0], tot[r][1], sum(1 for (br, _) in base if br == r)))
    print("  W    census      3DS compile warnings: %d (ratchet per TU; the link adds one enum-size note per object)"
          % sum(v for (r, _), v in cur.items() if r == "W"))
    if ("F64", "turok.elf") in cur:
        print("  F64  census      `.f64` in turok.elf: %d (ratchet; ours + vendored + toolchain, see --r4-split)"
              % cur[("F64", "turok.elf")])
    if ("F64", "updater-portlibs") in cur:
        print("  F64  census      `.f64` in the updater's third-party portlibs: %d (ratchet; own row)"
              % cur[("F64", "updater-portlibs")])
    r6hot = sorted(((v["R6"], key(k)) for k, v in info.items() if v["R6"]), reverse=True)
    print("  R6   info        libm calls: %d in hot functions (%d functions), %d in the whole build; not gated "
          "(trig LUTs ruled unnecessary). VFPv2 has no float floor: floorf is always a call." %
          (sum(n for n, _ in r6hot), len(r6hot), r6all))
    r7hot = sum(v["R7"] for v in info.values())
    print("  R7   info        vdiv/vsqrt in hot functions: %d (review: hoist a reciprocal out of a loop)" % r7hot)
    print("  R4   scope       our TUs (src/ port/ turoksnd/); vendored lib/ and the toolchain: --r4-split")
    for n in notes:
        print("  note: " + n)
    for row in r1:
        print("  " + row)
    if a.list or a.burndown:
        print("hot functions (TU::name scope R2 R3 R5 R11 | R6 R7):")
        for k in sorted(hot):
            v = results.get(k)
            if v is None:
                continue
            print("  %-70s %-5s %3d %3d %3d %3d | %3d %3d" % (key(k), hot[k][0], v["R2"], v["R3"], v["R5"],
                                                              v["R11"], info[k]["R6"], info[k]["R7"]))
        for file, sym, status, state, n in corpus_rows:
            if state != "built":
                print("  corpus %-8s %s::%s (%s)" % (status, file, sym, state))
    if a.burndown:
        print("baseline, largest first:")
        for (r, k), b in sorted(base.items(), key=lambda kv: -kv[1])[:60]:
            print("  %-4s %5d  %s%s" % (r, b, k, "  [hot]" if k in hotkeys else ""))
        print("pins:")
        for p in pins:
            print("  %s:%d %s %s -> %s" % (p.file, p.line, ",".join(sorted(p.rules)), p.func,
                                           "suppresses " + ",".join(sorted(p.used)) if p.used else
                                           "suppresses nothing in this build (burn-down candidate)"))
    for t in tighten[:40]:
        print("  can tighten: " + t)
    if len(tighten) > 40:
        print("  can tighten: ... %d more (--bless)" % (len(tighten) - 40))
    if a.r4_split:
        r4_split(od, build, present_names, hotkeys, key)
    for e in errors:
        print("FAIL  " + e)
    for g in regress:
        print("FAIL  " + g)
    if a.json:
        Path(a.json).write_text(json.dumps({
            "errors": errors, "regressions": regress, "tighten": tighten,
            "totals": {r: {"hot": tot[r][0], "cold": tot[r][1]} for r in GATED},
            "hot": sorted(key(k) for k in hot),
            "pins": [{"file": p.file, "line": p.line, "rules": sorted(p.rules), "function": p.func,
                      "used": sorted(p.used)} for p in pins],
            "r6_hot": r6hot}, indent=1))
    bad = len(errors) + len(regress)
    print("gates_vfp: " + ("FAIL (%d)" % bad if bad else "PASS"))
    return 1 if bad else 0


def r4_split(od, build, present_names, hotkeys, key) -> None:
    """Every `.f64` instruction of the linked ELF, attributed: our TUs (hot/cold) / vendored lib/ / toolchain."""
    elf = build / "turok.elf"
    if not elf.is_file():
        print("  r4-split: no %s" % elf)
        return
    per = elf_f64_by_function(od, elf)
    tpn = third_party_names(od)
    owner = present_names
    vend = set()
    lib = build / "libcitro3d.a"
    if lib.is_file():
        nm = Path(od).with_name("arm-none-eabi-nm")
        vend = {base_name(ln.split()[-1]) for ln in subprocess.run([str(nm), "--defined-only", str(lib)],
                capture_output=True, text=True).stdout.splitlines() if re.search(r" [tTwW] ", ln)}
    buckets = defaultdict(int)
    tops = defaultdict(list)
    for fn, n in per.items():
        srcs = owner.get(fn)
        if not srcs and fn in vend:
            b = "vendored lib/citro3d"
        elif not srcs and fn in tpn:
            b = "third-party updater portlibs"
        elif srcs and all(s.startswith(THIRD_PARTY_SRC) for s in srcs):
            b = "third-party third_party/ (updater)"
        elif not srcs:
            b = "toolchain (newlib/libctru/libgcc)"
        else:
            hot = any(key((s, fn)) in hotkeys for s in srcs)
            b = "ours, hot" if hot else "ours, cold"
        buckets[b] += n
        tops[b].append((n, fn))
    print("  r4-split: %d `.f64` instructions in %s" % (sum(per.values()), elf.name))
    for b, n in sorted(buckets.items(), key=lambda kv: -kv[1]):
        print("    %-36s %5d   top: %s" % (b, n, ", ".join("%s %d" % (f, c) for c, f in sorted(tops[b], reverse=True)[:6])))


if __name__ == "__main__":
    sys.exit(main())
