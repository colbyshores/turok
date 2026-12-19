#!/usr/bin/env python3
"""Graphics effects, the shared seams: the REAL port/src/common/08_fx.inc compiled on the host with stubbed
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
inc = repo / "port/src/common/08_fx.inc"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-70s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

# --- source scan: every effect entry point in the stage/replay path sits behind its toggle ---
water_calls = re.findall(r"^.*turok_fx_water_stage\(.*$", stage, re.M)
water_calls = [l for l in water_calls if "static void" not in l]
ok(len(water_calls) == 2 and all("if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(" in l for l in water_calls),
   "both mesh stage paths call the water classifier only under fx_water / fx_water_warp")
ok("if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_WATER)" in stage,
   "replay reaches the water side table only for a flagged record")
for fn in re.findall(r"^.*turok_fx_(?:gather|shadow)\w*\(.*$", stage, re.M):
    if "static" in fn: continue
    ok(re.search(r"if \(g_cfg_fx_\w+", fn) is not None, "gated: " + fn.strip()[:60])

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
static const void *s_cur_owner;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_rays, g_cfg_fx_shadows, g_cfg_fx_rays_force, g_cfg_fx_sunlight;
int g_cfg_fx_heat, g_cfg_fx_heat_force, g_cfg_fx_water_warp, g_cfg_fx_grass;
/* the heat warp (common/09_fxheat.inc) has its own fixture, tools/test_fx_heat.py */
static void turok_fx_heat_stage(void) {}
static void turok_fx_heat_end_frame(void) {}
/* the grass (09_fxgrass.inc): tools/test_fx_grass.py */
static void turok_fx_grass_end_frame(void) {}
/* the water's scene reflection (common/09_fxwater.inc) has its own fixture, tools/test_fx_wrefl.py */
static void turok_fx_wrefl_stage(void) {}
static void turok_fx_wrefl_end_frame(void) {}
static void turok_fx_wbake_stage(void) {}
static void turok_fx_water_level(int l) { (void) l; }
static int turok_fx_wrefl_assign(int e, TGfxMesh m, const float *b, const float *mv) { (void)e;(void)m;(void)b;(void)mv; return 1; }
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
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) { (void)v;(void)mat;(void)prim;(void)st;(void)mp; s_staged += nv; return 1; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }
float turok_fx_game_ground(float x, float z, int *okp) { (void)x;(void)z; *okp = 1; return 0.0f; }
#include "%INC%"
static int fail;
static void ok(int c, const char *w) { printf("%-70s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static void mv_scale_translate(float *mv, float sx, float sy, float sz, float tx, float ty, float tz) {
  memset(mv, 0, 16 * sizeof(float)); mv[0] = sx; mv[5] = sy; mv[10] = sz; mv[15] = 1; mv[12] = tx; mv[13] = ty; mv[14] = tz; }
int main(void) {
  TGfxMaterial m; float mv[16], rot[16]; int i;
  memset(&m, 0, sizeof m);
  /* ---- water classifier ---- */
  mv_scale_translate(mv, 0.35f, 0.35f, 0.35f, 100, -50, 900);
  m.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; turok_fx_water_stage(&m, 1, 10, mv);
  ok((m.key.flags & TGFX_MF_WATER) && s_fx_water_n == 1, "1105 river tile (rm 1, 878x27x878 at 0.35) is water");
  for (i = 0; i < 3; i++) ok(s_fx_water[0].model[i][i] == 0.35f, "model row diagonal");
  ok(s_fx_water[0].model[0][3] == 100 && s_fx_water[0].model[1][3] == -50 && s_fx_water[0].model[2][3] == 900,
     "model rows carry the translation");
  m.key.flags = 0; m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; turok_fx_water_stage(&m, 1, 11, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "opaque section is not water");
  m.key.flags = 0; m.key.render = TGFX_RM_XLU_SURF; turok_fx_water_stage(&m, 2, 12, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "small translucent section is not water");
  m.key.flags = 0; turok_fx_water_stage(&m, 3, 13, mv);
  ok(!(m.key.flags & TGFX_MF_WATER), "tall translucent section is not water");
  /* the flat tile stood on its edge by the modelview: world-space flatness decides, not object space */
  memset(rot, 0, sizeof rot); rot[0] = 1; rot[6] = 1; rot[9] = 1; rot[15] = 1;   /* y <-> z */
  m.key.flags = 0; m.key.render = TGFX_RM_PASS_XLU_SURF; turok_fx_water_stage(&m, 1, 14, rot);
  ok(!(m.key.flags & TGFX_MF_WATER), "a vertical flat section (a window) is not water");
  m.key.flags = 0; m.key.render = TGFX_RM_XLU_INTER; turok_fx_water_stage(&m, 1, 20, mv);
  ok(m.key.flags & TGFX_MF_WATER, "second water record");
  /* ---- replay cursor ---- */
  turok_fx_water_replay(5);  ok(g_turok_fx_water_cur == NULL, "record before any entry: none");
  turok_fx_water_replay(10); ok(g_turok_fx_water_cur == &s_fx_water[0], "record 10 -> entry 0");
  turok_fx_water_replay(15); ok(g_turok_fx_water_cur == NULL, "record without an entry: none");
  turok_fx_water_replay(20); ok(g_turok_fx_water_cur == &s_fx_water[1], "record 20 -> entry 1");
  /* ---- side table cap ---- */
  for (i = 0; i < 80; i++) { m.key.flags = 0; m.key.render = TGFX_RM_XLU_SURF; turok_fx_water_stage(&m, 1, 100 + i, mv); }
  ok(s_fx_water_n == TURFX_WATER_MAX && s_fx_water_refused == 80 - (TURFX_WATER_MAX - 2), "side table caps and counts refusals");
  ok(!(m.key.flags & TGFX_MF_WATER), "a refused record is not flagged (no entry -> no reflection)");
  turok_fx_end_frame();
  ok(s_fx_water_n == 0 && g_turok_fx_water_cur == NULL, "frame boundary empties the table");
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
  g_cfg_fx_water = g_cfg_fx_glow = g_cfg_fx_rays = g_cfg_fx_shadows = 0;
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
      sm = pm; sm.key.render = TGFX_RM_XLU_SURF; ok(!turok_fx_emissive(&sm, c), "not the particle preset: not a source"); }
    memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
    /* a camera at the stub eye (1000,200,-500) looking down +x (row-vector clip = world * P) */
    memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
    s_nmtx_proj[3] = 1.0f; s_nmtx_proj[15] = -1000.0f;              /* w = x - 1000 */
    s_nmtx_proj[8] = -1.0f; s_nmtx_proj[12] = -500.0f;              /* x = -(z + 500) */
    s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -200.0f;               /* y = y - 200 */
    s_nmtx_proj[2] = 0.5f; s_nmtx_proj[14] = -500.0f;
    g_turok_fx.view_valid = 0; s_fx_src_n = 0; s_fx_src_final = 0;
    g_cfg_fx_glow = 1;   /* the gather classifies per toggle: emissive -> GLOW|LIGHT only while fx_glow is on */
    #define QUAD(cx, cy, cz, r) do { int _i; for (_i = 0; _i < 6; _i++) { q[_i].x = (cx) + ((_i == 1 || _i == 2 || _i == 4) ? (r) : -(r)); \
        q[_i].y = (cy) + ((_i >= 2 && _i != 3) ? (r) : -(r)); q[_i].z = (cz); } } while (0)
    for (k = 0; k < 5; k++) { QUAD(2000.0f + 3.0f * k, 300.0f + 5.0f * k, -500.0f, 20.0f); turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS); }
    ok(s_fx_src_n == 1 && s_fx_src[0].n == 5, "five flames of one torch merge into one source");
    QUAD(2000.0f, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 4, &pm, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 1 && s_fx_src[0].n == 5, "a non-quad dynamic draw is not gathered");
    for (k = 0; k < 40; k++) { QUAD(1000.0f + 400.0f * (k + 1), 200.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS); }
    n = turok_fx_sources(&src);
    ok(n == TURFX_SRC_MAX && s_fx_src_dropped > 0, "the list caps at TURFX_SRC_MAX and counts the overflow");
    { int sorted = 1, kept_near = 0; for (k = 1; k < n; k++) if (src[k].dist2 < src[k - 1].dist2) sorted = 0;
      for (k = 0; k < n; k++) if (src[k].pos[0] < 2500.0f) kept_near = 1;
      ok(sorted && kept_near, "nearest first, and the nearest emitters are the ones kept"); }
    ok(src[0].kinds == (TURFX_SRC_GLOW | TURFX_SRC_LIGHT), "a fire source feeds glow and light (heat comes from the heat table)");
    { int capped = 1; for (k = 0; k < n; k++) if (src[k].radius > 2.0f * 20.0f * 1.7321f + 0.01f) capped = 0;
      ok(capped, "a merged source is at most twice its largest flame"); }
    /* the overlay point with glow on: exactly one batched draw */
    g_cfg_fx_glow = 1; s_staged = 0; s_fx_src_final = 0; turok_fx_stage_overlays();
    ok(s_staged > 0 && s_staged <= TURFX_OVL_MAX * 6 && s_staged % 6 == 0, "glow on: one batched draw of whole quads");
    turok_fx_end_frame(); s_staged = 0; turok_fx_stage_overlays();
    ok(s_staged == 0, "glow on but no source this frame: no draw");
    g_cfg_fx_glow = 0;
    /* ---- sun streaks: gated by the probe, faded off-screen, one draw ---- */
    turok_fx_end_frame(); g_cfg_fx_rays = 1;
    g_turok_fx.view_valid = 0; turok_fx_view_now();
    g_turok_fx.sun_visible = 1; g_turok_fx.sun_opacity = 0.0f;
    g_turok_fx.sun_dir[0] = 1; g_turok_fx.sun_dir[1] = 0; g_turok_fx.sun_dir[2] = 0;   /* straight ahead (+x) */
    s_staged = 0; turok_fx_stage_overlays(); ok(s_staged == 0, "rays: probe opacity 0 (covered sun): no draw");
    g_turok_fx.sun_opacity = 1.0f; s_staged = 0; turok_fx_stage_overlays(); ok(s_staged == 6, "rays 1: one draw, one quad");
    g_cfg_fx_rays = 2; s_staged = 0; turok_fx_stage_overlays(); ok(s_staged == 12, "rays 2: one draw, two quads");
    g_turok_fx.sun_dir[0] = -1; s_staged = 0; turok_fx_stage_overlays(); ok(s_staged == 0, "rays: sun behind the camera: no draw");
    g_turok_fx.sun_dir[0] = 0.05f; g_turok_fx.sun_dir[2] = -0.9987f; s_staged = 0; turok_fx_stage_overlays();
    ok(s_staged == 0, "rays: sun far off the side of the screen: faded to nothing");
    g_turok_fx.fwd[0] = 1; g_turok_fx.fwd[1] = 0; g_turok_fx.fwd[2] = 0;   /* the stub camera looks down +x */
    g_turok_fx.sun_visible = 0; g_cfg_fx_rays_force = 1; s_staged = 0; turok_fx_stage_overlays();
    ok(s_staged == 12, "rays_force (DEV cost arm): drawn at the view centre regardless of the sun");
    g_cfg_fx_rays_force = 0; g_cfg_fx_rays = 0; }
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
    memcpy(mp, mv, sizeof mv); turok_fx_shadow_stretch(mp);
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
    ok(s_fx_shadows_drawn == 1, "one stretched shadow counted");
    g_turok_fx.sun_dir[0] = 0; g_turok_fx.sun_dir[2] = 0; g_turok_fx.sun_dir[1] = 1; s_fx_sh_ok = -1;   /* a new frame */
    memcpy(mp, mv, sizeof mv); turok_fx_shadow_stretch(mp);
    ok(!memcmp(mp, mv, sizeof mv), "sun overhead: the round blob is left alone"); }
  /* ---- the EFFECTS preset row: derived from the rows, round trip, custom detection ---- */
  { int p, ok_rt = 1, ok_rng = 1;
    for (p = TURFX_PRESET_OFF; p <= TURFX_PRESET_HIGH; p++) {
      turok_fx_preset_apply(p);
      if (turok_fx_preset_get() != p) ok_rt = 0;
      { int w = g_cfg_fx_water, g = g_cfg_fx_glow, r = g_cfg_fx_rays, sh = g_cfg_fx_shadows, h = g_cfg_fx_heat;
        int sl = g_cfg_fx_sunlight, gr = g_cfg_fx_grass;
        turok_fx_sanitize();
        if (w != g_cfg_fx_water || g != g_cfg_fx_glow || r != g_cfg_fx_rays || sh != g_cfg_fx_shadows || h != g_cfg_fx_heat
            || sl != g_cfg_fx_sunlight || gr != g_cfg_fx_grass) ok_rng = 0; } }
    ok(ok_rt, "every preset round-trips: apply -> the rows -> the same preset");
    ok(ok_rng, "every preset is inside the rows' ranges (sanitize leaves it alone)");
    turok_fx_preset_apply(TURFX_PRESET_OFF);
    ok(!g_cfg_fx_water && !g_cfg_fx_glow && !g_cfg_fx_rays && !g_cfg_fx_shadows && !g_cfg_fx_heat && !g_cfg_fx_sunlight
       && !g_cfg_fx_grass,
       "off = every effect 0");
    turok_fx_preset_apply(TURFX_PRESET_LOW);
    ok(g_cfg_fx_shadows == 1 && g_cfg_fx_heat == 1 && !g_cfg_fx_water && !g_cfg_fx_glow && !g_cfg_fx_rays && !g_cfg_fx_sunlight
       && !g_cfg_fx_grass, "low = shadows 1 + heat 1 (stock sunlight, no grass)");
    turok_fx_preset_apply(TURFX_PRESET_MEDIUM);
    ok(g_cfg_fx_water == 1 && g_cfg_fx_rays == 1 && g_cfg_fx_shadows == 1 && g_cfg_fx_heat == 2 && !g_cfg_fx_glow
       && g_cfg_fx_sunlight == 1 && g_cfg_fx_grass == 1, "medium = low + water 1 + rays 1, heat 2, sunlight 1, grass 1");
    turok_fx_preset_apply(TURFX_PRESET_HIGH);
    ok(g_cfg_fx_water == 2 && g_cfg_fx_glow == 2 && g_cfg_fx_rays == 2 && g_cfg_fx_shadows == 1 && g_cfg_fx_heat == 3
       && g_cfg_fx_sunlight == TURFX_SUNLIGHT_MAX && g_cfg_fx_grass == 2 && g_cfg_fx_water_warp == 1,
       "high = every effect at its top level (water 2, sunlight TURFX_SUNLIGHT_MAX, grass 2, ripple 1)");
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
prog = prog.replace("%INC%", str(inc))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_seams: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1
print("test_fx_seams: FAIL" if fail else "test_fx_seams: PASS")
sys.exit(1 if fail else 0)
