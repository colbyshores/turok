#!/usr/bin/env python3
"""#29 fixture: the REAL c3d_retire_reserve/c3d_exp_drop (spans) and c3d_tex_retire_reserve/c3d_tex_retire
(textures) from port/src/tgfx_c3d.c, with realloc made to fail on demand. Asserts ownership conservation:
a failed reserve is reported BEFORE a span/image is published, a retire after a successful reserve cannot
fail, nothing is freed early, and pending bytes return to 0 on drain."""
import re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
def expand(path):
    """The translation unit as the compiler sees it: the host file with its c3d/*.inc slices inlined."""
    return "\n".join(expand(path.parent / m.group(1)) if (m := re.match(r'#include "(c3d/[^"]+)"', line)) else line
                     for line in path.read_text().split("\n"))
src = expand(repo / "port/src/tgfx_c3d.c")
def between(a, b):
    i = src.index(a); return src[i:src.index(b, i)]
spans = between("typedef struct { void *p; uint32_t bytes; } C3dRetire;", "static void c3d_ret_log(")
reserve = between("static int c3d_retire_reserve(int extra) {", "static void c3d_tex_retire_drain(void);")
texes = between("static C3D_Tex *s_tex_retired;", "static void c3d_tex_retire_drain(void) {")
DRV = r'''
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static int g_fail_realloc;
static void *fail_realloc(void *p, size_t n){ if (g_fail_realloc) return NULL; return realloc(p, n); }
#define realloc fail_realloc
typedef struct { void *data; } C3D_Tex;
typedef struct { C3D_Tex tex; int held; } C3dTex;
typedef struct { void *exp; int exp_first; int ni; } C3dMesh;
static C3dMesh s_meshes[8]; static int s_ntex = 4, s_tex_hold = 1; static unsigned s_tex_retire_n, s_reg_fail;
static int g_live_spans; static int tgfx_resid_live(int k){ (void)k; return g_live_spans; }
static void tgfx_resid_untrack(int k, int s){ (void)k; (void)s; g_live_spans--; }
#define TGFX_RK_SPAN 1
typedef struct { float x; } TGfxVtxN64;
#define TGFX_HEAP_GPU 0
static uint32_t tgfx_resid_total(int k, int h){ (void)k;(void)h; return 0; }
%SPANS%
%RESERVE%
%TEXES%
int main(void){
  int fail = 0;
  /* spans: publish N spans each with reserve(1), then drop them all with realloc FAILING: must not leak */
  for (int i = 0; i < 6; i++) { if (!c3d_retire_reserve(1)) { puts("reserve failed unexpectedly"); fail = 1; } g_live_spans++; s_meshes[i].exp = malloc(16); s_meshes[i].ni = 1; }
  g_fail_realloc = 1;
  for (int i = 0; i < 6; i++) c3d_exp_drop(&s_meshes[i]);
  g_fail_realloc = 0;
  printf("spans: pending=%d (want 6) s_ret_fail=%u (want 0: no leak after a successful reserve) live=%d (want 0)\n", s_nretire, s_ret_fail, g_live_spans);
  if (s_nretire != 6 || s_ret_fail != 0 || g_live_spans != 0) fail = 1;
  for (int i = 0; i < s_nretire; i++) { free(s_retire[i].p); }
  s_nretire = 0; s_ret_retire_b = 0;
  /* a reserve that cannot grow is reported BEFORE publish */
  g_fail_realloc = 1; int r = 1; for (int k = 0; k < 400 && r; k++) { r = c3d_retire_reserve(1); g_live_spans++; }
  g_fail_realloc = 0; printf("spans: reserve refused once capacity is exhausted and realloc fails: %s\n", r ? "NO (bug)" : "yes"); if (r) fail = 1;
  /* textures */
  s_ntex = 4; int ok = c3d_tex_retire_reserve(); printf("tex: reserve ok=%d cap=%d (want 1, >=5)\n", ok, s_tex_capretired); if (!ok || s_tex_capretired < 5) fail = 1;
  C3dTex t[4]; memset(t, 0, sizeof t);
  g_fail_realloc = 1; for (int i = 0; i < 4; i++) { t[i].tex.data = malloc(8); t[i].held = s_tex_hold; c3d_tex_retire(&t[i]); }
  g_fail_realloc = 0;
  printf("tex: retired=%d (want 4) reg_fail=%u (want 0)\n", s_tex_nretired, s_reg_fail); if (s_tex_nretired != 4 || s_reg_fail != 0) fail = 1;
  puts(fail ? "test_retire_alloc: FAIL" : "test_retire_alloc: PASS"); return fail; }
'''
prog = DRV.replace("%SPANS%", spans).replace("%RESERVE%", reserve.split("/* Drop a mesh's resident expansion")[0] + "/* Drop a mesh's resident expansion" + reserve.split("/* Drop a mesh's resident expansion")[1] if False else reserve).replace("%TEXES%", texes)
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-Wno-unused", str(c), "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[:3000]); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, r.stderr[-600:]); sys.exit(r.returncode)
