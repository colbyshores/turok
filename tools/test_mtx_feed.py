#!/usr/bin/env python3
"""Fixture test for tgfx_feed_n64mtx (port/src/common/03_matrix_light.inc): a game Mtx that feeds both the native
stack's walk and the backend's CPU transform is decoded ONCE.

1. Compiles the REAL turok_n64mtx_to_float and tgfx_feed_n64mtx out of the seam file against recording stand-ins for
   turok_native_walk_matrix, tgfx_set_projection and tgfx_load_matrix, and checks, on random Mtx bytes, that the
   calls, their order, their flags and every float bit equal the two-decode path it replaced (TUROK_MATRIX's decode
   and walk, then a second decode into set_projection / load_matrix), for a modelview and a projection load.
2. The class guard: no source pairs the walk with a second decode of the same Mtx again (the removed
   tgfx_load_n64mtx / tgfx_set_projection_n64mtx), and every tgfx_feed_n64mtx call site is a LOAD.
--selftest moves the walk after the HAL call in the compiled copy and must FAIL.
Usage: python3 tools/test_mtx_feed.py [--selftest]  (from the repo root)."""
import re, subprocess, sys, tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
seam = (root / "port/src/common/03_matrix_light.inc").read_text()
selftest = "--selftest" in sys.argv

def body(name):
    i = seam.index("void %s(" % name)
    return seam[i:seam.index("\n}\n", i) + 3]
decode, feed = body("turok_n64mtx_to_float"), body("tgfx_feed_n64mtx")
if selftest:   # sabotage: the walk runs after the HAL call
    feed = feed.replace("    turok_native_walk_matrix(flags, f);\n", "", 1).replace("\n}\n", "\n    turok_native_walk_matrix(flags, f);\n}\n")
consts = "\n".join(l for l in seam.splitlines() if re.match(r"#define TUROK_G_MTX_(PROJECTION|LOAD|PUSH)\b", l))

harness = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
CONSTS
static char g_log[4096]; static int g_n;
static void rec(const char *what, int flags, const float m[16])
{ int i; g_n += sprintf(g_log + g_n, "%s:%d", what, flags);
  for (i = 0; i < 16; i++) { uint32_t u; memcpy(&u, &m[i], 4); g_n += sprintf(g_log + g_n, ",%08x", u); }
  g_n += sprintf(g_log + g_n, ";"); }
void turok_native_walk_matrix(int flags, const float m[16]) { rec("walk", flags, m); }
void tgfx_set_projection(const float m[16]) { rec("proj", -1, m); }
void tgfx_load_matrix(const float m[16]) { rec("load", -1, m); }
DECODE
FEED
int main(void)
{
    static const int fl[2] = { TUROK_G_MTX_LOAD, TUROK_G_MTX_PROJECTION | TUROK_G_MTX_LOAD };
    int seed, k, bad = 0;
    for (seed = 1; seed <= 20000; seed++) {
        uint32_t mtx[16]; char ref[4096]; float f[16];
        srand(seed);
        for (k = 0; k < 16; k++) mtx[k] = ((uint32_t) rand() << 17) ^ ((uint32_t) rand() << 3) ^ (uint32_t) rand();
        for (k = 0; k < 2; k++) {
            g_n = 0;   /* the replaced path: decode + walk, then a second decode + the HAL call */
            turok_n64mtx_to_float(mtx, f); turok_native_walk_matrix(fl[k], f);
            turok_n64mtx_to_float(mtx, f);
            if (fl[k] & TUROK_G_MTX_PROJECTION) tgfx_set_projection(f); else tgfx_load_matrix(f);
            strcpy(ref, g_log);
            g_n = 0; tgfx_feed_n64mtx(fl[k], mtx);
            if (strcmp(ref, g_log)) bad++;
        }
    }
    printf("%d\n", bad);
    return 0;
}
""".replace("CONSTS", consts).replace("DECODE", decode).replace("FEED", feed)

fail = []
with tempfile.TemporaryDirectory() as td:
    c, exe = Path(td) / "t.c", Path(td) / "t"
    c.write_text(harness)
    r = subprocess.run(["cc", "-O2", "-w", "-o", str(exe), str(c)], capture_output=True, text=True)
    if r.returncode:
        print("test_mtx_feed: FAIL compile:", r.stderr[:2000]); sys.exit(1)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    nbad = int(r.stdout.strip()) if r.returncode == 0 and r.stdout.strip() else -1
    if nbad: fail.append("%s of 40000 feeds differ from the two-decode path" % ("all" if nbad < 0 else nbad))

srcs = [p for p in sorted((root / "src/PR/tengine").glob("*.c"))] + \
       [p for p in sorted((root / "port").rglob("*")) if p.suffix in (".c", ".h", ".inc", ".cpp")]
sites = []
for p in srcs:
    s = p.read_text(errors="replace")
    for old in ("tgfx_load_n64mtx(", "tgfx_set_projection_n64mtx("):
        if old in s:
            fail.append("%s uses %s: a second decode of a matrix the walk already decoded" % (p.relative_to(root), old[:-1]))
    if "/tengine/" in str(p):
        sites += [(p, m.group(1)) for m in re.finditer(r"tgfx_feed_n64mtx\(([^,]+),", s)]
for p, flags in sites:
    if "G_MTX_LOAD" not in flags:
        fail.append("%s feeds a non-LOAD matrix (%s): the HAL mirror replaces, it cannot multiply" % (p.relative_to(root), flags.strip()))
if len(sites) < 3:
    fail.append("expected the 3 mirror sites (camera projection, static instance draw, its retained replay), found %d" % len(sites))

for f in fail:
    print("test_mtx_feed: FAIL", f)
print("test_mtx_feed: %s (40000 feeds, %d call sites)%s" % ("FAIL" if fail else "PASS", len(sites),
      " [selftest: walk after the HAL call]" if selftest else ""))
sys.exit(1 if fail else 0)
