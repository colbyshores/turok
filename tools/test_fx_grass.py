#!/usr/bin/env python3
"""Shell grass (turok_fx.h seam 7): the REAL port/src/common/09_fxgrass.inc compiled on the host with stubbed
neighbours (the mesh/texture creates, the stage entry, the game's water scan), plus source scans of every hook.

Classes guarded:
  * off == absent     - every hook in the game and the stage is gated by fx_grass (source scan): the section build,
                        the texture note, the stage after the environment, the per-draw collect; the replay reaches
                        the grass side table only for a TGFX_MF_GRASS record; with the toggle 0 the stage returns
                        before any work and the frame boundary does nothing.
  * render side only  - the module creates its own meshes and textures, never writes a vertex it was handed, and
                        reads the collision only through the peeking helper (sun.c: GetDataPtr, never GetData).
  * floors only       - a triangle within 45 degrees of up (in the floors' winding) gets shells; walls, ceilings
                        and steeper slopes do not.
  * the cut           - the chunk grid conserves the floor's area, puts every triangle inside its cell, sorts the
                        index list into one contiguous run per chunk, keeps colours/texcoords and writes w (flag) 1.
  * identities        - only a grass (set, bitmap) pair tags a texture; a handle re-published for another identity
                        loses its tag; a texture that is not grass never makes a candidate.
  * the ramp          - land (height >= 0) is full; under the water the density falls with depth and is gone at
                        FXG_DEPTH; the distance fade is monotone and reaches 0 at the range.
  * the noise         - the blade rank (alpha) is uniform on 0..255, so a shell's reference IS its bare share.
  * tiers and LOD     - low 2 shells without sway, high 4 with sway; per tier the lift, the shade and the reference
                        rise with the shell; a nearer chunk never draws fewer shells than a farther one; a record
                        carries every visible chunk once with its shell count.
  * the tint          - the ground combiner evaluated with the identity's mean texel: TEXEL0*SHADE gives the mean
                        and keeps the vertex shade; a PRIM-only combiner gives PRIM and drops it."""
import subprocess, sys, tempfile, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
inc = repo / "port/src/common/09_fxgrass.inc"
src = inc.read_text()
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
geo = (repo / "src/PR/tengine/geometry.c").read_text()
tex = (repo / "src/PR/tengine/textload.c").read_text()
scene = (repo / "src/PR/tengine/scene.c").read_text()
sun = (repo / "src/PR/tengine/sun.c").read_text()
opts = (repo / "src/PR/tengine/options.c").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-74s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

# ---- source scans: the hooks ----
ok(re.search(r"if \(g_cfg_fx_grass && !hashSalt\)\s*\n\s*turok_fx_grass_section\(", geo) is not None,
   "geometry.c: the section build calls the grass only under fx_grass (never for a morph node)")
ok(len(re.findall(r"turok_fx_grass_section\(", geo)) == 1, "geometry.c: one section-build hook")
ok(re.search(r"if \(g_cfg_fx_grass\)[^\n]*\n\s*turok_fx_grass_tex_note\(", tex) is not None,
   "textload.c: the texture note only under fx_grass")
ok(re.search(r"if \(g_cfg_fx_grass\)\s*\n\s*turok_fx_stage_grass\(\);", scene) is not None
   and scene.index("turok_fx_stage_grass();") > scene.index("CScene__DrawEnvironment(pThis, ppDLP);")
   and scene.index("turok_fx_stage_grass();") < scene.index("CScene__DrawTransparentInstances(pThis, ppDLP);"),
   "scene.c: the stage point is after the environment, before the transparent ones")
calls = [l for l in re.findall(r"^.*turok_fx_grass_collect\(.*$", stage, re.M) if "static void" not in l]
ok(len(calls) == 2 and all(l.strip().startswith("if (g_cfg_fx_grass) turok_fx_grass_collect(") for l in calls),
   "both visible-mesh stage paths collect only under fx_grass")
ok("if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_GRASS) {" in stage,
   "the replay reaches the grass side table only for a flagged record")
ok("if (!(g_cfg_fx_grass | s_fxg_ncand | s_fxg_ndraw | s_fxg_nretire)) return;" in src, "the frame boundary does nothing while off")
ok(re.search(r"void turok_fx_stage_grass\(void\)\s*\{.*?if \(!g_cfg_fx_grass\) return;", src, re.S) is not None,
   "the stage returns first thing while off")
