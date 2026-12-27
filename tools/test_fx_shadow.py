#!/usr/bin/env python3
"""Shadows in the enemy's shape (turok_fx.h seam 10): the REAL port/src/effects/fx_lights.c + fx_shadows.c compiled
against stubs. Checks:
  * which: the nearest few within range, in the sun or by a flame; no light, or too far: the round shadow alone
  * the outline: every corner of every part inside the image
  * the geometry: a world point on the ray from the light through a point of the enemy reads that point's texel, and the
    strip runs from nothing at the enemy to full behind him to nothing at the shadow's length
  * the pieces: those the shadow can fall on, last frame's places deciding which are kept
  * where it ends: each of them is drawn into the image too, for how far the light gets, with the rows it is darkened by; so
    the first surface behind him is dark and what lies past it, a wall's far side, the floor beyond, the storey below, is
    not, nor anything before him (issue 6: a wall between him and the sun)
Exit 0 and "test_fx_shadow: PASS" when clean."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1
rom = (repo / "src/PR/tengine/romstruc.c").read_text(); scene = (repo / "src/PR/tengine/scene.c").read_text()
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text(); plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text(); glp = (repo / "port/src/gl/02_program.inc").read_text()
ok(rom.index("turok_fx_shadow_begin(") < rom.index("turok_fx_shadow_end();"), "the enemy's draw is bracketed")
ok(scene.index("CScene__DrawTransparentInstances(pThis);\n		turok_fx_stage_shadows();") > 0, "the shadows come after the last actor")
ok(c3d.index("    drawOutlines(); ") < c3d.index("    C3D_RenderTargetClear(left, C3D_CLEAR_ALL") and "i = sSilEnd - 1; continue;" in c3d, "PICA: the outlines once, before the eyes, which step over them")
ok("0x000000FF, 0);       // no outline" in c3d and "glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);" in (repo / "port/src/effects/gl/shadows_gl.inc").read_text(), "GL and PICA: an image starts with the light going on for ever")
ok("clamp((w.a - o.a) * 16.0 - 6.0 * 16.0 / 255.0, 0.0, 1.0)" in glp and "p->st[0].a_x4 = p->st[1].a_x4 = 1;" in plan, "GL and PICA: the same bias and gain")
vsh = (repo / "port/fast3d/shaders/tgfx_native.v.pica").read_text(); cl = vsh.index("max r15.xy, zerovec.xy, r15.xy")
ok("cmp zerovec.x, lt, lt, r12.x" in vsh[cl - 200:cl] and "ifc cmp.x" in vsh[cl - 60:cl], "PICA: the strip's place is not cut off at the vertices (a big wall's would be wrong all over)")
ok("p->at_en = 1; p->at_ref = 2;" in plan and "if (l.r <= 2.0 / 255.0) discard;" in glp, "GL and PICA: an empty pixel is left to the next shadow")
PROG = r"""
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../src/effects/fx.h"
TurokFxFrame g_turok_fx; const TurokFxLightDraw *g_turok_fx_light_cur; int g_cfg_fx_glow = 0, g_cfg_fx_lights = 0, g_cfg_fx_grass = 0, g_cfg_fx_shadows = 2;
static uint8_t strip[64 * 8 * 4]; TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void) f; (void) hsh; if (w * h == 512) memcpy(strip, t, sizeof strip); return 1; }
static float bmn[8][3], bmx[8][3];
int tgfx_mesh_bounds(TGfxMesh m, const float **a, const float **b) { *a = bmn[m]; *b = bmx[m]; return 8; }
TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv) { (void) m; (void) mv; return TGFX_NULL; }
static TGfxDrawState s_fs; const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_fs; }
static TGfxNativeDraw s_native_draws[64]; static uint32_t s_native_count; static float s_skin_box[2][3], s_skin_mv[16]; static int ops[12]; static uint32_t cnt;
uint32_t turok_native_stage_op(uint8_t k) { ops[k]++; return ++cnt; }
static float part_mp[64][16]; static int nparts, nshade, nreach;
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) { (void) m; (void) st;
  if (mat->key.flags & TGFX_MF_REACH) nreach++; else if (mat->key.flags & TGFX_MF_SHADE) nshade++; else memcpy(part_mp[nparts++], mp, 64); return ++cnt; }
