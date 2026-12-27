#!/usr/bin/env python3
"""The sun's light shafts (turok_fx.h seam 8): the REAL port/src/effects/fx_rays.inc compiled against stubs, and static
checks that the two backends draw the same thing. Checks:
  * strength: nothing with the sun shut in, a trace under an open sky, full with a third of the ring covered
  * gates: a level without the sun, the sun behind the camera, or 0.7 of a half screen off it: nothing staged
  * a change of strength is eased over frames, and the ops bracket the scene copy (mask first, shafts last)
  * GL and PICA use the same steps toward the sun, the same mask weight and the same screen blend
Exit 0 and "test_fx_rays: PASS" when clean."""
import re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1
fx = (repo / "port/src/effects/fx.inc").read_text()
gl = (repo / "port/src/effects/gl/rays_gl.inc").read_text()
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
ov = fx[fx.index("void turok_fx_stage_overlays(void)"):]
ov = ov[:ov.index("\n}\n")]
ok(ov.index("turok_fx_rays_mask()") < ov.index("turok_fx_heat_stage()") and ov.index("turok_fx_wrefl_stage()") < ov.index("turok_fx_rays_draw()"),
   "the mask goes in before the scene copy, the shafts over everything the effects drew")
ok("1.0f / 27.0f, 3.0f / 27.0f, 9.0f / 27.0f" in gl and "0.84f * step" in gl
   and "0.84f / 27.0f, 0.84f * 3.0f / 27.0f, 0.84f * 9.0f / 27.0f" in c3d, "GL and PICA: the same three steps toward the sun")
m = re.search(r"kR\[3\] = \{ ([\d.]+)f, ([\d.]+)f, ([\d.]+)f \}, kG\[4\] = \{ 0\.25f, 0\.25f \* ([\d.]+)f, 0\.25f \* ([\d.]+)f, 0\.0f \}", c3d)
ok(m is not None and all(abs((1 - float(m.group(i))) ** 1.5 - float(m.group(i + 3))) < 0.001 for i in (1, 2)) and float(m.group(3)) == 1.0
   and "pow(clamp(1.0 - r, 0.0, 1.0), 1.5)" in gl, "GL and PICA: the mask's weight is (1 - r)^1.5, gone one screen height from the sun")
ok("GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE" in gl and "GPU_ONE_MINUS_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE" in c3d,
   "GL and PICA: a screen blend, the target's alpha kept")
ex = c3d[c3d.index("void raysExec("):]; ex = ex[:ex.index("\n}\n")]
ok(ex.count("GPU_WRITE_ALPHA") == 2 and "TGFX3DS_DEPTH_SUN_PROBE" in ex, "PICA: the mask writes only alpha, where the sun probe's far test passes")
ok("raysDropShadows();" in ex, "PICA: the native material state is sent again after it")
ok(c3d.index("    drawRays(); ") < c3d.index("    C3D_RenderTargetClear(left, C3D_CLEAR_ALL"), "PICA: the image is made before the eyes")
PROG = r"""
#include <stdio.h>
#include <string.h>
#include "turok_fx.h"
#define TGFX_STAGE_RAYS_MASK 7
#define TGFX_STAGE_RAYS_DRAW 8
TurokFxFrame g_turok_fx; int g_cfg_fx_rays = 1;
static float s_fxr_sun[2], s_fxr_color[3];
static int s_ops[9]; static uint32_t turok_native_stage_op(uint8_t k) { s_ops[k]++; return 1; }
static void turok_fx_view_now(void) {}
#include "%E%/fx.h"
#include "%E%/fx_rays.inc"
static int fail; static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static float settle(float x, float w, float open) {
  int i; TurokFxFrame *f = &g_turok_fx;
  memset(f, 0, sizeof *f); f->proj[0] = 1; f->proj[5] = 1; f->proj[11] = 1; f->sun_on = 1; f->sun_open = open;
  f->sun_dir[0] = x * w; f->sun_dir[2] = w;
  for (i = 0; i < 200; i++) turok_fx_rays_mask();
  return s_fxr_staged ? s_fxr_color[0] : 0; }
int main(void) {
  float a, b;
  ok(settle(0, 1, 0.0f) == 0, "the sun shut in: nothing staged");
  a = settle(0, 1, 1.0f); ok(a > 0.05f && a < 0.12f, "an open sky: a trace");
  b = settle(0, 1, 0.6f); ok(b > 0.74f && b < 0.76f, "a third of the ring covered: full strength");
  a = settle(1.35f, 1, 0.6f); ok(a > 0.49f * b && a < 0.51f * b, "half way out of the fade past the screen's edge: half");
  ok(settle(1.8f, 1, 0.6f) == 0 && settle(0, -1, 0.6f) == 0, "far off the screen, or behind the camera: nothing");
  g_turok_fx.sun_on = 0; settle(0, 1, 0.6f); { int i; g_turok_fx.sun_on = 0; for (i = 0; i < 200; i++) turok_fx_rays_mask(); }
  ok(!s_fxr_staged, "a level without the sun, or a cinema: nothing");
  s_fxr_gain = 0; g_turok_fx.sun_on = 1; turok_fx_rays_mask(); ok(s_fxr_gain < 0.1f && s_fxr_gain > 0.05f, "it comes up over some frames");
  memset(s_ops, 0, sizeof s_ops); turok_fx_rays_mask(); turok_fx_rays_draw(); ok(s_ops[7] == 1 && s_ops[8] == 1, "two ops a frame");
  s_fxr_staged = 0; turok_fx_rays_draw(); ok(s_ops[8] == 1, "no mask, no shafts");
  printf("test_fx_rays(c): %s\n", fail ? "FAIL" : "PASS"); return fail; }
"""
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(PROG.replace("%E%", str(repo / "port/src/effects")))
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), str(c), "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[-2000:]); print("test_fx_rays: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, end=""); fail |= r.returncode
print("test_fx_rays: %s" % ("FAIL" if fail else "PASS")); sys.exit(1 if fail else 0)
