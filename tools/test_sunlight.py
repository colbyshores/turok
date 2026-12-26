#!/usr/bin/env python3
"""Sun lighting strength (fx_sunlight, turok_fx.h seam 5): the REAL port/src/common/09_sunlight.inc compiled on the host,
the game hooks that call it (source scan), and the level census its sun rule rests on (the retail ROM).

Classes guarded:
  * off == absent   - step 0, a level without the sun, or a load without a fresh region census: no render copy, the
                      actor light record untouched.
  * render copy     - a PRELIT section's copy keeps every byte but the three colour bytes; the colour is the curve at
                      the game's own bake index; the cached vertices passed in are never written.
  * the curve       - the flat-ground entry is the game's own light_table entry byte for byte, the curve rises with
                      the index, each step is at least as strong as the one below, nothing drops under the floor.
  * latching        - one curve per level: a same-level reload keeps it, a different level takes the new step.
  * hooks           - the census peeks the collision block (GetDataPtr, never GetData: cache age / LRU are game
                      state), the section hook sits inside the PRELIT branch before the game's colour loop, morph
                      nodes are excluded, and nothing calls the seam per frame.
  * sun rule        - (ROM present) every level's REGFLAG_SUN share is far from the threshold, the levels the game
                      draws the sun in are on, the interiors are off."""
import os, re, struct, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
src = repo / "port/src/common/09_sunlight.inc"
fail = 0


def ok(c, what):
    global fail
    print("%-78s %s" % (what, "ok" if c else "FAIL"))
    if not c:
        fail = 1


# ---------------------------------------------------------------- source scan of the game hooks
scene = (repo / "src/PR/tengine/scene.c").read_text()
geom = (repo / "src/PR/tengine/geometry.c").read_text()

m = re.search(r"static void CScene__SunlightCensus\(CScene \*pThis\)\n\{(.*?)\n\}", scene, re.S)
ok(m is not None, "scene.c has the region census helper")
if m:
    body = m.group(1)
    ok("CCacheEntry__GetDataPtr" in body and "CCacheEntry__GetData(" not in body,
       "the census peeks the collision block (GetDataPtr, never GetData)")
    ok("REGFLAG_SUN" in body, "the census counts REGFLAG_SUN regions")
cr = re.search(r"void CScene__CollisionReceived\(CScene \*pThis, CCacheEntry \*\*ppceTarget\)\n\{(.*?)\n\}", scene, re.S)
ok(cr is not None and "CScene__SunlightCensus(pThis);" in cr.group(1), "the census runs when the collision arrives")
li = re.search(r"void CScene__LevelInfoReceived\(.*?\n\}", scene, re.S)
ok(li is not None and li.group(0).find("turok_sunlight_level(") < li.group(0).find("CScene__SetupRealTimeLight(pThis)"),
   "the level latch runs before the real-time light is set up")
rt = re.search(r"void CScene__SetupRealTimeLight\(CScene \*pThis\)\n\{(.*?)\n\}", scene, re.S)
ok(rt is not None and "turok_sunlight_actor(thelight.a.l.col, thelight.a.l.colc, thelight.l[0].l.col, "
   "thelight.l[0].l.colc);" in rt.group(1), "the actor light record is adjusted where the game writes it")

i_prelit = geom.find("(pbNewGameSection->m_dwMatFlags & MATERIAL_PRELIT)")
i_hook = geom.find("pSunVerts = turok_sunlight_section(newVertices, nVertices, dir);")
i_loop = geom.find("pVert->v.cn[0] = light_table_red[dot];")
i_mesh = geom.find("pSunVerts ? (Vtx*) pSunVerts : newVertices")
i_reset = geom.find("pSunVerts = NULL;")
ok(0 < i_reset < i_prelit < i_hook < i_loop < i_mesh,
   "geometry.c: reset, PRELIT test, render copy, the game's own bake, then the mesh")
ok("if (nParts < 3)\n\t\t\t\t\t\t\tpSunVerts = turok_sunlight_section" in geom,
   "morph nodes (nParts >= 3) keep the game's colours")
