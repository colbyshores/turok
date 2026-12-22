#!/usr/bin/env python3
"""The water look-down pinch fix (port/src/common/09_fxwater.inc): the REAL 08_fx.inc + 09_fxwater.inc compiled on
the host with stubbed neighbours, built as the 3DS build sees them (PLATFORM_3DS). Checks the two fixes:
  * the unified pool proxy: every group of one pool draws with the same proxy box, the same top, the same cube and
    the same capture point (per-probe boxes, tops and captures pinched the reflection at the cell boundaries);
    fxw_pool_proxy_build unions the pool's probes, takes the highest top and the cube of the probe nearest the
    pool's centre, skips probes of another elevation, and keeps the old fallback for a pool no probe serves
  * the fine grid near the eye with the warp OFF: the near test runs whatever fx_water_warp says, the warp flag and
    the warp's scene copy stay gated on the warp, and a pure-C near cell stages no copy
Plus static checks: the stage reads the proxy (no per-probe box/cap left), the cold build is listed in the ARM census.
Exit 0 and "test_fx_water: PASS" when clean."""
import os, re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

fx = repo / "port/src/common/08_fx.inc"
wr = repo / "port/src/common/09_fxwater.inc"
wrt = wr.read_text()
# --- static: the stage draws from the pool proxy, not from the group's own probe ---
ok(wrt.count("s_fxw_pproxy[G->pool]") == 3, "stage: the cube test (x2) and the draw read the pool's unified proxy")
ok("s_fxw_probe[G->probe]" not in wrt, "stage: no per-probe box/top/cube/cap left in the draw path")
ok("fxw_pool_proxy_build" in (repo / "tools/check_fx_arm_ops.sh").read_text(),
   "the ARM census lists fxw_pool_proxy_build (cold)")
ok("if (warp && nf) m.key.flags |= TGFX_MF_WR_WARP;" in wrt and "e->warp[0] = (warp && nf)" in wrt,
   "the warp flag and amplitude stay gated on fx_water_warp even when the fine grid is drawn")

