#!/usr/bin/env python3
"""The 3DS native depth convention (port/include/tgfx_depth3ds.h), read from the real sources and run
through a model of the PICA's depth arithmetic: z/w and the mapped depth are f24 (1 sign, 7 exponent,
16 mantissa bits), then the buffer stores 24 bits (vault: 30-architecture/patterns/
mdk-original-paint-order-and-pica-reversed-depth.md, hardware-confirmed on the MDK port).

Guards the class "a depth value or bias expressed in a convention whose precision on the target is worse
than the content needs at the distances drawn":
  1. every C3D_DepthMap / C3D_DepthTest / depth clear in the 3DS renderer is spelled with the header's
     names (one convention, no scattered literals);
  2. the map, the compares, the clears, the mid-frame clear quad, the decal bias and the viewmodel band
     agree with each other;
  3. at every draw distance (1x .. the New 3DS ceiling, near = the cfg default) two surfaces
     max(0.25, d/1000) apart never store the same depth, a coplanar decal always stores in front of its
     surface, and the viewmodel band resolves the weapon to well under a unit.
The old map (`z/w + 1`, near 0, far 1) fails check 3: adding 1 rounds distant depths onto a 2^-17 grid."""
import math, re, sys
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
hdr = (repo / "port/include/tgfx_depth3ds.h").read_text()
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
apply_ = (repo / "port/src/c3d/06_material_apply.inc").read_text()
frame = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
config = (repo / "port/src/config.c").read_text()
fail = []


def code(text):   # the text with C/C++ comments blanked, so a quoted call in a comment is not a site
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def num(expr):    # a C float/int expression of literals, e.g. "(-1.0f)" or "0.0f + 0.0015f"
    expr = re.sub(r"(?<=[0-9a-fA-F])[uU]\b", "", expr)
    return float(eval(re.sub(r"(?<=[0-9.])f\b", "", expr), {"__builtins__": {}}))


macros = dict(re.findall(r"#define\s+(TGFX3DS_DEPTH_\w+)\s+(\S+)", hdr))


def val(name):
    if name not in macros:
        print(f"tgfx_depth3ds.h does not define {name}")
        sys.exit(2)
    return macros[name]


SCALE, OFF, FAR = num(val("TGFX3DS_DEPTH_SCALE")), num(val("TGFX3DS_DEPTH_OFFSET")), num(val("TGFX3DS_DEPTH_FAR"))
CLEAR, DECAL = int(num(val("TGFX3DS_DEPTH_CLEAR_WORD"))), num(val("TGFX3DS_DEPTH_DECAL_BIAS"))
VMS, VMO = num(val("TGFX3DS_DEPTH_VIEWMODEL_SCALE")), num(val("TGFX3DS_DEPTH_VIEWMODEL_OFFSET"))
T_NEAR, T_NEAR_EQ = val("TGFX3DS_DEPTH_TEST_NEARER"), val("TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL")

# 1. The sites: every depth call uses the header's names.
sites = []
for path, text in (("05_combiner_plan.inc", plan), ("06_material_apply.inc", apply_), ("gfx_citro3d.cpp", frame)):
    for m in re.finditer(r"C3D_DepthMap\(([^;]*)\);", code(text)):
        sites.append((path, "map", m.group(1)))
    for m in re.finditer(r"C3D_RenderTargetClear\(([^;]*)\);", code(text)):
        sites.append((path, "clear", m.group(1)))
for path, kind, args in sites:
    a = [x.strip() for x in args.split(",")]
    if kind == "map" and not (a[2].startswith("TGFX3DS_DEPTH_") or a[2] == "zoff"):
        fail.append(f"{path}: C3D_DepthMap({args}) has a literal offset; name it in tgfx_depth3ds.h")
    if kind == "map" and not (a[1].startswith("TGFX3DS_DEPTH_") or a[1] == "0.0f"):
        fail.append(f"{path}: C3D_DepthMap({args}) has a literal scale; name it in tgfx_depth3ds.h")
    if kind == "clear" and "C3D_CLEAR_COLOR" in a:
        continue                      # a target without depth (the shaped shadows' outlines)
    if kind == "clear" and a[-1] != "TGFX3DS_DEPTH_CLEAR_WORD":
        fail.append(f"{path}: C3D_RenderTargetClear({args}) does not clear to TGFX3DS_DEPTH_CLEAR_WORD")