water = sun[sun.index("int turok_fx_game_water("):]
water = water[:water.index("\n}\n")]
ok("fxgame_lava_regions(" in water and "GetData(" not in water.replace("GetDataPtr(", ""),
   "sun.c: the water scan peeks the collision (GetDataPtr), never GetData")
ok("GetData" not in src, "09_fxgrass.inc touches no cart-cache entry")
ok("g_cfg_fx_grass   = (g_cfg_fx_grass + 1) % 3" in opts and "text_fx_cost_plus" in opts,
   "options.c: the EFFECTS row cycles 0/1/2 with the cpu+gpu hint")
cfgc = (repo / "port/src/config.c").read_text()
ok('{ "fx_ground",' in cfgc and '{ "fx_grass", "fx_ground" }' in cfgc and '"fx_grass",          CK_' not in cfgc,
   "config.c: the key is fx_ground (\"ground detail\"); the old fx_grass is read as it, never written")
ok(all(('{"ground detail %s"}' % w) in opts for w in ("off", "low", "high")) and '{"grass ' not in opts,
   "options.c: the EFFECTS row reads ground detail off / low / high")
bake = src[src.index("#if TUROK_DEV && !defined(PLATFORM_3DS)\n/* ============================ the host bake"):]
bake = bake[:bake.index("#endif\n")]
ok("turokEnv(TENV_GRASS_BAKE)" in src and "fopen(path, \"wb\")" in bake and src.count("fopen(") == 3,
   "the pack is written only by the host bake (dev builds), read once by the runtime")
code = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
ok(re.search(r"(?<![\w.])\d+\.\d*(?:[eE][-+]?\d+)?(?![fF\w.])", code) is None, "no double literal in 09_fxgrass.inc (9c R4)")

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
#define TUROK_DEV 0
int g_cfg_fx_grass, g_cfg_fx_heat, g_cfg_debug;
static const void *s_cur_owner;
TurokFxFrame g_turok_fx;
const unsigned char g_turok_cc_selectors[TGFX_CC_COUNT][16] = {
    [TGFX_CC_MODULATERGB] = { 1, 31, 4, 31,  7, 7, 7, 1,  0, 0, 0, 0,  0, 0, 0, 0 },   /* TEXEL0 * SHADE */
    [TGFX_CC_PRIMITIVE]   = { 31, 31, 31, 3,  7, 7, 7, 3,  0, 0, 0, 0,  0, 0, 0, 0 },  /* PRIM */
};
static void turok_fx_view_now(void) { g_turok_fx.view_valid = 1; }
static TGfxDrawState s_fs;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_fs; }
static uint64_t s_hash[64]; static int s_nmesh = 0;
static TGfxVtxN64 s_lastv[8192]; static uint16_t s_lasti[8192]; static int s_lastnv, s_lastni;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t h) {
  int i; for (i = 0; i < s_nmesh; i++) if (s_hash[i] == h) return (TGfxMesh) (i + 1);
  s_hash[s_nmesh] = h; memcpy(s_lastv, v, (size_t) nv * sizeof *v); memcpy(s_lasti, idx, (size_t) ni * 2);
  s_lastnv = nv; s_lastni = ni; return (TGfxMesh) (++s_nmesh); }
uint64_t tgfx_mesh_hash(TGfxMesh m) { if (m == 5) return 0x1234; return (m >= 1 && (int) m <= s_nmesh) ? s_hash[m - 1] : 0; }
static float s_bmn[3], s_bmx[3];
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) {
  int i, k; (void) m;
  for (k = 0; k < 3; k++) { s_bmn[k] = 1e9f; s_bmx[k] = -1e9f; }
  for (i = 0; i < s_lastnv; i++) { const float p[3] = { s_lastv[i].x, s_lastv[i].y, s_lastv[i].z };
    for (k = 0; k < 3; k++) { if (p[k] < s_bmn[k]) s_bmn[k] = p[k]; if (p[k] > s_bmx[k]) s_bmx[k] = p[k]; } }
  *mn = s_bmn; *mx = s_bmx; return 1; }
