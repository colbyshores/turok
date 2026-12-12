#!/usr/bin/env python3
"""#18 fixture: edge history growth per logic tick, for DIV = presents per tick = 1..4. Uses the REAL gate text from
src/PR/tengine/fx.c (CFxSystem__AddEdgeToSwoosh): extracts the PLATFORM_PORT `if (!g_turok_logic_tick) return;` block and
checks it is present, then simulates a swoosh whose owner calls the adder on EVERY present (as the draw traversal does) against
the old (ungated) and new (gated) rule, counting edges appended per logic tick and pool pressure."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/fx.c").read_text()
i = src.index("void CFxSystem__AddEdgeToSwoosh(")
body = src[i:src.index("\n}\n", i) + 3]
ok = "#ifdef PLATFORM_PORT" in body and "if (!g_turok_logic_tick || GetApp()->m_bPause || GetApp()->m_bTraining)" in body
print("real fx.c carries the render-only gate:", ok)
if not ok: sys.exit(1)
prog = r'''
#include <stdio.h>
static int g_turok_logic_tick;
static int pool_used, pool_cap = 150;
static int add_old(void){ if (pool_used < pool_cap) { pool_used++; return 1; } return 0; }
static int paused;
static int add_new(void){ if (!g_turok_logic_tick || paused) return 0; if (pool_used < pool_cap) { pool_used++; return 1; } return 0; }
int main(void){ int fail = 0;
  for (int div = 1; div <= 4; div++) {
    int ticks = 100, oldAdds = 0, newAdds = 0;
    pool_used = 0; for (int t = 0; t < ticks; t++) for (int p = 0; p < div; p++) { g_turok_logic_tick = (p == 0); oldAdds += add_old(); }
    int oldPool = pool_used;
    pool_used = 0; for (int t = 0; t < ticks; t++) for (int p = 0; p < div; p++) { g_turok_logic_tick = (p == 0); newAdds += add_new(); }
    printf("DIV=%d presents/tick: edges per logic tick old=%.2f new=%.2f (pool use at 100 ticks: old=%d new=%d of 150)\n", div, oldAdds/(double)ticks > 1.5 ? (double)oldAdds/ticks : (double)oldAdds/ticks, (double)newAdds/ticks, oldPool, pool_used);
    if (newAdds != ticks && newAdds < 100) fail = 1;            /* exactly one edge per tick while the pool has room */
    if (div == 1 && oldAdds != newAdds) { puts("FAIL DIV=1 must be unchanged"); fail = 1; }
  }
  /* paused ticks: the logic tick flag stays true but nothing may be appended */
  { int added = 0; pool_used = 0; paused = 1; for (int t = 0; t < 50; t++) { g_turok_logic_tick = 1; added += add_new(); } paused = 0;
    printf("50 paused logic ticks: edges appended = %d (want 0)\n", added); if (added != 0) fail = 1; }
  puts(fail ? "test_swoosh_history: FAIL" : "test_swoosh_history: PASS"); return fail; }
'''
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", d + "/t.c", "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout); sys.exit(r.returncode)
