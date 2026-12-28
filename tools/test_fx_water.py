#!/usr/bin/env python3
"""The water's baked reflection (fx_water 3, port/include/turok_fx.h seam 2b): the REAL port/src/effects/fx_water.c compiled on
the host with stubbed neighbours, built as the 3DS build sees them (PLATFORM_3DS). Checks:
  * without a pack fx_water 3 is fx_water 1: the sky in the water draw, no overlay
  * the pack is read at fx_water 3 only, and given up when the setting leaves it
  * every group draws with its own probe's walls, map and capture point; a probe serves the smallest pool at its
    elevation that holds its capture point (a pool smaller than the grid cell keeps its map)
  * the cross-fade: over any water point the groups' weights sum to 1, change without a jump, and the draws, blended in
    their order with alpha = a*w / (1 - a*L), leave each reflection a*w and the water 1 - a
  * groups that share a band warp together, and draw in probe order; the warp flag and its scene copy follow the warp
  * the compiled PICA vertex program against the formulas of seam 2b (map point, fade, alpha, share), over random views
  * the fade: 0 before the ray clears the walls, and no step from one vertex to the next
  * the PICA combiner plan's arithmetic against the same formulas
Exit 0 and "test_fx_water: PASS" when clean."""
import os, re, shutil, subprocess, sys, tempfile
from pathlib import Path
import numpy as np

