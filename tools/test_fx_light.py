#!/usr/bin/env python3
"""Flames light the world (turok_fx.h seam 9): the REAL port/src/common/09_fxlight.inc compiled against stubs. Checks:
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
gl = (repo / "port/src/gl/09_fx.inc").read_text(); fx3 = (repo / "port/src/c3d/12_fx.inc").read_text()
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text(); scene = (repo / "src/PR/tengine/scene.c").read_text()
ok("glStencilFunc(GL_NOTEQUAL, g_turok_fx_light_cur->bit, g_turok_fx_light_cur->bit);" in gl and "C3D_StencilTest(true, GPU_NOTEQUAL, bit, bit, bit);" in fx3,
   "GL and PICA: a light passes a pixel once")
ok("C3D_StencilTest(true, GPU_ALWAYS, 1, 0xFF, 0x01);" in c3d and ">> 24) & 1u" in c3d, "PICA: the sun probe keeps to stencil bit 0")
ok(scene.index("turok_fx_stage_grass();") < scene.index("turok_fx_stage_lights();"), "the lit pieces come after the world and its grass")
PROG = r"""
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "turok_fx.h"
#define TENV 0
TurokFxFrame g_turok_fx; int g_cfg_fx_glow = 2, g_cfg_fx_lights = 1, g_cfg_fx_grass = 0;
static const void *s_cur_owner; static int s_fxl_nlight, s_fxl_closed;
static uint8_t tex[2][32 * 32 * 4]; static int ntex;
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void) f; (void) hsh; memcpy(tex[ntex], t, (size_t) w * h * 4); return ++ntex; }
static float bmn[3] = { -50, -20, -30 }, bmx[3] = { 70, 40, 90 };
int tgfx_mesh_bounds(TGfxMesh m, const float **a, const float **b) { (void) m; *a = bmn; *b = bmx; return 8; }
static TGfxMesh s_floor; static TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv) { (void) m; (void) mv; return s_floor; }
static TGfxDrawState s_fs; const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_fs; }
static TGfxMaterial lastm; static int staged;
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp) { (void) m; (void) st; (void) mp; lastm = *mat; return (uint32_t) ++staged; }
static void turok_fx_view_now(void) {}
static float turok_fx_fog_at(const float p[3], float *w) { (void) p; *w = 1; return 0; }
static float fxr_clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static TurokFxSource src[8]; static int nsrc; int turok_fx_sources(const TurokFxSource **o) { *o = src; return nsrc; }
#include "%INC%"
static int fail; static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static float row(const float *r, const float *p) { return r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]; }
static void lamp(int i, float x, float d, int kinds) { TurokFxSource *s = &src[i]; memset(s, 0, sizeof *s); s->pos[0] = x; s->radius = 60; s->dist2 = d * d; s->kinds = (uint8_t) kinds; s->rgb[0] = 200; s->rgb[1] = 100; }
static void run(int n) { int i; for (i = 0; i < 100; i++) turok_fx_light_update(); (void) n; }
int main(void) {
  /* a piece turned a quarter about y, twice as large, moved: world = mv * object */
  const float mv[16] = { 0,0,-2,0,  0,2,0,0,  2,0,0,0,  1000,50,-400,1 }; float mp[16] = { 0 }; TGfxMaterial m; int i, k, good; const TurokFxLightDraw *d;
  memset(&m, 0, sizeof m); m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA; m.key.combine = TGFX_CC_TRILERP_MODULATERGB;
  ok(fxl_textures() && tex[0][(16 * 32 + 16) * 4] > 250 && tex[0][0] == 0 && tex[0][16 * 4] == 0 && tex[1][16 * 4] > 250 && tex[1][0] == 0, "the disc and the strip: full in the middle, nothing on the edge");
  s_fxl_nlight = 1; s_fxl_light[0] = (FxlLight) { { 1100, 80, -380 }, 200, { 1, 1, 1 } };
  turok_fx_light_collect(5, &m, mp, mv); d = &s_fxl_draw[0].d;
  for (i = 0, good = s_fxl_ndraw == 1; i < 3; i++) for (k = -1; k <= 1; k++) {
    float w[3] = { 1100, 80, -380 }, o[3], h; w[i] += 200.0f * k;
    o[0] = (w[2] + 400) / -2; o[1] = (w[1] - 50) / 2; o[2] = (w[0] - 1000) / 2;
    h = row(d->fx[4], o) * 0.028571429f + 0.8f;
    if (fabsf(row(d->fx[2], o) - (i == 0 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f || fabsf(row(d->fx[3], o) - (i == 2 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f || fabsf(h - (i == 1 ? 0.5f + 0.5f * k : 0.5f)) > 1e-3f) good = 0; }
  ok(good, "a turned, scaled, moved piece: the light in the textures' middle, its reach on their edges");
  { s_fxl_draw[0].idx1 = 7; turok_fx_light_replay(7); int a = g_turok_fx_light_cur && g_turok_fx_light_cur->first == 1; s_fxl_cursor = 0; turok_fx_light_replay(7); ok(d->bit == 2 && a && !g_turok_fx_light_cur->first, "stencil bit 1 for the first light, the first piece replayed clears the stencil"); s_fxl_cursor = 0; }
  s_fxl_ndraw = 0; s_fxl_light[0].pos[0] = 3000; turok_fx_light_collect(5, &m, mp, mv); ok(s_fxl_ndraw == 0, "a piece out of reach is not lit");
  s_fxl_light[0].pos[0] = 1100;
  m.key.flags = TGFX_MF_LIGHTING; turok_fx_light_collect(5, &m, mp, mv); m.key.flags = 0;
  m.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; turok_fx_light_collect(5, &m, mp, mv); m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_AA;
  m.key.combine = TGFX_CC_SELFILLUM_TEXTURE_PASS2; turok_fx_light_collect(5, &m, mp, mv); m.key.combine = TGFX_CC_TRILERP_MODULATERGB;
  ok(s_fxl_ndraw == 0, "no actor, no translucent, no self-lit piece");
  /* grass: eye 110 over the ground, a camera along -z (clip z = A w + B, near 4, far 1000) */
  { const float A = 1004.0f / 996, B = -8000.0f / 996; const float H = 110, D = 500; float g, t, tip;
    memset(&g_turok_fx, 0, sizeof g_turok_fx); g_turok_fx.proj[10] = A; g_turok_fx.proj[11] = 1; g_turok_fx.proj[14] = B; g_turok_fx.eye[1] = 50 + 20 + H;
    g_cfg_fx_grass = 1; s_floor = 9; memset(mp, 0, sizeof mp); turok_fx_light_collect(5, &m, mp, mv);
    ok(s_fxl_ndraw == 1 && s_fxl_draw[0].mesh == 9, "ground that grows grass: its floor is lit, not its sides");
    g = (A * D + B + s_fxl_draw[0].mp[14]) / D;                        /* the lit ground at distance D */
    t = D * (1 - FXL_BLADE / H); tip = (A * t + B) / t;                /* the blade whose tip hides it */
    ok(g <= tip + 1e-6f && g > (A * (t * 0.98f) + B) / (t * 0.98f), "its depth lies at the blade's tip, no nearer");
    for (i = 0, good = 1; i < 16; i++) if (i != 14 && s_fxl_draw[0].mp[i] != 0) good = 0;
    ok(good, "only the depth moved, not the place on the screen"); g_cfg_fx_grass = 0; }
  s_fxl_ndraw = 0;
  /* the lights */
  lamp(0, 0, 100, TURFX_SRC_GLOW | TURFX_SRC_LIGHT); lamp(1, 500, 200, TURFX_SRC_GLOW | TURFX_SRC_LIGHT); lamp(2, 1000, 300, TURFX_SRC_GLOW); lamp(3, 1500, 1400, TURFX_SRC_GLOW | TURFX_SRC_LIGHT); nsrc = 4; run(4);
  ok(s_fxl_nlight == 2 && s_fxl_light[0].pos[0] == 0 && s_fxl_light[1].pos[0] == 500, "the near flames light; lava and one past the range do not");
  ok(s_fxl_light[0].col[0] > 0.99f && s_fxl_light[0].reach == 300, "full strength near the eye, the reach from the flame's size");
  lamp(2, 1000, 300, 5); lamp(3, 1500, 310, 5); run(4);
  ok(s_fxl_nlight == 3 && s_fxl_light[2].col[0] < 0.12f && s_fxl_light[1].col[0] > 0.9f, "four flames: three lights, and the third fades as the fourth is as near (no pop)");
  memset(g_turok_fx.proj, 0, sizeof g_turok_fx.proj); g_turok_fx.proj[15] = 1; /* all of it in sight */
  nsrc = 0; run(0); ok(s_fxl_nlight == 0, "the flames gone: no light");
  printf("test_fx_light(c): %s\n", fail ? "FAIL" : "PASS"); return fail; }
"""
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(PROG.replace("%INC%", str(repo / "port/src/common/09_fxlight.inc")))
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-DPLATFORM_3DS=1", "-I", str(repo / "port/include"), str(c), "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr[-2500:]); print("test_fx_light: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, end=""); fail |= r.returncode
print("test_fx_light: %s" % ("FAIL" if fail else "PASS")); sys.exit(1 if fail else 0)
