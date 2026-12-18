#!/usr/bin/env python3
"""The 3DS native depth convention, read from the real sources and run through a model of the PICA's
depth arithmetic: z/w and the mapped depth are f24 (1 sign, 7 exponent, 16 mantissa bits), then the
buffer stores 24 bits (vault: 30-architecture/patterns/mdk-original-paint-order-and-pica-reversed-depth.md,
hardware-confirmed on the MDK port).

Checks that the map, the compare functions, the frame clear, the mid-frame (viewmodel) clear quad and the
viewmodel band agree with each other, and that two surfaces a small distance apart never store the same
depth anywhere out to the farthest draw distance. The old map (`z/w + 1`, near 0, far 1) fails the last
check: adding 1 rounds distant depths onto a 2^-17 grid, which is the 3DS-only z-fighting."""
import math, re, sys
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
apply_ = (repo / "port/src/c3d/06_material_apply.inc").read_text()
frame = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
config = (repo / "port/src/config.c").read_text()
fail = []


def num(expr):   # a C float expression of literals, e.g. "1.0f - 0.0015f"
    return float(eval(re.sub(r"(?<=[0-9.])f\b", "", expr), {"__builtins__": {}}))


def grab(pattern, text, what):
    m = re.search(pattern, text, re.S)
    if not m:
        print(f"cannot find {what} in the source")
        sys.exit(2)
    return m.groups()


(scale,) = grab(r"C3D_DepthMap\(true, ([-0-9.f ]+), p->depth_zoff\)", apply_, "the native depth map")
scale = num(scale)
dec, opa = grab(r"p->depth_zoff = \(dp_zmode == TGFX_ZMODE_DEC\) \? ([^:]+) : ([^;]+);", plan, "depth_zoff")
dec, opa = num(dec), num(opa)
f_dec, f_opa = grab(r"p->depth_func = !dp_cmp \? \(int\) GPU_ALWAYS.*?\? \(int\) (GPU_\w+) : \(int\) (GPU_\w+);",
                    plan, "depth_func")
clears = re.findall(r"(?m)^\s+C3D_RenderTargetClear\((?:left|right|bottom), C3D_CLEAR_ALL, [^,]+, ([^)]+)\);", frame)
quad_off, = grab(r"C3D_DepthMap\(true, 0\.0f, ([-0-9.f]+)\);[^\n]*\n\s*C3D_DepthTest\(true, GPU_ALWAYS, GPU_WRITE_DEPTH\)",
                 frame, "the mid-frame depth clear quad")
vm_s, vm_o, vm_f = grab(r"if \(afterClear && !\(nd->flags & NATF_2D\)\) \{.*?C3D_DepthMap\(true, ([-0-9.f]+), ([-0-9.f]+)\);"
                        r"\s*C3D_DepthTest\(true, (GPU_\w+), GPU_WRITE_ALL\)", frame, "the viewmodel band")
(near,) = grab(r"float g_cfg_nearclip\s*= ([0-9.f]+);", config, "the near clip default")
(ddmax,) = grab(r"return s_new3ds \? ([0-9.f]+) : [0-9.f]+;", config, "the New 3DS draw-distance ceiling")
near, ddmax = num(near), num(ddmax)
far = 1024.0 * ddmax                            # SCALING_FAR_CLIP (scaling.h) at the slider's ceiling
print(f"map: stored = z/w * {scale:g} + ({opa:g} | decal {dec:g}), compare {f_opa} (decal {f_dec}); "
      f"clear {clears}; near {near:g}, far {far:g}")


def f24(x):
    if x == 0.0:
        return 0.0
    m, e = math.frexp(abs(x))                   # m in [0.5, 1): 1 hidden + 16 stored mantissa bits
    return math.copysign(math.floor(m * 2 ** 17 + 0.5) / 2 ** 17 * 2 ** e, x)


