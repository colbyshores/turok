#!/usr/bin/env python3
"""The halo mask cache (turok_fx.h seam 3b): the REAL port/src/effects/fx_glow.inc compiled on the host with a
fake texture registry, plus source scans of the decode hook and the gates.

Why: the shaped halo masks by the sprite's own alpha (MODULATERGBA). The star/sparkle sprites (the +3 halo
draws of the warp 3490 boss-death cinecam, the capture whose ON/OFF diff was pure black) are CI4_IA frames
whose IA16 palette carries the shape in the INTENSITY and leaves alpha a weak core (measured on the decoded
bytes: alpha max 204, mean 13/255, frac(a > lum + 24) == 0.000 -- alpha is a strict subset of the RGB shape,
on a black background: lmin == 0). The union mask max(alpha, luminance) is the shape for those and equals
alpha for the graded-alpha flames (their |a - lum| <= 24 everywhere), so flames keep the alpha path -- and
their published captures -- unchanged.

Classes guarded:
  * the formula       - mask byte == max(alpha, (r*77+g*150+b*28)>>8) per texel, exactly.
  * flame untouched   - a graded-alpha texture (lum never exceeds alpha by more than the margin) gets NO
                        entry: its halo keeps drawing the sprite itself, no look change.
  * star gets a mask  - an empty-alpha RGB-shape texture gets one; the uploaded GPU texture is white with
                        the mask in alpha (MODULATERGBA then multiplies the tint by the mask on the alpha
                        pipe and by 1 on RGB), same dimensions, hash distinct from the source's.
  * creation-time only- the bits are derived at texture creation (textload.c hook, once per decode); the
                        halo path allocates nothing (static upload scratch, lazy first-use upload).
  * cache + lifetime  - dedup by content hash; capped with a counted drop; entries swept when the source
                        dies (the level-reset path), releasing the mask texture with it -- no leak.
  * the halo uses it  - a masked sprite's halo stages the MASK texture with the sprite's own UV mapping;
                        an unmasked one stages the sprite; the two feathered layers, gains, FX_ADD,
                        MODULATERGBA and the world projection are unchanged."""
import subprocess, sys, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fxdir = repo / "port/src/effects"; inc = fxdir / "fx_glow.inc"
textload = (repo / "src/PR/tengine/textload.c").read_text()
header = (repo / "port/include/turok_fx.h").read_text()
gate = (repo / "tools/check_fx_arm_ops.sh").read_text()
corpus = (repo / "tools/contracts/hotpath_corpus.json").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-78s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
#include "../src/tgfx_stage.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_sunlight;
int g_cfg_fx_heat, g_cfg_fx_water_warp, g_cfg_fx_grass;
static void turok_fx_heat_stage(void) {}
int g_cfg_fx_rays; static void turok_fx_rays_mask(void) {} static void turok_fx_rays_draw(void) {}   /* tools/test_fx_rays.py */
int g_cfg_fx_lights; static void turok_fx_light_update(void) {} static void turok_fx_light_end_frame(void) {}   /* tools/test_fx_light.py */
static void turok_fx_grass_use(int i) { (void) i; } static void turok_fx_piece_use(int i) { (void) i; } static void turok_fx_heat_use(int i) { (void) i; } static void turok_fx_water_use(int i) { (void) i; } static void turok_fx_wrefl_use(int i) { (void) i; }
static void turok_fx_shadow_end_frame(void) {} static void turok_fx_piece_end_frame(void) {}   /* tools/test_fx_shadow.py */
static void turok_fx_heat_end_frame(void) {}
static void turok_fx_grass_end_frame(void) {}
static void turok_fx_wrefl_stage(void) {}
static void turok_fx_wrefl_end_frame(void) {}
static void turok_fx_wbake_stage(void) {}
static void turok_fx_water_level(int l) { (void) l; }
static void turok_fx_round_end_frame(void) {} static void turok_fx_water_end_frame(void) {}   /* shadow_round.inc, fx_water.inc */
static void turok_fx_light_level(void) {} static void turok_fx_grass_level(int l) { (void) l; }
static void turok_sunlight_level(int l, const uint8_t a[3], const uint8_t d[3], const signed char v[3]) { (void) l; (void) a; (void) d; (void) v; }
static int turok_fx_wrefl_assign(int e, TGfxMesh m, const float *b, const float *mv) { (void)e;(void)m;(void)b;(void)mv; return 1; }
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float b_mn[3] = {0,0,0}, b_mx[3] = {1,1,1};
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) { (void)m; *mn = b_mn; *mx = b_mx; return 4; }
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = 1000; f->eye[1] = 200; f->eye[2] = -500;
  f->fwd[2] = -1; f->right[0] = 1; f->up[1] = 1; }