if sum(1 for s in sites if s[1] == "clear" and "C3D_CLEAR_COLOR" not in s[2]) != 4:
    fail.append(f"expected the mirror image, left, right and bottom target clears, found {[s for s in sites if s[1] == 'clear']}")
need = {
    "the native map": (apply_, r"C3D_DepthMap\(true, TGFX3DS_DEPTH_SCALE, zoff\);"),
    "the compares": (plan, r"\? \(int\) TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL : \(int\) TGFX3DS_DEPTH_TEST_NEARER;"),
    "the decal offset": (plan, r"p->depth_zoff = \(dp_zmode == TGFX_ZMODE_DEC\) \? TGFX3DS_DEPTH_OFFSET \+ "
                               r"TGFX3DS_DEPTH_DECAL_BIAS\s*: TGFX3DS_DEPTH_OFFSET;"),
    "the clear quad": (frame, r"C3D_DepthMap\(true, 0\.0f, TGFX3DS_DEPTH_FAR\);\s*C3D_DepthTest\(true, GPU_ALWAYS, GPU_WRITE_DEPTH\)"),
    "the viewmodel band": (frame, r"C3D_DepthMap\(true, TGFX3DS_DEPTH_VIEWMODEL_SCALE, TGFX3DS_DEPTH_VIEWMODEL_OFFSET\);"
                                  r"\s*C3D_DepthTest\(true, TGFX3DS_DEPTH_TEST_NEARER, GPU_WRITE_ALL\)"),
}
for what, (text, pat) in need.items():
    if not re.search(pat, code(text)):
        fail.append(f"{what} is not spelled with tgfx_depth3ds.h's names")
for path, text in (("05_combiner_plan.inc", plan), ("06_material_apply.inc", apply_), ("gfx_citro3d.cpp", frame)):
    if re.search(r"GPU_(LESS|LEQUAL)\b", code(text)):
        fail.append(f"{path} compares with GPU_LESS/GPU_LEQUAL, the unreversed convention")

(near,) = re.search(r"float g_cfg_nearclip\s*= ([0-9.f]+);", config).groups()
(ddmax,) = re.search(r"return cfg_is_new3ds\(\) \? ([0-9.f]+) : [0-9.f]+;", config).groups()
near, ddmax = num(near), num(ddmax)
print(f"map: stored = z/w * {SCALE:g} + {OFF:g} (decal +{DECAL:g}), compare {T_NEAR} / {T_NEAR_EQ}, clear {CLEAR:#x}; "
      f"viewmodel z/w * {VMS:g} + {VMO:g}; near {near:g}, draw distance up to {ddmax:g}x; {len(sites)} sites named")


def f24(x):
    if x == 0.0:
        return 0.0
    m, e = math.frexp(abs(x))                   # m in [0.5, 1): 1 hidden + 16 stored mantissa bits
    return math.copysign(math.floor(m * 2 ** 17 + 0.5) / 2 ** 17 * 2 ** e, x)


def stored(zw, s, o):                           # the PICA's z/w (f24) -> map (f24) -> 24-bit buffer
    v = f24(f24(f24(zw) * s) + o)
    return min(max(math.floor(v * 0xFFFFFF + 0.5), 0), 0xFFFFFF)


def zw_of(d, n, f):                             # the native MVP's folded PICA z/w: ((z/w)_gl - 1) / 2
    return ((f + n) / (f - n) - 2.0 * f * n / ((f - n) * d) - 1.0) / 2.0


PASS = {"GPU_LESS": lambda a, b: a < b, "GPU_LEQUAL": lambda a, b: a <= b,
        "GPU_GREATER": lambda a, b: a > b, "GPU_GEQUAL": lambda a, b: a >= b}
if T_NEAR not in PASS or T_NEAR_EQ not in PASS:
    print("unexpected compare names")
    sys.exit(2)
nearer, nearer_eq = PASS[T_NEAR], PASS[T_NEAR_EQ]

