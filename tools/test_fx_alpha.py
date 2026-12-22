#!/usr/bin/env python3
"""Additive FX modes keep the framebuffer alpha (the abc858f8 fix, static contract on both backends).

Classes guarded:
  * GL   - TGFX_RM_FX_ADD / FX_ADD_NODEPTH set the alpha pipe with glBlendFuncSeparate(..., ZERO, ONE);
           a bare glBlendFunc(GL_SRC_ALPHA, GL_ONE) in those cases is the lifted-alpha bug (SRC_ALPHA runs
           on the alpha pipe too and raises framebuffer alpha wherever it was under 1 - fog/compositor
           corruption; found by the god-rays capture check over the foggy temple sky).
  * PICA - the same modes set C3dMatPlan.blend_keep_a, and the applier realises it as GPU_ZERO/GPU_ONE
           on the alpha pipe (the FX_BLEND precedent). A plan that blends without keep_a re-derives alpha
           from the blend factors - the same bug class."""
import re, sys
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
gl = (repo / "port/src/gl/05_material.inc").read_text()
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
apply_ = (repo / "port/src/c3d/06_material_apply.inc").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-78s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

def gl_case(mode):
    m = re.search(r"case TGFX_RM_%s:\s*(?:/\*.*?\*/\s*)?((?:[^;]*;\s*){2,6}?break;)" % mode, gl, re.S)
    return m.group(1) if m else ""

for mode in ("FX_ADD", "FX_ADD_NODEPTH"):
    body = gl_case(mode)
    ok(body != "", "GL case %s exists" % mode)
    ok("glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE)" in body,
       "GL %s: RGB additive, alpha pipe ZERO,ONE (keeps framebuffer alpha)" % mode)
    ok(not re.search(r"glBlendFunc\(GL_SRC_ALPHA,\s*GL_ONE\)", body),
       "GL %s: no bare glBlendFunc(SRC_ALPHA, ONE) (the lifted-alpha bug)" % mode)

body = gl_case("FX_BLEND")
ok("glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE)" in body,
   "GL FX_BLEND still keeps alpha (the precedent the additive modes now follow)")

# PICA: both additive modes set blend_keep_a in the plan builder
m = re.search(r"case TGFX_RM_FX_ADD:\s*case TGFX_RM_FX_ADD_NODEPTH:.*?break;", plan, re.S)
ok(m is not None and "p->blend = 1" in m.group(0) and "p->blend_keep_a = 1" in m.group(0),
   "PICA plan: FX_ADD and FX_ADD_NODEPTH set blend_keep_a = 1")
m = re.search(r"case TGFX_RM_PASS_XLU_SURF:.*?break;", plan, re.S)
ok(m is not None and "blend_keep_a" not in m.group(0),
   "PICA plan: ordinary translucent surfaces still own alpha (keep_a is FX-modes-only)")

# PICA: the applier realises blend_keep_a as ZERO,ONE on the alpha pipe
ok(re.search(r"blend_keep_a \? GPU_ZERO :", apply_) and re.search(r"blend_keep_a \? GPU_ONE :", apply_),
   "PICA applier: blend_keep_a maps to alpha src ZERO, alpha dst ONE (dst kept)")
ok("s_st.bka != p->blend_keep_a" in apply_,
   "PICA applier: blend_keep_a is in the blend-state cache (a plan switch re-applies it)")

print("test_fx_alpha: " + ("PASS" if not fail else "FAIL"))
sys.exit(fail)
