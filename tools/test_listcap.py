#!/usr/bin/env python3
"""B5 fixture: the REAL CScene__Add*Instance / LCS_ADD macros from src/PR/tengine/scene.c, compiled with small caps. Adds cap+1 entries to each
list and checks: accepted == cap, attempted == cap+1, high-water == cap, firstDrop is the frame of the first refused add, the list contents are the
first `cap` entries in order (a refused add must not overwrite or shift), and a list below its cap never records a drop."""
import subprocess, sys, tempfile, re
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/scene.c").read_text()
a = src.index("typedef struct { unsigned att, acc, high, firstDrop; } ListCapStat;")
b = src.index("#else", src.index("CScene__AddActiveAnimInstance", a))
macros = src[a:b]
c2 = src.index("#define CScene__AddCollisionInstance(pThis, pInst) do { LCS_ADD(g_lcsColl")
macros += src[c2:src.index("\n", c2) + 1]
prog = r'''
#include <stdio.h>
#define COLLISION_MAX_INSTANCES 8
#define STATICEVENTS_MAX_INSTANCES 4
#define MAX_ACTIVE_ANIM_INSTANCES 6
#define PLATFORM_PORT 1
static unsigned game_frame_number;
typedef struct { int m_nInstances, m_nStaticEventsInstances, m_nActiveAnimInstances; void *m_pInstances[COLLISION_MAX_INSTANCES]; void *m_pStaticEventsInstances[STATICEVENTS_MAX_INSTANCES]; void *m_pActiveAnimInstances[MAX_ACTIVE_ANIM_INSTANCES]; } CScene;
%MACROS%
static int fail;
static void chk(const char *n, ListCapStat s, int cap, int n_added, void **list, int count){
  int ok = s.att == (unsigned)n_added && s.acc == (unsigned)(n_added > cap ? cap : n_added) && s.high == (unsigned)(n_added > cap ? cap : n_added)
        && (n_added > cap ? s.firstDrop == 100u + (unsigned)cap + 1u + 1u : s.firstDrop == 0) && count == (n_added > cap ? cap : n_added);
  for (int i = 0; i < count && ok; i++) if (list[i] != (void*)(size_t)(i + 1)) ok = 0;
  printf("%-8s cap %d, added %d: att=%u acc=%u high=%u firstDrop=%u count=%d  %s\n", n, cap, n_added, s.att, s.acc, s.high, s.firstDrop, count, ok ? "ok" : "FAIL"); if (!ok) fail = 1; }
int main(void){ CScene sc = {0}, *pThis = &sc;
  for (int i = 1; i <= 9; i++) { game_frame_number = 100u + (unsigned)i; CScene__AddCollisionInstance(pThis, (void*)(size_t)i); }                 /* cap 8: +1 over */
  for (int i = 1; i <= 5; i++) { game_frame_number = 100u + (unsigned)i; CScene__AddStaticEventsInstance(pThis, (void*)(size_t)i); }              /* cap 4: +1 over */
  for (int i = 1; i <= 3; i++) { game_frame_number = 100u + (unsigned)i; CScene__AddActiveAnimInstance(pThis, (void*)(size_t)i); }                 /* cap 6: under */
  chk("coll", g_lcsColl, 8, 9, sc.m_pInstances, sc.m_nInstances);
  chk("events", g_lcsEvents, 4, 5, sc.m_pStaticEventsInstances, sc.m_nStaticEventsInstances);
  chk("anim", g_lcsAnim, 6, 3, sc.m_pActiveAnimInstances, sc.m_nActiveAnimInstances);
  puts(fail ? "test_listcap: FAIL" : "test_listcap: PASS"); return fail; }
'''.replace("%MACROS%", macros)
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", d + "/t.c", "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[:2500]); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout); sys.exit(r.returncode)
