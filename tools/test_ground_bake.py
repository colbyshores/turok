#!/usr/bin/env python3
"""The ground-detail mask bake (port/host/grass_bake.c): the REAL bake compiled on the host with stubbed neighbours
(the mesh table, the environment, the region flags), driven through a one-grid tour of a made-up level, and its
intermediate (GRB2) read back with tools/ground/build_ground_pack.py's own reader.

One flat grass instance (320 x 320 at y 0) carries one case per class the full-game pack got wrong or must keep:
  * covered ground    - other ground lying flush on the grass (0.3 above it, 80 units wide) masks the whole of its
                        footprint, not a one-texel rim (the pack until 2026-12-19 reset every covered texel more than
                        a texel from free grass to 255: the blades stood through basin floors and flush slabs);
  * a level device    - a key-floor slab (an animated instance, AI_OBJECT_DEVICE_KEYFLOOR) 4.5 high: the object phase
                        draws it still and its top masks the grass (the tour drew only static and simple instances:
                        warp 2666's key floors had blades through them);
  * a pickup          - an opaque pickup lying on the grass never masks it (it is collected: a bald patch would stay);
  * a low rock        - a pyramid 30 high masks the ring where its faces are within the blades' reach (the old rule
                        took only boxes under 10 high: every rock's foot had blades through it);
  * an arch           - a face 5 above the grass with more of the same solid above it (an underside) masks nothing:
                        the blades run into the solid there, they do not stand out of it;
  * a wall            - a vertical face beside the grass cuts no bald strip along it;
  * wavy water        - a water surface that is not flat (2 to 6 over the grass) goes texel by texel at the
                        triangles' own height (no plane at the draw's middle height): deeper is sparser;
  * another layer     - water whose active flags no region shares with the grass's never touches it.
Also: the mask's own margin is bounded (grass three texels from the slab is full), and a 900-unit instance gets a
128 x 128 mask (5.6-7.5-unit texels, not 14.7)."""
import importlib.util, os, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("bgp", repo / "tools/ground/build_ground_pack.py")
GP = importlib.util.module_from_spec(spec)
spec.loader.exec_module(GP)

prog = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "turok_env.h"
#include "turok_gfx.h"
#include "turok_grassbake.h"
const char *turokEnv(TurokEnvId id) { return id == TENV_GRASS_BAKE ? getenv("TUROK_GRASS_BAKE") : NULL; }
/* the mesh table: id -> vertices, triangle list, content hash, bounds */
typedef struct { TGfxVtxN64 v[64]; uint16_t ix[96]; int nv, ni; uint64_t h; float mn[3], mx[3]; } Mesh;
static Mesh s_m[16];
uint64_t tgfx_mesh_hash(TGfxMesh m) { return m < 16 ? s_m[m].h : 0; }
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) { if (m >= 16 || !s_m[m].nv) return 0; *mn = s_m[m].mn; *mx = s_m[m].mx; return 1; }
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **idx, int *ni)
{ if (m >= 16 || !s_m[m].nv) return 0; *v = s_m[m].v; *nv = s_m[m].nv; *idx = s_m[m].ix; *ni = s_m[m].ni; return 1; }
int turok_fx_game_region_active_flags(unsigned char seen[256]) { seen[1] = seen[2] = 1; return 2; }   /* no region shows 1 and 2 */
static int vtx(int m, int x, int y, int z)
{ Mesh *q = &s_m[m]; TGfxVtxN64 *p = &q->v[q->nv]; int k; const float f[3] = { (float) x, (float) y, (float) z };
  memset(p, 0, sizeof *p); p->x = (int16_t) x; p->y = (int16_t) y; p->z = (int16_t) z;
  for (k = 0; k < 3; k++) { if (!q->nv || f[k] < q->mn[k]) q->mn[k] = f[k]; if (!q->nv || f[k] > q->mx[k]) q->mx[k] = f[k]; }
  q->h = q->h * 31u + (uint64_t) (x * 7 + y * 13 + z * 17) + 1u; return q->nv++; }