void turok_fx_view_now(void) {}
float turok_fx_fog_at(const float p[3], float *w) { (void) p; *w = 1; return 0; }
int turok_fx_sources(const TurokFxSource **o) { *o = 0; return 0; }
#define pinned_tex_create(w, h, px, hash) tgfx_tex_create(w, h, TGFX_TF_RGBA32, px, hash)
FxGate g_fx_gate;
TGfxNativeDraw *turok_stage_record(uint32_t i) { return &s_native_draws[i - 1]; }
const float *turok_stage_skin_box(const float **mn, const float **mx) { *mn = s_skin_box[0]; *mx = s_skin_box[1]; return s_skin_mv; }
#include "%E%/fx_worldpiece.c"
#include "%E%/fx_lights.c"
#include "%E%/fx_shadows.c"
#include "../../tools/fx_rec_stub.h"
static int fail; static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static float row(const float *r, const float *p) { return r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]; }
static const float I[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
static const void *who = "a"; static float *fxdir(void) { static float d[3]; int k; for (k = 0; k < 3; k++) d[k] = -s_shape.actor[0].ax[2][k]; return d; }
#define FXDIR fxdir()
static int frame(const float at[3], int sun) {     /* a man of two parts at `at`, on a big floor, a wall far off */
  TGfxMaterial w, a; float mv[16], mp[16] = { 0 }; int i, k;
  memset(&w, 0, sizeof w); w.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; w.key.combine = TGFX_CC_TRILERP_MODULATERGB; a = w; a.key.flags = TGFX_MF_LIGHTING;
  nparts = nshade = nreach = 0;
  if (s_shape.nzone) { turok_fx_shadow_collect(1, &w, mp, I); turok_fx_shadow_collect(2, &w, mp, I); }
  k = turok_fx_shadow_begin(who, at, sun, 0, 1.0f);
  memcpy(mv, I, sizeof mv); mv[12] = at[0]; mv[13] = at[1]; mv[14] = at[2];
  if (s_shape.cur >= 0) for (i = 3; i < 5; i++) turok_fx_shadow_collect(i, &a, mp, mv);
  turok_fx_shadow_end(); turok_fx_stage_shadows(); return k; }
static void done(void) { turok_fx_shadow_end_frame(); s_piece.n = 0; cnt = 0; }
int main(void) {
  const float sun[3] = { -.669f, .477f, -.569f }, at[3] = { 100, 0, 200 }, far_[3] = { 5000, 0, 0 }; int i, k, good; float q;
  static const float box[5][6] = { { 0 }, { -1000, -10, -1000, 1000, 0, 1000 }, { 4000, 0, 4000, 4100, 100, 4100 }, { -20, 0, -15, 20, 60, 15 }, { -12, 60, -12, 12, 100, 40 } };
  for (i = 1; i < 5; i++) { memcpy(bmn[i], box[i], 12); memcpy(bmx[i], box[i] + 3, 12); }
  memset(&g_turok_fx, 0, sizeof g_turok_fx); memcpy(g_turok_fx.sun_dir, sun, 12); g_turok_fx.eye[1] = 100; s_shape.cut = FXS_FAR; for (i = 0; i <= FXS_MAX; i++) s_shape.near_[i] = 1e9f;
  ok(frame(at, 0) == 0 && nparts == 0, "no sun and no flame: the round shadow alone"); done();
  ok(frame(far_, 1) == 0, "past the range: the round shadow alone"); done();
  who = "c"; ok(frame(at, 1) == 256 && nparts == 2 && ops[9] == 1 && ops[10] == 1, "in the sun, near: all shaped, his parts between the image's two marks"); done();
  for (i = 0, good = 1; i < 2; i++) for (k = 0; k < 8; k++) { const float *mn = bmn[3 + i], *mx = bmx[3 + i], *m = part_mp[i]; const float p[3] = { k & 1 ? mx[0] : mn[0], k & 2 ? mx[1] : mn[1], k & 4 ? mx[2] : mn[2] };
    float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13]; if (fabsf(x) > .99f || fabsf(y) > .99f) good = 0; }
  ok(good, "every corner of his parts lies inside the image");
  frame(at, 1); ok(nshade == 1 && nreach == 1 && s_piece.n == 2 && s_piece.draw[1].mesh == 1 && s_piece.draw[0].d.reach, "the floor under him is darkened, the wall out of reach is not");
  { const TurokFxLightDraw *d = &s_piece.draw[1].d; good = 1;
    for (k = 0; k < 8; k++) { /* a head corner: where its ray meets the floor, the floor reads that corner's texel */
      const float p[3] = { at[0] + (k & 1 ? 12 : -12), k & 2 ? 100 : 60, at[2] + (k & 4 ? 40 : -12) }, t = p[1] / sun[1], g[3] = { p[0] - sun[0] * t, 0, p[2] - sun[2] * t };
      const float o[3] = { p[0] - at[0], p[1] - at[1], p[2] - at[2] }, *m = part_mp[1];
      const float x = .5f + .5f * (o[0] * m[0] + o[1] * m[4] + o[2] * m[8] + m[12]), y = .5f - .5f * (o[0] * m[1] + o[1] * m[5] + o[2] * m[9] + m[13]);
      if (fabsf(row(d->fx[2], g) - x) > 1e-3f || fabsf(row(d->fx[3], g) - y) > 1e-3f) good = 0; }
    ok(good, "a point the ray through him meets reads the texel he covers there");
    q = row(d->fx[4], (float[3]) { at[0], 0, at[2] }) * 0.028571429f + 0.8f;
    ok(q > 0.02f && q < 0.3f && strip[(int) (q * 64) * 4] == 255, "at his feet the shadow has begun");
    ok(strip[0] == 0 && strip[2 * 4] == 255 && strip[20 * 4] == 255 && strip[63 * 4] == 0 && strip[48 * 4] < 140, "the strip: nothing before him, full behind, fading out at its length");
    ok(d->sil == 1 && d->bit == FXS_BIT, "the outline image, the shadows' stencil bit"); }
  done();
  /* how far the light gets: a wall behind him and one of the next room, the storey below, a wall between him and the sun */
  { TGfxMaterial w, a2; float mv[16]; int n; memset(&w, 0, sizeof w); w.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; w.key.combine = TGFX_CC_TRILERP_MODULATERGB; a2 = w; a2.key.flags = TGFX_MF_LIGHTING;
    static const float bx[2][6] = { { 60, 0, -300, 61, 200, 300 }, { 90, 0, -300, 91, 200, 300 } }; for (i = 0; i < 2; i++) { memcpy(bmn[5 + i], bx[i], 12); memcpy(bmx[5 + i], bx[i] + 3, 12); }
    who = "w"; frame(at, 1); done(); turok_fx_shadow_begin(who, at, 1, 0, 1.0f); memcpy(mv, I, 64); mv[12] = at[0]; mv[13] = at[1]; mv[14] = at[2]; nshade = nreach = 0;
    turok_fx_shadow_collect(3, &a2, mv, mv); turok_fx_shadow_end(); turok_fx_shadow_collect(1, &w, I, I); turok_fx_shadow_collect(5, &w, mv, mv); turok_fx_shadow_collect(6, &w, mv, mv); turok_fx_stage_shadows();
    ok(nreach == 3 && nshade == 3 && s_piece.n == 6, "every piece in his way goes into the image once and is darkened once");
    for (i = 0, good = 1; i < 3; i++) if (!s_piece.draw[i].d.reach || s_piece.draw[i].d.sil || s_piece.draw[i].d.bit || s_piece.draw[3 + i].d.reach || s_piece.draw[3 + i].d.sil != 1 || s_piece.draw[i].mesh != s_piece.draw[3 + i].mesh || memcmp(s_piece.draw[i].d.fx, s_piece.draw[3 + i].d.fx, sizeof s_piece.draw[i].d.fx)) good = 0;
    ok(good, "both with the same rows: a surface compares with itself as equal");
    for (n = 0, good = 1; n < 3; n++) { const FxPiece *d = &s_piece.draw[n]; const float p[3] = { 13 + 7 * n, 20 * n, 31 }; const float x = p[0] * d->mp[0] + p[1] * d->mp[4] + p[2] * d->mp[8] + d->mp[12], y = p[0] * d->mp[1] + p[1] * d->mp[5] + p[2] * d->mp[9] + d->mp[13];
      if (fabsf(.5f + .5f * x - row(d->d.fx[2], p)) > 1e-3f || fabsf(.5f - .5f * y - row(d->d.fx[3], p)) > 1e-3f) good = 0; } ok(good, "a point lands in the image on the texel it reads there");
#define PLACE(D, X, Y, Z) (row((D)->d.fx[4], (float[3]) { X, Y, Z }) * 0.028571429f + 0.8f)
#define AT(V, C) ((V) <= .5f / 64 ? strip[C] : strip[4 * (int) fminf(63, 64 * (V)) + (C)])
#define GONE(OWN, MAP) (((OWN) - (MAP) - TURFX_SHADE_BIAS) * TURFX_SHADE_GAIN >= 255)
    { /* the ray through his chest: wall 5 at x = at + 60, wall 6 at + 90, the floor's plane, a floor 200 below */
      const float c0[3] = { 0, 60, 0 }, t5 = 60 / -sun[0], t6 = 90 / -sun[0]; const FxPiece *w5 = &s_piece.draw[4], *w6 = &s_piece.draw[5], *f = &s_piece.draw[3];
      const float a5 = AT(PLACE(w5, c0[0] - sun[0] * t5, c0[1] - sun[1] * t5, c0[2] - sun[2] * t5), 3), a6 = AT(PLACE(w6, c0[0] - sun[0] * t6, c0[1] - sun[1] * t6, c0[2] - sun[2] * t6), 3);
      const float fl = 60 / sun[1], low = 260 / sun[1], aa = AT(PLACE(f, at[0] - sun[0] * fl, 0, at[2] - sun[2] * fl), 3), al = AT(PLACE(f, at[0] - sun[0] * low, -200, at[2] - sun[2] * low), 3);
      ok(!GONE(a5, a5) && GONE(a6, a5), "the wall behind him is dark, the next room's is not"); ok(!GONE(aa, aa) && GONE(al, aa), "the floor is dark, the storey below is not");
      { const float t = -70 / -sun[0], v = PLACE(w5, c0[0] - sun[0] * t, c0[1] - sun[1] * t, c0[2] - sun[2] * t); ok(v < .5f / 64 && AT(v, 0) == 0 && AT(v, 3) == 255, "a wall between him and the sun: not dark, and it does not stop the light"); }
      for (i = 2, good = 1; i < 64; i++) if (strip[4 * i + 3] <= strip[4 * i - 1]) good = 0; ok(good && strip[7] < 8 && strip[255] > 250, "the strip's alpha is the place along the way"); } }
  done(); done(); done(); done(); done(); done();
  for (k = 0; k < FXS_MAX + 2; k++) { const float p[3] = { 100 + 50.0f * k, 0, 0 }; turok_fx_shadow_begin(p, p, 1, 0, 1.0f); turok_fx_shadow_end(); } done();
  { const float a[3] = { 100, 0, 0 }, z[3] = { 100 + 50.0f * FXS_MAX, 0, 0 }; int ka = turok_fx_shadow_begin(a, a, 1, 0, 1.0f), kz = turok_fx_shadow_begin(z, z, 1, 0, 1.0f); ok(ka > 230 && kz == 0, "more enemies than images: the nearest are shaped, the next stays round"); }
  done(); done(); done(); done(); done();
  /* a dinosaur stretched out on the ground, turned a little every frame: the outline stays off the image's rim (it clamps: a
   * texel there is a slab across the ground), its scale changes in steps, and the shadow begins under him */
  { static const float lng[2][3] = { { -150, 0, -12 }, { 150, 25, 12 } }; TGfxMaterial b; float mv[16]; int n, changes = 0, rim = 0; float was = 0; const float p[3] = { 100, 0, 0 };
    memset(&b, 0, sizeof b); b.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; b.key.combine = TGFX_CC_TRILERP_MODULATERGB; b.key.flags = TGFX_MF_LIGHTING; memcpy(bmn[5], lng[0], 12); memcpy(bmx[5], lng[1], 12); s_lights.n = 0; who = "dino";
    for (n = 0; n < 60; n++) { const float t = n * .1f; int k2; nparts = 0; memcpy(mv, I, 64); mv[0] = mv[10] = cosf(t); mv[2] = -sinf(t); mv[8] = sinf(t); mv[12] = p[0];
      turok_fx_shadow_begin(who, p, 1, 0, 1.0f); turok_fx_shadow_collect(5, &b, mv, mv); turok_fx_shadow_end(); turok_fx_stage_shadows();
      for (k2 = 0; k2 < 8; k2++) { const float *m = part_mp[0], q[3] = { k2 & 1 ? 150 : -150, k2 & 2 ? 25 : 0, k2 & 4 ? 12 : -12 }; const float x = q[0] * m[0] + q[1] * m[4] + q[2] * m[8] + m[12], y = q[0] * m[1] + q[1] * m[5] + q[2] * m[9] + m[13]; if (fabsf(x) > 1 - 2 / 128.f || fabsf(y) > 1 - 2 / 128.f) rim++; }
      done(); }
    ok(!rim, "a long body at every angle keeps off the image's rim");
    for (n = 0; n < 60; n++) { float e; bmx[5][1] = 25 + 2 * sinf(n * .4f); nparts = 0; turok_fx_shadow_begin(who, p, 1, 0, 1.0f); memcpy(mv, I, 64); mv[12] = p[0]; turok_fx_shadow_collect(5, &b, mv, mv); turok_fx_shadow_end(); turok_fx_stage_shadows(); e = part_mp[0][0]; if (n && e != was) changes++; was = e; done(); }
    ok(changes <= 4, "a breathing body does not rescale its shadow every frame"); }
  done(); done(); done(); done(); done();
  /* he dies: his shaped shadow goes while he falls and the round one does not take its place; one who had the round one keeps it */
  { const float p[3] = { 100, 0, 0 }; int n, kk, last = 256, jump = 0; who = "e"; for (n = 0; n < 3; n++) { turok_fx_shadow_begin(who, p, 1, 0, 1.0f); turok_fx_shadow_end(); done(); }
    for (n = 0; n < 40; n++) { int now; kk = turok_fx_shadow_begin(who, p, 1, 1, 1.0f); now = s_shape.cur >= 0 ? (int) (256 * s_shape.actor[0].k) : 0; turok_fx_shadow_end(); if (last - now > 20 || now > last || kk < 250) jump = 1; last = now; done(); }
    ok(!jump && last == 0, "a dying enemy: the shaped shadow fades out, and no round one comes back");
    who = "f"; for (n = 0; n < 3; n++) { turok_fx_shadow_begin(who, p, 0, 0, 1.0f); done(); } ok(turok_fx_shadow_begin(who, p, 1, 1, 1.0f) == 0 && s_shape.cur < 0, "one who died with the round shadow keeps it"); turok_fx_shadow_end(); }
  done(); done(); done(); done(); done();
  /* a change of light: he leaves the sun beside a torch */
  { TurokFxLight *L = &s_lights.light[0]; const float p[3] = { 0, 0, 0 }; float last[3]; int n, swung = 0, dip = 256; s_lights.n = 1; L->pos[0] = 150; L->pos[1] = 120; L->pos[2] = 0; L->reach = 400; L->col[0] = 1; L->flame = 3; who = "b";
    frame(p, 1); memcpy(last, FXDIR, 12); done();
    for (n = 0; n < 24; n++) { int kk = frame(p, 0); const float *q = FXDIR; if (kk > 40 && q[0] * last[0] + q[1] * last[1] + q[2] * last[2] < .99f) swung = 1; if (kk) memcpy(last, q, 12); if (kk < dip) dip = kk; k = kk; done(); }
    ok(!swung && dip < 40 && k > 100 && last[0] > .5f, "a change of light: his shadow fades out and comes back from the other one, it never swings");
    s_lights.light[2] = *L; s_lights.light[2].flame = 7; s_lights.light[2].burst = 1; s_lights.light[2].pos[0] = 60; L->flame = 4; L->pos[0] = 149; s_lights.light[1] = *L; s_lights.light[1].pos[0] = 160; s_lights.light[1].flame = 3; s_lights.n = 3; frame(p, 0); for (n = 0; s_shape.held[n].who != who; n++) {} ok(s_shape.held[n].src == 3, "a torch hardly nearer does not take over, nor does gunfire"); done(); }
  /* the torch leaves the screen: it burns on; one that is missing in sight goes out */
  { FxlFlame *f = &s_lights.flame[5]; memset(s_lights.flame, 0, sizeof s_lights.flame); g_cfg_fx_glow = g_cfg_fx_lights = 1; g_turok_fx.eye[0] = g_turok_fx.eye[1] = g_turok_fx.eye[2] = 0;
    memset(g_turok_fx.proj, 0, sizeof g_turok_fx.proj); g_turok_fx.proj[0] = g_turok_fx.proj[5] = 1; g_turok_fx.proj[11] = -1; /* looks down -z */
    g_turok_fx.fwd[2] = -1; f->used = 1; f->steady = 1; f->on = 1; f->gain = 1; f->reach = 300; f->rgb[0] = 255; f->pos[2] = 300; for (i = 0; i < 60; i++) turok_fx_light_update(); ok(f->used && f->gain == 1 && s_lights.n == 1 && s_lights.light[0].flame == 5, "a torch behind the player burns on");
    f->pos[2] = -300; for (i = 0; i < 40; i++) turok_fx_light_update(); ok(!f->used && !s_lights.n, "one missing in plain sight goes out");
    f->used = 1; f->steady = 0; f->gain = 1; f->age = 10; f->pos[2] = 300; for (i = 0; i < 30; i++) turok_fx_light_update(); ok(!f->used, "a burst of fire is not a torch: it goes out off the screen too"); }
  printf("test_fx_shadow(c): %s\n", fail ? "FAIL" : "PASS"); return fail; }
"""
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(PROG.replace("%E%", str(repo / "port/src/effects")))
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-ffunction-sections", "-Wl,--gc-sections", "-w", "-DPLATFORM_3DS=1", "-I", str(repo / "port/include"), str(c), "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[-2500:]); print("test_fx_shadow: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, end=""); fail |= r.returncode
print("test_fx_shadow: %s" % ("FAIL" if fail else "PASS")); sys.exit(1 if fail else 0)
