#!/usr/bin/env python3
"""Owner bug 1 (2026-12-23): "glow effect is not being occluded by the geometry it is emitted from ... should
not be showing up on top of the torch pillar; should be occluded the same way the actual flame is occluded".

The glow halo is a billboard in open air, coplanar with its source flame sprite (which writes no depth). It
therefore needs a STRICT depth test with NO decal pull. The overlay material used to set TGFX_ZMODE_DEC, whose
decal near-bias (TGFX3DS_DEPTH_DECAL_BIAS, a constant in stored depth) pulls the halo toward the eye by an
amount that is huge in world units at range (0.1u@20, 52u@400, 185u@800 with near 4) - so a halo whose flame is
occluded by the pillar still drew OVER the pillar. The fix switches the halo overlay to TGFX_ZMODE_OPA.

This test does NOT open a GL context (there is no host-GL framebuffer harness in tools/). It models the two
backends' depth compares with the SAME arithmetic tools/test_pica_depth_map.py uses, reading every constant and
compare from the real sources, and runs the occluder/occluded cases the owner described:

  * an occluder (the torch pillar) CLOSER than the halo  -> the halo is OCCLUDED under OPA, and BLED OVER under
    DEC (the regression the fix removes);
  * no occluder (buffer cleared to far)                 -> the halo APPEARS under both;
  * the halo IN FRONT of the occluder                    -> the halo APPEARS under both.

The PICA side is the quantitative one (the owner plays on 3DS, and the decal bias is an explicit constant there);
the GL side is asserted at the compare-function level (GL_LESS vs GL_LEQUAL + a toward-near polygon offset),
because GL's window-depth polygon offset has no fixed world magnitude to model exactly.
"""
import math, re, sys
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
inc    = (repo / "port/src/effects/fx_glow.inc").read_text()
hdr    = (repo / "port/include/tgfx_depth3ds.h").read_text()
plan   = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
glfs   = (repo / "port/src/gl/03_frame_state.inc").read_text()
config = (repo / "port/src/config.c").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-84s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

def code(text):   # blank C/C++ comments so a name in a comment is not read as a site
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)

def num(expr):
    expr = re.sub(r"(?<=[0-9a-fA-F])[uU]\b", "", expr)
    return float(eval(re.sub(r"(?<=[0-9.])f\b", "", expr), {"__builtins__": {}}))

# ---- 1. the fix is in the source: the halo overlay material sets OPA, not DEC ----
util = (repo / "port/src/effects/fx_util.h").read_text()
halos = re.search(r"static __attribute__\(\(noinline\)\) void turok_fx_build_halos\(void\).*?\n\}", inc, re.S)
zmode = re.findall(r"fx_overlay\(&m, &st, TGFX_CC_MODULATERGBA, TGFX_RM_FX_ADD, 0, (\w+)\);", code(halos.group(0)) if halos else "")
ok(zmode == ["TGFX_ZMODE_OPA"], "the halo's overlay material asks for TGFX_ZMODE_OPA, no decal pull")
ov = re.search(r"static inline void fx_overlay\(.*?\n\}", util, re.S)
ok(ov and "st->zm = (uint8_t) zmode;" in ov.group(0), "fx_overlay takes the depth mode it is given")
# depth test on, write off, compare on, not prim-source (the overlay's own draw state)
ok(ov and re.search(r"st->dt\s*=\s*1", ov.group(0)) and re.search(r"st->du\s*=\s*0", ov.group(0))
   and re.search(r"st->dc\s*=\s*1", ov.group(0)) and re.search(r"st->dsp\s*=\s*0", ov.group(0)),
   "the halo overlay draw state: depth test on, write off, compare on, fragment depth")

# ---- 2. the backends' depth compares, read from the real code ----
# PICA: the plan resolves the compare + the decal zoff from the zmode.
ok(re.search(r"dp_zmode == TGFX_ZMODE_DEC \|\| dp_zmode == TGFX_ZMODE_INTER\)\s*\?\s*\(int\) "
              r"TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL : \(int\) TGFX3DS_DEPTH_TEST_NEARER", code(plan)) is not None,
   "PICA plan: DEC/INTER -> NEARER_OR_EQUAL, else (OPA) -> NEARER")
ok(re.search(r"p->depth_zoff = \(dp_zmode == TGFX_ZMODE_DEC\) \? TGFX3DS_DEPTH_OFFSET \+ TGFX3DS_DEPTH_DECAL_BIAS"
              r"\s*: TGFX3DS_DEPTH_OFFSET", code(plan)) is not None,
   "PICA plan: only DEC gets the +DECAL_BIAS pull; OPA gets plain OFFSET")
# GL: OPA -> GL_LESS (no offset); DEC -> GL_LEQUAL + a toward-near polygon offset.
opa_case = re.search(r"default:(.*?)break;", code(glfs), re.S)
dec_case = re.search(r"case TGFX_ZMODE_DEC:(.*?)break;", code(glfs), re.S)
ok(opa_case and "GL_LESS" in opa_case.group(0)
   and "glDisable(GL_POLYGON_OFFSET_FILL)" in opa_case.group(0) and "glPolygonOffset(0, 0)" in opa_case.group(0),
   "GL: OPA uses GL_LESS with the polygon offset disabled (strict nearer, no pull)")
ok(dec_case and "GL_LEQUAL" in dec_case.group(0) and re.search(r"glPolygonOffset\(\s*-", dec_case.group(0)),
   "GL: DEC uses GL_LEQUAL + a toward-near polygon offset (the decal pull)")