prog = r'''
#define PLATFORM_3DS 1
#define TUROK_DEV 0
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
static const void *s_cur_owner;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_rays, g_cfg_fx_shadows, g_cfg_fx_rays_force, g_cfg_fx_heat, g_cfg_fx_heat_force,
    g_cfg_fx_sunlight, g_cfg_fx_water_warp, g_cfg_fx_water_var, g_cfg_fx_warp_r = 100, g_cfg_fx_grass;
static void turok_fx_heat_stage(void) {}
static void turok_fx_heat_end_frame(void) {}
static void turok_fx_grass_end_frame(void) {}
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float s_eye[3] = { 100, 60, 100 };
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = s_eye[0]; f->eye[1] = s_eye[1]; f->eye[2] = s_eye[2]; f->fwd[2] = 1;
  f->right[0] = 1; f->up[1] = 1; f->heat_fields = 75; f->heat_sub = 0.25f; f->sun_dir[1] = 1; }
float turok_fx_game_ground(float x, float z, int *okp) { (void)x;(void)z; *okp = 0; return 0.0f; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; }
TGfxTex turok_fx_heat_noise_tex(void) { return 9; }
int turokFindDataFile(const char *n, char *o, size_t k) { (void)n;(void)o;(void)k; return 0; }   /* no pack */
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) { (void)v;(void)nv;(void)mat;(void)prim;(void)st;(void)mp; return 0; }
/* the game's water: one pool (elevation 0) over x, z in [-2000, 3000] */
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig) {
  static const float t[2][9] = { { -2000,0,-2000, 3000,0,-2000, 3000,0,3000 }, { -2000,0,-2000, 3000,0,3000, -2000,0,3000 } };
  int i; (void) max; if (sig) *sig = 42; if (!tri) return 0;
  for (i = 0; i < 2; i++) { memcpy(tri + 9 * i, t[i], sizeof t[i]); elev[i] = 0; pool[i] = 0; }
  return 2; }
/* the stage (07's in the real TU) */
typedef struct { TGfxMesh mesh; TGfxMaterial mat; int dyn_off; uint8_t kind; uint8_t screen; float mp[16];
  uint8_t st_fog[4]; int16_t st_fmul, st_foff; uint8_t st_gf, st_df; float st_ao, st_asc, st_arat; int st_afb; } TGfxNativeDraw;
#define TGFX_STAGE_DRAW 0
static TGfxNativeDraw s_native_draws[64]; static uint32_t s_native_count;
static float s_scene_copy_x[2]; static int s_scene_copy_n, s_copies;
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { s_scene_copy_n++; s_copies++; s_scene_copy_x[0] = x0; s_scene_copy_x[1] = x1; return ++s_native_count; }
static int s_wrefl_draws, s_bad_draw, s_warp_draws, s_a_draws; static TGfxMesh s_last_mesh;
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp) {
  (void)st;(void)mp; s_last_mesh = m;
  if (!(mat->key.flags & TGFX_MF_WREFL) || mat->key.render != TGFX_RM_FX_BLEND) s_bad_draw++;
  if (mat->key.flags & TGFX_MF_WR_WARP) s_warp_draws++;
  if (mat->key.flags & TGFX_MF_WR_A) s_a_draws++;
  s_wrefl_draws++; return ++s_native_count; }
/* mesh 1 = a 435-unit square (diagonal 615: n = 8 coarse AND fine, capped); mesh 2 = a 200-unit square
 * (diagonal 283: n = 4 coarse, n = 6 fine: the two grids differ, so the drawn grid is observable) */
static TGfxVtxN64 src_v[4]  = { {0,0,0,1,0,0,{{0}}}, {435,0,0,1,0,0,{{0}}}, {435,0,435,1,0,0,{{0}}}, {0,0,435,1,0,0,{{0}}} };
static TGfxVtxN64 src2_v[4] = { {0,0,0,1,0,0,{{0}}}, {200,0,0,1,0,0,{{0}}}, {200,0,200,1,0,0,{{0}}}, {0,0,200,1,0,0,{{0}}} };
static uint16_t src_i[6] = { 0, 1, 2, 0, 2, 3 };
static float b_mn[3] = { 0, 0, 0 }, b_mx[3] = { 435, 0, 435 };
static float b2_mn[3] = { 0, 0, 0 }, b2_mx[3] = { 200, 0, 200 };
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) {
  if (m == 1) { *mn = b_mn; *mx = b_mx; return 4; }
  if (m == 2) { *mn = b2_mn; *mx = b2_mx; return 4; }
  return 0; }
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) {
  if (m == 1) { *v = src_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
  if (m == 2) { *v = src2_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
  return 0; }
uint64_t tgfx_mesh_hash(TGfxMesh m) { return m == 1 ? 0x1234 : (m == 2 ? 0x2345 : 0); }
static int s_tess_tris;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  (void)v;(void)nv;(void)idx;(void)hsh; s_tess_tris = ni / 3; return 100 + (int) (hsh & 0xFF); }
void tgfx_mesh_release(TGfxMesh m) { (void) m; }
int tgfx_fx_cube_create(int n, int levels, const uint8_t *const chain[6]) { (void)n;(void)levels;(void)chain; return 1; }
void tgfx_fx_cube_release(int c) { (void) c; }
#include "%FX%"
#include "%WR%"
static int fail;
static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
/* one frame: water records (mesh m at world offsets xs[i], zs[i]) through the real classifier */
static void frame(int n, const float *xs, const float *zs, TGfxMesh m) {
  int i; float mv[16];
  s_native_count = 0;
  for (i = 0; i < n; i++) {
    TGfxNativeDraw *d = &s_native_draws[s_native_count];
    memset(d, 0, sizeof *d); memset(mv, 0, sizeof mv);
    mv[0] = mv[5] = mv[10] = mv[15] = 1; mv[12] = xs[i]; mv[14] = zs[i];
    d->mesh = m; d->mat.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; d->dyn_off = -1; memcpy(d->mp, mv, sizeof mv);
    turok_fx_water_stage(&d->mat, m, s_native_count + 1, mv);
    s_native_count++;
  }
}
static void reset(void) { s_wrefl_draws = s_bad_draw = s_warp_draws = s_a_draws = 0; s_copies = 0; s_tess_tris = 0; }
static void synth_probe(int k, float elev, const float cell[4], const float box[4], float top, const float cap[3], int cube)
{   FxwProbe *p = &s_fxw_probe[k]; memset(p, 0, sizeof *p);
    p->elev = elev; memcpy(p->cell, cell, sizeof p->cell); memcpy(p->box, box, sizeof p->box);
    p->top = top; memcpy(p->cap, cap, sizeof p->cap); p->cube = cube; }
int main(void) {
  const float x0[1] = { 0 }, z0[1] = { 0 };
  const float xcell[2] = { 0, 1100 }, zcell[2] = { 0, 0 };
  turok_fx_water_level(7);
  /* ---- the fallback proxy (no pack): the pool's own box, a top fitted to its size ---- */
  g_cfg_fx_water = 2; g_cfg_fx_water_warp = 0; g_cfg_fx_water_var = 0;
  frame(1, x0, z0, 1); turok_fx_stage_overlays();
  ok(s_fxw_npool == 1 && s_fxw_nprobe == 0 && s_fxw_pack_missing, "one pool, no pack: the level update ran");
  ok(s_fxw_pproxy[0].cube == 0 && s_fxw_pproxy[0].box[0] == -2000.0f && s_fxw_pproxy[0].box[2] == 3000.0f
     && s_fxw_pproxy[0].top == 1600.0f, "no probe: the proxy is the pool's box with the fitted top (the old fallback)");
  turok_fx_end_frame(); reset();
  /* ---- fxw_pool_proxy_build: union, highest top, the cube nearest the pool's centre, elevation respected ---- */
  {   const float c0[4] = { -512, -512, 512, 512 },   b0[4] = { -600, -600, 600, 600 },   cp0[3] = { 10, 40, -10 };
      const float c1[4] = { 512, -512, 1536, 512 },   b1[4] = { 400, -700, 1700, 700 },   cp1[3] = { 900, 40, 800 };
      const float c2[4] = { 0, 0, 100, 100 },         b2[4] = { -9999, -9999, 9999, 9999 }, cp2[3] = { 0, 0, 0 };
      synth_probe(0, 0.0f, c0, b0, 300.0f, cp0, 7);
      synth_probe(1, 0.0f, c1, b1, 500.0f, cp1, 9);          /* its capture sits nearer the pool centre (500,500) */
      synth_probe(2, 100.0f, c2, b2, 9999.0f, cp2, 11);      /* another elevation: never serves this pool */
      s_fxw_nprobe = 3;
      fxw_pool_proxy_build();
      ok(s_fxw_pproxy[0].box[0] == -600.0f && s_fxw_pproxy[0].box[1] == -700.0f
         && s_fxw_pproxy[0].box[2] == 1700.0f && s_fxw_pproxy[0].box[3] == 700.0f,
         "the proxy box is the union of the pool's probes (the other elevation's box excluded)");
      ok(s_fxw_pproxy[0].top == 500.0f, "the proxy top is the highest of the pool's probes");
      ok(s_fxw_pproxy[0].cube == 9 && s_fxw_pproxy[0].cap[0] == 900.0f && s_fxw_pproxy[0].cap[2] == 800.0f,
         "one shared capture: the cube of the probe nearest the pool's centre");
  }
  /* ---- every group of the pool draws with the same proxy (the pinch is gone at the cell boundary) ---- */
  g_cfg_fx_water_var = TURFX_WVAR_C;
  frame(2, xcell, zcell, 1); turok_fx_stage_overlays();
  ok(s_fxw_ngroup == 2 && s_fxw_draw_n == 2 && s_bad_draw == 0, "two cells of one pool: two group draws");
  ok(s_fxw_draw[0].plane[1] == s_fxw_draw[1].plane[1] && memcmp(s_fxw_draw[0].box, s_fxw_draw[1].box, sizeof s_fxw_draw[0].box) == 0,
     "both groups ray-cast the SAME proxy box and top (continuous H across the boundary)");
  ok(s_fxw_draw[0].cube == 9 && s_fxw_draw[0].cube == s_fxw_draw[1].cube
     && memcmp(s_fxw_draw[0].cap, s_fxw_draw[1].cap, sizeof s_fxw_draw[0].cap) == 0 && s_fxw_draw[1].cap[3] == 1.0f,
     "both groups sample the SAME cube from the SAME capture point (pure C has no seam)");
  ok(s_copies == 0, "pure C near, warp off: no scene copy staged");
  turok_fx_end_frame(); reset();
  g_cfg_fx_water_var = TURFX_WVAR_CA;
  frame(2, xcell, zcell, 1); turok_fx_stage_overlays();
  ok(s_copies == 1 && s_a_draws == 2, "C+A still stages the one shared copy");
  turok_fx_end_frame(); reset();
  /* ---- the fine grid near the eye with the warp OFF (mesh 2: coarse n = 4, fine n = 6) ---- */
  s_eye[0] = 2100; s_eye[2] = 2100;                          /* a fresh pair of cells around the new eye */
  {   const float xn[1] = { 2100 }, zn[1] = { 2100 }, xf[1] = { -1500 }, zf[1] = { -1500 };
      frame(1, xn, zn, 2); turok_fx_stage_overlays();
      ok(s_wrefl_draws == 1 && s_tess_tris == 72, "warp off, near: the fine 48-unit grid (n = 6, 2 x 36 tris)");
      ok(s_warp_draws == 0, "warp off, near: the fine grid draws WITHOUT the warp flag");
      turok_fx_end_frame(); reset();
      frame(1, xf, zf, 2); turok_fx_stage_overlays();
      ok(s_wrefl_draws == 1 && s_tess_tris == 32, "warp off, far (over R + 384): the coarse 80-unit grid (n = 4)");
      turok_fx_end_frame(); reset();
      /* the warp on still warps the near cell (and stages its copy) */
      g_cfg_fx_water_warp = 1;
      frame(1, xn, zn, 2); turok_fx_stage_overlays();   /* the fine mesh is already built: no rebuild, no new tris */
      ok(s_wrefl_draws == 1 && s_warp_draws == 1 && s_copies == 1, "warp on, near: the fine grid warps and stages its copy");
      turok_fx_end_frame(); reset();
      g_cfg_fx_water_warp = 0; }
  printf("test_fx_water(c): %s\n", fail ? "FAIL" : "PASS");
  return fail;
}
'''
d = tempfile.mkdtemp(prefix="fxwater.")
src = os.path.join(d, "t.c")
open(src, "w").write(prog.replace("%FX%", str(fx)).replace("%WR%", str(wr)))
r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), src, "-o", os.path.join(d, "t"), "-lm"],
                   capture_output=True, text=True)
if r.returncode != 0:
    print(r.stderr[-3000:]); print("test_fx_water: FAIL (build)"); sys.exit(1)
r = subprocess.run([os.path.join(d, "t")], capture_output=True, text=True)
print(r.stdout, end="")
if r.returncode != 0: fail = 1
print("test_fx_water: %s" % ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