static void tri(int m, int a, int b, int c) { Mesh *q = &s_m[m]; q->ix[q->ni++] = (uint16_t) a; q->ix[q->ni++] = (uint16_t) b; q->ix[q->ni++] = (uint16_t) c; }
/* a horizontal quad at height y; the engine's floors wind so that the cross product points down */
static void quad(int m, int x0, int z0, int x1, int z1, int y)
{ const int a = vtx(m, x0, y, z0), b = vtx(m, x1, y, z0), c = vtx(m, x1, y, z1), d = vtx(m, x0, y, z1); tri(m, a, b, c); tri(m, a, c, d); }
static int floor_down(const TGfxVtxN64 *a, const TGfxVtxN64 *b, const TGfxVtxN64 *c)
{ const float e1[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, e2[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
  const float ny = e1[2] * e2[0] - e1[0] * e2[2], nx = e1[1] * e2[2] - e1[2] * e2[1], nz = e1[0] * e2[1] - e1[1] * e2[0];
  return ny < 0 && 0.5f * (nx * nx + ny * ny + nz * nz) <= ny * ny; }
static const float I[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
static TGfxMaterial mat(int rm, unsigned flags) { TGfxMaterial t; memset(&t, 0, sizeof t); t.key.render = (uint16_t) rm; t.key.flags = flags; return t; }
enum { GRASS = 1, FLUSH, SLAB, PICKUP, ROCK, ARCH, WALL, WATER, WATER2, BIG, WG, WWAVE, LG, WATER3, OSOL };
int main(void)
{
  const TGfxMaterial opa = mat(TGFX_RM_FOG_SHADE_A_OPA_INTER_RA, 0), wat = mat(TGFX_RM_FOG_SHADE_A_XLU_SURF, TGFX_MF_WATER);
  int f, g, k;
  quad(GRASS, 0, 0, 320, 320, 0);
  quad(FLUSH, 40, 40, 120, 120, 0);                                      /* flush with the grass (other ground) */
  quad(SLAB, 200, 40, 240, 90, 5);                                       /* the key floor's top (4.5 -> 5 in int16) */
  { const int a = vtx(SLAB, 200, 0, 40), b = vtx(SLAB, 240, 0, 40), c = vtx(SLAB, 240, 5, 40), d = vtx(SLAB, 200, 5, 40);
    tri(SLAB, a, b, c); tri(SLAB, a, c, d); }                            /* a side: steep, no mask of its own */
  quad(PICKUP, 200, 200, 230, 230, 3);
  { const int p = vtx(ROCK, 160, 30, 160), a = vtx(ROCK, 140, 0, 140), b = vtx(ROCK, 180, 0, 140), c = vtx(ROCK, 180, 0, 180),
        d = vtx(ROCK, 140, 0, 180); tri(ROCK, p, b, a); tri(ROCK, p, c, b); tri(ROCK, p, d, c); tri(ROCK, p, a, d); }
  quad(ARCH, 40, 200, 120, 280, 40); quad(ARCH, 40, 200, 120, 280, 5);   /* the top at 40, the underside at 5 */
  { const int a = vtx(WALL, 300, 0, 0), b = vtx(WALL, 300, 0, 320), c = vtx(WALL, 300, 50, 320), d = vtx(WALL, 300, 50, 0);
    tri(WALL, a, b, c); tri(WALL, a, c, d); }
  { const int a = vtx(WATER, 0, 2, 280), b = vtx(WATER, 320, 2, 280), c = vtx(WATER, 320, 6, 320), d = vtx(WATER, 0, 6, 320);
    tri(WATER, a, c, b); tri(WATER, a, d, c); }                          /* not flat: 2 at z 280, 6 at z 320 */
  quad(WATER2, 0, 0, 100, 30, 10);                                       /* another layer's water (flags 2) */
  quad(BIG, 1000, 1000, 1920, 1920, 0);
  quad(WG, 500, 0, 820, 320, 0);                                         /* grass wholly under a wavy surface */
  { const int a = vtx(WWAVE, 480, 2, -20), b = vtx(WWAVE, 840, 2, -20), c = vtx(WWAVE, 840, 6, 340), d = vtx(WWAVE, 480, 6, 340);
    tri(WWAVE, a, c, b); tri(WWAVE, a, d, c); }
  quad(LG, 0, 1000, 320, 1320, 0);                                       /* grass under another layer's flat water only */
  quad(WATER3, -20, 980, 340, 1340, 10);
  quad(OSOL, 250, 250, 280, 280, 5);                                     /* a slab from another layer (flags 2) */
  turok_grassbake_level(5);
  turok_grassbake_section(GRASS, s_m[GRASS].h, 1021, s_m[GRASS].v, s_m[GRASS].ix, s_m[GRASS].ni, floor_down);
  turok_grassbake_section(FLUSH, s_m[FLUSH].h, 555, s_m[FLUSH].v, s_m[FLUSH].ix, s_m[FLUSH].ni, floor_down);
  turok_grassbake_section(BIG, s_m[BIG].h, 1021, s_m[BIG].v, s_m[BIG].ix, s_m[BIG].ni, floor_down);
  turok_grassbake_section(WG, s_m[WG].h, 1021, s_m[WG].v, s_m[WG].ix, s_m[WG].ni, floor_down);
  turok_grassbake_section(LG, s_m[LG].h, 1021, s_m[LG].v, s_m[LG].ix, s_m[LG].ni, floor_down);
  for (f = 0; f < 400; f++) {
    g = turok_grassbake_tour_grid(1, 5);
    if (g == 0) {
      const float wmn[3] = { 0, 0, 0 }, wmx[3] = { 320, 0, 320 }, bmn[3] = { 1000, 0, 1000 }, bmx[3] = { 1920, 0, 1920 };
      const TGfxMaterial gm = mat(TGFX_RM_FOG_SHADE_A_OPA_INTER_RA, 0);
      turok_grassbake_static(1);
      turok_grassbake_active(1);
      turok_grassbake_draw(GRASS, &gm, I, 1); turok_grassbake_instance(wmn, wmx, -1.0e6f, GRASS, I, 1021, 0);
      turok_grassbake_draw(BIG, &gm, I, 1); turok_grassbake_instance(bmn, bmx, -1.0e6f, BIG, I, 1021, 0);
      { const float a[3] = { 500, 0, 0 }, b[3] = { 820, 0, 320 }, c[3] = { 0, 0, 1000 }, e[3] = { 320, 0, 1320 };
        turok_grassbake_draw(WG, &gm, I, 1); turok_grassbake_instance(a, b, -1.0e6f, WG, I, 1021, 0);
        turok_grassbake_draw(LG, &gm, I, 1); turok_grassbake_instance(c, e, -1.0e6f, LG, I, 1021, 0); }
      turok_grassbake_draw(WWAVE, &wat, I, 0);
      turok_grassbake_draw(FLUSH, &opa, I, 0);
      turok_grassbake_draw(ROCK, &opa, I, 0);
      turok_grassbake_draw(ARCH, &opa, I, 0);
      turok_grassbake_draw(WALL, &opa, I, 0);
      turok_grassbake_draw(WATER, &wat, I, 0);
      turok_grassbake_active(2);
      turok_grassbake_draw(WATER2, &wat, I, 0);
      turok_grassbake_draw(WATER3, &wat, I, 0);
      turok_grassbake_draw(OSOL, &opa, I, 0);
      turok_grassbake_static(0);
      turok_grassbake_static(2);
      turok_grassbake_simple(425); turok_grassbake_active(1);           /* a shotgun-shells pickup */
      turok_grassbake_draw(PICKUP, &opa, I, 0);
      turok_grassbake_static(0);
      turok_grassbake_tour_report(0, 1, 1);
    } else if (g == TUROK_GRASSBAKE_OBJECTS) {
      const float pos[3] = { 220, 0, 65 };
      if (turok_grassbake_object(1, 325, 1, pos)) {                     /* AI_OBJECT_DEVICE_KEYFLOOR */
        const TGfxMaterial sm = mat(TGFX_RM_FOG_SHADE_A_OPA_SURF_RA, TGFX_MF_LIGHTING);
        turok_grassbake_active(1);
        turok_grassbake_draw(SLAB, &sm, I, 0);
        turok_grassbake_object_drawn(1, 1);
      }
      turok_grassbake_objects_report();                                 /* writes the file and exits */
    }
  }
  fprintf(stderr, "the tour never ended\n");
  return 3;
}
'''

fail = 0
def ok(c, what):
    global fail
    print("%-80s %s" % (what, "ok" if c else "FAIL"))
    if not c:
        fail = 1

with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-DTUROK_DEV=1", "-Wall", "-Wno-unused", "-Wno-misleading-indentation",
                        "-I" + str(repo / "port/include"), d + "/t.c", str(repo / "port/host/grass_bake.c"),
                        "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_ground_bake: FAIL (build)"); sys.exit(2)
    env = dict(os.environ, TUROK_GRASS_BAKE=d + "/5.grb@5")
    r = subprocess.run([d + "/t"], capture_output=True, text=True, env=env, timeout=120)
    if r.returncode or not Path(d, "5.grb").exists():
        print(r.stderr[-2000:]); print("test_ground_bake: FAIL (the bake did not write its file)"); sys.exit(1)
    lv = GP.read_grb(d + "/5.grb")

inst = {(round(i["mn"][0]), round(i["mn"][2])): i for i in lv["inst"]}
g, big = inst.get((0, 0)), inst.get((1000, 1000))
ok(g is not None and big is not None and g["w"] == 64, "both grass instances baked; the 320-unit one has a 64 x 64 mask")
W, cell = g["w"], g["size"] / g["w"]
def m(x, z):
    """The mask at world (x, z) (the texel containing it)."""
    tx, tz = int((x - g["x0"]) / cell), int((z - g["z0"]) / cell)
    return g["mask"][tz * W + tx]
ok(all(m(x, z) == 0 for x in range(50, 115, 8) for z in range(50, 115, 8)),
   "covered ground: flush ground 80 wide masks its whole footprint, not a one-texel rim")
ok(m(220, 65) == 0 and m(205, 45) == 0, "a level device (key floor, object phase) masks the grass under its top")
ok(m(200 - 3 * cell - 1, 65) == 255 and m(220, 90 + 3 * cell + 1) == 255,
   "the solid margin is bounded: grass three texels off the slab is full")
ok(m(215, 215) == 255, "a pickup never masks the grass (it is collected)")
ok(m(142, 160) == 0 and m(160, 142) == 0, "a low rock's faces within the blades' reach mask its foot")
ok(m(80, 240) == 255, "an arch's underside (more of the solid above it) masks nothing")
ok(m(300 - 2 * cell, 160) == 255, "a wall beside the grass cuts no bald strip")
under = [m(160, z) for z in (282, 296, 312)]
ok(g["noplane"] == 1 and all(v < 200 for v in under) and under[0] > under[2],
   "wavy water: no plane; texel by texel at the surface's own height, deeper is sparser (%s)" % under)
ok(m(50, 15) == 255, "water from a layer no region shows with the grass never thins it")
ok(m(265, 265) == 255, "a solid from a layer no region shows with the grass never masks it")
wg, lg = inst.get((500, 0)), inst.get((0, 1000))
def mw(x, z):
    tx, tz = int((x - wg["x0"]) / (wg["size"] / wg["w"])), int((z - wg["z0"]) / (wg["size"] / wg["w"]))
    return wg["mask"][tz * wg["w"] + tx]
ok(wg is not None and wg["noplane"] == 1 and 0 < mw(660, 300) < mw(660, 20) < 200,
   "grass wholly under a wavy surface: no plane, the water texel by texel (%s > %s)" % (mw(660, 20), mw(660, 300)))
ok(lg is not None and lg["wy"] < -5e5 and not lg["noplane"] and lg["water_texels"] == 0,
   "grass under only another layer's water has no water at all (no plane, no texel)")
solids = {s["src"]: s for s in lv["solids"]}
ok(any(s["src"] == 3 and s["type"] == 325 and s["texels"] > 0 for s in lv["solids"]),
   "the object phase recorded the device as a solid")
ok(any(o["idx"] == -1 and o["type"] == 425 for o in lv["objects"]) and not any(s["src"] == 2 for s in lv["solids"]),
   "the pickup is in the census, never a solid")
ok(big["w"] == 128 and abs(big["size"] / big["w"] - 7.3125) < 0.01, "a 920-unit instance gets a 128 x 128 mask (7.3-unit texels)")
pak, counts, _ = GP.build([lv], 0x1234)
ok(pak[:8] == b"TUROKGM2" and int.from_bytes(pak[8:12], "little") == 2, "the pack is version 2 (128 x 128 masks: flag 8)")
print("test_ground_bake: FAIL" if fail else "test_ground_bake: PASS")
sys.exit(1 if fail else 0)