static uint8_t s_tex[2][128 * 128 * 4 * 2]; static int s_ntex, s_levels[2];
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void) f; (void) hsh;
  memcpy(s_tex[s_ntex], t, (size_t) w * h * 4); s_levels[s_ntex] = 1; return (TGfxTex) (100 + s_ntex++); }
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t hsh) { (void) hsh;
  if (!im->rgba || im->fmt != 6) return TGFX_NULL;
  memcpy(s_tex[s_ntex], im->data, im->bytes); s_levels[s_ntex] = im->levels; return (TGfxTex) (100 + s_ntex++); }
static float s_wbox[4] = { -1000, 1000, -1000, 1000 }, s_welev = 10.0f;
int turok_fx_game_water(float *box, float *elev, int max, uint32_t *sig) { if (sig) *sig = 7u; if (!box) return 0;
  if (max < 1) return 0; memcpy(box, s_wbox, sizeof s_wbox); elev[0] = s_welev; return 1; }
void tgfx_tex_release(TGfxTex t) { (void) t; }
static int s_pack_present;   /* the optional mask pack: absent = today's behaviour */
int turokFindDataFile(const char *name, char *out, size_t n) { (void) name; if (!s_pack_present) return 0; snprintf(out, n, "%s", "/nonexistent"); return 1; }
static int s_staged; static TGfxMaterial s_staged_mat;
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp)
{ (void) m; (void) st; (void) mp; s_staged_mat = *mat; return (uint32_t) (++s_staged + 1000); }
#include "%INC%"
static int fail;
static void ok(int c, const char *w) { printf("%-74s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static TGfxVtxN64 V(int x, int y, int z, int s, int t, int r) { TGfxVtxN64 v; memset(&v, 0, sizeof v);
  v.x = (int16_t) x; v.y = (int16_t) y; v.z = (int16_t) z; v.s = (int16_t) s; v.t = (int16_t) t;
  v.cn.rgba[0] = (uint8_t) r; v.cn.rgba[1] = 100; v.cn.rgba[2] = 50; v.cn.rgba[3] = 255; return v; }
static double tri_area_xz(const TGfxVtxN64 *a, const TGfxVtxN64 *b, const TGfxVtxN64 *c) {
  return 0.5 * fabs((double) (b->x - a->x) * (c->z - a->z) - (double) (c->x - a->x) * (b->z - a->z)); }
int main(void) {
  int i, k;
  /* ---- floors only ---- */
  { const TGfxVtxN64 a = V(0,0,0,0,0,0), b = V(100,0,0,0,0,0), c = V(0,0,100,0,0,0), w = V(0,100,0,0,0,0);
    const TGfxVtxN64 s2 = V(0,110,100,0,0,0);
    ok(fxg_floor(&a, &b, &c), "a flat floor (the floors' winding) is a floor");
    ok(!fxg_floor(&a, &c, &b), "the same triangle wound the other way (a ceiling) is not");
    ok(!fxg_floor(&a, &b, &w) && !fxg_floor(&a, &w, &b), "a wall is not");
    ok(!fxg_floor(&a, &s2, &b) && !fxg_floor(&a, &b, &s2), "a slope steeper than 45 degrees is not"); }
  /* ---- the cut: two big floor triangles (a 1000 x 1000 square) and one wall ---- */
  { TGfxVtxN64 v[5], snap[5]; uint16_t idx[9] = { 0, 1, 2,  1, 3, 2,  0, 1, 4 };
    double a_in, a_out = 0; int bad_cell = 0, flag_ok = 1, col_ok = 1, y_ok = 1, cover = 0, contiguous = 1, runs_ok = 1;
    v[0] = V(-500,0,-500,0,0,10); v[1] = V(500,0,-500,1024,0,20); v[2] = V(-500,0,500,0,1024,30); v[3] = V(500,0,500,1024,1024,40);
    v[4] = V(0,800,-500,0,0,0);
    memcpy(snap, v, sizeof v);
    a_in = tri_area_xz(&v[0], &v[1], &v[2]) + tri_area_xz(&v[1], &v[3], &v[2]);
    g_cfg_fx_grass = 2;
    turok_fx_grass_section(5, 0x1234, v, 5, idx, 9, 1021, (const void *) 0x8000);
    ok(memcmp(snap, v, sizeof v) == 0, "the handed vertices are never written");
    { const FxgMesh *e = fxg_slot(5, 0);
      ok(e && e->grass != TGFX_NULL && e->nck > 1 && e->nck <= TURFX_GRASS_CK_MAX, "a grass set's floor gets a shell mesh, cut into chunks");
      for (i = 0; i + 2 < s_lastni; i += 3) {
        a_out += tri_area_xz(&s_lastv[s_lasti[i]], &s_lastv[s_lasti[i + 1]], &s_lastv[s_lasti[i + 2]]);
        for (k = 0; k < 3; k++) { const TGfxVtxN64 *z = &s_lastv[s_lasti[i + k]];
          if (z->flag != 1) flag_ok = 0;
          if (z->y != 0) y_ok = 0;
          if (z->cn.rgba[1] != 100 || z->cn.rgba[2] != 50 || z->cn.rgba[3] != 255) col_ok = 0; } }
      ok(fabs(a_out - a_in) < 0.002 * a_in, "the cut conserves the floor's area (the wall adds none)");
      ok(flag_ok && y_ok && col_ok, "w (flag) 1, the floor height and the vertex colours kept");
      if (e) {
        int expect = 0;
        for (k = 0; k < e->nck; k++) {
          const float c0 = e->ckc[k][0], c2 = e->ckc[k][2];
          if (e->ck[k][0] != expect) contiguous = 0;
          expect = e->ck[k][0] + e->ck[k][1];
          for (i = e->ck[k][0]; i < e->ck[k][0] + e->ck[k][1]; i++) {
            int j;
            for (j = 0; j < 3; j++) { const TGfxVtxN64 *z = &s_lastv[s_lasti[i * 3 + j]];
              if (fabsf((float) z->x - c0) > 64.6f || fabsf((float) z->z - c2) > 64.6f) bad_cell++; } }
          if (e->ck[k][1] == 0) runs_ok = 0;
          cover += e->ck[k][1]; }
        ok(contiguous && runs_ok && cover * 3 == s_lastni, "one contiguous, non-empty index run per chunk, covering all");
        ok(bad_cell == 0, "every triangle lies inside its chunk's cell"); } } }
  { TGfxVtxN64 v[3]; uint16_t idx[3] = { 0, 1, 2 }; const int before = s_nmesh;
    v[0] = V(0,0,0,0,0,0); v[1] = V(100,0,0,0,0,0); v[2] = V(0,0,100,0,0,0);
    turok_fx_grass_section(6, 0x99, v, 3, idx, 3, 777, (const void *) 0x9000);
    ok(s_nmesh == before && !fxg_slot(6, 0), "a set that is not grass gets nothing"); }
  /* ---- identities: the texture note ---- */
  turok_fx_grass_tex_note(50, (const void *) 0x8000, 0);
  ok(s_fxg_ntex == 1 && s_fxg_tex[0] == 50, "set 1021 bitmap 0 (grass) tags its texture");
  turok_fx_grass_tex_note(51, (const void *) 0x8000, 1);
  ok(s_fxg_ntex == 1, "set 1021 bitmap 1 (dirt) does not");
  turok_fx_grass_tex_note(50, (const void *) 0x9000, 0);
  ok(s_fxg_ntex == 0, "a handle re-published for another identity loses its tag");
  turok_fx_grass_tex_note(50, (const void *) 0x8000, 0);
  /* ---- the noise first (texture 0), then the ramp (texture 1) ---- */
  turok_fx_grass_noise_tex();
  turok_fx_grass_ramp_tex();
  { const uint8_t *r = s_tex[1]; int mono = 1, land = 1, x, y;
    for (y = 0; y < 64; y++) for (x = 1; x < 64; x++) if (r[(y * 64 + x) * 4 + 3] < r[(y * 64 + x - 1) * 4 + 3]) mono = 0;
    for (x = 0; x < 64; x++) for (y = 1; y < 64; y++) if (r[(y * 64 + x) * 4 + 3] > r[((y - 1) * 64 + x) * 4 + 3]) mono = 0;
    for (x = 52; x < 64; x++) if (r[x * 4 + 3] != 255) land = 0;
    ok(mono, "the ramp rises with the height and falls with the distance");
    ok(land, "land (height >= 0, s >= 0.8) is full density near the eye");
    ok(r[50 * 4 + 3] < 255 && r[50 * 4 + 3] > 100, "just under the waterline only part survives (the speckles)");
    ok(r[0 * 4 + 3] == 0, "at FXG_DEPTH below the water nothing survives");
    { int t, kk, bad = 0;   /* at each shell's chunk band the ramp is under that shell's reference: no cut ring */
      for (t = 0; t < 2; t++) for (kk = 0; kk < s_fxg_tier[t].nshell; kk++) {
        int row = (int) (s_fxg_tier[t].band[kk] / s_fxg_tier[t].range * 64.0f); if (row > 63) row = 63;
        if (r[(row * 64 + 63) * 4 + 3] >= (int) (s_fxg_tier[t].shell[kk][3] * 255.0f)) bad++; }
      ok(!bad, "at each shell's chunk band the ramp is under its reference (the LOD ring fades, not cuts)"); } }
  { const uint8_t *n = s_tex[0]; int hist[16] = { 0 }, lo = 1 << 30, hi = 0, rgb_ok = 1, lvl, w, uni = 1; double rs = 0;
    for (i = 0; i < 128 * 128; i++) { hist[n[i * 4 + 3] >> 4]++; rs += n[i * 4 + 1]; if (n[i * 4 + 1] > 250) rgb_ok = 0; }
    if (rs / (128 * 128) < 0.45 * 255 || rs / (128 * 128) > 0.7 * 255) rgb_ok = 0;
    for (i = 0; i < 16; i++) { if (hist[i] < lo) lo = hist[i]; if (hist[i] > hi) hi = hist[i]; }
    { const uint8_t *m = n; for (lvl = 0, w = 128; lvl < s_levels[0]; lvl++, m += w * w * 4, w >>= 1) {
        int hh[4] = { 0 }; for (i = 0; i < w * w; i++) hh[m[i * 4 + 3] >> 6]++;
        for (i = 0; i < 4; i++) if (hh[i] != w * w / 4) uni = 0; } }
    ok(s_levels[0] == 5 && uni, "the noise has a 5-level mip chain and every level's rank is uniform (no clumping far)");
    if (hi - lo > 2) printf("hist lo %d hi %d\n", lo, hi);
    ok(hi == lo, "the blade rank (alpha) is uniform: a shell's reference is its bare share");
    ok(rgb_ok, "the colour variation is stored at half (mean ~0.5-0.7: the tint carries x2)"); }
  /* ---- tiers ---- */
  { int t, mono = 1;
    ok(s_fxg_tier[0].nshell == 2 && !s_fxg_tier[0].wind, "low: 2 shells, a static lean, no wind");
    ok(s_fxg_tier[1].nshell == 4 && s_fxg_tier[1].wind && s_fxg_tier[1].sway > 0.0f, "high: 4 shells and wind");
    { int t2, sh_ok = 1; for (t2 = 0; t2 < 2; t2++) for (k = 0; k < s_fxg_tier[t2].nshell; k++)
        if (s_fxg_tier[t2].shell[k][1] > 1.0f) sh_ok = 0;
      ok(sh_ok, "every shade <= 1 (the PICA clamps the vertex colour)"); }
    for (t = 0; t < 2; t++) for (k = 1; k < s_fxg_tier[t].nshell; k++) {
      if (!(s_fxg_tier[t].shell[k][0] > s_fxg_tier[t].shell[k - 1][0])) mono = 0;
      if (!(s_fxg_tier[t].shell[k][1] > s_fxg_tier[t].shell[k - 1][1])) mono = 0;
      if (!(s_fxg_tier[t].shell[k][3] > s_fxg_tier[t].shell[k - 1][3])) mono = 0;
      if (!(s_fxg_tier[t].band[k] < s_fxg_tier[t].band[k - 1])) mono = 0; }
    ok(mono, "lift, shade and reference rise with the shell; the bands shrink");
    ok(s_fxg_tier[1].range > s_fxg_tier[0].range, "high reaches farther than low"); }
  /* ---- the stage: off, then on ---- */
  { TGfxMaterial m; float mp[16], mv[16]; const FxgMesh *e = fxg_slot(5, 0);
    memset(&m, 0, sizeof m); m.tex = 50; m.key.combine = TGFX_CC_MODULATERGB; m.key.flags = TGFX_MF_FOG;
    for (i = 0; i < 16; i++) mp[i] = mv[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    g_cfg_fx_grass = 0; s_staged = 0;
    turok_fx_stage_grass();
    ok(s_staged == 0, "fx_grass 0: the stage does nothing");
    g_cfg_fx_grass = 2;
    turok_fx_grass_collect(5, &m, mp, mv, 0);
    ok(s_fxg_ncand == 1, "a grass-textured staged section is a candidate");
    { TGfxMaterial m2 = m; m2.tex = 51; turok_fx_grass_collect(5, &m2, mp, mv, 0);
      ok(s_fxg_ncand == 1, "the same mesh drawn with a non-grass texture is not"); }
    g_turok_fx.eye[0] = -480.0f; g_turok_fx.eye[1] = 60.0f; g_turok_fx.eye[2] = -480.0f;
    turok_fx_stage_grass();
    ok(s_staged == 1 && s_fxg_ndraw == 1, "one record for the section, whatever its shells");
    ok((s_staged_mat.key.flags & TGFX_MF_GRASS) && s_staged_mat.tex == s_fxg_noise, "the record is a grass draw on the noise");
    if (s_fxg_ndraw == 1 && e) {
      const TurokFxGrassDraw *d = &s_fxg_draw[0].d; int mono = 1, seen = 0;
      float dist[TURFX_GRASS_CK_MAX];
      for (i = 0; i < d->nck; i++) {
        int c; for (c = 0; c < e->nck; c++) if (e->ck[c][0] == d->ck[i * 3]) break;
        dist[i] = hypotf(e->ckc[c][0] - g_turok_fx.eye[0], e->ckc[c][2] - g_turok_fx.eye[2]);
        if (d->ck[i * 3 + 2] > d->nshell) mono = 0; }
      for (i = 0; i < d->nck; i++) for (k = 0; k < d->nck; k++)
        if (dist[i] + 1.0f < dist[k] && d->ck[i * 3 + 2] < d->ck[k * 3 + 2]) mono = 0;
      for (i = 0; i < d->nck; i++) seen += d->ck[i * 3 + 2] == 4;
      ok(mono && seen > 0, "a nearer chunk never draws fewer shells than a farther one");
      ok(d->nshell == 4 && d->shell[3][2] > 0.0f, "high: the nearest chunk draws 4 shells with sway");
      ok(fabsf(d->fx[4][3] + 10.0f) < 1e-3f, "the height row is world y minus the water surface (10)");
      ok(fabsf(d->fx[0][1] - 1.0f) < 1e-4f && fabsf(d->fx[0][3] - 1.0f) < 1e-6f, "the lift is world up; MODULATERGB keeps the shade");
      ok(d->mask == TGFX_NULL && !(s_staged_mat.key.flags & TGFX_MF_GRASSMASK) && d->fx[7][0] == 0.0f,
         "without the mask pack: no mask, no mask flag, no mask row (today's behaviour)");
      ok(s_staged_mat.prim[0] == 2 * s_fxg_ids[0].rgb[0][0] && s_staged_mat.prim[1] == 2 * s_fxg_ids[0].rgb[0][1],
         "TEXEL0*SHADE tints with twice the identity's mean texel (the noise is at half)"); }
    turok_fx_grass_end_frame();
    ok(s_fxg_ncand == 0 && s_fxg_ndraw == 0, "the frame boundary empties the lists");
    { TGfxMaterial mp2 = m; mp2.key.combine = TGFX_CC_PRIMITIVE; mp2.prim[0] = 200; mp2.prim[1] = 10; mp2.prim[2] = 20;
      turok_fx_grass_collect(5, &mp2, mp, mv, 0); s_staged = 0; turok_fx_stage_grass();
      ok(s_staged == 1 && s_staged_mat.prim[0] == 255 && s_staged_mat.prim[1] == 20 && s_fxg_draw[0].d.fx[0][3] == 0.0f,
         "a PRIM-only combiner tints with PRIM and drops the vertex shade");
      turok_fx_grass_end_frame(); }
    g_cfg_fx_grass = 0; turok_fx_grass_end_frame(); }
  puts(fail ? "test_fx_grass(c): FAIL" : "test_fx_grass(c): PASS");
  return fail; }
'''
prog = prog.replace("%INC%", str(inc))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_grass: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1
print("test_fx_grass: FAIL" if fail else "test_fx_grass: PASS")
sys.exit(1 if fail else 0)