# 2. Coherence, at the deepest draw distance.
far = 1024.0 * ddmax                            # SCALING_FAR_CLIP (scaling.h) at the slider's ceiling
farval = stored(0.0, SCALE, OFF)
if (CLEAR & 0xFFFFFF) != farval or stored(0.0, 0.0, FAR) != farval:
    fail.append(f"the clear ({CLEAR:#x}) / clear quad ({stored(0.0, 0.0, FAR):#08x}) is not the far plane's {farval:#08x}")
for d in (near * 1.01, 10.0, 100.0, 1000.0, far * 0.99):
    if not nearer(stored(zw_of(d, near, far), SCALE, OFF), farval):
        fail.append(f"an opaque fragment at {d:g} units fails against the cleared buffer")
if not nearer(stored(zw_of(near * 1.5, near, far), SCALE, OFF), stored(zw_of(near * 3, near, far), SCALE, OFF)):
    fail.append(f"{T_NEAR} does not keep the nearer of two fragments under this map")

# 3. Precision at every draw-distance step (the slider moves in 0.5 steps from 1x).
for k in range(2, int(ddmax * 2) + 1):
    f = 1024.0 * k / 2.0
    ties = decal_ties = n = 0
    d = near * 2.0
    while d < f * 0.95:
        z1 = zw_of(d, near, f)
        n += 1
        if stored(z1, SCALE, OFF) == stored(zw_of(d + max(0.25, d / 1000.0), near, f), SCALE, OFF):
            ties += 1
        dec, srf = stored(z1, SCALE, OFF + DECAL), stored(z1, SCALE, OFF)
        if dec == srf or not nearer_eq(dec, srf):
            decal_ties += 1
        d *= 1.002
    print(f"  {k / 2:g}x (far {f:g}): {ties}/{n} distances tie for surfaces max(0.25, d/1000) apart; "
          f"decal not in front at {decal_ties}")
    if ties or decal_ties:
        fail.append(f"{k / 2:g}x: {ties} separation ties, {decal_ties} decal ties (the depth grid is too coarse)")

# 3a. The decal's pull (c3d_depth_offset): in front of its surface, never by more than DECAL_PULL units.
PULL, most, lost = num(val("TGFX3DS_DEPTH_DECAL_PULL")), 0.0, 0
d = near * 2.0
while d < far * 0.95:
    o = min(DECAL, PULL * near / (d * d))
    lost += not nearer(stored(zw_of(d, near, far) * (1.0 - 1.1e-4), SCALE, OFF + o), stored(zw_of(d, near, far), SCALE, OFF))
    p = d * o / (near / d) if near / d > o else 0.0        # units: stored = near / d
    most = max(most, p)
    d *= 1.01
print(f"  decals: pulled at most {most:.1f} units towards the eye, behind their surface at {lost} distances")
if lost or most > PULL * 1.05 or not re.search(r"TURFX_LT\(most, TGFX3DS_DEPTH_DECAL_BIAS\) \? most : TGFX3DS_DEPTH_DECAL_BIAS", code(apply_)):
    fail.append("a decal's pull is not capped, or loses it to its surface")

# 3b. The viewmodel band: above the clear quad's value, ordered, resolving the weapon near the eye.
quadval = stored(0.0, 0.0, FAR)
first = 0.0
for i in range(1, 200):
    d = near + i * 0.1                          # the weapon's range: near .. ~24 units
    a, b = stored(zw_of(d, near, far), VMS, VMO), stored(zw_of(d + 0.01, near, far), VMS, VMO)
    if not nearer(a, quadval):
        fail.append(f"the viewmodel at {d:g} units fails against the mid-frame clear")
        break
    if not nearer_eq(a, b):
        fail.append(f"the viewmodel band orders {d:g} behind {d + 0.01:g}")
        break
    if a == b and not first:
        first = d
print(f"  viewmodel band: two weapon surfaces 0.01 units apart first tie at {first:g} units (0 = never within 24)")
if first and first < 20.0:
    fail.append(f"the viewmodel band cannot separate 0.01 units at {first:g} units from the eye")

for f in fail:
    print("FAIL", f)
print("test_pica_depth_map: " + ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