repo = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(repo / "tools"))
from pica_vsh_equiv import F, Shader
fail = 0
def ok(c, what):
    global fail
    print("%-110s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

fxdir = repo / "port/src/effects"
fx = fxdir / "fx.c"
wr = fxdir / "fx_water.c"

prog = r'''
#define PLATFORM_3DS 1
static int s_tts_w = 400;   /* the render width tgfx_target_size reports; the driver flips 400 <-> 800 (issue #8) */
void tgfx_target_size(int *w, int *h) { *w = s_tts_w; *h = 240; }
#include <stdint.h>
#include <stdbool.h>
typedef int LightSemaphore; typedef int32_t s32;
#define CUR_THREAD_HANDLE 0
#define LightSemaphore_Init(s, a, b) ((void) 0)
#define LightSemaphore_Acquire(s, n) ((void) 0)
#define LightSemaphore_Release(s, n) ((void) 0)
#define svcGetThreadPriority(p, h) ((void) 0)
#define threadCreate(f, a, z, p, c, d) ((void *) 0)
void plat3dsFloatMode(void) {}
#define TUROK_DEV 0
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "../src/effects/fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_heat,
    g_cfg_fx_sunlight, g_cfg_fx_water_warp, g_cfg_fx_grass;
void turok_fx_heat_stage(void) {}
int g_cfg_fx_rays; void turok_fx_rays_mask(void) {} void turok_fx_rays_draw(void) {}
int g_cfg_fx_lights; void turok_fx_light_update(void) {} void turok_fx_light_end_frame(void) {}
void turok_fx_grass_use(int i) { (void) i; } void turok_fx_piece_use(int i) { (void) i; } void turok_fx_heat_use(int i) { (void) i; }
void turok_fx_shadow_end_frame(void) {} void turok_fx_piece_end_frame(void) {}
void turok_fx_heat_end_frame(void) {}
void turok_fx_grass_end_frame(void) {}
void turok_fx_light_level(void) {} void turok_fx_grass_level(int l) { (void) l; }
void turok_sunlight_level(int l, const uint8_t a[3], const uint8_t d[3], const signed char v[3]) { (void) l; (void) a; (void) d; (void) v; }
void turok_fx_round_end_frame(void) {}   /* shadow_round.c */
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float s_eye[3] = { 100, 60, 100 };
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = s_eye[0]; f->eye[1] = s_eye[1]; f->eye[2] = s_eye[2]; f->fwd[2] = 1;
  f->right[0] = 1; f->up[1] = 1; f->heat_fields = 75; f->heat_sub = 0.25f; f->sun_dir[1] = 1; }

static int s_maps, s_released; static uint32_t s_map[128 * 128];
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { if (w != 128 || h != 128 || f != TGFX_TF_RGBA32) return 0;
  memcpy(s_map, t, sizeof s_map); return 100 + ++s_maps; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; s_released++; }
TGfxTex turok_fx_heat_noise_tex(void) { return 9; }
static const char *s_pack; static int s_opened;
int turokFindDataFile(const char *n, char *o, size_t k) { (void)n; if (!s_pack) return 0; s_opened++; snprintf(o, k, "%s", s_pack); return 1; }
uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp, int fx) { (void)v;(void)nv;(void)mat;(void)prim;(void)st;(void)mp; return 0; }
/* the game's water: one pool (elevation 0) over x, z in [-2000, 3000] */
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig) {
  static const float t[2][9] = { { -2000,0,-2000, 3000,0,-2000, 3000,0,3000 }, { -2000,0,-2000, 3000,0,3000, -2000,0,3000 } };
  int i; (void) max; if (sig) *sig = 42; if (!tri) return 0;
  for (i = 0; i < 2; i++) { memcpy(tri + 9 * i, t[i], sizeof t[i]); elev[i] = 0; pool[i] = 0; }
  return 2; }
/* the stage (07's in the real TU) */
static TGfxNativeDraw s_native_draws[64]; static uint32_t s_native_count;
static int s_copies;
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { (void) x0; (void) x1; s_copies++; return ++s_native_count; }
int tgfx_mirror_available(void) { return 1; }
static float s_wide[2] = { 400.0f / 512, 240.0f / 256 }; void tgfx_mirror_scale(const float water[2], float ripple, float k[2]) { k[0] = s_wide[0]; k[1] = s_wide[1]; }
static int s_nat_mp_valid;
uint32_t turok_native_stage_op(uint8_t kind) { (void) kind; return ++s_native_count; }
static int s_wrefl_draws, s_bad_draw, s_warp_draws;
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) {
  (void)m;(void)st;(void)mp;
  if (!(mat->key.flags & TGFX_MF_WREFL) || mat->key.render != TGFX_RM_FX_BLEND) s_bad_draw++;
  if (mat->key.flags & TGFX_MF_WR_WARP) s_warp_draws++;
  if (!(mat->key.flags & TGFX_MF_WR_BAKED) || (mat->key.flags & TGFX_MF_WR_MIRROR)) s_bad_draw++;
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
#include "../../tools/fx_mesh_stub.h"
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) {
  if (m == 1) { *v = src_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
  if (m == 2) { *v = src2_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
  return mesh_kept(m, v, nv, i, ni); }
uint64_t tgfx_mesh_hash(TGfxMesh m) { return m == 1 ? 0x1234 : (m == 2 ? 0x2345 : mesh_kept_hash(m)); }
int tgfx_mesh_is_dynamic(TGfxMesh m) { (void) m; return 0; }
static int s_tess_tris, s_nzero;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  int i; s_tess_tris = ni / 3; for (i = 0; i < nv; i++) if (v[i].cn.rgba[0] + v[i].cn.rgba[1] > 256) s_nzero++; return mesh_keep(v, nv, idx, ni, hsh); }
void tgfx_mesh_release(TGfxMesh m) { (void) m; }
#include "../../tools/fx_slots_stub.h"   /* beside port/include, on the include path */
#include "../../tools/fx_stage_stub.h"
TGfxNativeDraw *turok_stage_record(uint32_t idx1) { return idx1 && idx1 <= s_native_count ? &s_native_draws[idx1 - 1] : NULL; }
void tgfx_mirror_on(const float clip[4], const uint8_t fog[3]) { (void) clip; (void) fog; } void tgfx_mirror_off(void) {}
#include "%E%/fx_sources.c"
#include "%E%/fx_glow.c"
#include "%E%/water.h"
#include "%E%/water_mirror.c"
#include "%E%/water_cube.c"
#include "%E%/fx_water.c"
#include "%E%/fx.c"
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
    d->fx = -1; turok_fx_water_stage(d, s_native_count + 1, mv);
    s_native_count++;
  }
}
static void reset(void) { s_wrefl_draws = s_bad_draw = s_warp_draws = 0; s_copies = 0; s_tess_tris = 0; }
static void synth_probe(int k, float elev, const float cell[4], const float box[4], float top, const float cap[3], int cube)
{   FxwProbe *p = &s_cube.probe[k]; memset(p, 0, sizeof *p);
    p->elev = elev; memcpy(p->cell, cell, sizeof p->cell); memcpy(p->box, box, sizeof p->box);
    p->top = top; memcpy(p->cap, cap, sizeof p->cap); p->map = (TGfxTex) cube; }
int main(int argc, char **argv) {
  const float x0[1] = { 0 }, z0[1] = { 0 };
  turok_fx_water_level(7);
  /* ---- no pack: fx_water 3 is fx_water 1 ---- */
  g_cfg_fx_water = TURFX_WATER_BAKED;
  frame(1, x0, z0, 1); turok_fx_stage_overlays();
  ok(s_water.npool == 1 && s_cube.n == 0 && s_wrefl_draws == 0 && s_copies == 0 && (s_native_draws[0].mat.key.flags & TGFX_MF_WATER),
     "no pack: the sky in the water draw, no overlay (fx_water 1's picture)");
  turok_fx_end_frame(); reset();
  /* ---- a pack written by tools/water_cube_bake.py's layout: read at fx_water 3 only ---- */
  s_pack = argv[1]; g_cfg_fx_water = TURFX_WATER_MIRROR; frame(1, x0, z0, 1); turok_fx_end_frame();
  ok(s_opened == 0 && s_cube.n == 0 && s_maps == 0, "the mirror never opens the pack");
  g_cfg_fx_water = TURFX_WATER_BAKED; frame(1, x0, z0, 1); turok_fx_stage_overlays();
  ok(s_opened == 1 && s_cube.n == 2 && s_maps == 2 && s_cube.probe[0].pool == 0 && s_cube.probe[0].top == 300.0f && s_cube.probe[1].cap[0] == 1500.0f,
     "switched to the baked setting in the level: the pack's two probes are read");
  ok(s_wrefl_draws == 1 && !s_bad_draw && (s_native_draws[0].mat.key.flags & TGFX_MF_WATER), "the map is laid over the sky of the water draw");
  {   /* the last map read: every texel shows the face its direction falls on (each face one colour in the pack) */
      int i, bad = 0, seen = 0;
      for (i = 0; i < 128 * 128; i++) {
        const float a = (((i & 127) + 0.5f) / 64 - 1) * TURFX_WMAP_R, b = (((i >> 7) + 0.5f) / 64 - 1) * TURFX_WMAP_R;
        const float d[3] = { 2 * a, 1 - a * a - b * b, 2 * b }, x = fabsf(d[0]), y = fabsf(d[1]), z = fabsf(d[2]);
        const int f = x >= y && x >= z ? (d[0] < 0) : y >= z ? 2 + (d[1] < 0) : 4 + (d[2] < 0);
        const uint32_t c = s_map[i]; seen |= 1 << f;
        if (abs((int) (c & 255) - (f + 1) * 34) > 8 || (c >> 24) != 255) bad++; }
      ok(!bad && (seen & ~8) == 0x37, "the map holds the cube's faces where their directions fall (all but straight down)"); }
  turok_fx_end_frame(); reset();
  g_cfg_fx_water = TURFX_WATER_MIRROR; frame(1, x0, z0, 1);
  ok(s_cube.n == 0 && s_released == 2, "switched to the mirror: the probes go and their maps are released");
  turok_fx_end_frame();
  s_pack = NULL; reset(); g_cfg_fx_water = TURFX_WATER_BAKED; frame(1, x0, z0, 1); turok_fx_end_frame();
  /* ---- which pool a probe serves ---- */
  {   const float c0[4] = { 0, 0, 1024, 1024 },       b0[4] = { -100, -100, 1100, 1100 },  cp0[3] = { 500, 40, 500 };
      const float c1[4] = { 1024, 0, 2048, 1024 },    b1[4] = { 900, -50, 2100, 1050 },    cp1[3] = { 1500, 40, 400 };
      const float c2[4] = { 0, 0, 1024, 1024 },       b2[4] = { -9999, -9999, 9999, 9999 }, cp2[3] = { 20, 140, 20 };
      const WaterPool small = { 100.0f, { 10.0f, 10.0f, 60.0f, 60.0f } }, big = { 100.0f, { -900.0f, -900.0f, 900.0f, 900.0f } };
      fxw_groups_release(); water_cube_release();
      synth_probe(0, 0.0f, c0, b0, 300.0f, cp0, 7);
      synth_probe(1, 0.0f, c1, b1, 500.0f, cp1, 9);
      synth_probe(2, 100.0f, c2, b2, 9999.0f, cp2, 11);
      s_water.pool[1] = big; s_water.pool[2] = small; s_water.npool = 3; s_cube.n = 3;
      fxw_probe_pools(s_water.pool, s_water.npool);
      ok(s_cube.probe[0].pool == 0 && s_cube.probe[1].pool == 0, "a probe serves the pool at its elevation that holds its capture point");
      ok(s_cube.probe[2].pool == 2, "a pool far smaller than the grid cell keeps its probe (the smallest pool that holds the capture)");
      }
  /* ---- the weights: a partition of unity without a jump; the blended result ---- */
  {   int x, bad_sum = 0, bad_jump = 0, bad_mix = 0; float pw[2] = { -1, -1 };
      for (x = -300; x <= 2300; x += 2) {
        float w[2], l[2], bg = 1.0f, c[2] = { 0, 0 }; const float a = 0.85f; int i, q;
        for (i = 0; i < 2; i++) water_cube_weights(0, i, (float) x, 500.0f, &w[i], &l[i]);
        if (fabsf(w[0] + w[1] - 1.0f) > 1.0e-5f || l[1] != 0.0f || fabsf(l[0] - w[1]) > 1.0e-6f) bad_sum++;
        for (i = 0; i < 2; i++) { if (pw[i] >= 0 && fabsf(w[i] - pw[i]) > 2.1f / FXW_BLEND) bad_jump++; pw[i] = w[i]; }
        for (i = 0; i < 2; i++) { const float al = a * w[i] / (1.0f - a * l[i]); bg *= 1 - al; for (q = 0; q < 2; q++) c[q] *= 1 - al; c[i] += al; }
        if (fabsf(bg - (1 - a)) > 1.0e-4f || fabsf(c[0] - a * w[0]) > 1.0e-4f || fabsf(c[1] - a * w[1]) > 1.0e-4f) bad_mix++; }
      ok(!bad_sum, "across two cells and past the pool's last one: the weights sum to 1");
      ok(!bad_jump, "the weights change without a jump (no edge between two captures)");
      ok(!bad_mix, "drawn in order, each reflection keeps a*w and the water 1 - a (no lighter or darker band)");
      {   float w, l; water_cube_weights(0, 0, 500.0f, 500.0f, &w, &l); ok(w == 1.0f && l == 0.0f, "away from the border a cell has all the weight"); } }
  /* ---- every group draws with its own probe ---- */
  {   const float xa[3] = { 1500, 850, 100 }, za[3] = { 100, 100, 100 };     /* cell 1, the border, cell 0 */
      int i;
      for (i = 0; i < 4; i++) { reset(); frame(3, xa, za, 2); turok_fx_stage_overlays(); if (i < 3) turok_fx_end_frame(); }
      ok(s_water.ngroup == 2 && s_water.nover == 2 && s_bad_draw == 0, "water over two cells and their border: two group draws");
      ok(s_water.over[0].of.cube.map == 7 && s_water.over[1].of.cube.map == 9, "drawn in probe order whatever order the sections came in, each with its own map");
      ok(s_water.over[0].of.cube.cap[0] == 500.0f && s_water.over[1].of.cube.cap[0] == 1500.0f
         && fabsf(s_water.over[0].of.cube.lid[0] - 300.0f * s_water.over[0].of.cube.lid[1]) < 1e-4f && fabsf(s_water.over[1].of.cube.lid[0] - 500.0f * s_water.over[1].of.cube.lid[1]) < 1e-4f
         && memcmp(s_water.over[0].of.cube.box, s_cube.probe[0].box, 16) == 0 && memcmp(s_water.over[1].of.cube.box, s_cube.probe[1].box, 16) == 0,
         "each group: its own probe's capture point, walls and top");
      ok(s_water.group[0].nsec + s_water.group[1].nsec == 4, "the border section is in both groups, the others in one");
      ok(s_nzero == 0, "no vertex carries more than a full weight"); }
  ok(s_copies == 0 && s_warp_draws == 0, "warp off: no scene copy staged, no warp flag");
  turok_fx_end_frame(); reset();
  /* ---- the warp: one cell in its reach ---- */
  g_cfg_fx_water_warp = 1;   /* radius 480: cell 1's water at 1500 is far out of it */
  {   const float xa[2] = { 100, 1500 }, za[2] = { 100, 100 };
      int i;
      for (i = 0; i < 4; i++) { reset(); frame(2, xa, za, 2); turok_fx_stage_overlays(); if (i < 3) turok_fx_end_frame(); }
      ok(s_wrefl_draws == 3 && s_warp_draws == 1 && s_copies == 1 && s_water.over[0].wobble > 0.0f && s_water.group[0].probe == 1 && !s_water.group[0].near_,
         "the warp: the near cell's wobble, one scene copy");
      ok(s_water.over[0].of.cube.map == TGFX_NULL && s_water.over[1].of.cube.map == 7 && s_water.over[2].of.cube.map == 9 && !s_water.over[1].wobble && !s_water.over[2].wobble,
         "and over it both cells' reflections, as without the warp"); }
  turok_fx_end_frame();
  /* ---- the radius follows the render width (issue #8): 2*A*400 = 480 at the panel, 2*A*800 = 960 wide.
     The eye at x 550 puts cell 1's water box 950 units away: past rout (480+384 = 864) at the 400 panel,
     inside rin (960+128 = 1088) at 800. Reverting fxw_warp_radius to the hardcoded 400 makes this FAIL. */
  {   const float xa[2] = { 100, 1500 }, za[2] = { 100, 100 };
      int i;
      s_eye[0] = 550.0f;
      for (i = 0; i < 4; i++) { reset(); frame(2, xa, za, 2); turok_fx_stage_overlays(); if (i < 3) turok_fx_end_frame(); }
      ok(!s_water.group[0].near_ && s_warp_draws == 1,
         "950 away: out of the 480 radius at the 400 panel (only the near cell wobbles)");
      turok_fx_end_frame();
      s_tts_w = 800;
      for (i = 0; i < 4; i++) { reset(); frame(2, xa, za, 2); turok_fx_stage_overlays(); if (i < 3) turok_fx_end_frame(); }
      ok(s_water.group[0].near_ && s_warp_draws >= 2 && s_copies == 1,
         "the wide panel's radius 960: the 950-away cell wobbles too (480 at the 400 panel left it out)");
      turok_fx_end_frame(); s_tts_w = 400; s_eye[0] = 100.0f; }
  printf("test_fx_water(c): %s\n", fail ? "FAIL" : "PASS");
  return fail;
}
'''
import struct
d = tempfile.mkdtemp(prefix="fxwater.")
# a two-probe pack: level 7, signature 42, cells 0 and 1, faces 64 -> 8
face = sum((64 >> k) ** 2 for k in range(4))
rec = lambda cell, box, top, cap, off: struct.pack("<f4f4ff3fIIII", 0.0, *cell, *box, top, *cap, 64, 4, off, face)
body = rec((0, 0, 1024, 1024), (-100, -100, 1100, 1100), 300.0, (500, 40, 500), 184) + rec((1024, 0, 2048, 1024), (900, -50, 2100, 1050), 500.0, (1500, 40, 400), 184 + 6 * face)
blob = b"TRKWCP01" + struct.pack("<IIIIII", 1, 1, 32, 184 + 12 * face, 64, 0) + struct.pack("<iIII", 7, 42, 2, 48) + body
assert len(blob) == 184
# each face one grey, (face + 1) * 34: an ETC1A4 block = 8 bytes of alpha (255), 8 of colour (individual mode, both halves the same)
solid = lambda f: b"\xff" * 8 + bytes(4) + bytes([0, *[(f + 1) * 34] * 3])
Path(d, "w.pak").write_bytes(blob + b"".join(solid(f) * (face // 16) for _ in range(2) for f in range(6)))
src = os.path.join(d, "t.c")
open(src, "w").write(prog.replace("%E%", str(fxdir)))
open(os.path.join(d, "3ds.h"), "w").close()   # its types are the fixture's
r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), "-I", d, src, "-o", os.path.join(d, "t"), "-lm"],
                   capture_output=True, text=True)
if r.returncode != 0:
    print(r.stderr[-3000:]); print("test_fx_water: FAIL (build)"); sys.exit(1)
r = subprocess.run([os.path.join(d, "t"), os.path.join(d, "w.pak")], capture_output=True, text=True)
print(r.stdout, end="")
if r.returncode != 0: fail = 1

# ---- the vertex program ----
picasso = os.environ.get("PICASSO") or shutil.which("picasso") or "/opt/devkitpro/tools/bin/picasso"
try:
    subprocess.run([picasso, "-o", d + "/n.shbin", str(repo / "port/fast3d/shaders/tgfx_native.v.pica")], check=True)
except (OSError, subprocess.CalledProcessError) as e:
    print("test_fx_water: FAIL (picasso: %s)" % e); sys.exit(1)
sh = Shader(d + "/n.shbin")
reg = {typ: r for typ, r, _ in sh.outs}
OFF = dict.fromkeys(("uv_quant", "texgen_en", "light_en", "fog_en", "eye3d", "light_more", "skin_en",
                     "light_baked", "heat_en", "grass_en", "wcopy_en"), False)
def tri(x): return 4 * abs(x - np.floor(x) - .5) - 1
def model(D, W, g):
    # seam 2b in doubles: D = water - eye, W = the water point (y 0), both relative to the group's origin
    R = D * (1, -1, 1); cv = R[1] / np.linalg.norm(D); f = .12 + .88 * (1 - cv) ** 4
    w0 = tri(W[0] * .00137 + W[2] * .00083 + g["ph"]); w1 = tri(-W[0] * .00071 + W[2] * .00149 - 1.37 * g["ph"])
    R = R + 2 * g["tilt"] * R[1] * np.array([w0, 0, w1])
    x0, z0, x1, z1 = g["box"]
    R = np.where(R == 0, 1e-12, R)
    t = min(abs(((x1 if R[0] > 0 else x0) - W[0]) / R[0]), abs(((z1 if R[2] > 0 else z0) - W[2]) / R[2]))
    H = W + R * t; d = H - g["cap"]
    lid = np.clip((g["top"] - H[1]) / (.3 * g["top"]), 0, 1)
    clear = np.clip(g["clear"][0] + g["clear"][1] / (g["w"] * (1 + t)), 0, 1)
    turn = np.clip(R @ d / np.linalg.norm(R) / np.linalg.norm(d) * 2.25 - .585, 0, 1)
    return d, f, lid * clear * turn, H
def rows(g, eye):
    fxr = np.zeros((57, 4))
    fxr[0, :3] = eye; fxr[0, 3] = 900
    fxr[1] = 1e-3, 1e-3, .1, .2
    fxr[2] = 2 * g["tilt"], 0, g["k"], 0; fxr[5, :2] = g["ph"], -1.37 * g["ph"]
    fxr[5, 3], fxr[8, 3] = g["clear"]
    fxr[6, 2:] = g["top"] / (.3 * g["top"]), 1 / (.3 * g["top"])
    fxr[7] = g["box"]; fxr[8, :3] = g["cap"]
    return fxr.astype(F)
rng = np.random.default_rng(5)
worst = np.zeros(3); kept = []
def run(W, eye, g, col):
    attrs = np.zeros((16, 4), F); attrs[:, 3] = 1
    attrs[0, :3] = W; attrs[2] = col[0], col[1], 255, 255
    mvp = np.zeros((4, 4)); mvp[0, 0] = mvp[1, 1] = mvp[2, 2] = 1; mvp[3, 3] = g["w"]      # clip w = g.w wherever the vertex is
    fv = dict(mvp=mvp.astype(F), uvx=np.zeros((3, 4), F), tgv=np.zeros((2, 4), F), lights=np.zeros((9, 4), F), fogv=[np.zeros(4, F)],
              eye=[np.zeros(4, F)], fx=rows(g, eye))
    return sh.run(attrs, fv, dict(OFF, water_en=True, wrefl_en=True, wbaked_en=True))
for i in range(3000):
    g = dict(tilt=.035, ph=rng.uniform(0, 1), k=rng.uniform(.1, .85), top=rng.uniform(100, 700), w=rng.uniform(50, 1500),
             box=np.array([-rng.uniform(200, 900), -rng.uniform(200, 900), rng.uniform(200, 900), rng.uniform(200, 900)]),
             clear=(rng.uniform(-.5, 1.2), rng.uniform(0, 900)))
    W = np.array([rng.uniform(g["box"][0], g["box"][2]), 0, rng.uniform(g["box"][1], g["box"][3])]).round()
    g["cap"] = np.array([W[0] + rng.uniform(-300, 300), 40, W[2] + rng.uniform(-300, 300)])
    eye = W + rng.uniform((-900, 20, -900), (900, 600, 900))
    dd, f, fade, H = model(W - eye, W, g)
    col = [int(rng.integers(0, 256)), 0]; col[1] = int(rng.integers(0, 256 - col[0]))
    o = run(W, eye, g, col); w, L = col[0] / 255, col[1] / 255
    a = g["k"] * f * fade; S = w / max(1 - a * L, 1e-4)
    q = np.linalg.norm(dd) + dd[1]; tc = np.array([dd[0] / 3 + q / 2, q / 2 - dd[2] / 3, q])     # t = 1 - v: the PICA's rows
    worst = np.maximum(worst, [np.linalg.norm(o[reg[3], :3] - tc) / np.linalg.norm(tc), abs(o[reg[2], 0] - g["k"] * f),
                               abs(o[reg[2], 1] - a * S)])
    kept.append(fade)
print("   vertex program against the formulas, worst: map point %.1e, F %.1e, alpha %.1e (fade > 0 in %.0f%%)"
      % (*worst, 100 * np.mean(np.array(kept) > 0)))
ok(worst.max() < 2e-3, "PICA: the compiled program computes the map point, the fade, the alpha and the cell's share")
# the wobble: the copy's texcoord is the pixel's own screen point (homogeneous, so the chip's per-pixel division gives
# it back everywhere between the corners, also from one behind the eye) plus the waves' shift, faded by the distance
worst = np.zeros(2)
for i in range(2000):
    W = np.array([rng.uniform(-900, 900), 0, rng.uniform(-900, 900)]).round(); eye = np.array([rng.uniform(-900, 900), rng.uniform(5, 400), rng.uniform(-900, 900)])
    clip = np.array([rng.uniform(-600, 600), rng.uniform(-600, 600), 1, rng.uniform(-300, 900)]); ph = rng.uniform(0, 1); w = rng.uniform(.05, 1); L = rng.uniform(0, 1 - w)
    attrs = np.zeros((16, 4), F); attrs[:, 3] = 1; attrs[0, :3] = W; attrs[2] = round(255 * w), round(255 * L), 255, 255
    mvp = np.zeros((4, 4)); mvp[:, 3] = clip
    fxr = np.zeros((57, 4)); fxr[0, :3] = eye; fxr[3] = .46875, 0, 0, .46875; fxr[4] = 0, .390625, 0, .609375
    amp = np.array([240 / 256, -240 / 512]) * (i & 1); R = 480; k = 1 / (.4 * R); fxr[5] = *amp, ph, -1.7 * ph; fxr[6, :2] = R * k, k
    fv = dict(mvp=mvp.astype(F), uvx=np.zeros((3, 4), F), tgv=np.zeros((2, 4), F), lights=np.zeros((9, 4), F), fogv=[np.zeros(4, F)], eye=[np.zeros(4, F)], fx=fxr.astype(F))
    o = sh.run(attrs, fv, dict(OFF, water_en=True, wrefl_en=True, wcopy_en=True))
    near = np.clip((R - np.linalg.norm(W - eye)) * k, 0, 1)
    wave = np.array([tri(-W[0] * .0049 + W[2] * .0062 - 1.7 * ph), tri(W[0] * .0071 + W[2] * .0043 + ph)])     # up (s), right (-t)
    tc = np.array([.46875 * (clip[0] + clip[3]), .390625 * clip[1] + .609375 * clip[3]]) + amp * near * wave
    share = min(round(255 * w) / 255 / max(1 - round(255 * L) / 255, 1e-4), 1)
    worst = np.maximum(worst, [np.abs(o[reg[3], :2] - tc).max(), abs(min(o[reg[2], 0], 1) - share)])
    if abs(o[reg[3], 2] - clip[3]) > 1e-3: worst[0] = 9
print("   the wobble against the formulas, worst: texcoord %.1e, share %.1e" % tuple(worst))
ok(worst.max() < 5e-3, "PICA: the wobble's texcoord is the pixel's own point plus the shift, over the clip w")
# the mirror's lookup: the pixel's own screen point, moved to the right by wave 0 and up by wave 1, as gl/02_program.inc has it
worst = 0
for i in range(1000):
    W = np.array([rng.uniform(-900, 900), 0, rng.uniform(-900, 900)]).round(); eye = np.array([rng.uniform(-900, 900), rng.uniform(5, 400), rng.uniform(-900, 900)])
    clip = np.array([rng.uniform(-600, 600), rng.uniform(-600, 600), 1, rng.uniform(-300, 900)]); ph = rng.uniform(0, 1)     # clip x = the panel's y (up), y = -x (left)
    attrs = np.zeros((16, 4), F); attrs[:, 3] = 1; attrs[0, :3] = W; attrs[2] = 255, 0, 255, 255
    mvp = np.zeros((4, 4)); mvp[:, 3] = clip
    fxr = np.zeros((57, 4)); fxr[0] = *eye, 900; fxr[3] = .46875, 0, 0, .5; fxr[4] = 0, .390625, 0, .5
    A = 600; fxr[2, :2] = A / 256, -A / 512; fxr[5, :2] = ph, -1.37 * ph
    fv = dict(mvp=mvp.astype(F), uvx=np.zeros((3, 4), F), tgv=np.zeros((2, 4), F), lights=np.zeros((9, 4), F), fogv=[np.zeros(4, F)], eye=[np.zeros(4, F)], fx=fxr.astype(F))
    o = sh.run(attrs, fv, dict(OFF, water_en=True, wrefl_en=True))
    r0, r1 = tri(W[0] * .00137 + W[2] * .00083 + ph), tri(-W[0] * .00071 + W[2] * .00149 - 1.37 * ph)
    right, up = -clip[1] * 200 + A * r0, clip[0] * 120 + A * r1        # screen pixels x w, from the middle
    worst = max(worst, abs(o[reg[3], 0] - (up / 256 + .5 * clip[3])), abs(o[reg[3], 1] - (-right / 512 + .5 * clip[3])), abs(o[reg[3], 2] - clip[3]))
print("   the mirror against the formulas, worst: texcoord %.1e" % worst)
ok(worst < 5e-3, "PICA: the mirror's two waves move the picture along the axes the GL program moves it")
bad = jump = 0
g = dict(tilt=0., ph=0., k=.85, top=400., w=300., box=np.array([-600., -500., 700., 600.]), cap=np.array([40., 40., -30.]), clear=(1., 0.))
for z in range(-480, 580, 60):
    prev = None
    for x in range(-590, 690, 10):                     # one row of water, the eye fixed above it: steep to grazing
        W = np.array([x, 0., z]); eye = np.array([150., 300., 80.])
        o = run(W, eye, g, (255, 0)); _, f, fade, H = model(W - eye, W, g)
        if H[1] >= g["top"] and o[reg[2], 1] > 1e-6: bad += 1
        if prev is not None and abs(o[reg[2], 1] - prev) > .12: jump += 1
        prev = o[reg[2], 1]
ok(bad == 0, "the picture is gone wherever the ray clears the walls")
ok(jump == 0, "over a sheet of water the fade changes without a jump (at most 0.12 over 10 units)")

# ---- the combiner plan, evaluated ----
t = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
def cut(a, b): i = t.index(a); return t[i:t.index(b, i)]
enums = "/opt/devkitpro/libctru/include/3ds/gpu/enums.h"
tev = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#define BIT(n) (1u << (n))
#include "%ENUMS%"
#include "turok_fx.h"
%DEFS%
static float src(const C3dMatPlan *p, int s, int op, int ch, float t[3][4], const float *prim, const float *konst, const float *prev, int alpha) {
  const float *v = s == GPU_TEXTURE0 ? t[0] : s == GPU_TEXTURE1 ? t[1] : s == GPU_TEXTURE2 ? t[2] : s == GPU_PRIMARY_COLOR ? prim : s == GPU_CONSTANT ? konst : prev;
  if (alpha) { static const int c[8] = { 3, 3, 0, 0, 1, 1, 2, 2 }; return op & 1 ? 1 - v[c[op]] : v[c[op]]; }
  if (op < 2) return op ? 1 - v[ch] : v[ch];
  if (op < 4) return op & 1 ? 1 - v[3] : v[3];
  return op & 1 ? 1 - v[(op - 4) / 4] : v[(op - 4) / 4]; }
static float fn(int f, float a, float b, float c) {
  float r = f == GPU_REPLACE ? a : f == GPU_MODULATE ? a * b : f == GPU_ADD ? a + b : f == GPU_INTERPOLATE ? a * c + b * (1 - c)
          : f == GPU_SUBTRACT ? a - b : f == GPU_MULTIPLY_ADD ? a * b + c : -1;
  return r < 0 ? 0 : (r > 1 ? 1 : r); }
int main(void) {
  int i, k, w, n; float worst = 0;
  for (i = 0; i < 20000; i++) for (w = 0; w < 2; w++) {
    float t[3][4], prim[4], konst[4], prev[4] = { 0 }, out[4]; C3dMatPlan p;
    for (k = 0; k < 4; k++) { t[0][k] = rand() / (float) RAND_MAX; t[1][k] = rand() / (float) RAND_MAX; t[2][k] = rand() / (float) RAND_MAX; prim[k] = rand() / (float) RAND_MAX; konst[k] = rand() / (float) RAND_MAX; }
    memset(&p, 0, sizeof p);
    c3d_fx_plan_wrefl(&p, TGFX_MF_WREFL | (w ? TGFX_MF_WR_WARP : TGFX_MF_WR_BAKED));
    for (n = 0; n < p.nstages; n++) { const C3dTevStage *s = &p.st[n];
      for (k = 0; k < 3; k++) out[k] = fn(s->rgb_func, src(&p, s->rgb_src[0], s->rgb_op[0], k, t, prim, konst, prev, 0), src(&p, s->rgb_src[1], s->rgb_op[1], k, t, prim, konst, prev, 0), src(&p, s->rgb_src[2], s->rgb_op[2], k, t, prim, konst, prev, 0));
      out[3] = fn(s->a_func, src(&p, s->a_src[0], s->a_op[0], 3, t, prim, konst, prev, 1), src(&p, s->a_src[1], s->a_op[1], 3, t, prim, konst, prev, 1), src(&p, s->a_src[2], s->a_op[2], 3, t, prim, konst, prev, 1));
      memcpy(prev, out, sizeof prev); }
    {   const float a = t[0][3] * prim[1];
        for (k = 0; k < 3; k++) { float c = t[0][k] - (1 - prim[0]) * t[1][k] * konst[k], e; if (c < 0) c = 0;
          e = fabsf(prev[k] - (w ? t[0][k] : c)); if (e > worst) worst = e; }
        k = fabsf(prev[3] - (w ? prim[0] : a)) > 1e-5f; if (k) worst = 9; } }
  printf("   the plan against the formulas, worst %.1e\n", worst);
  return worst > 1e-5f; }
'''
defs = cut("enum { C3D_S_UNSUP", ";") + ";\n" + cut("typedef struct {\n    int rgb_func, a_func;", "} C3dTevStage;") + "} C3dTevStage;\n" \
    + cut("typedef struct {\n    int          nstages", "} C3dMatPlan;") + "} C3dMatPlan;\n" + cut("static void c3d_tev_set(", "static void c3d_fx_plan_wrefl(") \
    + t[t.index("static void c3d_fx_plan_wrefl(C3dMatPlan *p, uint32_t flags)\n"):]
defs = defs[:defs.index("\n}\n", defs.index("static void c3d_fx_plan_wrefl(C3dMatPlan *p, uint32_t flags)\n")) + 3]
Path(d, "p.c").write_text(tev.replace("%ENUMS%", enums).replace("%DEFS%", defs))
r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), d + "/p.c", "-o", d + "/p", "-lm"], capture_output=True, text=True)
if r.returncode:
    print(r.stderr[-3000:]); print("test_fx_water: FAIL (plan build)"); sys.exit(1)
r = subprocess.run([d + "/p"], capture_output=True, text=True)
print(r.stdout, end="")
ok(r.returncode == 0, "PICA: the stages give map - (1 - F) sky and the alpha; the wobble the shifted copy and the share")
shutil.rmtree(d)
print("test_fx_water: %s" % ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
