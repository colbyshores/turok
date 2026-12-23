#!/usr/bin/env python3
"""An enemy that teleports in fades from nothing to solid, and an enemy's own effects reach his body.

CGameObjectInstance__TeleportShown is compiled from romstruc.c and stepped through the game's timers."""
import pathlib, re, subprocess, sys, tempfile
root = pathlib.Path(__file__).resolve().parent.parent
eng = root / "src/PR/tengine"
rom, geo = (eng / "romstruc.c").read_text(errors="replace"), (eng / "geometry.c").read_text(errors="replace")
bad = 0
def ok(c, what):
    global bad
    print(f"{what:<100} {'ok' if c else 'FAIL'}"); bad += not c
def body(src, head):
    i = src.index(head); return src[i:src.index("\n}\n", i) + 3]

ok("fx_mode" not in body(geo, "void CGeometry__ResetDrawModes(void)\n{"), "the draw mode reset, which DrawShadow calls before the body, leaves the effect alone")
for f in ("tengine.c", "scene.c"):
    ok((eng / f).read_text(errors="replace").count("CGeometry__ResetEffect();") == 1, f"{f} clears a leaked effect once")
ok('#include "turok_fx.h"' in rom, "romstruc.c sees the shadow call's prototype: without it the float goes over as a double")
defs = "\n".join(re.findall(r"^#define\s+APPEARANCE\w*_LENGTH.*$", (eng / "aistruc.h").read_text(errors="replace"), re.M))
c = r'''
#include <stdio.h>
#include "turok_fx.h"
#define FRAME_FPS 15.0f
#define max(a,b) ((a)>(b)?(a):(b))
''' + defs + r'''
typedef struct { struct { float m_cRegenerateAppearance, m_cRegenerateAppearanceWhite; } m_AI; } CGameObjectInstance;
''' + body(rom, "static float CGameObjectInstance__TeleportShown(CGameObjectInstance *pThis)\n{") + r'''
int main(void) {
    CGameObjectInstance o = {{0, 0}}; float last, big = 0; int n = 0, up = 1;
    if (CGameObjectInstance__TeleportShown(&o) != 1.0f) return puts("an ordinary enemy is not solid"), 1;
    o.m_AI.m_cRegenerateAppearance = APPEARANCE_LENGTH*7/8;
    last = CGameObjectInstance__TeleportShown(&o);
    if (last > 0.001f) return puts("he shows before he arrives"), 1;
    while (o.m_AI.m_cRegenerateAppearance > 0 || o.m_AI.m_cRegenerateAppearanceWhite > 0) {   /* as AI_Advance steps them */
        float now;
        if (o.m_AI.m_cRegenerateAppearance > 0) { if ((o.m_AI.m_cRegenerateAppearance -= 0.5f) <= 0) { o.m_AI.m_cRegenerateAppearance = 0; o.m_AI.m_cRegenerateAppearanceWhite = APPEARANCEWHITE_LENGTH; } }
        else if ((o.m_AI.m_cRegenerateAppearanceWhite -= 0.5f) <= 0) o.m_AI.m_cRegenerateAppearanceWhite = 0;
        now = CGameObjectInstance__TeleportShown(&o); if (now < last) up = 0; if (now - last > big) big = now - last; last = now; n++;
    }
    printf("%d ticks, largest step %.3f\n", n, big);
    return !(up && last == 1.0f && big < 0.05f && n > 45 && n < 55);
}
'''
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d); (p / "t.c").write_text(c)
    subprocess.run(["gcc", "-w", "-I", root / "port/include", "-o", p / "t", p / "t.c"], check=True)
    r = subprocess.run([p / "t"], capture_output=True, text=True); print(r.stdout.strip())
    ok(r.returncode == 0, "he comes in steadily, from nothing to solid, over the whole effect")
print("test_teleport_fade:", "FAIL" if bad else "PASS"); sys.exit(bool(bad))
