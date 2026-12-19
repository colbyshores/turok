#!/usr/bin/env python3
"""Graphics effects, water seam on the PICA: the REAL c3d_fx_plan_water / c3d_fx_nsrc from
port/src/c3d/05_combiner_plan.inc, compiled on the host against libctru's GPU enums.

The class it guards: "a water draw moves its shade off the vertex colour". The vertex program writes the
reflection weight into the shade RGB, so EVERY combiner stage that reads the shade RGB must read the
per-draw constant instead, the shade ALPHA (the fog factor) must be left alone, and a plan where that is
not exactly possible must stay untouched (no reflection) rather than render the weight as lighting.
Cases: the measured warp-1105 water plan (2-cycle PSEUDO x LIGHTED2), a plan that never reads the shade,
the shade read through a single channel, a stage whose constant is already taken, the shade alpha read as
a colour, and a plan with no room for two more stages."""
import re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
src = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
enums = Path("/opt/devkitpro/libctru/include/3ds/gpu/enums.h")
if not enums.exists():
    print("test_fx_water_plan: FAIL (no libctru enums at %s)" % enums); sys.exit(1)

def cut(start, end_marker):
    a = src.index(start)
    return src[a:src.index(end_marker, a)]

classes = cut("enum { C3D_S_UNSUP", ";") + ";\n"
stage_t = cut("typedef struct {\n    int rgb_func, a_func;", "} C3dTevStage;") + "} C3dTevStage;\n"
plan_t = cut("typedef struct {\n    int          nstages", "} C3dMatPlan;") + "} C3dMatPlan;\n"
fns = cut("static int c3d_fx_nsrc(int func)", "/* Full plan for a material.")

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#define BIT(n) (1u << (n))
#include "%ENUMS%"
%CLASSES%
%STAGE%
%PLAN%
%FNS%
static int fail;
static void ok(int c, const char *what) { printf("%-64s %s\n", what, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static void st(C3dTevStage *s, int f, int s0, int s1, int s2, int af, int a0) {
  memset(s, 0, sizeof *s); s->rgb_func = f; s->rgb_src[0] = s0; s->rgb_src[1] = s1; s->rgb_src[2] = s2;
  s->a_func = af; s->a_src[0] = a0; s->a_src[1] = GPU_PRIMARY_COLOR; s->a_src[2] = GPU_PRIMARY_COLOR;
  s->rgb_const = C3D_S_UNSUP; s->a_const = C3D_S_UNSUP; }
static void water_1105(C3dMatPlan *p) {   /* the plan logged at warp 1105 (rm 1, cc 4, 2-cycle) */
  memset(p, 0, sizeof *p); p->nstages = 3;
  st(&p->st[0], GPU_REPLACE, GPU_CONSTANT, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_MODULATE, GPU_TEXTURE0);
  p->st[0].a_src[1] = GPU_CONSTANT; p->st[0].rgb_const = C3D_S_CENV; p->st[0].a_const = C3D_S_CPRIM;
  st(&p->st[1], GPU_INTERPOLATE, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE0, GPU_REPLACE, GPU_PREVIOUS);
  p->st[1].rgb_const = C3D_S_CPRIM;
  st(&p->st[2], GPU_MODULATE, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_REPLACE, GPU_PREVIOUS);
  p->st[2].a_const = C3D_S_CZERO;   /* recorded by the classifier, never read (alpha REPLACE(PREVIOUS)) */
}
int main(void) {
  C3dMatPlan p, q;
  water_1105(&p); c3d_fx_plan_water(&p);
  ok(p.water == 1 && p.nstages == 4, "1105 water plan takes the reflection stage");
  ok(p.st[2].rgb_src[1] == GPU_CONSTANT && p.st[2].rgb_const == C3D_S_WLIT, "the shade stage reads the WLIT constant");
  ok(p.st[0].rgb_src[0] == GPU_CONSTANT && p.st[0].rgb_const == C3D_S_CENV && p.st[1].rgb_const == C3D_S_CPRIM,
     "stages that never read the shade are unchanged");
  ok(p.st[3].rgb_func == GPU_MULTIPLY_ADD && p.st[3].rgb_src[0] == GPU_TEXTURE1 && p.st[3].rgb_src[1] == GPU_PRIMARY_COLOR
     && p.st[3].rgb_src[2] == GPU_PREVIOUS && p.st[3].a_func == GPU_REPLACE && p.st[3].a_src[0] == GPU_PREVIOUS,
     "added stage = TEX1 * PRIMARY + PREVIOUS, alpha passes");
  /* a 1-cycle plan that never reads the shade: only the reflection stage is added */
  memset(&p, 0, sizeof p); p.nstages = 1; st(&p.st[0], GPU_MODULATE, GPU_TEXTURE0, GPU_CONSTANT, GPU_PRIMARY_COLOR, GPU_REPLACE, GPU_TEXTURE0);
  p.st[0].rgb_const = C3D_S_CPRIM; q = p; c3d_fx_plan_water(&p);
  ok(p.water == 1 && p.nstages == 2 && !memcmp(&p.st[0], &q.st[0], sizeof q.st[0]), "a shade-free plan keeps its stages");
  /* the shade through a single channel: cannot be a constant colour -> untouched */
  water_1105(&p); p.st[2].rgb_op[1] = GPU_TEVOP_RGB_SRC_R; q = p; c3d_fx_plan_water(&p);
  ok(p.water == 0 && !memcmp(&p, &q, sizeof p), "single-channel shade read: plan untouched");
  /* the shade stage's constant already read by its alpha pipe -> untouched */
  water_1105(&p); p.st[2].a_func = GPU_MODULATE; p.st[2].a_src[1] = GPU_CONSTANT; q = p; c3d_fx_plan_water(&p);
  ok(p.water == 0 && !memcmp(&p, &q, sizeof p), "shade stage with its constant taken: plan untouched");
  /* the shade ALPHA read as a colour (the fog factor) is not the weight's channel: left as is */
  water_1105(&p); p.st[1].rgb_src[2] = GPU_PRIMARY_COLOR; p.st[1].rgb_op[2] = GPU_TEVOP_RGB_SRC_ALPHA; c3d_fx_plan_water(&p);
  ok(p.water == 1 && p.st[1].rgb_src[2] == GPU_PRIMARY_COLOR, "shade alpha as a colour: kept on PRIMARY");
  /* no room for the reflection and the fog stage */
  water_1105(&p); p.nstages = 5; q = p; c3d_fx_plan_water(&p);
  ok(p.water == 0 && !memcmp(&p, &q, sizeof p), "five stages: plan untouched");
  puts(fail ? "test_fx_water_plan: FAIL" : "test_fx_water_plan: PASS");
  return fail;
}
'''
prog = (prog.replace("%ENUMS%", str(enums)).replace("%CLASSES%", classes).replace("%STAGE%", stage_t)
        .replace("%PLAN%", plan_t).replace("%FNS%", fns))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", d + "/t.c", "-o", d + "/t"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:3000]); print("test_fx_water_plan: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    sys.exit(r.returncode)
