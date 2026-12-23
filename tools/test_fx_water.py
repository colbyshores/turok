#!/usr/bin/env python3
"""The water reflection's probes (port/src/common/09_fxwater.inc): the REAL 08_fx.inc + 09_fxwater.inc compiled on the
host with stubbed neighbours, built as the 3DS build sees them (PLATFORM_3DS). One cube for a whole pool bent the
reflection inward at an angle (median 69 of 400 px off a true mirror; a cell's own probe: 4). Checks:
  * every group draws with its own probe's box, top, cube and capture point; a probe serves the smallest pool at its
    elevation that holds its capture point (a pool smaller than the grid cell keeps its cube); a pool without probes
    keeps the fitted box
  * the cross-fade: over any water point the groups' weights sum to 1, change without a jump, and the draws, blended in
    their order with alpha = a*w / (1 - a*L), leave each reflection a*w and the water 1 - a
  * groups that share a band warp together, and draw in probe order
  * the fine grid near the eye with the warp OFF; the warp flag and its scene copy stay gated on the warp
Plus static checks on the two backends and the ARM census. Exit 0 and "test_fx_water: PASS" when clean."""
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
pica = (repo / "port/fast3d/shaders/tgfx_native.v.pica").read_text()
gl = (repo / "port/src/gl/02_program.inc").read_text()
c3d = (repo / "port/src/c3d/12_fx.inc").read_text()
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
# --- static ---
ok("fxw_probe_pools" in (repo / "tools/check_fx_arm_ops.sh").read_text(), "the ARM census lists fxw_probe_pools (cold)")
ok("if (warps) m.key.flags |= TGFX_MF_WR_WARP;" in wrt and "e->warp[0] = warps ?" in wrt,
   "the warp flag and amplitude follow the pool's warp (fx_water_warp and a cell in reach)")
ok("e->fx[7][3] = warp ? 0.0f : 1.0f;" in c3d and "e->fx[8][3] = w->strength;" in c3d and "mul r12.xy, inv255.xy, incn.xy" in pica,
   "PICA: the vertex weight, the strength and the no-warp switch reach the shader")
ok(plan.count("GPU_REPLACE, GPU_PRIMARY_COLOR, GPU_TEVOP_A_SRC_B, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al);") == 2,
   "PICA: a warping draw's alpha is the group's share (r4.z), not 1")
ok("a * v_fxa.z / max(1.0 - a * v_fxr.z, 1.0e-4)" in gl and "v_fxa.z / max(1.0 - v_fxr.z, 1.0e-4)" in gl,
   "GL: the same two alphas")