/* the staging stub records every overlay draw */
#define STAGE_MAX 40
static int s_staged_draws, s_staged_verts;
static TGfxVtxDyn s_stage_v[STAGE_MAX][12];
static TGfxMaterial s_stage_m[STAGE_MAX];
static float s_stage_mp[STAGE_MAX][16];
static int s_stage_nv[STAGE_MAX];
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp, int fx) {
  (void)prim; (void)st;
  if (s_staged_draws < STAGE_MAX && nv <= 12) {
    memcpy(s_stage_v[s_staged_draws], v, (size_t)nv * sizeof(TGfxVtxDyn));
    s_stage_m[s_staged_draws] = *mat; memcpy(s_stage_mp[s_staged_draws], mp, sizeof s_stage_mp[0]);
    s_stage_nv[s_staged_draws] = nv;
  }
  s_staged_draws++; s_staged_verts += nv; return 1; }
/* a fake texture registry: hash-dedup like the backends, alive/release observable, texels copied */
#define REG_MAX 64
static uint64_t s_reg_hash[REG_MAX]; static int s_reg_alive[REG_MAX], s_reg_n, s_reg_releases;
static uint8_t s_reg_tex[REG_MAX][4096 * 4]; static int s_reg_w[REG_MAX], s_reg_h[REG_MAX], s_reg_fmt[REG_MAX];
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) {
  int i;
  for (i = 0; i < s_reg_n; i++) if (s_reg_hash[i] == hsh) { s_reg_alive[i] = 1; return (TGfxTex)(i + 1); }
  if (s_reg_n >= REG_MAX) return TGFX_NULL;
  s_reg_hash[s_reg_n] = hsh; s_reg_alive[s_reg_n] = 1; s_reg_w[s_reg_n] = w; s_reg_h[s_reg_n] = h; s_reg_fmt[s_reg_n] = (int)f;
  memcpy(s_reg_tex[s_reg_n], t, (size_t)w * h * 4);
  return (TGfxTex)(++s_reg_n); }
