#!/usr/bin/env python3
"""test_pica_vsh_outputs.py -- the PICA200 vertex-output contract.

Every vertex-shader output register must be written EXACTLY ONCE per execution path, with all
four components defined. On real PICA200 hardware a second write to an output register --
including one inside an `ifu` / `ifc` block -- hangs the GPU (the reference port's "bug 12/14";
emulators tolerate it and never show it), and a component no path writes arrives as garbage.
The 2026-12 heat-hang investigation on this port matched the rule exactly: every hanging effect
(heat, shell grass, the water scene reflection) re-wrote outpos or outtc0 inside its
`ifu water_en` branch, and the one water path that wrote each output once (the sky reflection)
did not hang. This gate holds the contract so it cannot come back.

The rule is enforced per output COMPONENT, not per register: the canonical
`dp4 outpos.x ... dp4 outpos.w` pattern (gfx_citro3d.v.pica, hardware-proven on this and the
sibling ports) writes one register four times and is fine -- each component is still written
exactly once per path. An output register read as a source is also rejected: picasso encodes an
output read at the attribute source ids, so `mov r, outpos` silently fetches an attribute.

Three things are checked, on every enumerated path:
  * exactly-once. Each output component is written once and only once ON EVERY PATH -- not "once
    somewhere in the program". A write that only happens inside `ifu A` leaves the `not A` path
    with zero writes, and that is a violation, not a pass. The two halves of the contract are
    judged separately: a SECOND write is fatal on any lane (the hang does not care what the output
    map says), while a MISSING write only matters for a lane the output map maps, since an unmapped
    lane is never delivered (outtc0's w lane is exactly that -- texcoord0.st is x,y and texcoord0w
    is z, so outtc0 has three mapped lanes).
  * defined source lanes. The lanes an output write reads must be DEFINED on that path. A temp
    register lane counts as defined only where a preceding instruction on that path wrote it;
    attributes, `.fvec` uniforms and `.constf` constants are defined everywhere. Component masks,
    swizzles and the op's own read set are accounted for: `dp3 r.x, r11, r11` reads r11.xyz (not
    .w), `mov r13.zw, r13.xxxy` reads r13.x and r13.y, `rcp r7.y, k.w` reads k.w. This is what
    catches the failure mode the write-count rule cannot: an output written once per path from a
    lane only some paths ever write (the pre-fix heat path wrote outtc1 from r13.zw, which nothing
    in that block defined).
  * program limits. <= 512 instructions, <= 128 instruction descriptors, <= 15 bool uniforms
    (b15 is the reserved true constant), <= 4 output registers.

Two layers, both always run (the gate never skips):
  1. text mode over every port/fast3d/shaders/*.v.pica: static path analysis of the picasso
     source. `ifu`/`ifc` ... `.else` ... `.end` are structured, so the path set is enumerated
     exactly (no aliasing between paths). The output map is read off the `.out` declarations
     (texcoord0.st -> x,y; texcoord0w / `outtc0.p` -> z), which is what the compiled layer then
     confirms out of the DVLB's own output table.
  2. compiled mode: each shader is assembled with picasso (PICASSO env, then PATH, then the
     devkitPro default) and the DVLB is decoded -- the ifu/ifc encoding (jump address +
     else-skip count) gives the same block tree, so the same per-path rule runs on the bytes the
     GPU actually executes. This catches a second write the text scan could mis-parse, proves
     picasso did not duplicate a block, and holds exactly-once against the REAL output map (the
     DVLB output table's component masks: texcoord0.st is x,y and texcoord0w is z, so outtc0 has
     three mapped lanes, not four). The committed tgfx_native_shbin.h is checked against the
     freshly assembled program: its declared size always, its byte array when it carries one, and
     the assembled bytes themselves against $(BUILD)/<stem>.shbin when a build tree is reachable
     (TUROK_SHBIN_DIR, else build_3ds) -- a same-size stale program only fails there, because
     `bin2s -H` commits extern declarations plus the size and no bytes.
     picasso is REQUIRED: if it cannot be run the gate FAILS. A source-only pass is not a pass --
     the bytes the GPU executes are the thing under contract (same policy as tools/test_fx_grass.py).

`selftest` (explicit only; not part of the default gate) proves the checker itself: a shader whose
output is written once per path from a lane only one path defines must fail the lane rule while
passing the write-count rule.

Pre-fix red on f6c0bf22 (the commit before the write-once fix) is 32 violations: 16 write-count
(outpos.xyzw and outtc0.xyzw written 1/2 -- 8 from the source scan, 8 from the assembled DVLB) and
16 undefined-source-lane (outtc0 read from r9.zw and outtc1 from r13.zw / r9.zw on paths that never
write those lanes -- 6 from the source scan, 10 from the DVLB). The write-count half alone was
16, which is the number the fix commit's message should have said. Green on the fixed pair.

Exit: 0 PASS, 1 FAIL, 2 usage / parse error.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
COMP = "xyzw"
# internal component-bit convention (matches the picasso instruction descriptor): 8=x 4=y 2=z 1=w
MAX_INSTRUCTIONS = 512
MAX_DESCRIPTORS = 128
MAX_BOOLS = 15          # b0..b14; b15 is the reserved constant true
MAX_OUT_REGS = 4        # v0..v3


class ParseError(Exception):
    pass


def strip_comment(line):
    return line.split(";", 1)[0].strip()


def base_reg(operand):
    m = re.match(r"-?([A-Za-z_]\w*)", operand.strip())
    return m.group(1) if m else None


def dest_mask(operand):
    """The component mask a destination operand writes: `r9.zw` -> z|w, bare -> all four."""
    m = re.search(r"\.([xyzw]+)\s*$", operand.strip())
    if not m:
        return 0xF
    msk = 0
    for c in m.group(1):
        msk |= 8 >> COMP.index(c)
    return msk


# ---------------------------------------------------------------- source-lane model

# The swizzled source components an opcode reads. None = elementwise: it reads exactly the
# components the destination mask writes. dp3/dp4 read a fixed prefix whatever the destination,
# and rcp/rsq read only swizzled component 0 (picasso puts the named lane there: `rcp r7.y, k.w`
# assembles swizzle [3,2,3,3]). Verified against picasso's encoding, see the probe in the
# 2026-12-20 review of this gate.
TEXT_READS = {"dp3": (0, 1, 2), "dp4": (0, 1, 2, 3), "rcp": (0,), "rsq": (0,)}
OP_READS = {0x01: (0, 1, 2), 0x02: (0, 1, 2, 3), 0x0E: (0,), 0x0F: (0,)}
OP_SINGLE_SOURCE = {0x0B, 0x0E, 0x0F, 0x12, 0x13}  # flr, rcp, rsq, mova, mov
OP_MOVA = 0x12                                     # writes the address register; its destination field reads 0, not o0
OP_WIDE_SRC2 = {0x1A, 0x1B}                        # sgei, slti: source 2 is the wide operand

OPND_RE = re.compile(r"^([A-Za-z_]\w*)(\[[^\]]*\])?(?:\.([xyzw]+))?$")


def operand(text):
    """(name, [component indices] or None, negate) for a picasso operand, None if unparseable."""
    o = text.strip()
    neg = o.startswith("-")
    if neg or o.startswith("+"):
        o = o[1:].strip()
    m = OPND_RE.match(o)
    if not m:
        return None
    return (m.group(1), [COMP.index(c) for c in m.group(3)] if m.group(3) else None, neg)


def read_lanes(comps, dmask, reads):
    """Which components of the unswizzled source an operand contributes.

    A bare operand is the identity swizzle. A 4-letter suffix is by-index: picasso encodes
    `mov r13.zw, r13.xxxy` as swizzle [0,0,0,1], so dest z takes x and dest w takes y. A shorter
    suffix lines up in order with the components the instruction reads -- the written destination
    components for an elementwise op (`mul r9.y, k.y, r9.y` reads k.y), the fixed prefix for
    dp3/dp4/rcp/rsq (`dp3 r11.x, r11.xyz, r11.xyz` reads x, y, z)."""
    idx = list(reads) if reads is not None else [i for i in range(4) if dmask & (8 >> i)]
    if comps is None:
        return set(idx)
    if len(comps) == 4:
        return {comps[i] for i in idx}
    return {comps[k] for k in range(min(len(comps), len(idx)))}


def shbin_read_lanes(swz, dmask, reads):
    """The same, from an encoded 8-bit swizzle field: swizzled component i is source[(swz >> 2*(3-i)) & 3]."""
    idx = list(reads) if reads is not None else [i for i in range(4) if dmask & (8 >> i)]
    return {(swz >> (2 * (3 - i))) & 3 for i in idx}


class Decls:
    """What the picasso source declares: the names that are defined without being written."""

    def __init__(self, text):
        self.uniforms, self.consts, self.aliases = set(), set(), set()
        for ln in (strip_comment(l) for l in text.splitlines()):
            for pat, into in ((r"^\.fvec\s+(\w+)", self.uniforms),
                              (r"^\.constf\s+(\w+)", self.consts),
                              (r"^\.alias\s+(\w+)\s+v\d+\s*$", self.aliases)):
                m = re.match(pat, ln)
                if m:
                    into.add(m.group(1))
                    break

    def kind(self, name, outs):
        m = re.fullmatch(r"r(\d+)", name)
        if m and int(m.group(1)) < 16:
            return "temp"
        if re.fullmatch(r"v(\d+)", name) or name in self.aliases:
            return "attr"
        if name in self.uniforms or name in self.consts:
            return "uniform"
        if name in outs:
            return "out"
        return "other"


def lane_bit(reg, comp):
    return 1 << (4 * reg + comp)


# ---------------------------------------------------------------- text mode

class Branch:
    def __init__(self, kind):
        self.kind = kind          # "ifu" / "ifc"
        self.then = []
        self.els = []


def parse_proc_main(text):
    """The `.proc main` body as a statement tree: (op, rest) tuples and Branch nodes."""
    lines = [strip_comment(l) for l in text.splitlines()]
    try:
        start = lines.index(".proc main")
    except ValueError:
        raise ParseError("no `.proc main`")
    top = []
    cur = top
    stack = []                  # (Branch, enclosing_list)
    for ln in lines[start + 1:]:
        if not ln:
            continue
        if ln == ".else":
            if not stack:
                raise ParseError(".else outside a block")
            br, enc = stack[-1]
            if br.els:
                raise ParseError("second .else in one block")
            cur = br.els
            continue
        if ln == ".end":
            if not stack:
                break           # the .end that closes .proc main
            br, enc = stack.pop()
            cur = enc
            continue
        parts = ln.split(None, 1)
        op = parts[0]
        rest = parts[1] if len(parts) > 1 else ""
        if op in ("ifu", "ifc"):
            br = Branch(op)
            cur.append(br)
            stack.append((br, cur))
            cur = br.then
        elif op == "end":
            break               # main ends
        elif op.startswith("."):
            continue            # any other directive line inside the proc
        else:
            cur.append((op, rest))
    if stack:
        raise ParseError("unbalanced if blocks in main")
    return top


# A picasso output semantic names its components s/t/p/q (texcoords) or r/g/b/a (colour); the
# register lanes they land in are x/y/z/w. `texcoord0w` therefore maps a register's z lane -- which
# is what the assembled DVLB says (mask 0x4), and what the heat path's `mov r10.zw, r0.ww` relies on.
SEM_COMP = {"x": 0, "y": 1, "z": 2, "w": 3,
            "s": 0, "t": 1, "p": 2, "q": 3,
            "r": 0, "g": 1, "b": 2, "a": 3}


def outs_of(text):
    """The output register names, in declaration order (a `.out - <sem> <reg>.<lanes>` line names one too)."""
    names = []
    for reg, _mask in out_decls(text):
        if reg not in names:
            names.append(reg)
    return names


def out_decls(text):
    """[(register, mapped component mask)] for every `.out`, in declaration order.

    `.out outtc0 texcoord0.st` maps x,y; `.out - texcoord0w outtc0.p` adds z; a `.out` with no
    component suffix on either side (position, color) maps the whole register. This mirrors the
    output table the compiled layer reads out of the DVLB, so both layers hold the same contract."""
    out = []
    for ln in (strip_comment(l) for l in text.splitlines()):
        parts = ln.split()
        if not parts or parts[0] != ".out":
            continue
        if len(parts) == 3:
            reg_src, sem = parts[1], parts[2]
        elif len(parts) == 4 and parts[1] == "-":
            sem, reg_src = parts[2], parts[3]
        else:
            continue
        if "." in reg_src:
            reg, lanes = reg_src.split(".", 1)
        else:
            reg, lanes = reg_src, (sem.split(".", 1)[1] if "." in sem else None)
        mask = 0xF if not lanes else \
            sum(8 >> SEM_COMP[c] for c in lanes.lower() if c in SEM_COMP)
        if reg and mask:
            out.append((reg, mask))
    return out


def out_masks(text):
    """register -> union of its mapped component masks."""
    masks = {}
    for reg, mask in out_decls(text):
        masks[reg] = masks.get(reg, 0) | mask
    return masks


def bools_of(text):
    return [m.group(1) for m in
            re.finditer(r"^\.bool\s+(\w+)", text, flags=re.M)]


def apply_stmt(states, op, operands, decls, outs, viol, where, slot_of):
    """One statement over a set of paths. states: {(write-counts, defined-lane mask)} -> new states.

    An output write checks its sources against the path it is on; a temp write defines lanes.
    slot_of[(output index, component)] is the position of that component in the write-count vector --
    it is NOT simply 4*index+component once the output map leaves lanes unmapped."""
    dest = operand(operands[0]) if operands else None
    dkind = decls.kind(dest[0], outs) if dest else None
    dmask = dest_mask(operands[0]) if dest else 0
    reads = TEXT_READS.get(op)
    srcs = []
    if op != "cmp":             # cmp's first operand is the cmp register, not a register write
        for a in operands[1:]:
            p = operand(a)
            if p and decls.kind(p[0], outs) == "temp":
                srcs.append(p)
    out = set()
    for counts, defined in states:
        if dkind == "out":
            oi = outs.index(dest[0])
            counts = list(counts)
            for c in range(4):
                if dmask & (8 >> c) and (oi, c) in slot_of:
                    counts[slot_of[(oi, c)]] += 1
            counts = tuple(counts)
            for name, comps, _neg in srcs:
                t = int(re.fullmatch(r"r(\d+)", name).group(1))
                for lane in sorted(read_lanes(comps, dmask, reads)):
                    if not defined & lane_bit(t, lane):
                        viol.add("%s: `%s %s, %s` writes output %s from %s.%s, which no "
                                 "instruction on this path defines (the lane reaches the GPU as "
                                 "garbage)" % (where, op, operands[0], name, dest[0], name, COMP[lane]))
        elif dkind == "temp":
            t = int(re.fullmatch(r"r(\d+)", dest[0]).group(1))
            for c in range(4):
                if dmask & (8 >> c):
                    defined |= lane_bit(t, c)
        out.add((counts, defined))
    return out


def analyze_text(stmts, decls, outs, states, viol, where, slot_of):
    for s in stmts:
        if isinstance(s, Branch):
            states = (analyze_text(s.then, decls, outs, states, viol, where, slot_of)
                      | analyze_text(s.els, decls, outs, states, viol, where, slot_of))
        else:
            operands = [a.strip() for a in s[1].split(",")] if s[1] else []
            states = apply_stmt(states, s[0], operands, decls, outs, viol, where, slot_of)
    return states


def report(states, slots, label):
    """One violation per (slot, distinct write-count set) that breaks the contract.

    The two halves of the contract fail differently, and only the first one covers every component:
      * more than one write to a component on a path -- a second write to an output register is what
        hangs the GPU, and it hangs whatever the output map says about that lane;
      * no write at all on a path -- the lane arrives at the rasteriser as garbage, which only
        matters for a lane the output map actually maps (an unmapped lane is never read)."""
    fails = []
    for i, slot in enumerate(slots):
        o, c = slot[0], slot[1]
        mapped = slot[2] if len(slot) > 2 else True
        vals = sorted({st[0][i] for st in states})
        if vals == [1]:
            continue
        if any(v > 1 for v in vals):
            fails.append("%s: %s.%s written %s time(s) across %d path state(s) "
                         "(a second write to an output register hangs the GPU; every path must "
                         "write it exactly once)" % (label, o, c, "/".join(map(str, vals)), len(states)))
        elif mapped:
            fails.append("%s: %s.%s written %s time(s) across %d path state(s) "
                         "(a mapped output lane no path writes reaches the rasteriser as garbage)"
                         % (label, o, c, "/".join(map(str, vals)), len(states)))
    return fails


def census(states, slots):
    """`outpos.x:1` per output component, for the log line; unmapped lanes are marked."""
    per = []
    for i, slot in enumerate(slots):
        o, c = slot[0], slot[1]
        mapped = slot[2] if len(slot) > 2 else True
        vals = sorted({st[0][i] for st in states})
        per.append("%s.%s:%s%s" % (o, c, "/".join(map(str, vals)), "" if mapped else "(unmapped)"))
    return " ".join(per)


def check_text(path):
    text = Path(path).read_text()
    outs = outs_of(text)
    if not outs:
        raise ParseError("%s: no .out declarations" % path)
    fails = []
    viol = set()
    nb = len(bools_of(text))
    if nb > MAX_BOOLS:
        fails.append("%s: %d .bool uniforms (the vertex program has b0..b%d; b15 is reserved true)"
                     % (path, nb, MAX_BOOLS - 1))
    body = parse_proc_main(text)
    decls = Decls(text)
    # outputs read as sources (picasso maps an output read onto the attribute ids -- a silent bug)
    def scan_src(stmts):
        for s in stmts:
            if isinstance(s, Branch):
                scan_src(s.then)
                scan_src(s.els)
            else:
                operands = [a.strip() for a in s[1].split(",")] if s[1] else []
                for a in operands[1:]:
                    if base_reg(a) in outs:
                        fails.append("%s: output %s read as a source of `%s %s`" % (path, a, s[0], s[1]))
    scan_src(body)
    masks = out_masks(text)
    slots = [(o, c, bool(masks.get(o, 0xF) & (8 >> i))) for o in outs for i, c in enumerate(COMP)]
    slot_of = {(oi, c): 4 * oi + c for oi in range(len(outs)) for c in range(4)}
    states = analyze_text(body, decls, outs, {(tuple([0] * (4 * len(outs))), 0)}, viol, str(path), slot_of)
    fails += report(states, slots, path)
    fails += sorted(viol)
    return fails, "text: %d output register(s), %d bool uniform(s); per-path write census: %s; " \
                  "%d undefined-source violation(s)" % (len(outs), nb, census(states, slots), len(viol))


# ---------------- compiled (DVLB) mode ----------------

OP_NOP, OP_END, OP_IFU, OP_IFC, OP_CMP1, OP_CMP2 = 0x21, 0x22, 0x27, 0x28, 0x2E, 0x2F


def flip_mask(mask):
    """The DVLB output table numbers components 1=x 2=y 4=z 8=w; the internal convention is 8=x 4=y 2=z 1=w."""
    return ((mask & 1) << 3) | ((mask & 2) << 1) | ((mask & 4) >> 1) | ((mask & 8) >> 3)


class Shbin:
    def __init__(self, path):
        d = Path(path).read_bytes()
        if d[:4] != b"DVLB":
            raise ParseError("%s: not a DVLB" % path)
        n = struct.unpack_from("<I", d, 4)[0]
        dvle = struct.unpack_from("<I", d, 8)[0]
        dvlp = 8 + 4 * n
        if d[dvlp:dvlp + 4] != b"DVLP" or d[dvle:dvle + 4] != b"DVLE":
            raise ParseError("%s: DVLP/DVLE not found" % path)
        _, coff, csz, ooff, osz = struct.unpack_from("<IIIII", d, dvlp + 4)
        self.ninstr, self.ndesc = csz, osz
        self.size = len(d)
        self.bytes = d
        self.code = struct.unpack_from("<%dI" % csz, d, dvlp + coff)
        self.desc = [struct.unpack_from("<I", d, dvlp + ooff + 8 * i)[0] for i in range(osz)]
        self.main, self.endmain = struct.unpack_from("<II", d, dvle + 8)
        ctoff, ctn, _, _, otoff, otn, utoff, utn, stoff, _ = struct.unpack_from("<10I", d, dvle + 0x18)
        self.outs = []
        self.mapped = {}        # output register -> union of its mapped component masks (internal)
        for i in range(otn):
            typ, reg, mask, _ = struct.unpack_from("<HHHH", d, dvle + otoff + 8 * i)
            m = flip_mask(mask)
            self.outs.append((typ, reg, m))
            self.mapped[reg] = self.mapped.get(reg, 0) | m
        self.unif = {}
        self.nbool = 0
        for i in range(utn):
            soff, r0, r1 = struct.unpack_from("<IHH", d, dvle + utoff + 8 * i)
            end = d.index(b"\0", dvle + stoff + soff)
            self.unif[d[dvle + stoff + soff:end].decode()] = (r0, r1)
            if r0 >= 0x78:
                self.nbool += 1


def analyze_range(sh, lo, hi, regs, states, viol, where, slot_of):
    pc = lo
    while pc < hi:
        w = sh.code[pc]
        op = w >> 26
        if op == OP_END:
            break
        if op == OP_NOP:
            pc += 1
            continue
        if op in (OP_IFU, OP_IFC):
            dst, num = (w >> 10) & 0xFFF, w & 0xFF
            if not (pc < dst <= hi) or dst + num > hi:
                raise ParseError("branch at %d jumps to %d+%d, outside its block (..%d)" % (pc, dst, num, hi))
            states = (analyze_range(sh, pc + 1, dst, regs, states, viol, where, slot_of)
                      | analyze_range(sh, dst, dst + num, regs, states, viol, where, slot_of))
            pc = dst + num
            continue
        if op in (OP_CMP1, OP_CMP2):
            pc += 1
            continue
        de = sh.desc[w & 0x7F]
        dreg = (w >> 21) & 0x1F
        dmask = de & 0xF
        reads = OP_READS.get(op)
        if op in OP_WIDE_SRC2:      # sgei / slti: source 1 is narrow, source 2 is the wide operand
            srcs = [((w >> 14) & 0x1F, (de >> 5) & 0xFF), ((w >> 7) & 0x7F, (de >> 14) & 0xFF)]
        else:
            srcs = [((w >> 12) & 0x7F, (de >> 5) & 0xFF)]
            if op not in OP_SINGLE_SOURCE:
                srcs.append(((w >> 7) & 0x1F, (de >> 14) & 0xFF))
        new_states = set()
        for counts, defined in states:
            if op == OP_MOVA:
                for sid, swz in srcs:
                    for lane in sorted(shbin_read_lanes(swz, dmask, reads)) if 0x10 <= sid < 0x20 else ():
                        if not defined & lane_bit(sid - 0x10, lane):
                            viol.add("%s: instruction %d loads the address register from r%d.%s, which no "
                                     "instruction on this path defines" % (where, pc, sid - 0x10, COMP[lane]))
            elif dreg < 0x10:
                if dreg in regs:
                    oi = regs.index(dreg)
                    counts = list(counts)
                    for c in range(4):
                        if dmask & (8 >> c) and (oi, c) in slot_of:
                            counts[slot_of[(oi, c)]] += 1
                    counts = tuple(counts)
                    for sid, swz in srcs:
                        if not 0x10 <= sid < 0x20:      # attributes and uniforms are always defined
                            continue
                        t = sid - 0x10
                        for lane in sorted(shbin_read_lanes(swz, dmask, reads)):
                            if not defined & lane_bit(t, lane):
                                viol.add("%s: instruction %d writes output v%d from r%d.%s, which no "
                                         "instruction on this path defines (the lane reaches the GPU "
                                         "as garbage)" % (where, pc, dreg, t, COMP[lane]))
            elif 0x10 <= dreg < 0x20:
                for c in range(4):
                    if dmask & (8 >> c):
                        defined |= lane_bit(dreg - 0x10, c)
            new_states.add((counts, defined))
        states = new_states
        pc += 1
    return states


def check_shbin(path):
    sh = Shbin(path)
    fails = []
    viol = set()
    if sh.ninstr > MAX_INSTRUCTIONS:
        fails.append("%s: %d instructions (the vertex program holds %d)" % (path, sh.ninstr, MAX_INSTRUCTIONS))
    if sh.ndesc > MAX_DESCRIPTORS:
        fails.append("%s: %d instruction descriptors (the vertex program holds %d)" % (path, sh.ndesc, MAX_DESCRIPTORS))
    if sh.nbool > MAX_BOOLS:
        fails.append("%s: %d bool uniforms (b0..b%d; b15 is reserved true)" % (path, sh.nbool, MAX_BOOLS - 1))
    regs = sorted({reg for _, reg, _ in sh.outs})
    if len(regs) > MAX_OUT_REGS:
        fails.append("%s: %d output registers (v0..v%d)" % (path, len(regs), MAX_OUT_REGS - 1))
    slots, slot_of = [], {}
    for oi, reg in enumerate(regs):
        typs = "/".join(map(str, sorted({t for t, r, _ in sh.outs if r == reg})))
        mapped = sh.mapped.get(reg, 0xF)
        for c in range(4):
            slot_of[(oi, c)] = len(slots)
            slots.append(("o%d(typ %s)" % (reg, typs), COMP[c], bool(mapped & (8 >> c))))
    states = analyze_range(sh, sh.main, sh.endmain, regs,
                           {(tuple([0] * len(slots)), 0)}, viol, str(path), slot_of)
    fails += report(states, slots, path)
    fails += sorted(viol)
    nmapped = sum(bin(m).count("1") for m in sh.mapped.values())
    return fails, "shbin: %d instructions, %d descriptors, %d bools; %d mapped output component(s); " \
                  "per-path write census: %s; %d undefined-source violation(s)" \
                  % (sh.ninstr, sh.ndesc, sh.nbool, nmapped, census(states, slots), len(viol)), sh


# ---------------- the committed embedded copy ----------------

C_ARRAY = re.compile(r"\b(\w+)\s*\[\s*\]\s*(?:__attribute__\s*\([^)]*\)\s*)?=\s*\{(.*?)\}", re.S)


def header_declared_size(text):
    m = re.search(r"\b\w*shbin_size\s*=\s*(\d+)", text)
    return int(m.group(1)) if m else None


def header_c_array(text, name):
    """The bytes of `const uint8_t name[] = {...}` if the header carries them, else None."""
    for m in C_ARRAY.finditer(text):
        if m.group(1) != name:
            continue
        return bytes(int(t, 0) for t in re.findall(r"0[xX][0-9a-fA-F]+|\b\d+\b", m.group(2)))
    return None


def built_shbin(stem):
    """$(BUILD)/<stem>.shbin from the environment or the default build dir, if it is there."""
    for d in [os.environ.get("TUROK_SHBIN_DIR"), str(repo / "build_3ds")]:
        if not d:
            continue
        p = Path(d) / (stem + ".shbin")
        if p.is_file():
            return p
    return None


def check_committed_header(hdr, stem, sh):
    """The committed bin2s header must describe the freshly assembled program.

    `bin2s -H` commits extern declarations and the size only -- the bytes go down a pipe into the
    assembler -- so a same-size stale program cannot be caught from the header alone. Two extra
    byte-for-byte comparisons close that gap where the bytes exist: a header that does carry a C
    array (any bin2s mode that embeds them), and $(BUILD)/<stem>.shbin when a build tree is
    reachable. Which comparison ran is printed, so a size-only pass is never read as a byte pass."""
    fails = []
    text = hdr.read_text()
    size = header_declared_size(text)
    if size is None:
        fails.append("%s: no shbin_size constant found" % hdr)
    elif size != sh.size:
        fails.append("%s: declares size %d but %s assembles to %d (stale embedded shader)"
                     % (hdr, size, stem, sh.size))
    arr = header_c_array(text, stem + "_shbin")
    if arr is not None:
        if arr != sh.bytes:
            n = next((i for i in range(min(len(arr), len(sh.bytes))) if arr[i] != sh.bytes[i]),
                     min(len(arr), len(sh.bytes)))
            fails.append("%s: its %d-byte array differs from the freshly assembled %d-byte program, "
                         "first difference at byte %d (stale embedded shader)"
                         % (hdr, len(arr), sh.size, n))
        how = "byte-for-byte against the header's C array"
    else:
        how = "size only (bin2s -H commits no bytes)"
        built = built_shbin(stem)
        if built is not None:
            if built.read_bytes() != sh.bytes:
                fails.append("%s: the built %s differs byte-for-byte from the freshly assembled "
                             "program (stale build artifact or stale shader)" % (hdr, built.name))
            else:
                how += ", bytes byte-for-byte against %s" % built
    return fails, how


def picasso_path():
    return os.environ.get("PICASSO") or shutil.which("picasso") or "/opt/devkitpro/tools/bin/picasso"


def assemble(psc, src, out):
    subprocess.run([psc, "-o", str(out), str(src)], check=True, capture_output=True)


def gate(psc):
    """The real gate: every shipped shader, source and assembled. Returns the exit code."""
    shaders = sorted((repo / "port/fast3d/shaders").glob("*.v.pica"))
    if not shaders:
        print("no *.v.pica shaders found")
        return 2
    fails = []
    for f in shaders:
        try:
            fl, line = check_text(f)
        except (ParseError, OSError) as e:
            print("test_pica_vsh_outputs: parse error: %s" % e)
            return 2
        fails += fl
        print("  %s" % line)
    if not os.path.isfile(psc):
        for f in fails:
            print("FAIL: %s" % f)
        print("FAIL: picasso not found (%s) -- tried $PICASSO, then PATH, then the devkitPro default. "
              "The assembled program is what the GPU runs, so the source scan alone is not a pass."
              % psc)
        print("test_pica_vsh_outputs: FAIL (picasso missing)")
        return 1
    with tempfile.TemporaryDirectory() as d:
        for f in shaders:
            sb = Path(d) / (f.stem + ".shbin")
            try:
                assemble(psc, f, sb)
            except (OSError, subprocess.CalledProcessError) as ex:
                print("test_pica_vsh_outputs: picasso failed on %s (%s)" % (f, ex))
                return 2
            try:
                fl, line, sh = check_shbin(sb)
            except (ParseError, ValueError, IndexError) as e:
                print("test_pica_vsh_outputs: parse error: %s" % e)
                return 2
            fails += fl
            print("  %s" % line)
            # the committed embedded copy must be the freshly assembled program
            # (Makefile.3ds: bin2s -a 4 -H port/fast3d/shaders/<stem>_shbin.h)
            stem = re.sub(r"\.v$", "", f.stem)          # tgfx_native.v.pica -> tgfx_native_shbin.h
            hdr = f.with_name(stem + "_shbin.h")
            if hdr.exists():
                fl, how = check_committed_header(hdr, stem, sh)
                fails += fl
                print("  %s: committed header checked %s" % (hdr.name, how))
            else:
                print("  %s: no committed _shbin.h (nothing to check)" % f.name)
    for f in fails:
        print("FAIL: %s" % f)
    if fails:
        print("test_pica_vsh_outputs: FAIL (%d violation(s))" % len(fails))
        return 1
    print("test_pica_vsh_outputs: PASS (%d shader(s) source + assembled: every output component "
          "written exactly once on every path, every output write sourced from defined lanes on "
          "every path, no output read, sizes within limits)" % len(shaders))
    return 0


# ---------------------------------------------------------------- selftest

# outpos is written once on every path; outclr is written once on every path too -- but on the
# `.else` path only r4.xyz was defined, and `mov outclr, r4` reads r4.w. The write-count rule is
# satisfied; the source-lane rule is not.
ST_HEAD = (".fvec mvp[4]\n.bool fog_en\n.constf k(2.0, 0.5, 0.0, 1.0)\n"
           ".out outpos position\n.out outclr color\n.alias inpos v0\n.proc main\n"
           "\tdp4 r0.x, mvp[0], inpos\n\tdp4 r0.y, mvp[1], inpos\n"
           "\tdp4 r0.z, mvp[2], inpos\n\tdp4 r0.w, mvp[3], inpos\n\tmov outpos, r0\n"
           "\tifu fog_en\n\t\tmov r4, k\n\t.else\n\t\t%s\n\t.end\n\tmov outclr, r4\n\tend\n.end\n")
ST_BODIES = {
    "defined": "mov r4, k",          # every lane defined on both paths
    "undefined": "mov r4.xyz, k",    # r4.w defined on no path -- the bug the count rule cannot see
}

# texcoord0.st maps only x and y, so a program that writes just those two lanes satisfies the
# contract: the unwritten z/w are never delivered. This is the negative control for the output-map
# half -- if the mask logic over-rejected, this shader would fail.
ST_UNMAPPED = (".fvec mvp[4]\n.constf k(2.0, 0.5, 0.0, 1.0)\n"
               ".out outpos position\n.out outtc0 texcoord0.st\n.alias inpos v0\n.proc main\n"
               "\tdp4 r0.x, mvp[0], inpos\n\tdp4 r0.y, mvp[1], inpos\n"
               "\tdp4 r0.z, mvp[2], inpos\n\tdp4 r0.w, mvp[3], inpos\n\tmov outpos, r0\n"
               "\tmov r4.xy, k\n\tmov outtc0.xy, r4\n\tend\n.end\n")


def selftest(psc):
    import tempfile as tf
    tmp = tf.mkdtemp()
    results = {}
    sources = {name: ST_HEAD % body for name, body in ST_BODIES.items()}
    sources["unmapped"] = ST_UNMAPPED
    for name, text in sources.items():
        src = Path(tmp) / (name + ".v.pica")
        src.write_text(text)
        fl_text, line_text = check_text(src)
        lane_text = [f for f in fl_text if "which no instruction on this path defines" in f]
        count_text = [f for f in fl_text if f not in lane_text]
        entry = {"text_lane": bool(lane_text), "text_count": bool(count_text)}
        if os.path.isfile(psc):
            sb = Path(tmp) / (name + ".shbin")
            try:
                assemble(psc, src, sb)
                fl_bin, _line, _sh = check_shbin(sb)
                lane_bin = [f for f in fl_bin if "which no instruction on this path defines" in f]
                entry["shbin_lane"] = bool(lane_bin)
                entry["shbin_count"] = bool([f for f in fl_bin if f not in lane_bin])
            except (OSError, subprocess.CalledProcessError, ParseError) as ex:
                entry["shbin_lane"] = None
                print("  selftest: picasso unavailable (%s) -- the compiled layer is not self-tested" % ex)
        results[name] = entry
        print("  %-10s text lane-rule fired: %-5s  write-count rule fired: %-5s%s"
              % (name, entry["text_lane"], entry["text_count"],
                 "" if "shbin_lane" not in entry else
                 "  shbin lane-rule fired: %-5s  write-count rule fired: %s"
                 % (entry["shbin_lane"], entry["shbin_count"])))
    d, u, m = results["defined"], results["undefined"], results["unmapped"]
    checks = [(not (d["text_lane"] or d["text_count"]),
               "source: the all-lanes-defined shader must pass both rules"),
              (u["text_lane"],
               "source: the undefined-lane write must trip the lane rule"),
              (not u["text_count"],
               "source: the undefined-lane write must NOT trip the write-count rule"),
              (not (m["text_lane"] or m["text_count"]),
               "source: leaving an UNMAPPED output lane unwritten must pass")]
    if u.get("shbin_lane") is not None:
        checks += [(not (d["shbin_lane"] or d["shbin_count"]),
                    "compiled: the all-lanes-defined shader must pass both rules"),
                   (u["shbin_lane"],
                    "compiled: the undefined-lane write must trip the lane rule"),
                   (not u["shbin_count"],
                    "compiled: the undefined-lane write must NOT trip the write-count rule"),
                   (not (m["shbin_lane"] or m["shbin_count"]),
                    "compiled: leaving an UNMAPPED output lane unwritten must pass")]
    bad = [why for good, why in checks if not good]
    print("selftest:", "PASS" if not bad else "FAIL (%s)" % "; ".join(bad))
    return 0 if not bad else 1


def main(argv):
    psc = picasso_path()
    if argv and argv[0] == "selftest":
        return selftest(psc)
    return gate(psc)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
