#!/usr/bin/env python3
"""test_grass_ramp_clamp.py -- the grass ramp / mask uv arrive at the sampler inside [0, 1],
and the baked mask's s lane is the s coordinate.

WHY (the 2026-12-20/21 grass diagnostics, Old 3DS hardware).

1. THE CLAMP. The no-water instance sentinel in port/src/common/09_fxgrass.inc (wy = -1e6 when the
   ground pack's flag says "no water plane", bit 4) makes fx[4][3] = height - wy = +1e6, so the
   vertex program's ramp s = fxg.y + fxg.x * dp4(fx[4], inpos) lands at ~28,571 -- far outside the
   64x64 ramp. GL and Mandarine clamp the out-of-range float coordinate to the edge texel (s = 1,
   the land column, alpha >= 92) and the blades draw; the real PICA sampler returns 0 for an
   out-of-range float coordinate instead, the ramp alpha reads 0, and the alpha test drops every
   blade (the device's 0-pixel TDGRASS arm; RAMPONLY / ALPHAMUL / WHITENOISE all 0 px while ALL255
   at the real UV drew 13,026 px). The fix clamps the ramp uv and the mask uv to [0, 1] in the
   grass block before they are packed into outtc1 -- max/min against zerovec / onevec -- which is
   exactly the CLAMP_TO_EDGE semantics GL applied. In-range values pass through untouched.

2. THE MASK s LANE. picasso encodes a 2-char `.zw` source swizzle LEFT-aligned ([z,w,w,w]) when
   src2 is the destination register itself, so the committed `add r15.zw, fx[7].xxyz, r15.zw`
   delivered mask s = bias_u + k*t (the t coordinate!) on hardware -- latently wrong, invisible
   only because the ramp bug kept every blade dark. The line now spells the swizzle `.xxzw`
   (explicit right-aligned, encodes [.,.,z,w]). The hardware reads lanes 2,3 for a .zw write --
   proven by the heat path's `mov r10.zw, r0.ww` (right-aligned bytes, device-verified).

CHECKS, all on the assembled program (picasso -> .shbin -> the host interpreter in
pica_vsh_equiv.py; the bytes the GPU runs, not the text):

  * THE SENTINEL: the no-water draw (fx[4][3] = +1e6) delivers ramp s == 1.0 exactly -- the land
    column GL's sampler clamped to. RED on the pre-fix program (ramp s ~28,573 reaches the output).
  * THE MASK INSTANCE: a controlled instance delivers mask uv == (clamp(bias_u + k*s),
    1 - clamp(bias_v + k*t)) exactly -- RED on the pre-fix program (z = bias_u + k*t).
  * THE RANGE PROPERTY: on the grass path no finite outtc1 lane is outside [0, 1].
  * THE CLASSIFICATION (needs the pre-fix shbin): over the full equivalence domain every old-vs-new
    output difference is (a) an outtc1 lane where new == clamp(old, 0, 1), or (b) the mask s lane
    (outtc1.z) -- the documented lane correction. No other register or lane may differ, and no
    IN-RANGE outtc1 value other than the mask s lane may change. That is the proof the clamp
    changed nothing in range; the equivalence sweep itself reports DIFFERENT at the first
    out-of-range sample (the intended behavioural change), so equivalence alone cannot carry it.

usage: test_grass_ramp_clamp.py [PREFIX.shbin]   # the pre-fix program (e.g. master's shbin)
env:   PICASSO (default /opt/devkitpro/tools/bin/picasso)
exit:  0 PASS, 1 FAIL, 2 usage / parse error
"""
import math
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(repo / "tools"))

fails = []


def ok(cond, what):
    print("  %s %s" % ("ok  " if cond else "FAIL", what))
    if not cond:
        fails.append(what)


def clamp01(v):
    return min(1.0, max(0.0, float(v)))


