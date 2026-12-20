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

Two layers, both always run (the gate never skips):
  1. text mode over every port/fast3d/shaders/*.v.pica: static path analysis of the picasso
     source. `ifu`/`ifc` ... `.else` ... `.end` are structured, so the path set is enumerated
     exactly (no aliasing between paths).
  2. compiled mode: each shader is assembled with picasso (PICASSO env, then PATH, then the
     devkitPro default) and the DVLB is decoded -- the ifu/ifc encoding (jump address +
     else-skip count) gives the same block tree, so the same per-path rule runs on the bytes the
     GPU actually executes. This catches a second write the text scan could mis-parse, proves
     picasso did not duplicate a block, and holds the program-size limits (<= 512 instructions,
     <= 128 instruction descriptors, <= 15 bool uniforms -- b15 is the reserved true constant,
     <= 4 output registers). The committed tgfx_native_shbin.h must carry the size of the
     freshly assembled program (no stale embedded shader).
     If picasso cannot be run at all, the gate DEGRADES to the source analysis of layer 1 and
     says so -- it never silently passes the compiled layer.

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


def outs_of(text):
    names = []
    for ln in (strip_comment(l) for l in text.splitlines()):
        m = re.match(r"^\.out\s+(\S+)\s+\S+", ln)
        if m and m.group(1) != "-":
            names.append(m.group(1))
    return names


def bools_of(text):
    return [m.group(1) for m in
            re.finditer(r"^\.bool\s+(\w+)", text, flags=re.M)]


def apply_write(states, operands, outs):
    out = set()
    for st in states:
        st = list(st)
        if operands:
            b = base_reg(operands[0])
            if b in outs:
                oi = outs.index(b)
                m = dest_mask(operands[0])
                for c in range(4):
                    if m & (8 >> c):
                        st[4 * oi + c] += 1
        out.add(tuple(st))
    return out


def analyze_text(stmts, outs, states):
    for s in stmts:
        if isinstance(s, Branch):
            states = analyze_text(s.then, outs, states) | analyze_text(s.els, outs, states)
        else:
            operands = [a.strip() for a in s[1].split(",")] if s[1] else []
            states = apply_write(states, operands, outs)
    return states


def report(states, slots, label):
    """One violation per (slot, distinct write-count set) that is not exactly-once."""
    fails = []
    for i, (o, c) in enumerate(slots):
        vals = sorted({st[i] for st in states})
        if vals != [1]:
            fails.append("%s: %s.%s written %s time(s) across %d path(s) "
                         "(every path must write it exactly once)"
                         % (label, o, c, "/".join(map(str, vals)), len(states)))
    return fails


def census(states, slots):
    """`outpos 1 (all paths)` per output, for the log line."""
    per = []
    for i, (o, c) in enumerate(slots):
        vals = sorted({st[i] for st in states})
        per.append("%s.%s:%s" % (o, c, "/".join(map(str, vals))))
    return " ".join(per)


def check_text(path):
    text = Path(path).read_text()
    outs = outs_of(text)
    if not outs:
        raise ParseError("%s: no .out declarations" % path)
    fails = []
    nb = len(bools_of(text))
    if nb > MAX_BOOLS:
        fails.append("%s: %d .bool uniforms (the vertex program has b0..b%d; b15 is reserved true)"
                     % (path, nb, MAX_BOOLS - 1))
    body = parse_proc_main(text)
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
    states = analyze_text(body, outs, {tuple([0] * (4 * len(outs)))})
    slots = [(o, c) for o in outs for c in COMP]
    fails += report(states, slots, path)
    return fails, "text: %d output register(s), %d bool uniform(s); per-path write census: %s" \
                  % (len(outs), nb, census(states, slots))


# ---------------- compiled (DVLB) mode ----------------

OP_NOP, OP_END, OP_IFU, OP_IFC, OP_CMP1, OP_CMP2 = 0x21, 0x22, 0x27, 0x28, 0x2E, 0x2F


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
        self.code = struct.unpack_from("<%dI" % csz, d, dvlp + coff)
        self.desc = [struct.unpack_from("<I", d, dvlp + ooff + 8 * i)[0] for i in range(osz)]
        self.main, self.endmain = struct.unpack_from("<II", d, dvle + 8)
        ctoff, ctn, _, _, otoff, otn, utoff, utn, stoff, _ = struct.unpack_from("<10I", d, dvle + 0x18)
        self.outs = []
        for i in range(otn):
            typ, reg, mask, _ = struct.unpack_from("<HHHH", d, dvle + otoff + 8 * i)
            # the output-table mask is 1=x 2=y 4=z 8=w -- flip to the internal convention
            m = ((mask & 1) << 3) | ((mask & 2) << 1) | ((mask & 4) >> 1) | ((mask & 8) >> 3)
            self.outs.append((typ, reg, m))
        self.unif = {}
        self.nbool = 0
        for i in range(utn):
            soff, r0, r1 = struct.unpack_from("<IHH", d, dvle + utoff + 8 * i)
            end = d.index(b"\0", dvle + stoff + soff)
            self.unif[d[dvle + stoff + soff:end].decode()] = (r0, r1)
            if r0 >= 0x78:
                self.nbool += 1


def analyze_range(sh, lo, hi, regs, states):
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
            states = (analyze_range(sh, pc + 1, dst, regs, states)
                      | analyze_range(sh, dst, dst + num, regs, states))
            pc = dst + num
            continue
        if op in (OP_CMP1, OP_CMP2):
            pc += 1
            continue
        dreg = (w >> 21) & 0x1F
        if dreg < 0x10:
            m = sh.desc[w & 0x7F] & 0xF
            oi = regs.index(dreg)
            new_states = set()
            for st in states:
                st = list(st)
                for c in range(4):
                    if m & (8 >> c):
                        st[4 * oi + c] += 1
                new_states.add(tuple(st))
            states = new_states
        pc += 1
    return states


def check_shbin(path):
    sh = Shbin(path)
    fails = []
    if sh.ninstr > MAX_INSTRUCTIONS:
        fails.append("%s: %d instructions (the vertex program holds %d)" % (path, sh.ninstr, MAX_INSTRUCTIONS))
    if sh.ndesc > MAX_DESCRIPTORS:
        fails.append("%s: %d instruction descriptors (the vertex program holds %d)" % (path, sh.ndesc, MAX_DESCRIPTORS))
    if sh.nbool > MAX_BOOLS:
        fails.append("%s: %d bool uniforms (b0..b%d; b15 is reserved true)" % (path, sh.nbool, MAX_BOOLS - 1))
    regs = sorted({reg for _, reg, _ in sh.outs})
    if len(regs) > MAX_OUT_REGS:
        fails.append("%s: %d output registers (v0..v%d)" % (path, len(regs), MAX_OUT_REGS - 1))
    states = analyze_range(sh, sh.main, sh.endmain, regs, {tuple([0] * (4 * len(regs)))})
    slots = []
    for reg in regs:
        typs = "/".join(map(str, sorted({t for t, r, _ in sh.outs if r == reg})))
        for c in COMP:
            slots.append(("o%d(typ %s)" % (reg, typs), c))
    fails += report(states, slots, path)
    return fails, "shbin: %d instructions, %d descriptors, %d bools; per-path write census: %s" \
                  % (sh.ninstr, sh.ndesc, sh.nbool, census(states, slots)), sh


def picasso_path():
    return os.environ.get("PICASSO") or shutil.which("picasso") or "/opt/devkitpro/tools/bin/picasso"


def main(argv):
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
    # compiled layer: assemble each shader and re-check the bytes; degrade loudly if picasso is absent
    psc = picasso_path()
    if not os.path.isfile(psc):
        print("  picasso not found (%s): DEGRADED to the source analysis above; the compiled "
              "program was not checked" % psc)
        for f in fails:
            print("FAIL: %s" % f)
        print("test_pica_vsh_outputs: " + ("FAIL" if fails else "PASS (source-only)"))
        return 1 if fails else 0
    with tempfile.TemporaryDirectory() as d:
        for f in shaders:
            sb = Path(d) / (f.stem + ".shbin")
            try:
                subprocess.run([psc, "-o", str(sb), str(f)], check=True, capture_output=True)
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
            # the committed embedded copy must match the freshly assembled program's size
            # (Makefile.3ds: bin2s -H port/fast3d/shaders/<stem>_shbin.h)
            stem = re.sub(r"\.v$", "", f.stem)          # tgfx_native.v.pica -> tgfx_native_shbin.h
            hdr = f.with_name(stem + "_shbin.h")
            if hdr.exists():
                m = re.search(r"shbin_size\s*=\s*(\d+)", hdr.read_text())
                if not m:
                    fails.append("%s: no shbin_size constant found" % hdr)
                elif int(m.group(1)) != sh.size:
                    fails.append("%s: declares size %s but %s assembles to %d (stale embedded shader)"
                                 % (hdr, m.group(1), f.name, sh.size))
            else:
                print("  %s: no committed _shbin.h (nothing to size-check)" % f.name)
    for f in fails:
        print("FAIL: %s" % f)
    if fails:
        print("test_pica_vsh_outputs: FAIL (%d violation(s))" % len(fails))
        return 1
    print("test_pica_vsh_outputs: PASS (%d shader(s) source + assembled: every output component "
          "written exactly once on every path, no output read, sizes within limits)" % len(shaders))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
