#!/usr/bin/env python3
"""Graphics effects, the shared seams: the REAL port/src/effects/ fx.c, fx_sources, fx_glow, fx_water and shadow_round compiled on the host with stubbed
neighbours (the mesh bounds, the game view, the dynamic stage), plus the gate lines of the stage that call it.

Classes guarded:
  * water surface   - the classifier flags exactly the flat translucent world sections (world-space
                      flatness through the modelview, any of the six translucent world render modes), never an
                      opaque, small or sloped one; the side table hands every flagged record its own model rows
                      in stream order and a record without an entry gets none.
  * sky plane       - the shared texcoord affine reproduces CScene__DrawSky's own formula
                      ((p - eye/2 + scroll) * 16384/far * scale), modulo whole texture repeats, on both v
                      conventions.
  * off == absent   - every stage/replay call site is gated by its toggle (source scan of 07_stage_replay.inc),
                      and the overlay point with every toggle 0 stages nothing and reads no game state.
  * source list     - see the glow step: emissive classification, merge, cap, nearest-first.
  * preset row      - the EFFECTS preset is derived from the rows (never stored): every preset round-trips, a
                      changed row reads custom, activate cycles off/low/medium/high and leaves custom to off."""
import subprocess, sys, tempfile, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fxdir = repo / "port/src/effects"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-70s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

# --- source scan: every effect entry point in the stage/replay path sits behind its toggle ---
hooks = (fxdir / "fx.h").read_text(); hooks = hooks[hooks.index("inline void turok_fx_world_draw("):]; hooks = hooks[:hooks.index("\n}\n")]
ok(stage.count("turok_fx_world_draw(d, ") == 2 and "    if (g_fx_gate.mirror) return;\n    if (" in hooks, "both mesh stage paths offer the draw to the effects, none of the mirrored walk")
ok("if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(d->mat.key.render)) turok_fx_water_stage(" in hooks,
   "the water classifier runs only under fx_water / fx_water_warp")
ok("if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_WATER)" in stage,
   "replay reaches the water's table only for a flagged record")
for fn in re.findall(r"^.*turok_fx_(?:gather|shadow|light|grass)\w*\(.*$", stage + hooks, re.M):
    if "static" in fn: continue
    ok(re.search(r"if \(+(g_cfg_fx_\w+|g_fx_gate\.\w+)", fn) is not None, "gated: " + fn.strip()[:60])

