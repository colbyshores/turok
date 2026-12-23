#!/usr/bin/env python3
"""Glow halos and the blood exclusion (turok_fx.h seam 3/3c/3d/4): the REAL port/src/common/08_fx.inc compiled
on the host with stubbed neighbours, plus source scans of the particle draw and the stage.

Classes guarded (the pillar-torch report, owner 2026-12-22: "glow effect is not showing up at all angles
around the pillar ... this is a class of bug"):
  * classification   - emissive across the particle render modes (ZB_CLD_SURF, CLD_SURF, ZB_XLU_DECAL,
                       PCL_SURF_BLEND sparkle, TEX_EDGE, XLU_SURF) and both particle combiners:
                        - CI4_IA (PSEUDOCOLOR_PRIMALPHA): saturated flames (mx>=160, range>=96) AND
                          white-hot / pale / blue-white (mn>=192 and mx>=224). The measured smoke/dust/
                          debris pairs (173,173,156 / 140,139,113 / 215,210,174 / 114,114,86) stay out:
                          their darkest channel is <= 174.
                        - CI4_RGBA / CI8_RGBA (DECALRGBA_PRIMALPHA, ENV white): the texture's brightness
                          census (seam 3c, made at decode) decides: a bright core passes tinted by the
                          sprite's channel maxima; a dark sprite does not.
                       A faded particle (PRIM a < 24) never glows. World render modes never classify.
  * known emitters   - turok_fx_glow_particle answers TGFX_MF_GLOWFORCE for the torch / PILLAR-torch /
                       fire-niche / brazier / lava-lick identities (the heat table's census): they glow
                       whatever the pair draws. Blood is checked FIRST (NOGLOW wins over a force type).
  * blood            - unchanged hard exclusion: every *BLOOD* type in parttype.h and any effect carrying
                       PARTICLE_BEHAVIOR_BLOODEFFECT is tagged NOGLOW; a tagged draw makes no source,
                       no halo at all. The tag is stripped at stage (like GLOWFORCE).
  * per-emitter halos- ONE halo per merged source (the largest alpha-weighted particle of the frame, so
                       the representative follows the animation), travelling with the source through the
                       finish sort and the cap's eviction. A close torch can no longer fill the cap with
                       its own particles and starve every other emitter (the old halo dropped=11629).
                       The area budget trims enlargement down to a floor: an emitter is never starved whole.
  * wrap fidelity    - the halo samples with the SOURCE's wrap/mirror bits (particle.c binds the sprite
                       G_TX_WRAP|G_TX_MIRROR and folds the mirror into raw UVs 0..2): a halo that clamped
                       where the sprite mirrored read the edge texels and the silhouette was wrong/empty.
  * shaped halos     - tier 1: two enlarged additive copies of the sprite itself (tight rim + wider soft
                       stroke); tier 2 adds a THIRD, wider very-soft feathered layer (K_FAR) - the softer
                       tier. The sprite's own texture/UV mapping, fog and fade scaling, FX_ADD +
                       MODULATERGBA, staged with the world projection; fogged-out and behind-the-eye
                       flames draw nothing.
  * no ground pools  - the radial dot and the fx_glow 2 ground light pools are GONE (owner 2026-12-22:
                       "I dont like the yellow blob light at the base of the lightsource"). No dot
                       texture, no blob quads anywhere; the [fx] log keeps blobs= (always 0) for parser
                       compatibility.
  * rays are gone    - the sun-streak overlay stays removed."""
import subprocess, sys, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
inc = repo / "port/src/common/08_fx.inc"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
parttype = (repo / "src/PR/tengine/parttype.h").read_text()
particle_c = (repo / "src/PR/tengine/particle.c").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-78s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

# ---- census: the blood type list == every *BLOOD* type in parttype.h ----
pt = {m.group(1): int(m.group(2)) for m in re.finditer(r"^#define\s+(PARTICLE_TYPE_\w+)\s+(\d+)\b", parttype, re.M)}
blood_pt = {v for n, v in pt.items() if "BLOOD" in n.upper()}
inc_src = inc.read_text()
enum = re.search(r"enum \{ FXG_PT_BLOOD.*?\};", inc_src, re.S)
ok(enum is not None, "the blood type enum exists in 08_fx.inc")
fxg = {int(v) for v in re.findall(r"FXG_PT_\w+\s*=\s*(\d+)", enum.group(0))} if enum else set()
ok(fxg == blood_pt, "the blood enum == every *BLOOD* PARTICLE_TYPE_* in parttype.h (%d types)" % len(blood_pt))
if fxg != blood_pt:
    print("   only in enum:", sorted(fxg - blood_pt), " only in parttype.h:", sorted(blood_pt - fxg))
ok("PARTICLE_BEHAVIOR_BLOODEFFECT" in parttype and "(1 << 25)" in parttype,
   "parttype.h PARTICLE_BEHAVIOR_BLOODEFFECT is (1 << 25) (the flag FXG_BLOOD_EFFECT_FLAG mirrors)")