uint64_t tgfx_tex_hash(TGfxTex t) { int i = (int)t - 1; return (i >= 0 && i < s_reg_n) ? s_reg_hash[i] : 0; }
int tgfx_tex_alive(TGfxTex t) { int i = (int)t - 1; return (i >= 0 && i < s_reg_n) ? s_reg_alive[i] : 0; }
void tgfx_tex_release(TGfxTex t) { int i = (int)t - 1; if (i >= 0 && i < s_reg_n && s_reg_alive[i]) { s_reg_alive[i] = 0; s_reg_releases++; } }
#include "../../tools/fx_slots_stub.h"   /* beside port/include, on the include path */
#include "%E%/fx.h"
#include "%E%/fx_sources.inc"
#include "%E%/fx_glow.inc"
#include "%E%/fx.inc"
static int fail;
static void ok(int c, const char *w) { printf("%-78s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static int lum_of(const uint8_t *p) { return (p[0] * 77 + p[1] * 150 + p[2] * 28) >> 8; }
static void quad(TGfxVtxDyn q[6], float cx, float cy, float cz, float r) {
  int i; for (i = 0; i < 6; i++) {
    q[i].x = cx + ((i == 1 || i == 2 || i == 4) ? r : -r);
    q[i].y = cy + ((i >= 2 && i != 3) ? r : -r);
    q[i].z = cz; q[i].u = (i == 1 || i == 2) ? 32.0f : 0.0f; q[i].v = (i >= 2) ? 32.0f : 0.0f; } }
/* a graded-alpha flame frame: alpha == luminance (the measured CI4_IA 32x32 class, |a - lum| <= 24) */
static void make_flame(uint8_t *t) {
  int x, y; for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) {
    uint8_t *p = t + ((size_t)y * 32 + x) * 4; int dx = x - 16, dy = y - 16;
    int d = (int)sqrtf((float)(dx * dx + dy * dy)); int L = 255 - d * 8; if (L < 0) L = 0;
    p[0] = (uint8_t)L; p[1] = (uint8_t)(L > 40 ? 40 : L); p[2] = (uint8_t)(L > 10 ? 10 : L); p[3] = (uint8_t)L; } }
/* an empty-alpha star frame: the shape is in RGB on a black background (the measured CI4_IA 64x64 class:
 * alpha is a weak core, frac(a > lum + 24) == 0) -- a cross + a diagonal cross, ~18 % bright texels */
static void make_star(uint8_t *t) {
  int x, y; for (y = 0; y < 64; y++) for (x = 0; x < 64; x++) {
    uint8_t *p = t + ((size_t)y * 64 + x) * 4;
    int dx = x - 32, dy = y - 32, adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int on = ((adx <= 2 && ady <= 26) || (ady <= 2 && adx <= 26) ||
              (abs(adx - ady) <= 2 && adx <= 20));
    int L = on ? 255 : (adx + ady < 12 ? 90 : 0);
    p[0] = (uint8_t)(L * 144 / 255); p[1] = (uint8_t)L; p[2] = (uint8_t)(L * 161 / 255); p[3] = (uint8_t)(adx + ady < 6 ? 160 : 0); } }
int main(void) {
  TGfxVtxDyn q[6]; int i, k;
  static uint8_t flame[32 * 32 * 4], star[64 * 64 * 4], mix[16 * 16 * 4], one[64 * 64 * 4];
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
  s_nmtx_proj[3] = 1.0f; s_nmtx_proj[15] = -1000.0f; s_nmtx_proj[8] = -1.0f; s_nmtx_proj[12] = -500.0f;
  s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -200.0f; s_nmtx_proj[2] = 0.5f; s_nmtx_proj[14] = -500.0f;
  memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
  g_cfg_fx_glow = 1; g_turok_fx.view_valid = 0;
  make_flame(flame); make_star(star);

  /* ---- the flame: alpha already carries the shape -- no mask, the halo keeps the sprite ---- */
  { TGfxTex ft = tgfx_tex_create(32, 32, TGFX_TF_RGBA32, flame, 0xF1A0E00000000001ULL);
    turok_fx_tex_created(ft, 32, 32, flame, 0xF1A0E00000000001ULL);
    ok(turok_fx_halo_mask(ft) == TGFX_NULL, "a graded-alpha flame (alpha == luminance) gets NO mask: its soft alpha silhouette is untouched"); }

  /* ---- the star: empty alpha, shape in RGB -- the union mask is the shape ---- */
  { TGfxTex st = tgfx_tex_create(64, 64, TGFX_TF_RGBA32, star, 0x5774520000000002ULL);
    turok_fx_tex_created(st, 64, 64, star, 0x5774520000000002ULL);
    ok(fxgm_find(0x5774520000000002ULL) != NULL, "the empty-alpha star frame gets a mask entry at creation");
    TGfxTex mk = turok_fx_halo_mask(st);
    ok(mk != TGFX_NULL, "the star halo resolves to a mask texture (lazy first-use upload)");
    ok(s_reg_w[mk - 1] == 64 && s_reg_h[mk - 1] == 64 && s_reg_fmt[mk - 1] == (int)TGFX_TF_RGBA32,
       "the mask texture has the source's dimensions and RGBA32 (same UV mapping, both backends)");
    ok(s_reg_hash[mk - 1] != 0x5774520000000002ULL && s_reg_hash[mk - 1] == (0x5774520000000002ULL ^ FXGM_HASH_SALT),
       "the mask texture's hash is the source's salted: distinct from every game texture");
    { int good = 1; for (i = 0; i < 64 * 64; i++) {
        uint8_t *m = &s_reg_tex[mk - 1][(size_t)i * 4], *s = &star[(size_t)i * 4];
        int L = lum_of(s); if (m[0] != 255 || m[1] != 255 || m[2] != 255 || m[3] != (uint8_t)(L > s[3] ? L : s[3])) good = 0; }
      ok(good, "every mask texel is white with alpha == max(alpha, luminance) exactly (the union formula)"); }
    ok(turok_fx_halo_mask(st) == mk && s_glow.uploads == 1, "the second use is a handle read: one upload, no per-frame work"); }

  /* ---- the union formula on a mixed texture: both branches, per texel ---- */
  { for (i = 0; i < 16 * 16; i++) { uint8_t *p = mix + (size_t)i * 4;
      int L = (i * 13) % 256; p[0] = p[1] = p[2] = (uint8_t)L; p[3] = (uint8_t)((i * 29) % 256); }
    TGfxTex mt = tgfx_tex_create(16, 16, TGFX_TF_RGBA32, mix, 0x1111000000000003ULL);
    turok_fx_tex_created(mt, 16, 16, mix, 0x1111000000000003ULL);
    TGfxTex mk = turok_fx_halo_mask(mt);
    { int good = 1; for (i = 0; i < 16 * 16; i++) {
        uint8_t *m = &s_reg_tex[mk - 1][(size_t)i * 4], *s = &mix[(size_t)i * 4];
        int L = lum_of(s); if (m[3] != (uint8_t)(L > s[3] ? L : s[3])) good = 0; }
      ok(good, "mixed alpha/luminance texture: mask == max(a, lum) per texel (both branches exercised)"); } }

  /* ---- the threshold: one bright texel in 4096 is noise, not shape ---- */
  { memset(one, 0, sizeof one); one[(size_t)(40 * 64 + 40) * 4 + 1] = 255;   /* one green texel */
    TGfxTex ot = tgfx_tex_create(64, 64, TGFX_TF_RGBA32, one, 0x2222000000000004ULL);
    turok_fx_tex_created(ot, 64, 64, one, 0x2222000000000004ULL);
    ok(turok_fx_halo_mask(ot) == TGFX_NULL, "a texture with shape in <5 % of its texels gets no mask (the flame tolerance)"); }

  /* ---- dedup: the same content decoded again does not double the cache ---- */
  { int before = 0; for (i = 0; i < FXGM_MAX; i++) if (s_glow.mask[i].hash) before++;
    turok_fx_tex_created(tgfx_tex_create(64, 64, TGFX_TF_RGBA32, star, 0x5774520000000002ULL), 64, 64, star, 0x5774520000000002ULL);
    { int after = 0; for (i = 0; i < FXGM_MAX; i++) if (s_glow.mask[i].hash) after++;
      ok(after == before, "re-creating the same content does not add a second entry (content-hash dedup)"); } }

  /* ---- the level reset: the source dies, the mask goes with it ---- */
  { TGfxTex st = 0; uint64_t h = 0x5774520000000002ULL;
    FxgMask *e = fxgm_find(h); st = e->src;
    int rel0 = s_reg_releases;
    s_reg_alive[st - 1] = 0;                       /* the cart block died: the texture is gone */
    ok(turok_fx_halo_mask(st) == TGFX_NULL, "a dead source resolves to no mask");
    ok(s_reg_alive[st - 1] == 0 && e->hash == 0, "the lookup swept the stale entry and released the mask texture");
    ok(s_reg_releases == rel0 + 1, "the mask texture was released exactly once (no leak, no double free)");
    /* and the creation-time sweep catches it too, without any lookup */
    memset(one, 0, sizeof one);
    for (i = 0; i < 64; i++) { one[(size_t)i * 4] = one[(size_t)i * 4 + 1] = one[(size_t)i * 4 + 2] = 255; }  /* 8x8 all-white RGB: shape everywhere */
    { TGfxTex dt = tgfx_tex_create(8, 8, TGFX_TF_RGBA32, one, 0x3333000000000005ULL);
      turok_fx_tex_created(dt, 8, 8, one, 0x3333000000000005ULL);
      ok(fxgm_find(0x3333000000000005ULL) != NULL, "the next decode after a level reset still finds a slot (the sweep ran)"); } }

  /* ---- the halo draw uses the mask, with the sprite's own mapping ---- */
  { TGfxMaterial star_mat; memset(&star_mat, 0, sizeof star_mat);
    star_mat.key.render = TGFX_RM_ZB_CLD_SURF; star_mat.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
    star_mat.prim[0] = star_mat.prim[1] = star_mat.prim[2] = 255; star_mat.prim[3] = 200;
    star_mat.env[0] = 117; star_mat.env[1] = 255; star_mat.env[2] = 138; star_mat.env[3] = 255;   /* the measured sparkle tint */
    TGfxTex st = tgfx_tex_create(64, 64, TGFX_TF_RGBA32, star, 0xA577450000000006ULL);
    turok_fx_tex_created(st, 64, 64, star, 0xA577450000000006ULL);
    star_mat.tex = st; star_mat.tex_scale_s = 1.0f / 64.0f; star_mat.tex_scale_t = 1.0f / 64.0f;
    s_src.n = 0; s_src.finished = 0; s_staged_draws = 0; s_staged_verts = 0;
    quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
    turok_fx_gather(q, 6, &star_mat, TGFX_PRIM_TRIS);
    turok_fx_stage_overlays();
    ok(s_staged_draws == 1 && s_stage_nv[0] == 12, "the star halo still draws its two feathered layers");
    ok(s_stage_m[0].tex != st && s_stage_m[0].tex == turok_fx_halo_mask(st),
       "the star halo draws the UNION MASK, not the invisible-alpha sprite");
    ok(s_stage_m[0].tex_scale_s == star_mat.tex_scale_s && s_stage_m[0].tex_q_s == star_mat.tex_q_s,
       "the mask is sampled with the sprite's own scale/quantizer (the silhouette matches)");
    { const TGfxVtxDyn *v = s_stage_v[0];
      ok(v[6].rgba[0] > v[0].rgba[0] && v[0].rgba[0] > 0, "the feathered gains survive (inner rim over outer soft)");
      ok(v[0].rgba[1] > v[0].rgba[2], "the halo keeps the emitter tint (green sparkle: green over blue)"); }
    ok(s_stage_m[0].key.render == TGFX_RM_FX_ADD && s_stage_m[0].key.combine == TGFX_CC_MODULATERGBA,
       "mask + MODULATERGBA + FX_ADD: tint * mask added, framebuffer alpha kept");
    turok_fx_end_frame();
    /* an unmasked (flame) sprite keeps drawing itself */
    { TGfxMaterial fl; memset(&fl, 0, sizeof fl);
      fl.key.render = TGFX_RM_ZB_CLD_SURF; fl.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
      fl.prim[0] = fl.prim[1] = fl.prim[2] = 255; fl.prim[3] = 200;
      fl.env[0] = 247; fl.env[1] = 203; fl.env[2] = 0; fl.env[3] = 255;
      TGfxTex ft = tgfx_tex_create(32, 32, TGFX_TF_RGBA32, flame, 0xF1A0E00000000007ULL);
      turok_fx_tex_created(ft, 32, 32, flame, 0xF1A0E00000000007ULL);
      fl.tex = ft;
      s_src.n = 0; s_src.finished = 0; s_staged_draws = 0;
      quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
      turok_fx_gather(q, 6, &fl, TGFX_PRIM_TRIS);
      turok_fx_stage_overlays();
      ok(s_staged_draws == 1 && s_stage_m[0].tex == ft, "a flame halo still draws the SPRITE (no mask, no look change)"); }
    turok_fx_end_frame(); }

  /* ---- the cap: a bounded cache with a counted overflow ---- */
  { int made = 0, before = 0; uint64_t hh = 0x9000000000000000ULL;
    for (i = 0; i < FXGM_MAX; i++) if (s_glow.mask[i].hash) before++;
    for (i = 0; i < FXGM_MAX + 3; i++, hh++) {
      TGfxTex t = tgfx_tex_create(8, 8, TGFX_TF_RGBA32, one, hh);
      turok_fx_tex_created(t, 8, 8, one, hh); made++; }
    ok(s_glow.dropped == (unsigned)(made - (FXGM_MAX - before)),
       "the cache is capped at FXGM_MAX and counts the refused textures"); }

  puts(fail ? "test_fx_glow_mask(c): FAIL" : "test_fx_glow_mask(c): PASS");
  return fail; }
'''
prog = prog.replace("%E%", str(fxdir))
import tempfile
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_glow_mask: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1

# ---- the decode hook: textload.c feeds every decoded texture, once, after the create ----
ok(header.count("turok_fx_tex_created") >= 1, "turok_fx.h declares the seam 3b entry point")
ok(len(re.findall(r"turok_fx_tex_created\(g_turok_native_tex", textload)) == 1,
   "textload.c calls turok_fx_tex_created exactly once (the decode publish point)")
ok(re.search(r"tgfx_tex_create\(w, h, TGFX_TF_RGBA32, rgba, hash\);\s*\n\s*(?:/\*[^*]*\*+(?:[^/*][^*]*\*+)*/\s*)?turok_fx_tex_created", textload) is not None,
   "the hook runs immediately after tgfx_tex_create, on the same rgba and hash")

# ---- the gates know the new hot-path members ----
ok('"turok_fx_halo_mask": 1' in gate, "check_fx_arm_ops.sh: turok_fx_halo_mask is PER_FRAME")
ok('"turok_fx_tex_created": 1' in gate and '"fxgm_needs_mask": 1' in gate,
   "check_fx_arm_ops.sh: the per-decode mask functions are PER_TEXTURE")
for sym in ("turok_fx_halo_mask", "turok_fx_tex_created", "fxgm_needs_mask"):
    ok(f'"{sym}"' in corpus, f"hotpath_corpus.json has a {sym} entry")

# ---- the halo path allocates nothing: the upload scratch is static ----
body = re.search(r"static __attribute__\(\(noinline\)\) TGfxTex turok_fx_halo_mask.*?\n\}", inc.read_text(), re.S)
ok(body is not None and not re.search(r"malloc|calloc|realloc", body.group(0)),
   "turok_fx_halo_mask allocates nothing (static upload scratch; the lazy upload is cold)")

print("test_fx_glow_mask: FAIL" if fail else "test_fx_glow_mask: PASS")
sys.exit(1 if fail else 0)