calls = []
for f in sorted((repo / "src/PR/tengine").glob("*.c")) + sorted((repo / "port/src").rglob("*.[ci]*")):
    if f.name == "09_sunlight.inc":
        continue
    for ln in f.read_text(errors="replace").split("\n"):
        mm = re.search(r"\bturok_sunlight_(\w+)\(", ln)
        if mm and not ln.lstrip().startswith(("/*", "*", "//")) and "void turok_sunlight" not in ln:
            calls.append((f.name, mm.group(1)))
allowed = {("scene.c", "regions"), ("scene.c", "level"), ("scene.c", "actor"), ("geometry.c", "section"),
           ("sun.c", "level_sunlit")}   # the last only reads the census (the light shafts' gate)
ok(set(calls) == allowed, "the seam is called only from the three load-time hooks: %s" % sorted(set(calls)))

# ---------------------------------------------------------------- the real file on the host
prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include "turok_dev.h"
int g_cfg_fx_sunlight, g_cfg_debug;
void turokLogf(const char *fmt, ...) { (void) fmt; }
void turok_fx_grass_level(int level) { (void) level; }   /* the ground detail's per-level hook (09_fxgrass.inc) */
static void turok_fx_water_level(int l) { (void) l; }
static void turok_fx_light_level(void) {}   /* the water reflection's level hook (09_fxwater.inc) */
#include "%SRC%"
static int fail;
static void ok(int c, const char *w) { printf("%-78s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
/* the game's own table entry (scene.c CScene__LevelInfoReceived) */
static int game_entry(int amb, int dcol, int i) {
  float lighting = i/63.0f; int v = (int)(lighting*255 > 255 ? 255 : (lighting*255 < 0 ? 0 : lighting*255));
  int e = ((amb << 8) + dcol*v) >> 8; return e > 255 ? 255 : e; }
static uint8_t A[3] = {77, 68, 40}, D[3] = {241, 241, 233};   /* warp 2000's level light */
static signed char DIR[3] = {-80, 57, -68};
static uint8_t vtx[40 * 16], orig[40 * 16];
static void mkvtx(void) { int i, k; for (i = 0; i < 40; i++) { for (k = 0; k < 12; k++) vtx[i*16+k] = (uint8_t)(i*7 + k*13);
  vtx[i*16+12] = (uint8_t)(signed char)((i*37) % 255 - 127); vtx[i*16+13] = (uint8_t)(signed char)((i*53) % 255 - 127);
  vtx[i*16+14] = (uint8_t)(signed char)((i*11) % 255 - 127); vtx[i*16+15] = (uint8_t)(200 + i); }
  memcpy(orig, vtx, sizeof vtx); }
static int bake_index(const uint8_t *v, const int d[3]) { int dot = (((signed char)v[12])*d[0] + ((signed char)v[13])*d[1]
  + ((signed char)v[14])*d[2] + 16384) >> 9; return dot < 0 ? 0 : (dot > 63 ? 63 : dot); }
static uint8_t tab[4][64][3];
int main(void) {
  int d[3] = {-85, 60, -72}, s, i, c, k, good;
  uint8_t a[3], ac[3], dl[3], dc[3];
  mkvtx();
  /* off == absent */
  g_cfg_fx_sunlight = 0; turok_sunlight_regions(5470, 5770); turok_sunlight_level(8, A, D, DIR);
  ok(!turok_sunlight_active() && turok_sunlight_section(vtx, 40, d) == NULL, "step 0: no render copy");
  memcpy(a, A, 3); memcpy(ac, A, 3); memcpy(dl, D, 3); memcpy(dc, D, 3); turok_sunlight_actor(a, ac, dl, dc);
  ok(!memcmp(a, A, 3) && !memcmp(ac, A, 3) && !memcmp(dl, D, 3) && !memcmp(dc, D, 3), "step 0: actor light untouched");
  g_cfg_fx_sunlight = 3; turok_sunlight_regions(0, 2835); turok_sunlight_level(13, A, D, DIR);
  ok(!turok_sunlight_active() && turok_sunlight_section(vtx, 40, d) == NULL, "step 3, an interior (0 sun regions): off");
  turok_sunlight_level(12, A, D, DIR);
  ok(!turok_sunlight_active(), "step 3, no fresh region census for the load: off");
  ok(turok_sunlight_is_sunlit(1183, 6114) && !turok_sunlight_is_sunlit(14, 2238) && !turok_sunlight_is_sunlit(0, 0),
     "sun rule: 19 percent sunlit, 0.6 percent and an empty level not");
  /* each step on a sunlit level */
  for (s = 1; s <= 3; s++) {
    const uint8_t *cp; int pivot;
    g_cfg_fx_sunlight = s; turok_sunlight_regions(5470, 5770); turok_sunlight_level(100 + s, A, D, DIR);
    ok(turok_sunlight_active(), "sunlit level: active");
    cp = (const uint8_t *) turok_sunlight_section(vtx, 40, d);
    ok(cp != NULL && !memcmp(vtx, orig, sizeof vtx), "the cached vertices are not written");
    good = cp != NULL;
    for (i = 0; good && i < 40; i++) {
      if (memcmp(cp + i*16, orig + i*16, 12) || cp[i*16+15] != orig[i*16+15]) good = 0;
      for (c = 0; c < 3; c++) tab[s][bake_index(orig + i*16, d)][c] = cp[i*16+12+c];
    }
    ok(good, "the copy keeps position, flag, texcoord and alpha bytes");
    /* the whole curve through synthetic normals (0, y, 0) and the direction (0, 127, 0): index (127 y + 16384) >> 9 */
    pivot = (127 * 60 + 16384) >> 9;   /* the flat floor: normal (0, 127, 0) and the game's normalised y = 60 */
    {
      uint8_t v1[16]; int dk[3] = {0, 127, 0}, y;
      memset(v1, 0, 16);
      for (y = -127; y <= 127; y++) {
        v1[13] = (uint8_t)(signed char) y;
        cp = (const uint8_t *) turok_sunlight_section(v1, 1, dk);
        for (c = 0; c < 3; c++) tab[s][bake_index(v1, dk)][c] = cp[12+c];
      }
    }
    good = 1;
    for (c = 0; c < 3; c++) if (tab[s][pivot][c] != game_entry(A[c], D[c], pivot)) good = 0;
    ok(good, "the flat-ground entry is the game's light_table entry");
    good = 1;
    for (k = 1; k < 64; k++) for (c = 0; c < 3; c++) if (tab[s][k][c] < tab[s][k-1][c]) good = 0;
    ok(good, "the curve rises with the index");
    good = 1;
    for (k = 0; k < 64; k++) for (c = 0; c < 3; c++) if (tab[s][k][c] + 1 < (int)(A[c] * 0.5f)) good = 0;
    ok(good, "nothing below the ambient floor");
    memcpy(a, A, 3); memcpy(ac, A, 3); memcpy(dl, D, 3); memcpy(dc, D, 3); turok_sunlight_actor(a, ac, dl, dc);
    good = !memcmp(a, ac, 3) && !memcmp(dl, dc, 3);
    for (c = 0; c < 3; c++) {
      float up0 = A[c] + D[c] * (60.0f / 127.0f), up1 = a[c] + dl[c] * (60.0f / 127.0f);
      if (a[c] >= A[c] || (dl[c] < 255 && (up1 < up0 - 2.5f || up1 > up0 + 2.5f))) good = 0;
    }
    ok(good, "actors: ambient lower, the up normal keeps its light (col == colc)");
  }
  good = 1;
  for (s = 2; s <= 3; s++) for (k = 0; k < 64; k++) for (c = 0; c < 3; c++) {
    int pv = (127 * 60 + 16384) >> 9;
    if (k < pv && tab[s][k][c] > tab[s-1][k][c]) good = 0;
    if (k > pv && tab[s][k][c] < tab[s-1][k][c]) good = 0;
  }
  ok(good, "each step at least as strong as the one below it");
  /* latching */
  g_cfg_fx_sunlight = 2; turok_sunlight_regions(5470, 5770); turok_sunlight_level(500, A, D, DIR);
  g_cfg_fx_sunlight = 0; turok_sunlight_regions(5470, 5770); turok_sunlight_level(500, A, D, DIR);
  ok(turok_sunlight_active(), "same level reloaded: the latched curve stays");
  turok_sunlight_regions(5470, 5770); turok_sunlight_level(501, A, D, DIR);
  ok(!turok_sunlight_active(), "a different level takes the new step");
  printf("\ntest_sunlight(c): %s\n", fail ? "FAIL" : "PASS");
  return fail;
}
'''
with tempfile.TemporaryDirectory() as td:
    c = Path(td) / "t.c"
    c.write_text(prog.replace("%SRC%", str(src)))
    exe = Path(td) / "t"
    r = subprocess.run(["gcc", "-m32", "-std=gnu11", "-O1", "-Wall", "-Wno-unused-variable", "-DTUROK_DEV=1",
                        "-I", str(repo / "port/include"), str(c), "-o", str(exe), "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:])
        print("test_sunlight: FAIL (build)")
        sys.exit(1)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    if r.returncode:
        fail = 1

# ---------------------------------------------------------------- the sun rule against the cart's own data
rom = Path(os.environ.get("TUROK_ROM", repo / "baserom.us.v12.z64"))
if not rom.is_file():
    print("sun rule census: no ROM at %s (set TUROK_ROM); skipped" % rom)
else:
    sys.path.insert(0, str(repo / "tools"))
    import section_census as sc
    blob = rom.read_bytes()[sc.ROM_CART_OFFSET:sc.ROM_CART_OFFSET + sc.ROM_CART_SIZE]
    _, ro = sc.iset_header(blob)
    lb = ro[6]                                   # CART_ROOT_isLevels
    nl, lo = sc.iset_header(blob[lb:])

    def block(base, idx):
        _, o = sc.iset_header(blob[base:])
        p, _m = sc.rnc_block_at(blob, base + o[idx])
        return p if p is not None else blob[base + o[idx]:base + o[idx + 1]]

    def rec(us, size, count, i):                 # an unindexed set's record i (byte-plane interleaved on the cart)
        return bytes(us[8 + k * count + i] for k in range(size))

    share = {}
    for li in range(nl):
        col = block(lb + lo[li], 1)              # CART_LEVEL_isCollision
        _, co = sc.iset_header(col)
        at, rg = col[co[0]:], col[co[2]:]
        asz, acnt = sc.uset_header(at)
        rsz, rcnt = sc.uset_header(rg)
        sun = {a for a in range(acnt) if struct.unpack_from(">I", rec(at, asz, acnt, a), 52)[0] & (1 << 30)}
        nsun = sum(1 for r in range(rcnt) if struct.unpack_from(">H", rec(rg, rsz, rcnt, r), 0)[0] in sun)
        share[li] = (nsun, rcnt)
    near = [li for li, (n, t) in share.items() if t and 0.02 < n / t < 0.15]
    ok(not near, "no level's sun share sits near the 10 %% rule (2-15 %%): %s" % near)
    # cart levels (tools/tex_census_warps.txt): 2000 -> 8, 1000 -> 6, 8000 -> 21, 4000 -> 12, 4002 -> 13, 5003 -> 16
    on = [8, 6, 21, 12]
    off = [13, 16]
    ok(all(share[l][0] * 10 >= share[l][1] > 0 for l in on), "outdoor levels (warps 2000/1000/8000/4000) are sunlit")
    ok(all(share[l][0] * 10 < share[l][1] for l in off), "interiors (warps 4002/5003) are not")
    print("sun rule census: %d levels, %d sunlit" % (nl, sum(1 for n, t in share.values() if t and n * 10 >= t)))

print("test_sunlight: %s" % ("FAIL" if fail else "PASS"))
sys.exit(fail)