ok(re.search(r"#define FX_GL_CUBE_MAX 48\b", (repo / "port/src/gl/09_fx.inc").read_text()) and "#define FXW_PROBE_MAX 48" in wrt
   and "#define C3D_FX_CUBE_MAX 48" in c3d, "both backends hold a cube for every probe a level can have")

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
static int s_tess_tris, s_nzero;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  int i; (void)idx;(void)hsh; s_tess_tris = ni / 3; for (i = 0; i < nv; i++) if (v[i].cn.rgba[0] + v[i].cn.rgba[1] > 256) s_nzero++; return 100 + (int) (hsh & 0xFF); }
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
  ok(s_fxw_ngroup == 1 && s_fxw_group[0].probe == -1 && s_fxw_draw[0].cube == 0 && s_fxw_draw[0].box[0] == -2000.0f
     && s_fxw_draw[0].box[2] == 3000.0f && s_fxw_draw[0].plane[1] == 1600.0f, "no probe: the pool's box with the fitted top, no cube");
  turok_fx_end_frame(); reset();
  /* ---- which pool a probe serves ---- */
  {   const float c0[4] = { 0, 0, 1024, 1024 },       b0[4] = { -100, -100, 1100, 1100 },  cp0[3] = { 500, 40, 500 };
      const float c1[4] = { 1024, 0, 2048, 1024 },    b1[4] = { 900, -50, 2100, 1050 },    cp1[3] = { 1500, 40, 400 };
      const float c2[4] = { 0, 0, 1024, 1024 },       b2[4] = { -9999, -9999, 9999, 9999 }, cp2[3] = { 20, 140, 20 };
      const FxwPool small = { 100.0f, { 10.0f, 10.0f, 60.0f, 60.0f } }, big = { 100.0f, { -900.0f, -900.0f, 900.0f, 900.0f } };
      synth_probe(0, 0.0f, c0, b0, 300.0f, cp0, 7);
      synth_probe(1, 0.0f, c1, b1, 500.0f, cp1, 9);
      synth_probe(2, 100.0f, c2, b2, 9999.0f, cp2, 11);
      s_fxw_pool[1] = big; s_fxw_pool[2] = small; s_fxw_npool = 3; s_fxw_nprobe = 3;
      fxw_probe_pools();
      ok(s_fxw_probe[0].pool == 0 && s_fxw_probe[1].pool == 0, "a probe serves the pool at its elevation that holds its capture point");
      ok(s_fxw_probe[2].pool == 2, "a pool far smaller than the grid cell keeps its probe (the smallest pool that holds the capture)");
      fxw_groups_release(); }
  /* ---- the weights: a partition of unity without a jump; the blended result ---- */
  {   int x, bad_sum = 0, bad_jump = 0, bad_mix = 0; float pw[2] = { -1, -1 };
      for (x = -300; x <= 2300; x += 2) {
        float w[2], l[2], bg = 1.0f, c[2] = { 0, 0 }; const float a = 0.85f; int i, q;
        for (i = 0; i < 2; i++) fxw_weights(0, i, (float) x, 500.0f, &w[i], &l[i]);
        if (fabsf(w[0] + w[1] - 1.0f) > 1.0e-5f || l[1] != 0.0f || fabsf(l[0] - w[1]) > 1.0e-6f) bad_sum++;
        for (i = 0; i < 2; i++) { if (pw[i] >= 0 && fabsf(w[i] - pw[i]) > 0.05f) bad_jump++; pw[i] = w[i]; }
        for (i = 0; i < 2; i++) { const float al = a * w[i] / (1.0f - a * l[i]); bg *= 1 - al; for (q = 0; q < 2; q++) c[q] *= 1 - al; c[i] += al; }
        if (fabsf(bg - (1 - a)) > 1.0e-4f || fabsf(c[0] - a * w[0]) > 1.0e-4f || fabsf(c[1] - a * w[1]) > 1.0e-4f) bad_mix++; }
      ok(!bad_sum, "across two cells and past the pool's last one: the weights sum to 1");
      ok(!bad_jump, "the weights change without a jump (no edge between two captures)");
      ok(!bad_mix, "drawn in order, each reflection keeps a*w and the water 1 - a (no lighter or darker band)");
      {   float w, l; fxw_weights(0, 0, 500.0f, 500.0f, &w, &l); ok(w == 1.0f && l == 0.0f, "away from the border a cell has all the weight"); } }
  /* ---- every group draws with its own probe ---- */
  g_cfg_fx_water_var = TURFX_WVAR_C;
  {   const float xa[3] = { 1500, 850, 100 }, za[3] = { 100, 100, 100 };     /* cell 1, the border, cell 0 */
      int i;
      for (i = 0; i < 4; i++) { reset(); frame(3, xa, za, 2); turok_fx_stage_overlays(); if (i < 3) turok_fx_end_frame(); }
      ok(s_fxw_ngroup == 2 && s_fxw_draw_n == 2 && s_bad_draw == 0, "water over two cells and their border: two group draws");
      ok(s_fxw_draw[0].cube == 7 && s_fxw_draw[1].cube == 9, "drawn in probe order whatever order the sections came in, each with its own cube");
      ok(s_fxw_draw[0].cap[0] == 500.0f && s_fxw_draw[1].cap[0] == 1500.0f && s_fxw_draw[0].plane[1] == 300.0f && s_fxw_draw[1].plane[1] == 500.0f
         && memcmp(s_fxw_draw[0].box, s_fxw_probe[0].box, 16) == 0 && memcmp(s_fxw_draw[1].box, s_fxw_probe[1].box, 16) == 0,
         "each group: its own probe's capture point, box and top");
      ok(s_fxw_group[0].nsec + s_fxw_group[1].nsec == 4, "the border section is in both groups, the others in one");
      ok(s_nzero == 0, "no vertex carries more than a full weight"); }
  ok(s_copies == 0, "pure C near, warp off: no scene copy staged");
  turok_fx_end_frame(); reset();
  g_cfg_fx_water_var = TURFX_WVAR_CA;
  frame(2, xcell, zcell, 1); turok_fx_stage_overlays();
  ok(s_copies == 1 && s_a_draws == s_wrefl_draws && s_a_draws == 2, "C+A still stages the one shared copy");
  turok_fx_end_frame(); reset();
  /* ---- the fine grid near the eye with the warp OFF (mesh 2: coarse n = 4, fine n = 6) ---- */
  s_fxw_nprobe = 0; fxw_groups_release();                    /* a pool without probes: one group per grid cell */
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
