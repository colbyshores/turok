#!/usr/bin/env python3
"""The two 3D styles of the 3DS (gfx_citro3d.cpp stereo_terms, compiled from the source here):
 * classic, and every cinema camera whatever the setting: exactly the two fixed terms, world and weapon alike;
 * deep: a thing's shift is 0.5 * SEP * sx * (1/d - 1/FOCAL) at any near and far plane, and the weapon keeps its classic shift
   as long as that lies on the panel's side of the far plane;
 * camera.c hands over its cinema flag, and the menu, turok.cfg and the README know the setting."""
import os, re, subprocess, sys, tempfile
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
bad = 0
def check(what, ok):
    global bad
    bad += not ok
    print(("ok   " if ok else "FAIL ") + what)
rd = lambda p: open(p, encoding="utf-8", errors="replace").read()
src = rd("port/fast3d/gfx_citro3d.cpp")
a = src.index("#define STEREO_EYE_SEP"); b = src.index("// The settings (turok.cfg", a)
drv = """#include <math.h>
#include <stdio.h>
""" + src[a:b] + """
int main() {
  const float cam[3][3] = {{4, 1024, 1.0f}, {4, 4096, 1.3f}, {16, 700, 0.8f}};
  float worst = 0, gun = 0; int classic = 1;
  for (int s = 0; s < 4; s++) for (int c = 0; c < 3; c++) {
    const float n = cam[c][0], f = cam[c][1], sx = cam[c][2];
    sStereoStrength = (const float[]) {1.0f, 1.5f, 2.0f, 3.0f}[s];
    for (int m = 0; m < 3; m++) {               /* classic; classic + cinema; deep + cinema */
      sStereoDeep = m == 2; turokStereoView(n, f, -sx, m > 0);
      classic &= sShearZ == 0.10f * sStereoStrength && sShearW == 0.006f * sStereoStrength && sGunA == 1.0f && sGunB == 0.0f;
    }
    sStereoDeep = true; turokStereoView(n, f, -sx, 0);
    for (float d = n; d < f; d *= 1.3f) {
      const float z = n / (f - n) - f * n / ((f - n) * d);
      const float got = sShearZ * z + sShearW, want = -0.5f * 12.0f * sx * sStereoStrength / 3.0f * (1 / d - 1 / 300.0f);
      if (fabsf(got - want) > worst) worst = fabsf(got - want);
      const float g = sShearZ * (sGunA * z + sGunB) + sShearW, gw = (0.10f * z + 0.006f) * sStereoStrength;
      if (sGunB < 0 && fabsf(g - gw) > gun) gun = fabsf(g - gw);
    }
  }
  printf("%d %g %g\\n", classic, worst, gun); return 0; }
"""
with tempfile.TemporaryDirectory() as t:
    open(t + "/s.cpp", "w").write(drv)
    subprocess.run(["g++", "-std=gnu++17", "-O1", "-w", t + "/s.cpp", "-o", t + "/s"], check=True)
    c, w, g = subprocess.run([t + "/s"], check=True, capture_output=True, text=True).stdout.split()
check("classic, and every cinema camera: the two fixed terms, bit for bit", c == "1")
check(f"deep: the shift follows from the eyes' distance at any camera (off by {w})", float(w) < 2e-4)
check(f"deep: the weapon keeps its classic shift (off by {g})", float(g) < 2e-4)
check("camera.c hands over the cinema flag", "mfPerspective[0][0], pThis->m_CinemaMode)" in rd("src/PR/tengine/camera.c"))
opt = rd("src/PR/tengine/options.c")
check("the menu has the row", "DISPLAY_ROW_3DSTYLE:" in opt and "g_cfg_stereo_deep ^= 1" in opt)
check("turok.cfg and the README have the key", '"stereo_deep"' in rd("port/src/config.c") and "`stereo_deep`" in rd("README.md"))
print("test_stereo_style:", "FAIL" if bad else "PASS")
sys.exit(1 if bad else 0)
