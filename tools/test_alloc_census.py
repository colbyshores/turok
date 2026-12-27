#!/usr/bin/env python3
"""test_alloc_census.py -- heap allocation call sites per 3DS translation unit, ratcheted against a baseline.

Why: on the Old 3DS the malloc heap is a fixed 10 MiB that must keep a contiguous 4 MiB for the updater, and the
linear heap holds every GPU image. A malloc/free per texture, per read or per frame fragments it (the texture packs'
reader did: run-data/hdtex_read_pool_2026-12-18). New allocation sites must be a decision, not an accident.

What: every TU Makefile.3ds compiles (src/PR/tengine/*.c, turoksnd/abi/*.c, port/src/gu/*, port/src/*.c except the PC
SDL sink, port/src/effects/*.c, port/fast3d/gfx_3ds.c, port/fast3d/gfx_citro3d.cpp, port/src/updater_3ds_host.cpp), with its local
`#include "*.inc"` slices inlined, comments and string literals stripped; counts calls to malloc, calloc, realloc,
free, strdup, linearAlloc, linearMemAlign, linearFree. A text census: #ifdef branches of other platforms count too.

  tools/test_alloc_census.py            gate: FAIL if a TU has more sites than tools/alloc_census_baseline.txt
  tools/test_alloc_census.py --list     every site (file:line  call), grouped by TU
  tools/test_alloc_census.py --update   rewrite the baseline (do this only for a reviewed, justified site)
"""
import glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASELINE = os.path.join(ROOT, "tools", "alloc_census_baseline.txt")
CALL = re.compile(r"(?<![\w.>])(malloc|calloc|realloc|free|strdup|linearAlloc|linearMemAlign|linearFree)\s*\(")
INC = re.compile(r'^\s*#\s*include\s+"([^"]+\.inc)"', re.M)


def tus():
    rel = lambda p: os.path.relpath(p, ROOT)
    out = sorted(glob.glob(os.path.join(ROOT, "src/PR/tengine/*.c")))
    out += sorted(glob.glob(os.path.join(ROOT, "turoksnd/abi/*.c")))
    out += [os.path.join(ROOT, "port/src/gu", f) for f in ("mtxutil.c", "ortho.c", "perspective.c", "lookat.c", "lookatref.c")]
    out += sorted(p for p in glob.glob(os.path.join(ROOT, "port/src/*.c")) if rel(p) not in ("port/src/audio.c", "port/src/png_write.c"))
    out += sorted(glob.glob(os.path.join(ROOT, "port/src/effects/*.c")))
    out += [os.path.join(ROOT, p) for p in ("port/fast3d/gfx_3ds.c", "port/fast3d/gfx_citro3d.cpp", "port/src/updater_3ds_host.cpp")]
    return [p for p in out if os.path.exists(p)]


def strip(src):
    """Comments and string/char literals blanked, newlines kept (line numbers stay right)."""
    out, i, n = [], 0, len(src)
    while i < n:
        c = src[i]
        if src.startswith("/*", i):
            j = src.find("*/", i + 2); j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", src[i:j])); i = j
        elif src.startswith("//", i):
            j = src.find("\n", i); j = n if j < 0 else j
            out.append(" " * (j - i)); i = j
        elif c in "\"'":
            j = i + 1
            while j < n and src[j] != c and src[j] != "\n":
                j += 2 if src[j] == "\\" else 1
            out.append(c + re.sub(r"[^\n]", " ", src[i + 1:j]) + (c if j < n else "")); i = j + 1
        else:
            out.append(c); i += 1
    return "".join(out)


def sites(path, seen=None):
    """[(file, line, call)] for the file and the .inc slices it includes (depth-first, each once)."""
    seen = set() if seen is None else seen
    if path in seen:
        return []
    seen.add(path)
    src = open(path, encoding="utf-8", errors="replace").read()
    res = []
    for ln, line in enumerate(strip(src).split("\n"), 1):
        for m in CALL.finditer(line):
            res.append((os.path.relpath(path, ROOT), ln, m.group(1)))
    for m in INC.finditer(src):
        inc = os.path.normpath(os.path.join(os.path.dirname(path), m.group(1)))
        if os.path.exists(inc):
            res += sites(inc, seen)
    return res


def census():
    return {os.path.relpath(p, ROOT): sites(p) for p in tus()}


def load_baseline():
    base = {}
    if os.path.exists(BASELINE):
        for line in open(BASELINE):
            line = line.split("#", 1)[0].strip()
            if line:
                tu, n = line.rsplit(None, 1)
                base[tu] = int(n)
    return base


def main():
    c = census()
    if "--list" in sys.argv:
        for tu, s in c.items():
            if s:
                print("%s  (%d)" % (tu, len(s)))
                for f, ln, call in s:
                    print("    %s:%d  %s" % (f, ln, call))
        return 0
    if "--update" in sys.argv:
        with open(BASELINE, "w") as f:
            f.write("# tools/test_alloc_census.py baseline: heap allocation call sites per 3DS TU (with its .inc slices).\n"
                    "# A rise fails the gate. Raise a number only for a reviewed site that is not per texture / per read /\n"
                    "# per frame on a fixed heap (or that bounds itself), and say why in the commit.\n")
            for tu, s in c.items():
                if s:
                    f.write("%s %d\n" % (tu, len(s)))
        print("test_alloc_census: baseline written (%d TUs with sites)" % sum(1 for s in c.values() if s))
        return 0
    base = load_baseline()
    if not base:
        print("test_alloc_census: FAIL (no baseline at %s)" % os.path.relpath(BASELINE, ROOT))
        return 1
    over, under, total = [], [], 0
    for tu, s in c.items():
        total += len(s)
        b = base.get(tu, 0)
        if len(s) > b:
            over.append((tu, len(s), b, s))
        elif len(s) < b:
            under.append((tu, len(s), b))
    for tu, n, b, s in over:
        print("OVER  %s: %d sites, baseline %d" % (tu, n, b))
        for f, ln, call in s:
            print("        %s:%d  %s" % (f, ln, call))
    for tu, n, b in under:
        print("below %s: %d sites, baseline %d (lower the baseline: --update)" % (tu, n, b))
    print("test_alloc_census: %s (%d TUs, %d sites, %d TUs with sites)"
          % ("FAIL" if over else "PASS", len(c), total, sum(1 for s in c.values() if s)))
    return 1 if over else 0


if __name__ == "__main__":
    sys.exit(main())
