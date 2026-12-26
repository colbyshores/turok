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
#include "turok_fx.h"
""" + src[a:b] + src[src.index("static void shotSqueeze("):src.index("\n}\n", src.index("static void shotSqueeze(")) + 3] + """
int main() {
  const float cam[3][3] = {{4, 1024, 1.0f}, {4, 4096, 1.3f}, {16, 700, 0.8f}};
  float worst = 0, gun = 0, shot = 0, jump = 0; int classic = 1;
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
  for (int c = 0; c < 3; c++) {                 /* a shot flying away */
    const float n = cam[c][0], f = cam[c][1]; float last = -9;
    sStereoStrength = 3.0f; turokStereoView(n, f, cam[c][2], 0);
    const float muzzle = sShearZ * (sGunA * (n / (f - n) - f * n / ((f - n) * STEREO_MUZZLE)) + sGunB) + sShearW;   /* the drawn barrel's end */
    for (float d = 26.0f; d < 600.0f && d < f; d += 1.0f) {
      const float z = n / (f - n) - f * n / ((f - n) * d); float A, B;
      shotSqueeze(d, &A, &B);
      const float s = sShearZ * (A * z + B) + sShearW, deep = sShearZ * z + sShearW;
      if (d <= STEREO_MUZZLE && fabsf(s - muzzle) > shot) shot = fabsf(s - muzzle);
      if (d >= STEREO_FOCAL && fabsf(s - deep) > shot) shot = fabsf(s - deep);
      if (A * z + B > 0 || (last > -9 && fabsf(s - last) > jump)) jump = A * z + B > 0 ? 9 : fabsf(s - last);
      last = s;
    }
  }
  printf("%d %g %g %g %g\\n", classic, worst, gun, shot, jump); return 0; }
"""
with tempfile.TemporaryDirectory() as t:
    open(t + "/s.cpp", "w").write(drv)
    subprocess.run(["g++", "-std=gnu++17", "-O1", "-w", "-Iport/include", t + "/s.cpp", "-o", t + "/s"], check=True)
    c, w, g, sh, ju = subprocess.run([t + "/s"], check=True, capture_output=True, text=True).stdout.split()
check("classic, and every cinema camera: the two fixed terms, bit for bit", c == "1")
check(f"deep: the shift follows from the eyes' distance at any camera (off by {w})", float(w) < 2e-4)
check(f"deep: the weapon keeps its classic shift (off by {g})", float(g) < 2e-4)
check(f"deep: a shot has the barrel's depth in the barrel and the world's past the screen (off by {sh})", float(sh) < 2e-4)
check(f"deep: it goes from one to the other without a jump, never behind the far plane (largest step {ju} half screens)", float(ju) < 2e-3)
dyn = rd("port/src/c3d/11_dynamic_2d.inc")
check("what an orthographic matrix draws on the top screen (the menus' highlight bar) is flat", "!s_c3d_bottom && !mp[3] && !mp[7] && !mp[11], 0);" in dyn)
check("camera.c hands over the cinema flag", "mfPerspective[0][0], pThis->m_CinemaMode)" in rd("src/PR/tengine/camera.c"))
opt = rd("src/PR/tengine/menu_display.c")
check("the menu has the row", "{MENU_SETTING(g_cfg_stereo_deep, text_3dstyle), .changed = turok3dsRefreshStereo}" in opt)
check("turok.cfg and the README have the key", '"stereo_deep"' in rd("port/src/config.c") and "`stereo_deep`" in rd("README.md"))
print("test_stereo_style:", "FAIL" if bad else "PASS")
sys.exit(1 if bad else 0)
