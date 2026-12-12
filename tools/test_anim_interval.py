#!/usr/bin/env python3
"""#07 fixture: drawn frame for the interpolated pose, old (global step) vs new (the clip's own last increment), using the exact
expressions now in src/PR/tengine/romstruc.c. Cases from the spec: prev 10.0 / cur 10.5 / alpha .5, a stationary clip at 10 and a
frozen/skipped tick (step 0), a wrapped clip, a blend clip with its own step."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/romstruc.c").read_text()
need = ["float _sC = pThis->m_asCurrent.m_fStep, _sB = pThis->m_asBlend.m_fStep;", "!GetApp()->m_bPause && !GetApp()->m_bTraining",
        "if (_sC > 0.0f && _ipfC >= _sC) pThis->m_asCurrent.m_cFrame = _ipfC - _sC * (1.0f - _a);"]
anim = (repo / "src/PR/tengine/anim.c").read_text()
need2 = ["pThis->m_fStep = frame_increment;", "pThis->m_fStep = 0.0f;				/* #07: wrapped"]
okf = all(n in src for n in need) and all(n in anim for n in need2)
print("real sources carry the per-clip step form:", okf)
if not okf: sys.exit(1)
prog = r'''
#include <stdio.h>
#include <math.h>
static float oldf(float cur, float g, float a){ return (a > 0 && g > 0 && cur >= g) ? cur - g*(1-a) : cur; }
static float newf(float cur, float s, float a){ return (a > 0 && s > 0 && cur >= s) ? cur - s*(1-a) : cur; }
static int chk(const char *n, float got, float want){ int ok = fabsf(got - want) < 1e-6f; printf("%-52s got %.4f want %.4f %s\n", n, got, want, ok ? "ok" : "FAIL"); return !ok; }
int main(void){ int f = 0;
  f += chk("actual interval 10.0->10.5 (step .5), alpha .5: midpoint", newf(10.5f, 0.5f, 0.5f), 10.25f);
  printf("   (old global step 1.0 gave %.4f: a quarter frame behind the interval)\n", oldf(10.5f, 1.0f, 0.5f));
  f += chk("stationary clip (step 0): drawn exactly at its frame", newf(10.0f, 0.0f, 0.5f), 10.0f);
  printf("   (old gave %.4f: half a frame BEHIND a pose that did not move)\n", oldf(10.0f, 1.0f, 0.5f));
  f += chk("wrapped clip (step reset to 0): logic pose, no backwards blend", newf(1.2f, 0.0f, 0.5f), 1.2f);
  f += chk("slowed clip (step .25), alpha 0.25", newf(20.25f, 0.25f, 0.25f), 20.0625f);
  f += chk("alpha 0 (deterministic/dettick): unchanged", newf(10.5f, 0.5f, 0.0f), 10.5f);
  f += chk("step 1 == old global step: identical", newf(10.5f, 1.0f, 0.5f), oldf(10.5f, 1.0f, 0.5f));
  puts(f ? "test_anim_interval: FAIL" : "test_anim_interval: PASS"); return f; }
'''
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", d + "/t.c", "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout); sys.exit(r.returncode)
