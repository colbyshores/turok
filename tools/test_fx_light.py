#!/usr/bin/env python3
"""Flames light the world (turok_fx.h seam 9): the REAL port/src/effects/fx_lights.c compiled against stubs. Checks:
  * the falloff: 1 at the light, 0 from its reach on, in the plan and in the height; a piece's rows put the light in the
    middle of both textures and its reach on their edges, whatever the piece's matrix
  * which pieces: within reach only; no actor, no translucent or self-lit piece
  * grass: the floor alone, its depth in front of a blade's tip and its place on the screen unchanged
  * which lights: the three nearest flames, none past the range, no lava; the third fades as a fourth comes as near
  * one light a pixel: each light its own stencil bit, bit 0 left to the PICA's sun probe, the first piece marked
Exit 0 and "test_fx_light: PASS" when clean."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1
gl = (repo / "port/src/effects/gl/worldpiece_gl.c").read_text(); fx3 = (repo / "port/src/c3d/12_fx.inc").read_text() + (repo / "port/src/effects/c3d/worldpiece_c3d.inc").read_text()
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text(); scene = (repo / "src/PR/tengine/scene.c").read_text()
ok("glStencilFunc(GL_NOTEQUAL, (GLint) bit, bit); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);" in gl and "bit == TURFX_GRASS_BIT ? GPU_ALWAYS : GPU_NOTEQUAL, bit, bit, bit);" in fx3,
   "GL and PICA: a light passes a pixel once")
ok("glStencilFunc(GL_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit); glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);" in gl and "C3D_StencilTest(true, GPU_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit, bit);" in fx3
   and "GPU_STENCIL_INVERT" in fx3, "GL and PICA: over the grass it passes only where a blade was drawn, once (issue 6: the foot of a wall)")
ok("C3D_StencilTest(true, GPU_ALWAYS, 1, 0xFF, 0x01);" in c3d and ">> 24) & 1u" in c3d, "PICA: the sun probe keeps to stencil bit 0")
ok(scene.index("turok_fx_stage_grass();") < scene.index("turok_fx_stage_lights();"), "the lit pieces come after the world and its grass")
PROG = r"""
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../src/effects/fx.h"
#define TENV 0
TurokFxFrame g_turok_fx; const TurokFxLightDraw *g_turok_fx_light_cur; int g_cfg_fx_glow = 2, g_cfg_fx_lights = 1, g_cfg_fx_grass = 0, g_cfg_fx_shadows = 0;
static uint8_t tex[2][32 * 32 * 4]; static int ntex;
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void) f; (void) hsh; memcpy(tex[ntex], t, (size_t) w * h * 4); return ++ntex; }
static float bmn[3] = { -50, -20, -30 }, bmx[3] = { 70, 40, 90 };
int tgfx_mesh_bounds(TGfxMesh m, const float **a, const float **b) { (void) m; *a = bmn; *b = bmx; return 8; }
static TGfxMesh s_floor; TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv) { (void) m; (void) mv; return s_floor; }
static TGfxDrawState s_fs; const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_fs; }
static TGfxMaterial lastm; static int staged;
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) { (void) m; (void) st; (void) mp; lastm = *mat; return (uint32_t) ++staged; }
void turok_fx_view_now(void) {}
float turok_fx_fog_at(const float p[3], float *w) { (void) p; *w = 1; return 0; }
static TurokFxSource src[24]; static int nsrc; int turok_fx_sources(const TurokFxSource **o) { *o = src; return nsrc; }
#define pinned_tex_create(w, h, px, hash) tgfx_tex_create(w, h, TGFX_TF_RGBA32, px, hash)
#include "%E%/fx.h"
#include "%E%/fx_worldpiece.c"
#include "%E%/fx_lights.c"
#include "../../tools/fx_rec_stub.h"
static int fail; static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static float row(const float *r, const float *p) { return r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]; }
static void lamp(int i, float x, float d, int kinds) { TurokFxSource *s = &src[i]; memset(s, 0, sizeof *s); s->pos[0] = x; s->radius = 60; s->dist2 = d * d; s->kinds = (uint8_t) kinds; s->rgb[0] = 200; s->rgb[1] = 100; }
static void run(int n) { int i; for (i = 0; i < 100; i++) turok_fx_light_update(); (void) n; }
int main(void) {
  /* a piece turned a quarter about y, twice as large, moved: world = mv * object */
  const float mv[16] = { 0,0,-2,0,  0,2,0,0,  2,0,0,0,  1000,50,-400,1 }; float mp[16] = { 0 }; TGfxMaterial m; int i, k, good; const TurokFxLightDraw *d;
  memset(&m, 0, sizeof m); m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; m.key.combine = TGFX_CC_TRILERP_MODULATERGB;
  ok(fxl_textures() && tex[0][(16 * 32 + 16) * 4] > 250 && tex[0][0] == 0 && tex[0][16 * 4] == 0 && tex[1][16 * 4] > 250 && tex[1][0] == 0, "the disc and the strip: full in the middle, nothing on the edge");
  s_lights.n = 1; s_lights.light[0] = (TurokFxLight) { { 1100, 80, -380 }, 200, { 1, 1, 1 }, 0, 0, 2 };
  turok_fx_light_collect(5, &m, mp, mv); d = &s_piece.draw[0].d;
  for (i = 0, good = s_piece.n == 1; i < 3; i++) for (k = -1; k <= 1; k++) {
    float w[3] = { 1100, 80, -380 }, o[3], h; w[i] += 200.0f * k;
    o[0] = (w[2] + 400) / -2; o[1] = (w[1] - 50) / 2; o[2] = (w[0] - 1000) / 2;
    h = row(d->fx[4], o) * 0.028571429f + 0.8f;
    if (fabsf(row(d->fx[2], o) - (i == 0 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f || fabsf(row(d->fx[3], o) - (i == 2 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f || fabsf(h - (i == 1 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f) good = 0; }
  ok(good, "a turned, scaled, moved piece: the light in the textures' middle, its reach on their edges");
  { turok_fx_piece_use(0); ok(d->bit == 2 && g_turok_fx_light_cur == d && !((2 | 4 | 8 | 32) & (TURFX_GRASS_BIT | 1)), "stencil bit 1 for the first light; the grass and the sun probe have their own"); }
  s_piece.n = 0; s_lights.light[0].pos[0] = 3000; turok_fx_light_collect(5, &m, mp, mv); ok(s_piece.n == 0, "a piece out of reach is not lit");
  s_lights.light[0].pos[0] = 1100;
  m.key.flags = TGFX_MF_LIGHTING; turok_fx_light_collect(5, &m, mp, mv); m.key.flags = 0;
  m.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; turok_fx_light_collect(5, &m, mp, mv); m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA;
  m.key.combine = TGFX_CC_SELFILLUM_TEXTURE_PASS2; turok_fx_light_collect(5, &m, mp, mv); m.key.combine = TGFX_CC_TRILERP_MODULATERGB;
  ok(s_piece.n == 0, "no actor, no translucent, no self-lit piece");
  /* grass: eye 110 over the ground, a camera along -z (clip z = A w + B, near 4, far 1000) */
  { const float A = 1004.0f / 996, B = -8000.0f / 996; const float H = 110, D = 500; float g, t, tip;
    memset(&g_turok_fx, 0, sizeof g_turok_fx); g_turok_fx.proj[10] = A; g_turok_fx.proj[11] = 1; g_turok_fx.proj[14] = B; g_turok_fx.eye[1] = 50 + 20 + H;
    g_cfg_fx_grass = 1; s_floor = 9; memset(mp, 0, sizeof mp); turok_fx_light_collect(5, &m, mp, mv);
    ok(s_piece.n == 2 && s_piece.draw[0].mesh == 5 && !s_piece.draw[0].d.over && s_piece.draw[1].mesh == 9 && s_piece.draw[1].d.over && !memcmp(s_piece.draw[0].d.fx, s_piece.draw[1].d.fx, sizeof s_piece.draw[0].d.fx), "ground that grows grass: lit as it lies, and its floor over the blades");
    ok(s_piece.draw[0].mp[14] == B * 0 + mp[14] || fabsf(s_piece.draw[0].mp[14]) < .02f * D, "the first lies where the ground does");
    g = (A * D + B + s_piece.draw[1].mp[14]) / D;                        /* the lit ground at distance D */
    t = D * (1 - FX_PIECE_BLADE / H); tip = (A * t + B) / t;                /* the blade whose tip hides it */
    ok(g <= tip + 1e-6f && g > (A * (t * 0.98f) + B) / (t * 0.98f), "its depth lies at the blade's tip, no nearer");
    for (i = 0, good = 1; i < 16; i++) if (i != 14 && s_piece.draw[1].mp[i] != 0) good = 0;
    ok(good, "only the depth moved, not the place on the screen"); g_cfg_fx_grass = 0; }
  s_piece.n = 0;
  /* the lights */
  #define TORCH (TURFX_SRC_GLOW | TURFX_SRC_LIGHT | TURFX_SRC_TORCH)
  g_turok_fx.eye[0] = g_turok_fx.eye[1] = g_turok_fx.eye[2] = 0; g_turok_fx.fwd[0] = 1; memset(g_turok_fx.proj, 0, sizeof g_turok_fx.proj); g_turok_fx.proj[15] = 1; /* all of it in sight */
  lamp(0, 0, 0, TORCH); lamp(1, 500, 500, TORCH); lamp(2, 600, 600, TURFX_SRC_GLOW); lamp(3, 1500, 1500, TORCH); nsrc = 4; run(4);
  ok(s_lights.n == 2 && s_lights.light[0].pos[0] == 0 && s_lights.light[1].pos[0] == 500, "the near flames light; lava and one past the range do not");
  ok(s_lights.light[0].col[0] > 0.99f && s_lights.light[0].reach == 300, "full strength near the eye, the reach from the flame's size");
  { float at[4] = { 0, 200, 400, 650 }, was[4] = { 0 }, now[4], jump = 0, eye; int n, most = 0, bits = 1;
    for (i = 0; i < 4; i++) lamp(i, at[i], at[i], TORCH); run(4);
    for (n = 0; n < 160; n++) {                              /* past four torches: the first gives its place to the last */
      eye = 5.0f * n; g_turok_fx.eye[0] = eye; for (i = 0; i < 4; i++) src[i].dist2 = (at[i] - eye) * (at[i] - eye);
      turok_fx_light_update(); memset(now, 0, sizeof now); if (s_lights.n > most) most = s_lights.n;
      for (i = 0; i < s_lights.n; i++) { for (k = 0; k < i; k++) if (s_lights.light[i].bit == s_lights.light[k].bit) bits = 0; for (k = 0; k < 4; k++) if (fabsf(s_lights.light[i].pos[0] - at[k]) < 5) now[k] = s_lights.light[i].col[0]; }
      for (k = 0; k < 4 && n; k++) if (fabsf(now[k] - was[k]) > jump) jump = fabsf(now[k] - was[k]); memcpy(was, now, sizeof was); }
    ok(most == 3 && jump < 0.14f && now[3] > 0.9f && bits, "four torches on the way: three lights, each with its own stencil bit, and no light ever jumps");
    /* a torch's spark is a source of its own for a while */
    memset(s_lights.flame, 0, sizeof s_lights.flame); g_turok_fx.eye[0] = 0; lamp(0, 200, 200, TORCH); nsrc = 1; run(1); lamp(1, 260, 260, TORCH); nsrc = 2; run(1);
    ok(s_lights.n == 1 && fabsf(s_lights.light[0].col[0] - 1) < 0.01f, "a torch and its spark: one light");
    nsrc = 0; for (i = 0, good = 1; i < 10; i++) { turok_fx_light_update(); good &= s_lights.n == 1 && s_lights.light[0].col[0] > 0.99f; }
    ok(good, "a torch between two puffs of flame: its light stays");
    lamp(0, 200, 200, TORCH); lamp(1, 500, 500, TURFX_SRC_GLOW | TURFX_SRC_LIGHT | TURFX_SRC_SHOT); nsrc = 2; turok_fx_light_update();
    ok(s_lights.n == 2 && s_lights.light[s_lights.light[1].burst].burst && s_lights.light[1 - 0].col[0] > 0.99f, "gunfire lights at once, at full strength, beside the torches");
    nsrc = 1; for (i = 0; i < 7; i++) turok_fx_light_update(); ok(s_lights.n == 1, "... and is gone as fast"); }
  /* energy weapons: a muzzle flash, a shot that outruns FXL_SAME in every frame, then the wall it hits far behind both */
  { const int SHOT = TURFX_SRC_GLOW | TURFX_SRC_LIGHT | TURFX_SRC_SHOT, HIT = TURFX_SRC_GLOW | TURFX_SRC_LIGHT; int t, f, full;
    for (t = 0; t < 4; t += 3) {                             /* no torch about, then three */
      memset(s_lights.flame, 0, sizeof s_lights.flame); for (i = 0; i < t; i++) lamp(i, 100 + 200 * i, 100 + 200 * i, TORCH); nsrc = t; run(12);
      lamp(t, 40, 40, HIT); nsrc = t + 1; turok_fx_light_update();
      for (f = 0; f < 3; f++) { lamp(t, 150 + 150 * f, 150 + 150 * f, SHOT); turok_fx_light_update(); }
      lamp(t, 640, 640, HIT); turok_fx_light_update();
      for (i = 0, good = 0; i < s_lights.n; i++) good |= s_lights.light[i].burst && s_lights.light[i].pos[0] == 640 && s_lights.light[i].col[0] > 0.99f;
      ok(good && s_lights.n <= FXL_LIGHTS, t ? "a shot hits a wall among three torches: the wall is lit in that frame" : "a shot hits a wall: the wall is lit in that frame"); }
    for (t = 0; t < 4; t += 3) {                             /* as logged: sparks of radius 12 stay behind the shot, the flash is 577 */
      memset(s_lights.flame, 0, sizeof s_lights.flame); for (i = 0; i < t; i++) lamp(i, 100 + 200 * i, 100 + 200 * i, TORCH); nsrc = t; run(12);
      for (i = 0; i < 4; i++) { lamp(t + i, 700 + 140 * i, 700 + 140 * i, HIT); src[t + i].radius = 12; } nsrc = t + 4; turok_fx_light_update();
      lamp(t + 4, 1150, 1150, HIT); src[t + 4].radius = 577; nsrc = t + 5; turok_fx_light_update();
      for (i = 0, good = 0; i < s_lights.n; i++) good |= s_lights.light[i].burst && s_lights.light[i].pos[0] == 1150;
      ok(good, t ? "an energy shot's flash on the wall outshines the sparks of its trail, among torches" : "an energy shot's flash on the wall outshines the sparks of its trail"); }
    { float at0 = 0; int same = 1;                           /* the trail alone: one light, and it stays put */
      memset(s_lights.flame, 0, sizeof s_lights.flame); for (i = 0; i < 9; i++) { lamp(i, 128 + 51 * i, 128 + 51 * i, HIT); src[i].radius = 12; } nsrc = 9;
      for (f = 0; f < 30; f++) { turok_fx_light_update(); if (f == 1) at0 = s_lights.light[0].pos[0]; if (f > 1) same &= s_lights.n == 1 && s_lights.light[0].pos[0] == at0; }
      for (f = 0; f < 60; f++) turok_fx_light_update();
      ok(same && s_lights.n == 1 && s_lights.light[0].burst, "a trail of sparks in the air: one light, it does not hop, and it never turns into a torch");
      for (i = 0; i < 19; i++) { lamp(i, 130 * (i % 9) + 40, 130 * (i % 9) + 40, HIT); src[i].pos[1] = 200 * (i / 9); src[i].radius = 12; } nsrc = 19; turok_fx_light_update();
      lamp(19, 900, 900, HIT); src[19].pos[1] = 700; src[19].radius = 577; nsrc = 20; turok_fx_light_update();
      ok(s_lights.n == 1 && s_lights.light[0].pos[1] == 700, "more sparks than can be followed: the flash still lights"); }
    for (i = 0; i < 9; i++) src[i].radius = 60;
    memset(s_lights.flame, 0, sizeof s_lights.flame); lamp(0, 640, 640, HIT); lamp(1, 40, 40, HIT); nsrc = 2; turok_fx_light_update();
    ok(s_lights.n == 2, "the next muzzle flash does not put the impact's light out");
    memset(s_lights.flame, 0, sizeof s_lights.flame); for (f = 0, nsrc = 1, full = 1; f < 36; f++) { lamp(0, 30 * f + 150 * (f & 1), 30 * f + 150 * (f & 1), f % 4 == 3 ? HIT : SHOT); turok_fx_light_update(); full &= s_lights.light[0].pos[0] == src[0].pos[0]; }
    ok(full, "a hail of shots: the newest always lights"); }
  nsrc = 0; run(0); ok(s_lights.n == 0, "the flames gone: no light");
  printf("test_fx_light(c): %s\n", fail ? "FAIL" : "PASS"); return fail; }
"""
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(PROG.replace("%E%", str(repo / "port/src/effects")))
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-ffunction-sections", "-Wl,--gc-sections", "-w", "-DPLATFORM_3DS=1", "-I", str(repo / "port/include"), str(c), "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[-2500:]); print("test_fx_light: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, end=""); fail |= r.returncode
print("test_fx_light: %s" % ("FAIL" if fail else "PASS")); sys.exit(1 if fail else 0)