prog = r'''
/* fx_water.c whole, built as the 3DS build sees it; its reflections have their own fixtures (test_fx_water.py, test_fx_wrefl.py) */
#define PLATFORM_3DS 1
void tgfx_target_size(int *w, int *h) { *w = 400; *h = 240; }   /* the 3DS panel: the render width the water warp threshold reads (issue #8) */
#define TUROK_DEV 0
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
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "../src/effects/fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_sunlight;
int g_cfg_fx_heat, g_cfg_fx_water_warp, g_cfg_fx_grass;
/* the heat warp (fx_heat.c) has its own fixture, tools/test_fx_heat.py */
void turok_fx_heat_stage(void) {}
int g_cfg_fx_rays; void turok_fx_rays_mask(void) {} void turok_fx_rays_draw(void) {}   /* tools/test_fx_rays.py */
int g_cfg_fx_lights; void turok_fx_light_update(void) {} void turok_fx_light_end_frame(void) {}   /* tools/test_fx_light.py */
void turok_fx_grass_use(int i) { (void) i; } void turok_fx_piece_use(int i) { (void) i; } void turok_fx_heat_use(int i) { (void) i; }
void turok_fx_shadow_end_frame(void) {} void turok_fx_piece_end_frame(void) {}   /* tools/test_fx_shadow.py */
void turok_fx_heat_end_frame(void) {}
/* the grass (fx_ground.c): tools/test_fx_grass.py */
void turok_fx_grass_end_frame(void) {}
void turok_fx_light_level(void) {} void turok_fx_grass_level(int l) { (void) l; }
void turok_sunlight_level(int l, const uint8_t a[3], const uint8_t d[3], const signed char v[3]) { (void) l; (void) a; (void) d; (void) v; }
static TGfxDrawState s_frame_state;
static void turok_nmtx_mul(float *out, const float *a, const float *b) { float t[16]; int i, j;
  for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) t[i*4+j] = a[i*4]*b[j] + a[i*4+1]*b[4+j] + a[i*4+2]*b[8+j] + a[i*4+3]*b[12+j];
  memcpy(out, t, sizeof t); }
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
/* mesh bounds: mesh 1 = 878 x 27 x 878 (the 1105 river tile), 2 = a 40-unit cube, 3 = 878 x 300 x 878 */
static float b_mn[3] = {0,0,0}, b_mx[3];
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) {
  if (m == 1) { b_mx[0] = 878; b_mx[1] = 27; b_mx[2] = 878; }
  else if (m == 2) { b_mx[0] = 40; b_mx[1] = 40; b_mx[2] = 40; }
  else if (m == 3) { b_mx[0] = 878; b_mx[1] = 300; b_mx[2] = 878; }
  else return 0;
  *mn = b_mn; *mx = b_mx; return 4; }
static int s_view_calls;
void turok_fx_game_view(TurokFxFrame *f) { s_view_calls++; f->eye[0] = 1000; f->eye[1] = 200; f->eye[2] = -500;
  f->fwd[2] = -1; f->right[0] = 1; f->up[1] = 1; }
static int s_staged;
uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp, int fx) { (void)v;(void)mat;(void)prim;(void)st;(void)mp; s_staged += nv; return 1; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; }

int turokFindDataFile(const char *n, char *o, size_t k) { (void)n;(void)o;(void)k; return 0; }
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig) { (void)tri;(void)elev;(void)pool;(void)max;(void)sig; return -1; }
int tgfx_mirror_available(void) { return 0; }
void tgfx_mirror_scale(const float water[2], float ripple, float k[2]) { k[0] = k[1] = 1.0f; }
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) { (void)m;(void)v;(void)nv;(void)i;(void)ni; return 0; }
uint64_t tgfx_mesh_hash(TGfxMesh m) { (void)m; return 0; }
int tgfx_mesh_is_dynamic(TGfxMesh m) { (void)m; return 0; }
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *i, int ni, uint64_t h) { (void)v;(void)nv;(void)i;(void)ni;(void)h; return 0; }
void tgfx_mesh_release(TGfxMesh m) { (void)m; }
static TGfxNativeDraw s_native_draws[1]; static uint32_t s_native_count; static int s_nat_mp_valid;
uint32_t turok_native_stage_op(uint8_t kind) { (void)kind; return 0; }
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { (void)x0;(void)x1; return 0; }
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) { (void)m;(void)mat;(void)st;(void)mp; return 0; }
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
#include "%E%/shadow_round.c"
#include "%E%/fx.c"
static int last_fx;
static void water(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv) { TGfxNativeDraw d; memset(&d, 0, sizeof d); d.mesh = m; d.mat = *mat; d.fx = -1; turok_fx_water_stage(&d, idx1, mv); *mat = d.mat; last_fx = d.fx; }
static int fail;
static void ok(int c, const char *w) { printf("%-70s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static void mv_scale_translate(float *mv, float sx, float sy, float sz, float tx, float ty, float tz) {
  memset(mv, 0, 16 * sizeof(float)); mv[0] = sx; mv[5] = sy; mv[10] = sz; mv[15] = 1; mv[12] = tx; mv[13] = ty; mv[14] = tz; }
int main(void) {
  TGfxMaterial m; float mv[16], rot[16]; int i;
  memset(&m, 0, sizeof m);
  /* ---- water classifier ---- */
  mv_scale_translate(mv, 0.35f, 0.35f, 0.35f, 100, -50, 900);
  g_cfg_fx_water = TURFX_WATER_SKY;
  m.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; water(&m, 1, 10, mv);
  ok((m.key.flags & TGFX_MF_WATER) && s_water.n == 1, "1105 river tile (rm 1, 878x27x878 at 0.35) is water");
  for (i = 0; i < 3; i++) ok(s_water.draw[0].model[i][i] == 0.35f, "model row diagonal");
  ok(s_water.draw[0].model[0][3] == 100 && s_water.draw[0].model[1][3] == -50 && s_water.draw[0].model[2][3] == 900,
     "model rows carry the translation");
  m.key.flags = 0; m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; water(&m, 1, 11, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "opaque section is not water");
  m.key.flags = 0; m.key.render = TGFX_RM_XLU_SURF; water(&m, 2, 12, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "small translucent section is not water");
  m.key.flags = 0; water(&m, 3, 13, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "tall translucent section is not water");
  /* the flat tile stood on its edge by the modelview: world-space flatness decides, not object space */
  memset(rot, 0, sizeof rot); rot[0] = 1; rot[6] = 1; rot[9] = 1; rot[15] = 1;   /* y <-> z */
  m.key.flags = 0; m.key.render = TGFX_RM_PASS_XLU_SURF; water(&m, 1, 14, rot);
  ok(!(m.key.flags & TGFX_MF_WATER), "a vertical flat section (a window) is not water");
  m.key.flags = 0; m.key.render = TGFX_RM_XLU_INTER; water(&m, 1, 20, mv);
  ok(m.key.flags & TGFX_MF_WATER, "second water record");
  ok(last_fx == 1, "its record names entry 1");
  /* ---- replay: the parameters of a record ---- */
  { TGfxNativeDraw d; memset(&d, 0, sizeof d); d.mat.key.flags = TGFX_MF_WATER; d.fx = -1;
    ok(!turok_fx_params(&d) && g_turok_fx_water_cur == NULL, "a record without an entry: none");
    d.fx = 0; ok(turok_fx_params(&d) && g_turok_fx_water_cur == &s_water.draw[0], "entry 0");
    d.fx = 1; ok(turok_fx_params(&d) && g_turok_fx_water_cur == &s_water.draw[1], "entry 1");
    turok_fx_params_done(); ok(g_turok_fx_water_cur == NULL, "gone after the draw"); }
  /* ---- side table cap ---- */
  for (i = 0; i < 80; i++) { m.key.flags = 0; m.key.render = TGFX_RM_XLU_SURF; water(&m, 1, 100 + i, mv); }
  ok(s_water.n == TURFX_WATER_MAX && s_water.refused == 80 - (TURFX_WATER_MAX - 2), "side table caps and counts refusals");
  ok(!(m.key.flags & TGFX_MF_WATER), "a refused record is not flagged (no entry -> no reflection)");
  turok_fx_end_frame();
  ok(s_water.n == 0 && g_turok_fx_water_cur == NULL, "frame boundary empties the table");
  /* ---- sky affine == CScene__DrawSky's texcoord ---- */
  { TGfxMaterial sky; float aff[4], aff3[4]; int k, bad = 0; const float far = 640.0f;
    memset(&sky, 0, sizeof sky); sky.tex = 9; sky.tex_scale_s = 1.0f / 32768.0f; sky.tex_scale_t = 1.0f / 16384.0f;
    sky.key.combine = TGFX_CC_MODULATERGB;
    g_turok_fx.view_valid = 0; turok_fx_sky_publish(&sky, 1234.5f, -77.25f, 700.0f, far);
    ok(g_turok_fx.sky_valid && g_turok_fx.sky_tint[0] == 1.0f, "sky published (white tint for MODULATERGB)");
    turok_fx_sky_affine(1.0f, 1.0f, 0, aff);
    turok_fx_sky_affine(0.5f, 0.25f, 1, aff3);
    for (k = 0; k < 50; k++) {
      float px = (float) (k * 613 % 4000) - 2000.0f, pz = (float) (k * 377 % 4000) - 2000.0f;
      float rs = (px - 0.5f * g_turok_fx.eye[0] + 1234.5f) * (16384.0f / far) * sky.tex_scale_s;
      float rt = (pz - 0.5f * g_turok_fx.eye[2] - 77.25f) * (16384.0f / far) * sky.tex_scale_t;
      float us = px * aff[0] + aff[2], ut = pz * aff[1] + aff[3];
      float ds = (rs - us) - floorf(rs - us + 0.5f), dt = (rt - ut) - floorf(rt - ut + 0.5f);
      float vs = px * aff3[0] + aff3[2], vt = pz * aff3[1] + aff3[3];          /* padded + PICA v flip */
      float es = (rs * 0.5f - vs) - floorf(rs * 0.5f - vs + 0.5f), et = ((1.0f - rt * 0.25f) - vt) - floorf((1.0f - rt * 0.25f) - vt + 0.5f);
      if (fabsf(ds) > 1e-3f || fabsf(dt) > 1e-3f || fabsf(es) > 1e-3f || fabsf(et) > 1e-3f) bad++; }
    ok(bad == 0, "sky affine == DrawSky texcoord (mod 1), GL and PICA conventions");
    ok(fabsf(g_turok_fx.eye[0] * aff[0] + aff[2]) < 1.0f && fabsf(g_turok_fx.eye[2] * aff[1] + aff[3]) < 1.0f,
       "the eye's own texcoord is in [0,1) (small numbers for f24)");
    turok_fx_end_frame(); ok(g_turok_fx.sky_valid == 1, "sky survives one frame boundary (draws replayed before DrawSky)");
    turok_fx_end_frame(); ok(g_turok_fx.sky_valid == 0, "and not two");
  }
  /* ---- off == absent: the overlay point with every toggle 0 ---- */
  g_cfg_fx_water = g_cfg_fx_glow = g_cfg_fx_shadows = 0;
  s_view_calls = 0; s_staged = 0; turok_fx_stage_overlays();
  ok(s_view_calls == 0 && s_staged == 0, "all toggles 0: the overlay point stages nothing and reads nothing");
  /* ---- source list (glow / heat / light consumers) ---- */
  { TGfxMaterial pm; TGfxVtxDyn q[6]; int n, k; const TurokFxSource *src;
    memset(&pm, 0, sizeof pm); pm.key.render = TGFX_RM_ZB_CLD_SURF; pm.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
    pm.prim[0] = pm.prim[1] = pm.prim[2] = 255; pm.prim[3] = 200; pm.env[0] = 247; pm.env[1] = 203; pm.env[2] = 0;
    { uint8_t c[3]; ok(turok_fx_emissive(&pm, c) && c[0] > 240 && c[2] < 100, "flame colour pair (PRIM 255 / ENV 247,203,0) is a source");
      TGfxMaterial sm = pm; sm.prim[0] = 173; sm.prim[1] = 173; sm.prim[2] = 156; sm.env[0] = 140; sm.env[1] = 139; sm.env[2] = 113;
      ok(!turok_fx_emissive(&sm, c), "smoke (173,173,156 / 140,139,113) is not");
      sm = pm; sm.env[0] = 114; sm.env[1] = 114; sm.env[2] = 86; ok(!turok_fx_emissive(&sm, c), "dust ENV 114,114,86 is not");
      sm = pm; sm.env[0] = 120; sm.env[1] = 0; sm.env[2] = 0; ok(!turok_fx_emissive(&sm, c), "dark red (blood) is not");
      sm = pm; sm.prim[3] = 10; ok(!turok_fx_emissive(&sm, c), "a faded flame is not");
      sm = pm; sm.key.render = TGFX_RM_PASS_XLU_SURF; ok(!turok_fx_emissive(&sm, c), "a world render mode is not a source (XLU_SURF became glowable with the pillar classes: 653d5bfa)"); }
    memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
    /* a camera at the stub eye (1000,200,-500) looking down +x (row-vector clip = world * P) */
    memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
    s_nmtx_proj[3] = 1.0f; s_nmtx_proj[15] = -1000.0f;              /* w = x - 1000 */
    s_nmtx_proj[8] = -1.0f; s_nmtx_proj[12] = -500.0f;              /* x = -(z + 500) */
    s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -200.0f;               /* y = y - 200 */
    s_nmtx_proj[2] = 0.5f; s_nmtx_proj[14] = -500.0f;
    g_turok_fx.view_valid = 0; s_src.n = 0; s_src.finished = 0;
    g_cfg_fx_glow = 1;   /* the gather classifies per toggle: emissive -> GLOW|LIGHT only while fx_glow is on */
    #define QUAD(cx, cy, cz, r) do { int _i; for (_i = 0; _i < 6; _i++) { q[_i].x = (cx) + ((_i == 1 || _i == 2 || _i == 4) ? (r) : -(r)); \
        q[_i].y = (cy) + ((_i >= 2 && _i != 3) ? (r) : -(r)); q[_i].z = (cz); } } while (0)
    for (k = 0; k < 5; k++) { QUAD(2000.0f + 3.0f * k, 300.0f + 5.0f * k, -500.0f, 20.0f); turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS, s_nmtx_stack[0]); }
    ok(s_src.n == 1 && s_src.list[0].n == 5, "five flames of one torch merge into one source");
    QUAD(2000.0f, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 4, &pm, TGFX_PRIM_TRIS, s_nmtx_stack[0]);
    ok(s_src.n == 1 && s_src.list[0].n == 5, "a non-quad dynamic draw is not gathered");
    for (k = 0; k < 40; k++) { QUAD(1000.0f + 400.0f * (k + 1), 200.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS, s_nmtx_stack[0]); }
    n = turok_fx_sources(&src);
    ok(n == TURFX_SRC_MAX && s_src.dropped > 0, "the list caps at TURFX_SRC_MAX and counts the overflow");
    { int sorted = 1, kept_near = 0; for (k = 1; k < n; k++) if (src[k].dist2 < src[k - 1].dist2) sorted = 0;
      for (k = 0; k < n; k++) if (src[k].pos[0] < 2500.0f) kept_near = 1;
      ok(sorted && kept_near, "nearest first, and the nearest emitters are the ones kept"); }
    ok(src[0].kinds == (TURFX_SRC_GLOW | TURFX_SRC_LIGHT), "a fire source feeds glow and light (heat comes from the heat table)");
    { int capped = 1; for (k = 0; k < n; k++) if (src[k].radius > 2.0f * 20.0f * 1.7321f + 0.01f) capped = 0;
      ok(capped, "a merged source is at most twice its largest flame"); }
    /* the overlay point with glow on: per-emitter halo draws, whole quads only (no dot batch since 2026-12-22) */
    g_cfg_fx_glow = 1; s_staged = 0; s_src.finished = 0; turok_fx_stage_overlays();
    ok(s_staged > 0 && s_staged <= TURFX_SRC_MAX * 18 && s_staged % 6 == 0, "glow on: per-emitter halo draws of whole quads (bounded by the source cap)");
    turok_fx_end_frame(); s_staged = 0; turok_fx_stage_overlays();
    ok(s_staged == 0, "glow on but no source this frame: no draw");
    g_cfg_fx_glow = 0; }
  /* ---- blob shadows stretched along the sun, in the quad's own (sloped) plane ---- */
  { float mv[16], mp[16], id[16]; int k, plane = 1, near = 1; const float c30 = 0.8660254f, s30 = 0.5f;
    float nrm[3], d0, e[3];
    memset(id, 0, sizeof id); for (k = 0; k < 4; k++) id[k * 5] = 1.0f; memcpy(s_nmtx_proj, id, sizeof id);
    /* object x,z scaled by radius 30, tilted 30 degrees about world x (a slope), at (500, 40, -200) */
    memset(mv, 0, sizeof mv);
    mv[0] = 30.0f;                                     /* object x -> world x */
    mv[4] = 0.0f; mv[5] = c30; mv[6] = s30;            /* object y (the ground normal) */
    mv[8] = 0.0f; mv[9] = -s30 * 30.0f; mv[10] = c30 * 30.0f;   /* object z -> along the slope */
    mv[12] = 500.0f; mv[13] = 40.0f; mv[14] = -200.0f; mv[15] = 1.0f;
    memcpy(s_nmtx_stack[0], mv, sizeof mv); s_nmtx_depth = 0;
    g_turok_fx.view_valid = 1; g_turok_fx.sun_dir[0] = -0.515f; g_turok_fx.sun_dir[1] = 0.735f; g_turok_fx.sun_dir[2] = -0.441f;
    memcpy(mp, mv, sizeof mv); turok_fx_shadow_stretch(mp, s_nmtx_stack[0]);
    nrm[0] = mv[4]; nrm[1] = mv[5]; nrm[2] = mv[6]; d0 = nrm[0]*mv[12] + nrm[1]*mv[13] + nrm[2]*mv[14];
    for (k = 0; k < 4; k++) { const float ox = (k & 1) ? 1.0f : -1.0f, oz = (k & 2) ? 1.0f : -1.0f;
      const float wx = ox*mp[0] + oz*mp[8] + mp[12], wy = ox*mp[1] + oz*mp[9] + mp[13], wz = ox*mp[2] + oz*mp[10] + mp[14];
      if (fabsf(nrm[0]*wx + nrm[1]*wy + nrm[2]*wz - d0) > 1e-2f) plane = 0; }
    ok(plane, "stretched corners stay on the blob's own sloped plane");
    /* the edge under the actor (object -e) does not move; the centre moves away from the sun */
    { const float gx = 0.515f, gz = 0.441f; float ax = (gx*mv[0] + gz*mv[2]) / (mv[0]*mv[0]+mv[1]*mv[1]+mv[2]*mv[2]);
      float az = (gx*mv[8] + gz*mv[10]) / (mv[8]*mv[8]+mv[9]*mv[9]+mv[10]*mv[10]); float m = sqrtf(ax*ax+az*az);
      e[0] = -ax / m; e[2] = -az / m;
      for (k = 0; k < 3; k++) { const float a0 = e[0]*mv[k] + e[2]*mv[8+k] + mv[12+k], a1 = e[0]*mp[k] + e[2]*mp[8+k] + mp[12+k];
        if (fabsf(a0 - a1) > 1e-2f) near = 0; }
      ok(near, "the blob's edge under the actor stays put");
      ok((mp[12] - mv[12]) * 0.515f + (mp[14] - mv[14]) * 0.441f > 1.0f, "the shadow centre moves away from the sun"); }
    ok(s_round.drawn == 1, "one stretched shadow counted");
    g_turok_fx.sun_dir[0] = 0; g_turok_fx.sun_dir[2] = 0; g_turok_fx.sun_dir[1] = 1; s_round.ok = -1;   /* a new frame */
    memcpy(mp, mv, sizeof mv); turok_fx_shadow_stretch(mp, s_nmtx_stack[0]);
    ok(!memcmp(mp, mv, sizeof mv), "sun overhead: the round blob is left alone"); }
  /* ---- the EFFECTS preset row: derived from the rows, round trip, custom detection ---- */
  { int p, ok_rt = 1, ok_rng = 1;
    for (p = TURFX_PRESET_OFF; p <= TURFX_PRESET_HIGH; p++) {
      turok_fx_preset_apply(p);
      if (turok_fx_preset_get() != p) ok_rt = 0;
      if ((unsigned) g_cfg_fx_water > TURFX_WATER_BAKED || (unsigned) g_cfg_fx_glow > 2 || (unsigned) g_cfg_fx_shadows > 2
          || (unsigned) g_cfg_fx_heat > 3 || (unsigned) g_cfg_fx_sunlight > TURFX_SUNLIGHT_MAX || (unsigned) g_cfg_fx_grass > 1
          || (unsigned) g_cfg_fx_water_warp > 1) ok_rng = 0; }
    ok(ok_rt, "every preset round-trips: apply -> the rows -> the same preset");
    ok(ok_rng, "every preset is inside the rows' ranges");
    ok(TURFX_WATER_MIRROR == 2, "a saved fx_water 2 is the mirror, as in release 2.2.0");
    { int w[5], k; g_cfg_fx_water = TURFX_WATER_OFF; for (k = 0; k < 5; k++) { w[k] = g_cfg_fx_water; g_cfg_fx_water = turok_fx_water_next(); }
      ok(w[1] == TURFX_WATER_SKY && w[2] == TURFX_WATER_BAKED && w[3] == TURFX_WATER_MIRROR && w[4] == TURFX_WATER_OFF, "the menu steps off, sky, baked, mirror, off"); }
    turok_fx_preset_apply(TURFX_PRESET_OFF);
    ok(!g_cfg_fx_water && !g_cfg_fx_glow && !g_cfg_fx_shadows && !g_cfg_fx_heat && !g_cfg_fx_sunlight && !g_cfg_fx_grass,
       "off = every effect 0");
    turok_fx_preset_apply(TURFX_PRESET_LOW);
    ok(g_cfg_fx_shadows == 1 && g_cfg_fx_heat == 1 && !g_cfg_fx_water && !g_cfg_fx_glow && !g_cfg_fx_sunlight
       && !g_cfg_fx_grass, "low = shadows 1 + heat 1 (stock sunlight, no grass)");
    turok_fx_preset_apply(TURFX_PRESET_MEDIUM);
    ok(g_cfg_fx_water == TURFX_WATER_BAKED && g_cfg_fx_shadows == 1 && g_cfg_fx_heat == 2 && !g_cfg_fx_glow
       && g_cfg_fx_sunlight == 1 && !g_cfg_fx_grass, "medium = low + baked water, heat 2, sunlight 1, no grass");
    turok_fx_preset_apply(TURFX_PRESET_HIGH);
    ok(g_cfg_fx_water == TURFX_WATER_MIRROR && g_cfg_fx_glow == 2 && g_cfg_fx_shadows == 2 && g_cfg_fx_heat == 3
       && g_cfg_fx_sunlight == TURFX_SUNLIGHT_MAX && g_cfg_fx_grass == 1 && g_cfg_fx_water_warp == 1,
       "high = every effect at its top level (the water mirror, sunlight TURFX_SUNLIGHT_MAX, grass, ripple 1, shaped shadows)");
    g_cfg_fx_sunlight = 2;
    ok(turok_fx_preset_get() == TURFX_PRESET_CUSTOM, "high with the sunlight row lowered reads as custom");
    turok_fx_preset_apply(TURFX_PRESET_HIGH);
    g_cfg_fx_glow = 1;
    ok(turok_fx_preset_get() == TURFX_PRESET_CUSTOM, "one row changed afterwards reads as custom");
    ok(turok_fx_preset_next() == TURFX_PRESET_OFF && turok_fx_preset_get() == TURFX_PRESET_OFF, "custom -> activate -> off");
    ok(turok_fx_preset_next() == TURFX_PRESET_LOW && turok_fx_preset_next() == TURFX_PRESET_MEDIUM
       && turok_fx_preset_next() == TURFX_PRESET_HIGH && turok_fx_preset_next() == TURFX_PRESET_OFF, "activate cycles off, low, medium, high, off");
    turok_fx_preset_apply(99); ok(turok_fx_preset_get() == TURFX_PRESET_OFF, "an unknown preset changes nothing");
    turok_fx_preset_apply(TURFX_PRESET_OFF); }
  puts(fail ? "test_fx_seams(c): FAIL" : "test_fx_seams(c): PASS");
  return fail; }
'''
prog = prog.replace("%E%", str(fxdir))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog); Path(d, "3ds.h").write_text("")   # its types are the fixture's
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-ffunction-sections", "-Wl,--gc-sections", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), "-I" + d, d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_seams: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1
print("test_fx_seams: FAIL" if fail else "test_fx_seams: PASS")
sys.exit(1 if fail else 0)
