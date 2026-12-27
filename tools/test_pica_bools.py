#!/usr/bin/env python3
"""A vertex program has the bool uniforms b0 to b14 only: on the real PICA200 b15 always reads as set, and no emulator
shows it (vault: GX-to-PICA200/02-pica200-hardware-model.md). picasso gives them out from b0 on, one per .bool."""
import pathlib, re, sys
bad = 0
files = sorted((pathlib.Path(__file__).resolve().parents[1] / "port/fast3d/shaders").glob("*.v.pica"))
for f in files:
    code = re.sub(r";[^\n]*", "", f.read_text(encoding="utf-8"))
    n = sum(int(m[1] or 1) for m in re.finditer(r"^\s*\.bool\s+\w+(?:\s*\[(\d+)\])?", code, re.M))
    at15 = re.findall(r"\bb15\b", code)
    print(f"{f.name}: {n} bools" + (", names b15" if at15 else ""))
    bad += n > 15 or bool(at15)
assert files, "no vertex programs found"
print("test_pica_bools: " + ("FAIL: b15 would be used" if bad else "PASS"))
sys.exit(bool(bad))
