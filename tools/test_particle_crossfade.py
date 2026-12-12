#!/usr/bin/env python3
"""#28 fixture: crossfade layer count per present for a slow crossfade effect at DIV = presents/tick 1..4, old vs new eligibility,
using the exact expressions of src/PR/tengine/particle.c (checks the real file carries the g_turok_anim_step form)."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/particle.c").read_text()
need = ["float step = (frame_increment > 0.0f) ? frame_increment : g_turok_anim_step;", "&& ((advanceAmount + 0.01f) < step); }"]
print("real particle.c carries the stable-step crossfade test:", all(n in src for n in need))
if not all(n in src for n in need): sys.exit(1)
prog = r'''
#include <stdio.h>
static float frame_increment, g_turok_anim_step = 1.0f;
static int old_cf(float fps){ float adv = frame_increment*fps*(1.0f/30.0f); return (adv + 0.01f) < frame_increment; }
static int new_cf(float fps){ float step = (frame_increment > 0.0f) ? frame_increment : g_turok_anim_step; float adv = step*fps*(1.0f/30.0f); return (adv + 0.01f) < step; }
int main(void){ int fail = 0; float fps = 10.0f;   /* a slow effect: 10 of 30 fps => advances 1/3 frame per step => crossfades */
  for (int div = 1; div <= 4; div++) { int oldTwo = 0, newTwo = 0, n = 0;
    for (int t = 0; t < 60; t++) for (int p = 0; p < div; p++) { frame_increment = (p == 0) ? 1.0f : 0.0f; oldTwo += old_cf(fps); newTwo += new_cf(fps); n++; }
    printf("DIV=%d: presents using 2 layers  old=%d/%d  new=%d/%d\n", div, oldTwo, n, newTwo, n);
    if (newTwo != n) fail = 1;                     /* eligibility must not depend on the present index */
    if (div == 1 && oldTwo != newTwo) fail = 1;    /* DIV=1: unchanged */
  }
  /* a fast effect (advance >= step) never crossfades, tick or render-only */
  fps = 30.0f; frame_increment = 0.0f; if (new_cf(fps)) { puts("FAIL fast effect crossfaded"); fail = 1; }
  puts(fail ? "test_particle_crossfade: FAIL" : "test_particle_crossfade: PASS"); return fail; }
'''
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", d + "/t.c", "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout); sys.exit(r.returncode)