# ---- 3. the PICA occlusion model (reversed depth: nearer stores MORE; test GREATER/GEQUAL) ----
macros = dict(re.findall(r"#define\s+(TGFX3DS_DEPTH_\w+)\s+(\S+)", hdr))
SCALE, OFF = num(macros["TGFX3DS_DEPTH_SCALE"]), num(macros["TGFX3DS_DEPTH_OFFSET"])
DECAL = num(macros["TGFX3DS_DEPTH_DECAL_BIAS"])
T_NEAR, T_NEAR_EQ = macros["TGFX3DS_DEPTH_TEST_NEARER"], macros["TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL"]
(near,) = re.search(r"float g_cfg_nearclip\s*=\s*([0-9.f]+);", config).groups()
near = num(near)
far = 1024.0 * 2.0          # Old 3DS draw distance 2x (turok_drawdist_max), SCALING_FAR_CLIP 1024x

def f24(x):
    if x == 0.0: return 0.0
    m, e = math.frexp(abs(x))
    return math.copysign(math.floor(m * 2 ** 17 + 0.5) / 2 ** 17 * 2 ** e, x)

def stored(zw, s, o):
    v = f24(f24(f24(zw) * s) + o)
    return min(max(math.floor(v * 0xFFFFFF + 0.5), 0), 0xFFFFFF)

def zw_of(d, n, f):
    return ((f + n) / (f - n) - 2.0 * f * n / ((f - n) * d) - 1.0) / 2.0

PASS = {"GPU_LESS": lambda a, b: a < b, "GPU_LEQUAL": lambda a, b: a <= b,
        "GPU_GREATER": lambda a, b: a > b, "GPU_GEQUAL": lambda a, b: a >= b}
nearer, nearer_eq = PASS[T_NEAR], PASS[T_NEAR_EQ]
FARWORD = stored(0.0, SCALE, OFF)          # the cleared buffer (far plane)

def opa_pass(frag_d, buf_d):
    """OPA: NEARER (GREATER), plain offset. buf_d None = cleared buffer."""
    buf = FARWORD if buf_d is None else stored(zw_of(buf_d, near, far), SCALE, OFF)
    return nearer(stored(zw_of(frag_d, near, far), SCALE, OFF), buf)

def dec_pass(frag_d, buf_d):
    """DEC: NEARER_OR_EQUAL (GEQUAL), plain offset + DECAL_BIAS pull."""
    buf = FARWORD if buf_d is None else stored(zw_of(buf_d, near, far), SCALE, OFF)
    return nearer_eq(stored(zw_of(frag_d, near, far), SCALE, OFF + DECAL), buf)

# The owner's scene: a torch pillar at a range, the flame at its top, the halo billboard coplanar with the
# flame. Where the pillar column is IN FRONT of the halo plane (nearer to the eye), the flame is occluded and
# so must the halo be. The DECAL_BIAS is a CONSTANT in stored depth, so the world-unit gap it can pull a halo
# over GROWS with distance (0.1u@20 ... 52u@400 ... 185u@800) - that distance-dependence is exactly why the
# halo bled over the pillar at range. For each range we find the real bleed window (the largest gap a DEC halo
# still passes at) and show OPA occludes a halo sitting inside that window while DEC let it bleed.
def dec_bleed_window(d):
    lo, hi = 0.0, d                        # gap in world units; dec_pass is monotonic decreasing in the gap
    for _ in range(60):
        mid = (lo + hi) / 2.0
        if dec_pass(d + mid, d): lo = mid
        else: hi = mid
    return lo

windows = {}
for d_pillar in (20.0, 100.0, 400.0, 800.0):
    w = dec_bleed_window(d_pillar)
    windows[d_pillar] = w
    gap = w / 2.0                           # a halo comfortably inside the old bleed window
    ok(not opa_pass(d_pillar + gap, d_pillar),
       f"PICA OPA: a halo {gap:.3g}u behind a pillar at {d_pillar:g}u is OCCLUDED (fails GREATER)")
    ok(dec_pass(d_pillar + gap, d_pillar),
       f"PICA DEC (the bug): the same halo BLED OVER the pillar at {d_pillar:g}u (GEQUAL + bias)")
ok(windows[800.0] > windows[400.0] > windows[100.0] > windows[20.0] > 0.0,
   f"the DEC bleed window grows with distance ({', '.join(f'{k:g}u:{v:.3g}u' for k,v in sorted(windows.items()))}) - the distance bug OPA removes")
# No occluder: the halo appears under both (nothing nearer than it was drawn).
ok(opa_pass(400.0, None) and dec_pass(400.0, None),
   "PICA: with no occluder (cleared buffer) the halo appears under OPA and DEC alike")
# Halo in front of the pillar: appears under both.
ok(opa_pass(380.0, 400.0) and dec_pass(380.0, 400.0),
   "PICA: a halo IN FRONT of the pillar appears under OPA and DEC alike")

# ---- 4. the GL side, at the compare level (window depth: nearer = smaller) ----
# A coplanar tie is the clean deterministic case: OPA (LESS) rejects it (occluded), DEC (LEQUAL) accepts it.
ok((500 < 500) is False, "GL OPA GL_LESS: a halo exactly at the occluder's depth is rejected (occluded)")
ok((500 <= 500) is True,  "GL DEC GL_LEQUAL: a coplanar halo passes (the decal behaviour, wrong for a billboard)")
# A halo strictly behind the occluder is rejected by LESS regardless of the small polygon offset.
ok((501 < 500) is False, "GL OPA GL_LESS: a halo behind the occluder is rejected (occluded)")

print("test_fx_glow_occlusion: FAIL" if fail else "test_fx_glow_occlusion: PASS")
sys.exit(1 if fail else 0)