def stored(zw, s, o):                           # the PICA's z/w (f24) -> map (f24) -> 24-bit buffer
    v = f24(f24(f24(zw) * s) + o)
    return min(max(math.floor(v * 0xFFFFFF + 0.5), 0), 0xFFFFFF)


def zw_of(d, n=near, f=far):                    # the native MVP's folded PICA z/w: ((z/w)_gl - 1) / 2
    zgl = (f + n) / (f - n) - 2.0 * f * n / ((f - n) * d)
    return (zgl - 1.0) / 2.0


PASS = {"GPU_LESS": lambda a, b: a < b, "GPU_LEQUAL": lambda a, b: a <= b,
        "GPU_GREATER": lambda a, b: a > b, "GPU_GEQUAL": lambda a, b: a >= b}
for fn in (f_opa, f_dec, vm_f):
    if fn not in PASS:
        print(f"unexpected compare function {fn}")
        sys.exit(2)
nearer_wins = PASS[f_opa]

# 1. The frame clears and the mid-frame quad store the far plane's value, and everything in front of it passes.
farval = stored(0.0, scale, opa)
if len(clears) != 3:
    fail.append(f"expected the left, right and bottom target clears, found {clears}")
for c in clears:
    if (int(num(c)) & 0xFFFFFF) != farval:
        fail.append(f"frame clear {c} is not the far plane's stored depth {farval:#08x}")
if stored(0.0, 0.0, num(quad_off)) != farval:
    fail.append(f"the mid-frame clear quad stores {stored(0.0, 0.0, num(quad_off)):#08x}, not far {farval:#08x}")
for d in (near * 1.01, 10.0, 100.0, 1000.0, far * 0.99):
    if not nearer_wins(stored(zw_of(d), scale, opa), farval):
        fail.append(f"an opaque fragment at {d:g} units fails against the cleared buffer")

# 2. Nearer passes over farther; the decal bias pulls a coplanar decal in front of its surface.
for d in (near * 1.5, 20.0, 200.0, 2000.0):
    a, b = stored(zw_of(d), scale, opa), stored(zw_of(d * 1.05), scale, opa)
    if not nearer_wins(a, b) or nearer_wins(b, a):
        fail.append(f"ordering at {d:g} units: nearer {a:#08x} vs farther {b:#08x} under {f_opa}")
    if not PASS[f_dec](stored(zw_of(d), scale, dec), stored(zw_of(d), scale, opa)) \
            or stored(zw_of(d), scale, dec) == stored(zw_of(d), scale, opa):
        fail.append(f"the decal bias does not pull a coplanar decal in front at {d:g} units")

# 3. The viewmodel band (drawn after the mid-frame clear) passes against that clear and keeps its own order.
vs, vo = num(vm_s), num(vm_o)
quadval = stored(0.0, 0.0, num(quad_off))
steps = set()
for i in range(400):
    d = near * (1.0 + i * 0.05)                 # the viewmodel's range: near .. ~84 units
    v = stored(zw_of(d), vs, vo)
    steps.add(v)
    if not PASS[vm_f](v, quadval):
        fail.append(f"the viewmodel at {d:g} units fails against the mid-frame clear")
        break
if len(steps) < 380:
    fail.append(f"the viewmodel band resolves only {len(steps)} of 400 distinct depths near the camera")

# 4. Precision: two surfaces max(0.25, d/1000) apart must never store the same depth, near .. far.
ties, n = 0, 0
d = near * 2.0
while d < far * 0.95:
    sep = max(0.25, d / 1000.0)
    n += 1
    if stored(zw_of(d), scale, opa) == stored(zw_of(d + sep), scale, opa):
        ties += 1
    d *= 1.002
print(f"surfaces max(0.25, d/1000) apart: {ties}/{n} distances tie between {near * 2:g} and {far * 0.95:g} units")
if ties:
    fail.append(f"{ties}/{n} distances tie (the f24 depth grid is coarser than the separation)")

for f in fail:
    print("FAIL", f)
print("test_pica_depth_map: " + ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
