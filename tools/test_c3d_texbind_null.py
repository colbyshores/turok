#!/usr/bin/env python3
"""No C3D_TexBind(<unit 1 or 2>, NULL) anywhere in the 3DS sources.

The vendored citro3d's C3D_TexBind reads the texture's type for units 1 and 2 (lib/citro3d/source/texture.c:
`if (unitId > 0 && C3D_TexGetType(tex) != GPU_TEX_2D) return;`), so a NULL there reads address 12: a data abort on
the console. Mandarine reads 0 and carries on (one "unmapped Read32 @ 0x0000000C" in its log), so the emulator never
shows it as a crash. Found in feat/graphics-all2 (the effects' unit-2 release ran on every frame, effects on or off);
the units are released by binding a small white texture instead (port/src/c3d/12_fx.inc).

Checks every C3D_TexBind call in port/ and src/: the unit must be the literal 0, or the texture argument must not be
NULL / 0 / nullptr. --selftest runs the scan on a sample with the bad call and expects it to be found.
"""
import re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CALL = re.compile(r"\bC3D_TexBind\s*\(\s*([^,()]+?)\s*,\s*([^;]*?)\)\s*;")


def bad_calls(text):
    out = []
    for m in CALL.finditer(text):
        unit, tex = m.group(1).strip(), m.group(2).strip()
        if unit == "0":
            continue
        if re.fullmatch(r"\(?\s*(\(\s*C3D_Tex\s*\*\s*\)\s*)?(NULL|0|nullptr)\s*\)?", tex):
            out.append((text.count("\n", 0, m.start()) + 1, m.group(0)))
    return out


def main():
    if "--selftest" in sys.argv:
        sample = "x();\n    if (s_fx_u2) { C3D_TexBind(2, NULL); s_fx_u2 = 0; }\n    C3D_TexBind(0, NULL);\n"
        found = bad_calls(sample)
        ok = len(found) == 1 and found[0][0] == 2
        print("test_c3d_texbind_null --selftest: %s" % ("PASS (the bad call is found, unit 0 is allowed)" if ok else "FAIL"))
        return 0 if ok else 1
    n, bad = 0, []
    for base in ("port", "src"):
        for p in sorted((ROOT / base).rglob("*")):
            if p.suffix not in (".c", ".cpp", ".h", ".inc") or not p.is_file():
                continue
            t = p.read_text(errors="replace")
            n += len(CALL.findall(t))
            bad += [(p.relative_to(ROOT), ln, c) for ln, c in bad_calls(t)]
    for p, ln, c in bad:
        print("  %s:%d: %s" % (p, ln, c))
    if n == 0:
        print("test_c3d_texbind_null: FAIL (no C3D_TexBind call found: the scan is broken)")
        return 1
    print("test_c3d_texbind_null: %s (%d C3D_TexBind calls checked)" % ("PASS" if not bad else "FAIL (%d NULL binds on units 1/2)" % len(bad), n))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