# ---- the particle draw tags blood AND known emitters, gated by fx_glow, like the heat tag ----
ok(len(re.findall(r"pmat\.key\.flags \|= turok_fx_glow_particle", particle_c)) == 1
   and re.search(r"if \(g_cfg_fx_glow && pThis->m_pEffect\)[^\n]*\n\s*pmat\.key\.flags \|= turok_fx_glow_particle\(\(uint32_t\) pThis->m_pEffect->m_dwFlags, \(int\) pThis->m_pEffect->m_nTextureSet, \(int\) pThis->ah\.ih\.m_nObjType\)", particle_c) is not None,
   "particle.c calls turok_fx_glow_particle once, only under fx_glow, with flags + texture set + type")
ok("TGFX_MF_NOGLOW" in stage and re.search(r"flags &= ~\(uint32_t\)[^;]*TGFX_MF_NOGLOW", stage) is not None,
   "the stage strips TGFX_MF_NOGLOW: no backend sees the tag")
ok(re.search(r"flags &= ~\(uint32_t\)[^;]*TGFX_MF_GLOWFORCE", stage) is not None,
   "the stage strips TGFX_MF_GLOWFORCE too: no backend sees the force tag")
ok("TGFX_MF_GLOWFORCE" in (repo / "port/include/turok_gfx.h").read_text(),
   "TGFX_MF_GLOWFORCE is a key flag (set by the seam, read by the gather, stripped at stage)")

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
int g_cfg_debug;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_sunlight;
int g_cfg_fx_heat, g_cfg_fx_heat_force, g_cfg_fx_water_warp, g_cfg_fx_grass;
static void turok_fx_heat_stage(void) {}
static void turok_fx_heat_end_frame(void) {}
static void turok_fx_grass_end_frame(void) {}
static void turok_fx_wrefl_stage(void) {}
static void turok_fx_wrefl_end_frame(void) {}
static void turok_fx_wbake_stage(void) {}
static void turok_fx_water_level(int l) { (void) l; }
static int turok_fx_wrefl_assign(int e, TGfxMesh m, const float *b, const float *mv) { (void)e;(void)m;(void)b;(void)mv; return 1; }
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float b_mn[3] = {0,0,0}, b_mx[3] = {1,1,1};
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) { (void)m; *mn = b_mn; *mx = b_mx; return 4; }
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = 1000; f->eye[1] = 200; f->eye[2] = -500;
  f->fwd[2] = -1; f->right[0] = 1; f->up[1] = 1; }
/* the staging stub records every overlay draw: its vertices, material and matrix */
#define STAGE_MAX 40
static int s_staged_draws, s_staged_verts;
static TGfxVtxDyn s_stage_v[STAGE_MAX][18];
static TGfxMaterial s_stage_m[STAGE_MAX];
static TGfxDrawState s_stage_st[STAGE_MAX];
static float s_stage_mp[STAGE_MAX][16];
static int s_stage_nv[STAGE_MAX];
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) {
  (void)prim;
  if (s_staged_draws < STAGE_MAX && nv <= 18) {
    memcpy(s_stage_v[s_staged_draws], v, (size_t)nv * sizeof(TGfxVtxDyn));
    s_stage_m[s_staged_draws] = *mat; memcpy(s_stage_mp[s_staged_draws], mp, sizeof s_stage_mp[0]);
    s_stage_st[s_staged_draws] = *st;
    s_stage_nv[s_staged_draws] = nv;
  }
  s_staged_draws++; s_staged_verts += nv; return 1; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }
/* a small texture registry: handles 1..63 carry a content hash (0 = unknown). The seam 3c brightness
 * census and the seam 3b mask cache are both keyed by it; an unregistered handle hashes 0 and is
 * classified by the material alone (the flames), never by the census. */