def main(argv):
    import numpy as np
    import pica_vsh_equiv as P
    F = np.float32
    picasso = os.environ.get("PICASSO") or shutil.which("picasso") or "/opt/devkitpro/tools/bin/picasso"

    with tempfile.TemporaryDirectory() as d:
        sb = os.path.join(d, "new.shbin")
        subprocess.run([picasso, "-o", sb, str(repo / "port/fast3d/shaders/tgfx_native.v.pica")],
                       check=True, capture_output=True)
        sh = P.Shader(sb)
        old = None
        if len(argv) > 1:
            print("usage: test_grass_ramp_clamp.py [PREFIX.shbin]")
            return 2
        if len(argv) == 1:
            old = P.Shader(argv[0])      # a pre-assembled .shbin (picasso output), not a source

    tc1reg = [o for o in sh.outs if o[0] == 5][0][1]      # texcoord1 (texcoord2 shares it: .xy ramp, .zw mask)
    mapped = [(reg, mask) for _, reg, mask in sh.outs]

    # ---- a controlled instance: rotated/scaled/translated ground, known eye, known mask params ----
    c_, s_, sc, TILE, RANGE = math.cos(0.7), math.sin(0.7), 0.35, 20.0, 480.0
    M = np.array([[c_ * sc, 0, s_ * sc, 1234.5], [0, sc, 0, 40.0], [-s_ * sc, 0, c_ * sc, -2210.25]], F)
    K, BU, BV = 0.05, 0.1, 0.2
    fx = np.zeros((9, 4), F)
    fx[2] = M[0] / TILE
    fx[3] = M[2] / TILE
    fx[4] = M[1]
    fx[0] = [0, 1 / sc, 0, 1]
    fx[1] = [0.3, 0, 0.2, 0]
    fx[5] = [1300.0 / TILE, -2150.0 / TILE, 95.0, -0.3]
    fx[6] = [4.0, 0.64 - 1.0, 0.6, 0.58]
    fx[7] = [K, BU, BV, 1.0 / RANGE]
    fvals = dict(mvp=list(np.eye(4, dtype=F)), fx=list(fx), uvx=[[1, 1, 0, 0]] * 4,
                 eye=[[0] * 4], fogv=[[0] * 4])
    bvals = dict(water_en=1, grass_en=1, fog_en=1, eye3d=1)
    at = np.zeros((16, 4), F)
    at[:, 3] = 1
    at[2] = [200, 180, 160, 255]

    # the sentinel draw: the no-water instance (wy = -1e6 -> fx[4][3] = +1e6)
    fx_s = fx.copy()
    fx_s[4][3] += 1.0e6
    fvals_s = dict(fvals, fx=list(fx_s))
    raw_s = float(F(0.8) + F(0.028571429) * fx_s[4][3])
    ok(raw_s > 1.0e4, "the sentinel really is out of range before the clamp (ramp s ~%.0f)" % raw_s)
    o = sh.run(at, fvals_s, bvals)
    ok(float(o[tc1reg][0]) == 1.0,
       "sentinel draw: ramp s arrives as exactly 1.0 (the land column GL's sampler clamped to), got %r"
       % float(o[tc1reg][0]))
    lanes = [float(o[tc1reg][i]) for i in range(4)]
    ok(all(0.0 <= v <= 1.0 for v in lanes), "sentinel draw: every outtc1 lane in [0,1] %s" % lanes)

    # the mask instance: an in-range vertex on a plain translated ground, mask uv exactly intended
    Mm = np.array([[1, 0, 0, 10.0], [0, 1, 0, 5.0], [0, 0, 1, -20.0]], F)
    fxm = np.zeros((9, 4), F)
    fxm[2] = Mm[0] / TILE
    fxm[3] = Mm[2] / TILE
    fxm[4] = Mm[1]
    fxm[4][3] -= 10.0                       # water at y = 10: the vertex (y 12) is 2 above it
    fxm[0] = [0, 1, 0, 1]
    fxm[1] = [0.3, 0, 0.2, 0]
    fxm[5] = [0.0, 0.0, 10.0, -0.3]         # the eye in the noise frame
    fxm[6] = fx[6]
    fxm[7] = [K, BU, BV, 1.0 / RANGE]
    p = np.array([-40.0, 12.0, 20.0, 1.0], F)
    at2 = at.copy()
    at2[0] = p
    fvalsm = dict(fvals, fx=list(fxm))
    o = sh.run(at2, fvalsm, bvals)
    gs, gt = float(fxm[2] @ p), float(fxm[3] @ p)
    want_z, want_w = clamp01(BU + K * gs), 1.0 - clamp01(BV + K * gt)
    got_z, got_w = float(o[tc1reg][2]), float(o[tc1reg][3])
    inr = all(0.0 < v < 1.0 for v in (want_z, want_w, BU + K * gt))
    ok(inr, "mask instance is in range (the check distinguishes s from t): want (%.4f, %.4f)"
       % (want_z, want_w))
    ok(abs(got_z - want_z) < 1e-6 and abs(got_w - want_w) < 1e-6,
       "mask instance: uv == (clamp(bias_u + k*s), 1 - clamp(bias_v + k*t)) -- got (%.6f, %.6f), "
       "want (%.6f, %.6f); the pre-fix program gave z = bias_u + k*t = %.6f"
       % (got_z, got_w, want_z, want_w, BU + K * gt))

    # ---- the range property over the sampled domain ----
    rng = np.random.default_rng(7)
    nbad = 0
    for k in range(4000):
        attrs, fv, _ = P.sample(rng, k)
        fv["fx"][7] = np.array(fv["fx"][7], F); fv["fx"][7][3] = abs(fv["fx"][7][3]) + F(1e-4)   # grass: a range
        o = sh.run(attrs, fv, dict(bvals, heat_en=0, wrefl_en=0))
        for i in range(4):
            v = float(o[tc1reg][i])
            if np.isfinite(v) and not (0.0 <= v <= 1.0):
                nbad += 1
    ok(nbad == 0, "grass path: no finite out-of-range outtc1 lane in 4000 samples (%d bad)" % nbad)

    # ---- a flame's light and a shaped shadow (seams 9, 10; range 0): their place along the strip is not cut off, or the
    # line between two corners of a big wall would be bent (issue 6) ----
    for h, want in ((100.0, 0.8 + 100.0 / 35.0), (-300.0, 0.8 - 300.0 / 35.0)):
        fxl = np.zeros((9, 4), F)
        fxl[4] = [0, 0, 0, h]
        fxl[1][3] = 1.0
        o = sh.run(at, dict(fvals, fx=list(fxl)), bvals)
        ok(abs(float(o[tc1reg][0]) - want) < 1e-3, "a light's or a shadow's strip runs on past its ends: %.3f, want %.3f" % (float(o[tc1reg][0]), want))

    # ---- the classification against the pre-fix program ----
    if old is not None:
        oo = old.run(at, fvals_s, bvals)
        ok(float(oo[tc1reg][0]) > 1.0e4,
           "the pre-fix program really delivered the out-of-range ramp s (%r) -- the sweep is live"
           % float(oo[tc1reg][0]))
        oop = old.run(at2, fvalsm, bvals)
        ok(abs(float(oop[tc1reg][2]) - (BU + K * gt)) < 1e-5 and abs(float(oop[tc1reg][2]) - (BU + K * gs)) > 1e-3,
           "the pre-fix program really delivered the transposed mask s (%r == bias_u + k*t, not "
           "bias_u + k*s = %.4f) -- the lane bug is live" % (float(oop[tc1reg][2]), BU + K * gs))
        rng = np.random.default_rng(11)
        ncombo = 1 << len(P.BOOLS)
        samples = P.SAMPLES_PER_COMBO * ncombo
        nclamp = nmask = ninrange_bad = nother_bad = 0
        for k in range(samples):
            combo = k % ncombo
            bv = {n: bool(combo >> i & 1) for i, n in enumerate(P.BOOLS)}
            attrs, fv, ndir = P.sample(rng, k, bv.get("light_more"))
            oa, ob = old.run(attrs, fv, bv), sh.run(attrs, fv, bv)
            for reg, mask in mapped:
                for i in range(4):
                    if not (mask & (1 << i)):
                        continue
                    a, b = oa[reg, i], ob[reg, i]
                    if a.tobytes() == b.tobytes() or (np.isnan(a) and np.isnan(b)):
                        continue
                    if reg == tc1reg and i == 2:
                        nmask += 1                      # the mask s lane: the documented lane fix
                    elif np.isfinite(a) and clamp01(a) == float(b):
                        nclamp += 1                     # the intended change: out-of-range -> clamped
                    elif reg == tc1reg and 0.0 <= float(a) <= 1.0:
                        ninrange_bad += 1               # an IN-RANGE value changed -- not allowed
                    else:
                        nother_bad += 1                 # any other register or value changed
        ok(ninrange_bad == 0,
           "classification: no in-range outtc1 value changed outside the mask s lane (%d)" % ninrange_bad)
        ok(nother_bad == 0,
           "classification: no difference outside {clamp, mask s lane} (%d)" % nother_bad)
        ok(nclamp > 0 and nmask > 0,
           "classification: clamp fired %d times, mask s lane %d times, over %d samples (coverage live)"
           % (nclamp, nmask, samples))
        print("  (classification: %d clamp diffs, %d mask-s-lane diffs, %d in-range diffs, %d other "
              "diffs, %d samples x %d bool combinations)"
              % (nclamp, nmask, ninrange_bad, nother_bad, samples, ncombo))

    print("test_grass_ramp_clamp: FAIL" if fails else "test_grass_ramp_clamp: PASS")
    return 1 if fails else 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except (OSError, subprocess.CalledProcessError, ImportError, ValueError) as ex:
        print("test_grass_ramp_clamp: FAIL (%s)" % ex)
        sys.exit(2)