static uint64_t s_texhash[64];
uint64_t tgfx_tex_hash(TGfxTex t) { return (t > 0 && t < 64) ? s_texhash[t] : 0; }
int tgfx_tex_alive(TGfxTex t) { return t != 0; }
void tgfx_tex_release(TGfxTex t) { (void)t; }
float turok_fx_game_ground(float x, float z, int *okp) { (void)x;(void)z; *okp = 1; return 0.0f; }
#include "%INC%"
static int fail;
static void ok(int c, const char *w) { printf("%-78s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
/* a flame-like emissive material: PRIM white over ENV 247,203,0 (the measured torch pair) */
static TGfxMaterial s_flame;
/* a bright GREEN emissive pair: what green blood looks like to the colour test */
static TGfxMaterial s_green;
static void quad(TGfxVtxDyn q[6], float cx, float cy, float cz, float r) {
  int i; for (i = 0; i < 6; i++) {
    q[i].x = cx + ((i == 1 || i == 2 || i == 4) ? r : -r);
    q[i].y = cy + ((i >= 2 && i != 3) ? r : -r);
    q[i].z = cz; q[i].u = (i == 1 || i == 2) ? 32.0f : 0.0f; q[i].v = (i >= 2) ? 32.0f : 0.0f; } }
/* fill an 8x8 RGBA image: `lum` grey with full alpha (a sprite's decoded pixels) */
static void img_fill(uint8_t img[8*8*4], int r, int g, int b, int a) {
  int i; for (i = 0; i < 64; i++) { img[i*4] = (uint8_t) r; img[i*4+1] = (uint8_t) g; img[i*4+2] = (uint8_t) b; img[i*4+3] = (uint8_t) a; } }
static void set_view(void) {
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
  s_nmtx_proj[3] = 1.0f; s_nmtx_proj[15] = -1000.0f;
  s_nmtx_proj[8] = -1.0f; s_nmtx_proj[12] = -500.0f;
  s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -200.0f;
  s_nmtx_proj[2] = 0.5f; s_nmtx_proj[14] = -500.0f;
  memset(s_nmtx_stack, 0, sizeof s_nmtx_stack);
  { int k; for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f; }
  g_turok_fx.view_valid = 0; }
int main(void) {
  TGfxVtxDyn q[6]; int i, k;
  memset(&s_flame, 0, sizeof s_flame);
  s_flame.key.render = TGFX_RM_ZB_CLD_SURF; s_flame.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
  s_flame.prim[0] = s_flame.prim[1] = s_flame.prim[2] = 255; s_flame.prim[3] = 200;
  s_flame.env[0] = 247; s_flame.env[1] = 203; s_flame.env[2] = 0; s_flame.env[3] = 255;
  s_flame.tex = 41; s_flame.tex_scale_s = 1.0f / 32.0f; s_flame.tex_scale_t = 1.0f / 32.0f;
  s_flame.tex_q_s = 1.0f; s_flame.tex_q_t = 1.0f;
  s_green = s_flame; s_green.env[0] = 0; s_green.env[1] = 200; s_green.env[2] = 0;
  /* the camera: eye (1000,200,-500) looking down +x; w = x - 1000 */
  set_view();

  /* ---- the blood classification ---- */
  ok(turok_fx_glow_particle(0, 0, 9) == TGFX_MF_NOGLOW, "PARTICLE_TYPE_BLOOD (9) is tagged NOGLOW");
  ok(turok_fx_glow_particle(0, 0, 48) == TGFX_MF_NOGLOW && turok_fx_glow_particle(0, 0, 304) == TGFX_MF_NOGLOW,
     "green blood (48) and player impact blood (304) are tagged NOGLOW");
  ok(turok_fx_glow_particle(0, 0, 56) == TGFX_MF_NOGLOW && turok_fx_glow_particle(0, 0, 79) == TGFX_MF_NOGLOW,
     "the spurt/green-blood kill types are tagged NOGLOW");
  ok(turok_fx_glow_particle(1u << 25, 0, 13) == TGFX_MF_NOGLOW, "any effect with PARTICLE_BEHAVIOR_BLOODEFFECT is tagged, whatever its type");
  ok(turok_fx_glow_particle(1u << 25, 0, 286) == TGFX_MF_NOGLOW, "blood wins over the force list: a BLOODEFFECT-flagged pillar type is still NOGLOW");
  ok(turok_fx_glow_particle(0, 0, 5) == 0 && turok_fx_glow_particle(0, 0, 120) == 0,
     "plasma (5) and the energy shot (120) are NOT tagged: flames and energy keep their colour classification");
  ok(turok_fx_glow_particle(0x4000, 0, 946) == 0, "the lava flame effect pair WITHOUT its texture set is not forced (the set is part of the identity)");

  /* ---- known emitters force: the pillar report's flames glow whatever their colour pair ---- */
  ok(turok_fx_glow_particle(0, 0, 131) == TGFX_MF_GLOWFORCE && turok_fx_glow_particle(0, 0, 285) == TGFX_MF_GLOWFORCE
     && turok_fx_glow_particle(0, 0, 286) == TGFX_MF_GLOWFORCE,
     "torch (131), wall torch (285) and PILLAR torch (286) answer GLOWFORCE (the owner's pillar flames)");
  ok(turok_fx_glow_particle(0, 0, 181) == TGFX_MF_GLOWFORCE && turok_fx_glow_particle(0, 0, 182) == TGFX_MF_GLOWFORCE
     && turok_fx_glow_particle(0, 0, 190) == TGFX_MF_GLOWFORCE && turok_fx_glow_particle(0, 0, 191) == TGFX_MF_GLOWFORCE
     && turok_fx_glow_particle(0, 0, 193) == TGFX_MF_GLOWFORCE && turok_fx_glow_particle(0, 0, 297) == TGFX_MF_GLOWFORCE,
     "fire niches, braziers and burning shrines (the heat table's set-919 census) answer GLOWFORCE");
  ok(turok_fx_glow_particle(0x4000u, 946, 999) == TGFX_MF_GLOWFORCE && turok_fx_glow_particle(0x1004000u, 946, 999) == TGFX_MF_GLOWFORCE,
     "the lava-lick effect pair (flags 0x4000 / 0x1004000 on set 946) answers GLOWFORCE");
  /* a forced emitter gathers even with a dark pair (a charred flame frame), but not faded out */
  g_cfg_fx_glow = 1; g_cfg_fx_heat = 0;
  s_fx_src_n = 0; s_fx_src_final = 0;
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  { TGfxMaterial f = s_flame; f.key.flags = TGFX_MF_GLOWFORCE; f.env[0] = 30; f.env[1] = 25; f.env[2] = 20;
    f.prim[0] = 40; f.prim[1] = 35; f.prim[2] = 30;
    ok(!turok_fx_emissive(&f, (uint8_t[3]){0,0,0}), "a dark pair fails the colour test on its own (why force exists)");
    turok_fx_gather(q, 6, &f, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 1 && (s_fx_src[0].kinds & TURFX_SRC_GLOW), "a GLOWFORCE particle is a source whatever its colour pair"); }
  turok_fx_end_frame();
  s_fx_src_n = 0; s_fx_src_final = 0;
  { TGfxMaterial f = s_flame; f.key.flags = TGFX_MF_GLOWFORCE; f.prim[3] = 10;   /* faded out */
    turok_fx_gather(q, 6, &f, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 0, "a GLOWFORCE particle that has faded out (PRIM a 10) still makes no source"); }
  turok_fx_end_frame();

  /* ---- a tagged particle is not gathered, even when its colour passes the emissive test ---- */
  g_cfg_fx_glow = 1; g_cfg_fx_heat = 0;
  s_fx_src_n = 0; s_fx_src_final = 0;
  { TGfxMaterial g = s_green; uint8_t c[3];
    ok(turok_fx_emissive(&g, c) && c[1] > 150, "bright green (ENV 0,200,0) passes the emissive colour test (why blood needs a tag)"); }
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  { TGfxMaterial g = s_green; g.key.flags = TGFX_MF_NOGLOW;
    turok_fx_gather(q, 6, &g, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 0, "a NOGLOW-tagged bright particle makes no source (no halo at all)"); }
  { TGfxMaterial g = s_green;
    turok_fx_gather(q, 6, &g, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 1, "the same bright particle without the tag is a source"); }
  turok_fx_end_frame();

  /* ---- classification: the render modes a particle billboard can reach ---- */
  { const int rms[] = { TGFX_RM_ZB_CLD_SURF, TGFX_RM_CLD_SURF, TGFX_RM_ZB_XLU_DECAL, TGFX_RM_PCL_SURF_BLEND,
                        TGFX_RM_TEX_EDGE, TGFX_RM_TEX_EDGE_NODEPTH, TGFX_RM_XLU_SURF };
    int all = 1, k;
    for (k = 0; k < (int)(sizeof rms / sizeof rms[0]); k++) {
      TGfxMaterial m = s_flame; uint8_t c[3]; m.key.render = (uint16_t) rms[k];
      if (!turok_fx_emissive(&m, c)) all = 0; }
    ok(all, "every particle render mode classifies (ZB_CLD_SURF, CLD_SURF, XLU_DECAL, sparkle BLEND, TEX_EDGE, XLU_SURF)"); }
  { TGfxMaterial m = s_flame; uint8_t c[3]; m.key.render = TGFX_RM_PASS_XLU_SURF;   /* a world mode */
    ok(!turok_fx_emissive(&m, c), "a world render mode never classifies (the mask is the particle modes only)"); }

  /* ---- classification: white-hot / pale / blue-white flames pass; smoke/dust/debris stay out ---- */
  { const int whites[][3] = { {240,240,240}, {200,220,255}, {230,235,225}, {255,250,240} };
    int all = 1, k;
    for (k = 0; k < 4; k++) { TGfxMaterial m = s_flame; uint8_t c[3];
      m.env[0] = whites[k][0]; m.env[1] = whites[k][1]; m.env[2] = whites[k][2];
      if (turok_fx_emissive(&m, c) != FXG_PASS_WHITE) all = 0; }
    ok(all, "white-hot, blue-white and pale flames pass (the owner's pillar flames: mn>=192, mx>=224)"); }
  { const int smokes[][3] = { {173,173,156}, {140,139,113}, {215,210,174}, {114,114,86} };
    int all = 1, k;
    for (k = 0; k < 4; k++) { TGfxMaterial m = s_flame; uint8_t c[3];
      m.env[0] = smokes[k][0]; m.env[1] = smokes[k][1]; m.env[2] = smokes[k][2];
      if (turok_fx_emissive(&m, c)) all = 0; }
    ok(all, "the measured smoke/dust/debris pairs stay out (darkest channel <= 174: warm grey is not white-hot)"); }
  { TGfxMaterial m = s_flame; uint8_t c[3]; m.prim[3] = 10;
    ok(!turok_fx_emissive(&m, c), "a faded particle (PRIM a 10) never glows"); }

  /* ---- classification: DECALRGBA sprites (CI4_RGBA / CI8_RGBA) via the brightness census ---- */
  { static uint8_t img[8*8*4];
    TGfxMaterial m = s_flame; uint8_t c[3];
    m.key.combine = TGFX_CC_DECALRGBA_PRIMALPHA; m.env[0] = m.env[1] = m.env[2] = 255;   /* what particle.c sets */
    s_texhash[55] = 0xBEEF1234ABCD0001ULL;
    img_fill(img, 255, 252, 245, 255);
    turok_fx_tex_created(55, 8, 8, img, 0xBEEF1234ABCD0001ULL);
    m.tex = 55;
    ok(turok_fx_emissive(&m, c) == FXG_PASS_DECAL && c[0] >= 200, "a bright DECALRGBA sprite passes via the texture census, tinted by its own maxima");
    s_texhash[56] = 0xDEAD0000BEEF0002ULL;
    img_fill(img, 58, 56, 48, 255);
    turok_fx_tex_created(56, 8, 8, img, 0xDEAD0000BEEF0002ULL);
    m.tex = 56;
    ok(!turok_fx_emissive(&m, c), "a dark DECALRGBA sprite (debris, wet soot) is rejected by the census");
    m.tex = 57;   /* unregistered handle: no census entry */
    ok(!turok_fx_emissive(&m, c), "a DECALRGBA sprite with no census entry is not guessed bright"); }

  /* ---- per-emitter halos: one representative per merged source, fairness across emitters ---- */
  s_fx_src_n = 0; s_fx_src_final = 0;
  for (k = 0; k < 5; k++) { quad(q, 2000.0f + 3.0f * k, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS); }
  ok(s_fx_src_n == 1 && s_fx_halo[0].valid, "five flames of one torch merge into ONE source with ONE representative halo (per emitter, not per sprite)");
  ok(s_fx_halo[0].tex == s_flame.tex && s_fx_halo[0].ts == s_flame.tex_scale_s && s_fx_halo[0].tq == s_flame.tex_q_s,
     "the halo carries the sprite's own texture and texcoord mapping (the animated frame it drew)");
  ok(fabsf(s_fx_halo[0].c[0] - 2000.0f) < 4.0f && fabsf(s_fx_halo[0].c[1] - 300.0f) < 4.0f,
     "the halo quad was transformed to world space (identity modelview here)");
  ok(fabsf(s_fx_halo[0].v[0].u - q[0].u) < 1e-5f && fabsf(s_fx_halo[0].v[0].v - q[0].v) < 1e-5f,
     "the raw UVs are kept (the same sprite frame is sampled)");
  { float fade = 200.0f / 255.0f;
    ok(fabsf(s_fx_halo[0].fade - fade) < 1e-4f, "the sprite's own alpha (PRIM a 200/255) is carried as the halo fade"); }
  /* the representative is the largest alpha-weighted particle and follows the animation frame */
  { TGfxMaterial big = s_flame; big.tex = 42;                       /* a later frame, drawn bigger */
    quad(q, 2000.0f + 12.0f, 300.0f, -500.0f, 40.0f);
    turok_fx_gather(q, 6, &big, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 1 && s_fx_halo[0].tex == 42, "a bigger later particle becomes the emitter's representative (the halo follows the animation)");
    { TGfxMaterial dim = s_flame; dim.prim[3] = 30;                 /* same size, faded: lower score */
      quad(q, 2000.0f + 12.0f, 300.0f, -500.0f, 40.0f);
      turok_fx_gather(q, 6, &dim, TGFX_PRIM_TRIS);
      ok(s_fx_halo[0].tex == 42, "a faded same-size particle does not steal the representative (alpha-weighted score)"); } }
  turok_fx_end_frame();
  ok(!s_fx_halo[0].valid, "the frame boundary retires the representatives with their sources");

  /* fairness: one close torch (many particles) must not starve a far emitter */
  s_fx_src_n = 0; s_fx_src_final = 0;
  for (k = 0; k < 30; k++) { quad(q, 2000.0f + 3.0f * k, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS); }
  quad(q, 12000.0f, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  ok(s_fx_src_n == 2 && s_fx_halo[0].valid && s_fx_halo[1].valid,
     "30 flames of one torch + one far emitter: BOTH emitters get a halo (the old per-sprite cap starved the far one)");
  turok_fx_end_frame();

  /* the source cap: every kept emitter keeps its halo; the kept ones are the nearest */
  s_fx_src_n = 0; s_fx_src_final = 0;
  for (k = 0; k < 40; k++) { quad(q, 1000.0f + 400.0f * (k + 1), 200.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS); }
  turok_fx_sources_finish();
  ok(s_fx_src_n == TURFX_SRC_MAX && s_fx_src_dropped > 0, "the emitter cap holds at TURFX_SRC_MAX and counts the overflow");
  { int all_valid = 1, sorted = 1, kept_near = 0;
    for (i = 0; i < s_fx_src_n; i++) {
      if (!(s_fx_src[i].kinds & TURFX_SRC_GLOW) || !s_fx_halo[i].valid) all_valid = 0;
      if (i && s_fx_src[i].dist2 < s_fx_src[i - 1].dist2) sorted = 0;
      if (s_fx_src[i].pos[0] < 2500.0f) kept_near = 1; }
    ok(all_valid, "every capped source keeps a valid halo representative (the halo travels with the source)");
    ok(sorted && kept_near, "the kept emitters are the nearest ones, sorted nearest first"); }
  turok_fx_end_frame();

  /* ---- the overlay draws: two feathered layers, the sprite itself, additive ---- */
  g_cfg_fx_glow = 1; g_turok_fx.view_valid = 0;
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0; s_staged_verts = 0;
  turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  turok_fx_stage_overlays();
  ok(s_staged_draws == 1 && s_stage_nv[0] == 12, "one flame: one halo draw of two quads (the two feather layers)");
  ok(s_stage_m[0].tex == s_flame.tex, "the halo draws the SPRITE texture, not the radial dot");
  ok(s_stage_m[0].key.render == TGFX_RM_FX_ADD && s_stage_m[0].key.combine == TGFX_CC_MODULATERGBA,
     "additive, alpha-masked (texel * vertex colour), depth-tested: FX_ADD + MODULATERGBA");
  ok(s_stage_m[0].tex_q_s == s_flame.tex_q_s && s_stage_m[0].tex_scale_s == s_flame.tex_scale_s,
     "the halo samples with the sprite's own quantizer and scale (the silhouette matches the sprite)");
  { const TGfxVtxDyn *v = s_stage_v[0]; int layer, good = 1, uvgood = 1;
    for (layer = 0; layer < 2; layer++) {
      const float k = (layer == 0) ? TURFX_HALO_K_OUT : TURFX_HALO_K_IN;
      for (i = 0; i < 6; i++) {
        const TGfxVtxDyn *s = &v[layer * 6 + i];
        const float dx = s->x - 2000.0f, dy = s->y - 300.0f, dz = s->z + 500.0f;
        const float d0 = sqrtf((q[i].x - 2000.0f) * (q[i].x - 2000.0f) + (q[i].y - 300.0f) * (q[i].y - 300.0f));
        const float d1 = sqrtf(dx * dx + dy * dy + dz * dz);
        if (fabsf(d1 - k * d0) > 0.05f) good = 0;
        if (fabsf(s->u - q[i].u) > 1e-4f || fabsf(s->v - q[i].v) > 1e-4f) uvgood = 0; } }
    ok(good, "each layer is the sprite quad enlarged about its centre (outer then inner, K_OUT then K_IN)");
    ok(uvgood, "the enlarged copies keep the sprite's UVs (the same silhouette, not a resampled blob)"); }
  { const TGfxVtxDyn *v = s_stage_v[0]; int outer = v[0].rgba[0], inner = v[6].rgba[0];
    ok(inner > outer && outer > 0, "the inner rim layer is brighter than the outer soft one (feathered falloff)"); }
  { const TGfxVtxDyn *v = s_stage_v[0]; int tinted = v[0].rgba[0] > v[0].rgba[2];
    ok(tinted, "the halo carries the emitter's colour (orange flame: red over blue)"); }
  ok(memcmp(s_stage_mp[0], g_turok_fx.proj, sizeof g_turok_fx.proj) == 0, "staged with the world projection (stereo resubmits it like any draw)");
  ok(s_stage_m[0].key.render == TGFX_RM_FX_ADD, "halos are depth-tested (occlusion by walls holds)");
  /* owner bug 1 (2026-12-23): "glow effect is not being occluded by the geometry it is emitted from ...
     should not be showing up on top of the torch pillar; should be occluded the same way the actual flame is
     occluded". The halo is a billboard in open air coplanar with its source sprite (which writes no depth), so
     it needs a STRICT depth test with NO decal pull: TGFX_ZMODE_OPA (PICA GPU_GREATER / GL LESS, offset 0).
     DEC applied TGFX3DS_DEPTH_DECAL_BIAS (0.0015 stored-depth: 52u@400, 185u@800) so the halo bled over the
     pillar in front of the flame. Depth test ON, depth WRITE OFF (an additive overlay must not occlude the
     world), depth COMPARE ON, additive blend. */
  ok(s_stage_st[0].zm == TGFX_ZMODE_OPA,
     "halo overlay draw state uses TGFX_ZMODE_OPA (strict depth test, no decal pull) - owner bug 1");
  ok(s_stage_st[0].zm != TGFX_ZMODE_DEC,
     "halo overlay draw state is NOT TGFX_ZMODE_DEC (no decal bias bleeding the halo over the pillar)");
  ok(s_stage_st[0].dt == 1, "halo overlay: depth TEST on (a halo behind the pillar must fail depth)");
  ok(s_stage_st[0].du == 0, "halo overlay: depth WRITE off (an additive overlay must not occlude the world)");
  ok(s_stage_st[0].dc == 1, "halo overlay: depth COMPARE on (not ALWAYS)");
  ok(s_stage_st[0].dsp == 0, "halo overlay: depth from the interpolated fragment, not the primitive");
  ok(s_stage_m[0].key.render == TGFX_RM_FX_ADD, "halo overlay: additive blend (FX_ADD)");

  /* ---- fx_glow 2: the wider/softer tier - a third FAR feather layer, and NO ground pools anywhere ---- */
  turok_fx_end_frame();
  g_cfg_fx_glow = 2; g_turok_fx.view_valid = 0;
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0; s_staged_verts = 0;
  turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  turok_fx_stage_overlays();
  ok(s_staged_draws == 1 && s_stage_nv[0] == 18, "fx_glow 2: ONE halo draw of THREE quads (the FAR feather joins) and nothing else (no pool draw)");
  ok(s_fx_blobs == 0, "fx_glow 2 draws no ground blobs (the light pools are gone; the counter stays 0)");
  { const TGfxVtxDyn *v = s_stage_v[0]; int layer, good = 1;
    const float ks[3] = { TURFX_HALO_K_FAR, TURFX_HALO_K_OUT, TURFX_HALO_K_IN };
    for (layer = 0; layer < 3; layer++) {
      for (i = 0; i < 6; i++) {
        const TGfxVtxDyn *s2 = &v[layer * 6 + i];
        const float dx = s2->x - 2000.0f, dy = s2->y - 300.0f, dz = s2->z + 500.0f;
        const float d0 = sqrtf((q[i].x - 2000.0f) * (q[i].x - 2000.0f) + (q[i].y - 300.0f) * (q[i].y - 300.0f));
        const float d1 = sqrtf(dx * dx + dy * dy + dz * dz);
        if (fabsf(d1 - ks[layer] * d0) > 0.05f) good = 0; } }
    ok(good, "tier 2 layers are the FAR, OUT, IN enlargements of the sprite quad about its centre"); }
  { const TGfxVtxDyn *v = s_stage_v[0];
    ok(v[12].rgba[0] > v[6].rgba[0] && v[6].rgba[0] > v[0].rgba[0] && v[0].rgba[0] > 0,
       "tier 2 gains fall off outward: rim > outer > far (the wide feather is the softest)"); }
  turok_fx_end_frame();
  g_cfg_fx_glow = 1;

  /* ---- wrap fidelity: the source's mirror bits reach the halo material (raw UVs run 0..2) ---- */
  turok_fx_end_frame();
  s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0;
  { TGfxMaterial m = s_flame;   /* what particle.c actually builds: MIRROR_S|MIRROR_T, raw UVs 0..2 folded */
    m.key.flags = TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T;
    quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
    turok_fx_gather(q, 6, &m, TGFX_PRIM_TRIS); }
  ok(s_fx_halo[0].wrap == (uint32_t)(TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T),
     "the halo stores the source's wrap/mirror bits (not a hardcoded clamp)");
  turok_fx_stage_overlays();
  ok(s_staged_draws == 1 && (s_stage_m[0].key.flags & (TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T))
     && !(s_stage_m[0].key.flags & (TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T)),
     "the staged halo samples with the source's MIRROR wrap: a clamped halo on mirror-folded UVs reads edge texels");
  turok_fx_end_frame();
  s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0;
  { TGfxMaterial m = s_flame;   /* a source with no wrap bits: repeat, not clamp */
    quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
    turok_fx_gather(q, 6, &m, TGFX_PRIM_TRIS); }
  turok_fx_stage_overlays();
  ok(s_staged_draws == 1 && s_stage_m[0].key.flags == 0, "a source with no wrap bits repeats (the halo matches the source, never forces clamp)");
  turok_fx_end_frame();

  /* ---- angle invariance: the billboard's own orientation never loses the halo. The quad is built at the
     origin and the modelview rotates it about its centre (which stays at (2000,300,-500), in front of the
     eye), so the sprite PLANE turns through 0/90/180/270 while the emitter stays visible. ---- */
  { int angles = 1, a;
    const float cang[4] = { 1.0f, 0.0f, -1.0f, 0.0f }, sang[4] = { 0.0f, 1.0f, 0.0f, 1.0f };  /* yaw 0/90/180/270 */
    for (a = 0; a < 4; a++) {
      turok_fx_end_frame();
      set_view();                                   /* identity + projection, then rotate about the centre */
      memset(s_nmtx_stack[0], 0, 16 * sizeof(float));
      s_nmtx_stack[0][0] = cang[a];  s_nmtx_stack[0][2] = sang[a];
      s_nmtx_stack[0][5] = 1.0f;
      s_nmtx_stack[0][8] = -sang[a]; s_nmtx_stack[0][10] = cang[a];
      s_nmtx_stack[0][12] = 2000.0f; s_nmtx_stack[0][13] = 300.0f; s_nmtx_stack[0][14] = -500.0f;
      s_nmtx_stack[0][15] = 1.0f;
      s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0; s_staged_verts = 0;
      quad(q, 0.0f, 0.0f, 0.0f, 20.0f);             /* the sprite at its own origin: the modelview places it */
      turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
      turok_fx_stage_overlays();
      if (s_staged_draws != 1 || s_stage_nv[0] != 12) angles = 0;
      else { int v2, finite = 1;
        for (v2 = 0; v2 < 12; v2++) if (!(isfinite(s_stage_v[0][v2].x) && isfinite(s_stage_v[0][v2].y) && isfinite(s_stage_v[0][v2].z))) finite = 0;
        if (!finite) angles = 0; } }
    ok(angles, "the emitter draws its halo at every billboard yaw (0/90/180/270): geometry finite, no cull class"); }
  turok_fx_end_frame();
  set_view();                                       /* restore the identity modelview for the tests below */

  /* ---- the area budget trims to a floor: no emitter is starved whole ---- */
  s_fx_src_n = 0; s_fx_src_final = 0; s_staged_draws = 0;
  quad(q, 1100.0f, 300.0f, -500.0f, 800.0f);   /* a huge near flame: its halo alone exceeds the budget */
  turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  quad(q, 6000.0f, 300.0f, -500.0f, 20.0f);    /* a second emitter behind it */
  turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  turok_fx_stage_overlays();
  ok(s_staged_draws == 2 && s_fx_halo_trimmed > 0, "the budget trims the far emitter to its floor instead of dropping it (no whole-emitter starvation)");
  turok_fx_end_frame();

  /* fogged out: no draw */
  s_staged_draws = 0;
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  s_fx_src_n = 0; s_fx_src_final = 0; turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  s_frame_state.gf = 1; s_frame_state.fmul = 0; s_frame_state.foff = 300;   /* heavy fog: f = 300 -> clamps to 255 */
  turok_fx_stage_overlays();
  ok(s_staged_draws == 0, "a fogged-out flame draws no halo");
  s_frame_state.gf = 0;
  /* behind the eye: no draw */
  turok_fx_end_frame(); s_staged_draws = 0;
  quad(q, 500.0f, 300.0f, -500.0f, 20.0f);
  s_fx_src_n = 0; s_fx_src_final = 0; turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  turok_fx_stage_overlays();
  ok(s_staged_draws == 0, "a flame behind the eye draws no halo");
  turok_fx_end_frame();
  /* glow off: nothing at all */
  g_cfg_fx_glow = 0; s_staged_draws = 0;
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  s_fx_src_n = 0; s_fx_src_final = 0; turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS);
  turok_fx_stage_overlays();
  ok(s_staged_draws == 0 && s_fx_src_n == 0, "fx_glow 0: no capture, no halo draw");

  puts(fail ? "test_fx_glow(c): FAIL" : "test_fx_glow(c): PASS");
  return fail; }
'''
prog = prog.replace("%INC%", str(inc))
import tempfile
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_glow: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1

# ---- rays are gone: the removal scan ----
def has(path, pat):
    return re.search(pat, (repo / path).read_text()) is not None
ok(not has("port/src/common/08_fx.inc", r"rays|streak"), "08_fx.inc: no rays / streak code left")
ok(not has("port/include/turok_fx.h", r"g_cfg_fx_rays"), "turok_fx.h: no fx_rays toggles")
ok(not has("port/src/config.c", r"fx_rays"), "config.c: no fx_rays cfg rows (old cfgs keep loading: unknown keys are ignored)")
ok(not has("src/PR/tengine/options.c", r"RAYS|fx_rays"), "options.c: the EFFECTS menu has no sun rays row")
ok(not has("README.md", r"fx_rays|sun rays"), "README: no fx_rays row, no sun rays in the effect list")
ok(not has("tools/check_fx_arm_ops.sh", r"build_rays|streak"), "check_fx_arm_ops.sh: rays functions unlisted")
ok(not has("tools/contracts/hotpath_corpus.json", r"build_rays"), "hotpath_corpus.json: no stale rays entry")
ok(not has("port/src/common/08_fx.inc", r"FX_ROW_RAYS"), "no rays preset/menu wiring")
ok(not has("port/src/common/08_fx.inc", r"turok_fx_dot_tex|turok_fx_quad\b|turok_fx_build_glow|TURFX_BLOB|s_fx_ovl|s_fx_dot\b"),
   "08_fx.inc: the radial dot, the quad batcher and the ground pools are gone (no blob draws anywhere)")
ok(has("port/src/common/08_fx.inc", r"blobs=%u"), "[fx] log keeps the blobs= field (always 0: parser compatibility)")
# owner bug 1: the halo overlay material must use OPA (strict depth test), never DEC (decal pull).
_ov = re.search(r"static void turok_fx_overlay_material\(.*?\n\}", inc_src, re.S)
ok(_ov is not None and re.search(r"st->zm\s*=\s*\(uint8_t\)\s*TGFX_ZMODE_OPA", _ov.group(0)) is not None,
   "08_fx.inc: turok_fx_overlay_material sets st->zm = TGFX_ZMODE_OPA (owner bug 1: no decal pull on halos)")
ok(_ov is not None and "TGFX_ZMODE_DEC" not in _ov.group(0),
   "08_fx.inc: the halo overlay material no longer references TGFX_ZMODE_DEC")
ok(not has("tools/check_fx_arm_ops.sh", r"build_glow|turok_fx_quad|dot_tex"), "check_fx_arm_ops.sh: the removed helpers are unlisted")
ok(not has("tools/contracts/hotpath_corpus.json", r"build_glow|turok_fx_quad"), "hotpath_corpus.json: no stale entries for the removed helpers")

print("test_fx_glow: FAIL" if fail else "test_fx_glow: PASS")
sys.exit(1 if fail else 0)
