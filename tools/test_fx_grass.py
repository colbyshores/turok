#!/usr/bin/env python3
"""Shell grass (turok_fx.h seam 7): the REAL port/src/effects/ grass_mesh.inc, grass_masks.inc and fx_ground.inc compiled on the host with stubbed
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
                        FXG_DEPTH; the distance fade is monotone and reaches 0 at the range; its rgb (the colour
                        fade) falls from 1 to 0 and is 0 before the alpha fade ends.
  * the far edge      - the fade's distance is the vertex's WORLD distance from the eye in both programs (the chunk
                        LOD's radial metric, never the clip w); the PICA program, run on the host interpreter
                        (tools/pica_vsh_equiv.py), gives the GL formula's ramp t and shade; on the real staging code, a
                        chunk never drops a shell that would still draw a fragment (every vertex of a dropped chunk is
                        past that shell's band, where the ramp has thinned it to nothing), and along the ground, screen
                        row by screen row (centre and both sides), the drawn coverage equals the undropped one and
                        changes by no more than a small step per row (no ring, no step).
  * the noise         - the blade rank (alpha) is uniform on 0..255, so a shell's reference IS its bare share.
  * the look and LOD  - 4 shells with sway; the lift, the shade and the reference
                        rise with the shell; a nearer chunk never draws fewer shells than a farther one; a record
                        carries every visible chunk once with its shell count.
  * the tint          - the ground combiner evaluated with the identity's mean texel: TEXEL0*SHADE gives the mean
                        and keeps the vertex shade; a PRIM-only combiner gives PRIM and drops it."""
import subprocess, sys, tempfile, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fxdir = repo / "port/src/effects"
src = "".join((fxdir / n).read_text() for n in ("grass.h", "grass_mesh.inc", "grass_masks.inc", "fx_ground.inc"))
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
geo = (repo / "src/PR/tengine/geometry.c").read_text()
tex = (repo / "src/PR/tengine/textload.c").read_text()
scene = (repo / "src/PR/tengine/scene.c").read_text()
sun = (repo / "src/PR/tengine/sun.c").read_text()
opts = (repo / "src/PR/tengine/menu_effects.c").read_text()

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
   and scene.index("turok_fx_stage_grass();") > scene.index("CScene__DrawEnvironment(pThis);")
   and scene.index("turok_fx_stage_grass();") < scene.index("CScene__DrawTransparentInstances(pThis);"),
   "scene.c: the stage point is after the environment, before the transparent ones")
hooks = (fxdir / "fx.h").read_text()
ok(stage.count("turok_fx_world_draw(d, ") == 2 and "    if (g_cfg_fx_grass) turok_fx_grass_collect(d, mv);" in hooks,
   "both visible-mesh stage paths collect only under fx_grass")
ok("if (s_native_draws[idx - 1].mat.key.flags & TURFX_DRAW_FLAGS) {" in stage and "#define TURFX_DRAW_FLAGS (TGFX_MF_GRASS |" in hooks,
   "the replay reaches the ground detail's table only for a flagged record")
ok("if (!(g_cfg_fx_grass | s_ground.ncand | s_ground.ndraw)) return;" in src, "the frame boundary does nothing while off")
ok(re.search(r"void turok_fx_stage_grass\(void\)\s*\{.*?if \(!g_cfg_fx_grass\) return;", src, re.S) is not None,
   "the stage returns first thing while off")
water = sun[sun.index("int turok_fx_game_water_boxes("):]
water = water[:water.index("\n}\n")]
ok("fxgame_lava_regions(" in water and "GetData(" not in water.replace("GetDataPtr(", ""),
   "sun.c: the water scan peeks the collision (GetDataPtr), never GetData")
ok("GetData" not in src, "the ground detail's files touches no cart-cache entry")
ok("{MENU_SETTING(g_cfg_fx_grass, text_fx_grass), .cost = MENU_COST_BOTH}" in opts,
   "menu_effects.c: the EFFECTS row is on/off, with the cpu+gpu hint")
pica = (repo / "port/fast3d/shaders/tgfx_native.v.pica").read_text()
glp = (repo / "port/src/gl/02_program.inc").read_text()
gblk = pica[pica.index("ifu grass_en"):pica.index("ifu wrefl_en")]   # the grass block (the water overlay is its else)
ok("rsq " in gblk and "dp3 r11.x, r11.xyz, r11.xyz" in gblk and "r0.w" not in gblk,
   "PICA: the ramp's t is the vertex's world distance (dp3/rsq), never the clip w")
gvs = glp[glp.index('"  if (u_fxg >= 1) {\\n"'):]
gvs = gvs[:gvs.index('"  }\\n"')]
ok("length(vec3(" in gvs and "p.w" not in gvs, "GL: the ramp's t is the vertex's world distance, never p.w")
rs = src[src.index("static float fxg_res_scale(void)"):]
rs = rs[:rs.index("\n}\n")]
ok(re.search(r"#if defined\(PLATFORM_3DS\)\s*return 1\.0f;\s*#else", rs) is not None and "tgfx_target_size" in rs,
   "the 3DS keeps the bands (a constant 1, no work per frame); the PC scales them by its render height")
ok("fxgg(1.7857143, -0.26785714" in pica and "(0.85 - gd) * 1.7857143" in glp and "FXG_G_T0         0.29f" in src
   and "FXG_G_T1         0.85f" in src, "the colour fade line is the same in the module, the PICA and the GL program")
cfgc = (repo / "port/src/config.c").read_text()
ok('{ "fx_ground",' in cfgc and '{ "fx_grass", "fx_ground" }' in cfgc and '"fx_grass",          CK_' not in cfgc,
   "config.c: the key is fx_ground (\"ground detail\"); the old fx_grass is read as it, never written")
ok('{"ground detail off", "ground detail on"}' in opts and '"grass ' not in opts,
   "menu_effects.c: the EFFECTS row reads ground detail off / on")
hostbake = (repo / "port/host/grass_bake.c").read_text()
code_inc = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
ok(src.count("fopen(") == 1 and "fwrite(" not in src and "\"wb\"" in hostbake and "TENV_GRASS_BAKE" in hostbake,
   "the module only reads grass_masks.pak (one fopen); the bake that writes it lives in port/host (dev host only)")
ok(all(re.search(r"#if TUROK_DEV && !defined\(PLATFORM_3DS\)\s*\n[^#]*" + re.escape(h), src) for h in
       ("turok_grassbake_section(", "turok_grassbake_texture(", "turok_grassbake_level(", "turok_grassbake_refused(")),
   "every bake hook in the module is under TUROK_DEV && !PLATFORM_3DS")
mk3 = (repo / "Makefile.3ds").read_text()
ok("port/host" not in mk3, "the 3DS build never compiles port/host")
code = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
ok(re.search(r"(?<![\w.])\d+\.\d*(?:[eE][-+]?\d+)?(?![fF\w.])", code) is None, "no double literal in the ground detail's files (9c R4)")

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
#include "../src/tgfx_stage.h"
#define TUROK_DEV 0
int g_cfg_fx_grass, g_cfg_fx_heat, g_cfg_debug;
TurokFxFrame g_turok_fx;
const unsigned char g_turok_cc_selectors[TGFX_CC_COUNT][16] = {
    [TGFX_CC_MODULATERGB] = { 1, 31, 4, 31,  7, 7, 7, 1,  0, 0, 0, 0,  0, 0, 0, 0 },   /* TEXEL0 * SHADE */
    [TGFX_CC_PRIMITIVE]   = { 31, 31, 31, 3,  7, 7, 7, 3,  0, 0, 0, 0,  0, 0, 0, 0 },  /* PRIM */
};
static void turok_fx_view_now(void) { g_turok_fx.view_valid = 1; }
static TGfxDrawState s_fs;
uint32_t turokHdCartId(void) { return 0xC0FFEEu; }
static int s_target_h = 240;
void tgfx_target_size(int *w, int *h) { *w = s_target_h * 5 / 3; *h = s_target_h; }
uint32_t turokCrc32(const uint8_t *p, size_t n) { uint32_t c = 0xFFFFFFFFu, k; while (n--) { c ^= *p++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); } return ~c; }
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
static uint8_t s_tex[8][128 * 128 * 4 * 2]; static int s_ntex, s_levels[8], s_texw[8], s_released;
static TGfxTex s_tex_force;   /* != NULL: the create "finds" this live texture by its hash */
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void) f; (void) hsh;
  if (s_tex_force != TGFX_NULL) return s_tex_force;
  memcpy(s_tex[s_ntex], t, (size_t) w * h * 4); s_levels[s_ntex] = 1; s_texw[s_ntex] = w; return (TGfxTex) (100 + s_ntex++); }
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t hsh) { (void) hsh;
  if (!im->rgba || im->fmt != 6) return TGFX_NULL;
  memcpy(s_tex[s_ntex], im->data, im->bytes); s_levels[s_ntex] = im->levels; return (TGfxTex) (100 + s_ntex++); }
static float s_wbox[4] = { -1000, 1000, -1000, 1000 }, s_welev = 10.0f;
int turok_fx_game_water_boxes(float *box, float *elev, int max, uint32_t *sig) { if (sig) *sig = 7u; if (!box) return 0;
  if (max < 1) return 0; memcpy(box, s_wbox, sizeof s_wbox); elev[0] = s_welev; return 1; }
void tgfx_tex_release(TGfxTex t) { (void) t; s_released++; }
static int s_pack_present;   /* the optional mask pack: absent = today's behaviour */
static const char *s_pack_path = "/nonexistent";
int turokFindDataFile(const char *name, char *out, size_t n) { (void) name; if (!s_pack_present) return 0; snprintf(out, n, "%s", s_pack_path); return 1; }
void turokLog(const char *fmt, ...) { (void) fmt; }
static int s_staged; static TGfxMaterial s_staged_mat;
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx)
{ (void) m; (void) st; (void) mp; s_staged_mat = *mat; return (uint32_t) (++s_staged + 1000); }
#include "../../tools/fx_slots_stub.h"   /* beside port/include, on the include path */
#include "%E%/fx.h"
#include "%E%/grass_mesh.inc"
#include "%E%/grass_masks.inc"
#include "%E%/fx_ground.inc"
#include "../../tools/fx_rec_stub.h"
static int fail;
static void ok(int c, const char *w) { printf("%-74s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static TGfxVtxN64 V(int x, int y, int z, int s, int t, int r) { TGfxVtxN64 v; memset(&v, 0, sizeof v);
  v.x = (int16_t) x; v.y = (int16_t) y; v.z = (int16_t) z; v.s = (int16_t) s; v.t = (int16_t) t;
  v.cn.rgba[0] = (uint8_t) r; v.cn.rgba[1] = 100; v.cn.rgba[2] = 50; v.cn.rgba[3] = 255; return v; }
/* The ramp's alpha / rgb at t (land column), as the GPU samples it: linear between the 64 row centres, clamped. */
static float ramp_at(const uint8_t *r, float t, int ch) {
  float y = t * 64.0f - 0.5f; int y0; float f;
  if (y < 0.0f) y = 0.0f;
  if (y > 63.0f) y = 63.0f;
  y0 = (int) y; f = y - (float) y0; if (y0 >= 63) { y0 = 62; f = 1.0f; }
  return ((1.0f - f) * r[(y0 * 64 + 63) * 4 + ch] + f * r[((y0 + 1) * 64 + 63) * 4 + ch]) * (1.0f / 255.0f); }
/* Shell k's share of the ground at ramp t: keep rank - (1 - A) > ref, with the rank uniform on 0..1. */
static float shell_cov(const uint8_t *r, float t, float ref) { float c = ramp_at(r, t, 3) - ref; return c > 0.0f ? c : 0.0f; }
static void ok(int c, const char *w);
/* The far edge, on the real staged record `d` of mesh `e` (identity instance matrix, floor at y = 0, the eye at
 * g_turok_fx.eye). (1) every chunk the record leaves out for shell k (it draws `n` shells, k >= n) lies wholly past
 * shell k's band: at every one of its vertices the ramp keeps nothing of shell k. (2) along the ground, screen row by
 * screen row for the centre column and both side columns (+-35 degrees), the drawn coverage (shells limited by the
 * chunk counts) equals the undropped coverage, and the visible speckle (coverage x the colour fade) changes by at most
 * a small step between rows: a dissolve, no ring. */
static void far_edge(const FxgMesh *e, const TurokFxGrassDraw *d, const uint8_t *ramp, float rk) {
  const FxgLook *T = &s_fxg_look;
  const float range = T->range * rk;
  int i, k, j, drop_bad = 0, row_bad = 0, eq_bad = 0, col, ndrop = 0, nrow = 0, nfade = 0; float worst = 0.0f;
  for (i = 0; i < e->nck; i++) {
    int n = 0, c, v;
    for (c = 0; c < d->nck; c++) if (d->ck[c * 3] == e->ck[i][0]) n = d->ck[c * 3 + 2];
    ndrop += T->nshell - n;
    for (k = n; k < T->nshell; k++)
      for (v = e->ck[i][0] * 3; v < (e->ck[i][0] + e->ck[i][1]) * 3; v++) {
        const TGfxVtxN64 *z = &s_lastv[s_lasti[v]];
        const float dx = z->x - g_turok_fx.eye[0], dy = z->y - g_turok_fx.eye[1], dz = z->z - g_turok_fx.eye[2];
        const float t = sqrtf(dx * dx + dy * dy + dz * dz) / range;
        if (ramp_at(ramp, t, 3) * 255.0f + 0.5f > T->shell[k][3] * 255.0f) drop_bad++; } }
  ok(ndrop > 20 && drop_bad == 0, "a dropped chunk is past the shell's band at every vertex: the ramp kept nothing there");
  for (col = -1; col <= 1; col++) {
    const float yaw = 0.785398f + col * 0.6109f, pitch = -0.15f;   /* looking along the square's diagonal */
    float prev = -1.0f; int row;
    for (row = 0; row < 240; row++) {
      const float a = pitch + (120.0f - row - 0.5f) * (0.7854f / 240.0f);    /* 45 degrees over 240 rows */
      float dir[3], hit[3], tt, drawn = 0.0f, full = 0.0f, vis, dd;
      int c, n = 0;
      dir[0] = cosf(a) * cosf(yaw); dir[1] = sinf(a); dir[2] = cosf(a) * sinf(yaw);
      if (dir[1] > -1e-4f) { prev = -1.0f; continue; }
      tt = -g_turok_fx.eye[1] / dir[1];
      for (j = 0; j < 3; j++) hit[j] = g_turok_fx.eye[j] + dir[j] * tt;
      if (fabsf(hit[0]) > 499.0f || fabsf(hit[2]) > 499.0f) { prev = -1.0f; continue; }
      dd = tt / range;
      for (c = 0; c < e->nck; c++)
        if (fabsf(hit[0] - e->ckc[c][0]) <= 64.0f && fabsf(hit[2] - e->ckc[c][2]) <= 64.0f) {
          int q; for (q = 0; q < d->nck; q++) if (d->ck[q * 3] == e->ck[c][0]) n = d->ck[q * 3 + 2]; break; }
      for (k = 0; k < T->nshell; k++) { const float cv = shell_cov(ramp, dd, T->shell[k][3]); full += cv; if (k < n) drawn += cv; }
      if (fabsf(drawn - full) > 1e-6f) eq_bad++;
      nrow++; if (full > 0.0f && full < 0.2f) nfade++;
      vis = drawn * ramp_at(ramp, dd, 0);
      if (prev >= 0.0f) { const float st = fabsf(vis - prev); if (st > worst) worst = st; if (st > 0.03f) row_bad++; }
      prev = vis; } }
  ok(nrow > 100 && nfade > 10 && eq_bad == 0, "along the ground (centre and side columns) the chunk LOD removes no visible coverage");
  printf("  (far edge x%.2f: %d dropped chunk-shells checked, %d ground rows, %d in the fade tail; worst row step %.4f)\n",
         rk, ndrop, nrow, nfade, worst);
  ok(row_bad == 0, "row to row the visible speckle (coverage x colour contrast) moves by <= 0.03: no ring, no step");
}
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
    g_cfg_fx_grass = 1;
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
  ok(s_gmesh.ntex == 1 && s_gmesh.tex[0] == 50, "set 1021 bitmap 0 (grass) tags its texture");
  turok_fx_grass_tex_note(51, (const void *) 0x8000, 1);
  ok(s_gmesh.ntex == 1, "set 1021 bitmap 1 (dirt) does not");
  turok_fx_grass_tex_note(50, (const void *) 0x9000, 0);
  ok(s_gmesh.ntex == 0, "a handle re-published for another identity loses its tag");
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
    { int kk, bad = 0;   /* at each shell's chunk band the ramp is under that shell's reference: no cut ring */
      for (kk = 0; kk < s_fxg_look.nshell; kk++) {
        int row = (int) (s_fxg_look.band[kk] / s_fxg_look.range * 64.0f); if (row > 63) row = 63;
        if (r[(row * 64 + 63) * 4 + 3] >= (int) (s_fxg_look.shell[kk][3] * 255.0f)) bad++; }
      ok(!bad, "at each shell's chunk band the ramp is under its reference (the LOD ring fades, not cuts)"); }
    { int y, mono = 1, g0 = -1, g1 = -1, a0 = -1;   /* the colour fade in the rgb: 1 near, falling, 0 before the alpha */
      for (y = 0; y < 64; y++) {
        const int g = r[(y * 64 + 63) * 4 + 0];
        if (y && g > r[((y - 1) * 64 + 63) * 4 + 0]) mono = 0;
        if (r[(y * 64 + 63) * 4 + 1] != g || r[(y * 64 + 30) * 4 + 2] != g) mono = 0;
        if (g < 255 && g0 < 0) g0 = y;
        if (g == 0 && g1 < 0) g1 = y;
        if (r[(y * 64 + 63) * 4 + 3] <= 92 && a0 < 0) a0 = y; }    /* ~0.36: the last shell's reference + margin */
      ok(mono && g0 >= (int) (FXG_G_T0 * 64.0f) - 1 && g1 > g0 && g1 <= (int) (FXG_G_T1 * 64.0f) + 1 && (a0 < 0 || g1 <= a0 + 64),
         "the ramp's rgb: the shell colour near, fading to the plain ground colour, done before the range");
      ok(g1 >= 0 && g1 < 63 && r[(63 * 64 + 63) * 4 + 3] < (int) (s_fxg_look.shell[0][3] * 255.0f),
         "the colour fade is complete before the density fade ends (the last speckles carry no contrast)"); } }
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
  /* ---- the look ---- */
  { int mono = 1, sh_ok = 1;
    ok(s_fxg_look.nshell == 4 && s_fxg_look.sway > 0.0f, "4 shells and wind");
    for (k = 0; k < s_fxg_look.nshell; k++) if (s_fxg_look.shell[k][1] > 1.0f) sh_ok = 0;
    ok(sh_ok, "every shade <= 1 (the PICA clamps the vertex colour)");
    for (k = 1; k < s_fxg_look.nshell; k++) {
      if (!(s_fxg_look.shell[k][0] > s_fxg_look.shell[k - 1][0])) mono = 0;
      if (!(s_fxg_look.shell[k][1] > s_fxg_look.shell[k - 1][1])) mono = 0;
      if (!(s_fxg_look.shell[k][3] > s_fxg_look.shell[k - 1][3])) mono = 0;
      if (!(s_fxg_look.band[k] < s_fxg_look.band[k - 1])) mono = 0; }
    ok(mono, "lift, shade and reference rise with the shell; the bands shrink (the stage stops at the first one missed)"); }
  /* ---- the stage: off, then on ---- */
  { TGfxMaterial m; float mp[16], mv[16]; const FxgMesh *e = fxg_slot(5, 0);
    memset(&m, 0, sizeof m); m.tex = 50; m.key.combine = TGFX_CC_MODULATERGB; m.key.flags = TGFX_MF_FOG;
    for (i = 0; i < 16; i++) mp[i] = mv[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    g_cfg_fx_grass = 0; s_staged = 0;
    turok_fx_stage_grass();
    ok(s_staged == 0, "fx_grass 0: the stage does nothing");
    g_cfg_fx_grass = 1;
    turok_fx_grass_collect(5, &m, mp, mv);
    ok(s_ground.ncand == 1, "a grass-textured staged section is a candidate");
    { TGfxMaterial m2 = m; m2.tex = 51; turok_fx_grass_collect(5, &m2, mp, mv);
      ok(s_ground.ncand == 1, "the same mesh drawn with a non-grass texture is not"); }
    /* the piece as it is placed: a slab on its side or its back has no floor, for the grass, the flames' light and the shadows */
    { static const float up[6][3] = { {1,0,0}, {0,0,-1}, {0,-1,0}, {.8f,.6f,0}, {0,.8f,.6f}, {0,.35f,0} }; int bad = 0, u;
      for (u = 0; u < 6; u++) {
        float t[16]; const int lies = u > 3, was = s_ground.ncand;
        memcpy(t, mv, sizeof t); memcpy(t + 4, up[u], sizeof up[u]);
        turok_fx_grass_collect(5, &m, mp, t);
        bad += (s_ground.ncand - was != lies) + ((turok_fx_grass_floor(5, t) != TGFX_NULL) != lies);
        s_ground.ncand = was; }
      ok(!bad, "only a piece that lies within 45 degrees of flat has a floor"); }
    g_turok_fx.eye[0] = -480.0f; g_turok_fx.eye[1] = 60.0f; g_turok_fx.eye[2] = -480.0f;
    turok_fx_stage_grass();
    ok(s_staged == 1 && s_ground.ndraw == 1, "one record for the section, whatever its shells");
    ok((s_staged_mat.key.flags & TGFX_MF_GRASS) && s_staged_mat.tex == s_fxg_noise, "the record is a grass draw on the noise");
    if (s_ground.ndraw == 1 && e) {
      const TurokFxGrassDraw *d = &s_ground.draw[0]; int mono = 1, seen = 0;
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
         "TEXEL0*SHADE tints with twice the identity's mean texel (the noise is at half)");
      ok(s_staged_mat.env[0] == 128 && s_staged_mat.env[1] == 128 && s_staged_mat.env[2] == 128,
         "the record's ENV is 0.5 grey: the noise colour's fade target (x2 tint = the ground's colour)");
      ok(fabsf(d->fx[5][0] - (g_turok_fx.eye[0] / FXG_NOISE_TILE)) < 1e-3f && fabsf(d->fx[5][2] - (g_turok_fx.eye[1] - 10.0f)) < 1e-3f
         && fabsf(d->fx[7][3] - 1.0f / s_fxg_look.range) < 1e-9f && fabsf(d->shell[0][1] - (s_fxg_look.shell[0][1] - 1.0f)) < 1e-6f,
         "the eye row (s, t, height in the noise frame), ramp t per world unit, the rows' shade - 1");
      far_edge(e, d, s_tex[1], 1.0f); }
    turok_fx_grass_end_frame();
    ok(s_ground.ncand == 0 && s_ground.ndraw == 0, "the frame boundary empties the lists");
    { const float e0 = g_turok_fx.eye[0], e1 = g_turok_fx.eye[1], e2 = g_turok_fx.eye[2];
      s_target_h = 1024; g_turok_fx.eye[0] = g_turok_fx.eye[2] = -700.0f; g_turok_fx.eye[1] = 300.0f;
      turok_fx_grass_collect(5, &m, mp, mv); s_staged = 0; turok_fx_stage_grass();
      ok(s_ground.ndraw == 1 && fabsf(s_ground.draw[0].fx[7][3] * s_fxg_look.range * FXG_RES_CAP - 1.0f) < 1e-5f,
         "PC at 1024 lines: the range scales with the render height, capped at x3 (720 lines)");
      if (s_ground.ndraw == 1 && e) far_edge(e, &s_ground.draw[0], s_tex[1], FXG_RES_CAP);
      turok_fx_grass_end_frame();
      g_turok_fx.eye[0] = e0; g_turok_fx.eye[1] = e1; g_turok_fx.eye[2] = e2;
      s_target_h = 360; turok_fx_grass_collect(5, &m, mp, mv); turok_fx_stage_grass();
      ok(s_ground.ndraw == 1 && fabsf(s_ground.draw[0].fx[7][3] * s_fxg_look.range * 1.5f - 1.0f) < 1e-5f,
         "PC at 360 lines: x1.5 (proportional below the cap)");
      turok_fx_grass_end_frame();
      s_target_h = 240; }
    { TGfxMaterial mp2 = m; mp2.key.combine = TGFX_CC_PRIMITIVE; mp2.prim[0] = 200; mp2.prim[1] = 10; mp2.prim[2] = 20;
      turok_fx_grass_collect(5, &mp2, mp, mv); s_staged = 0; turok_fx_stage_grass();
      ok(s_staged == 1 && s_staged_mat.prim[0] == 255 && s_staged_mat.prim[1] == 20 && s_ground.draw[0].fx[0][3] == 0.0f,
         "a PRIM-only combiner tints with PRIM and drops the vertex shade");
      turok_fx_grass_end_frame(); }
    g_cfg_fx_grass = 0; turok_fx_grass_end_frame(); }
  /* ---- grass_masks.pak: the Python encoder's pack read back by the module (tools/ground/build_ground_pack.py) ---- */
  { static const float key[3] = { 100.25f, -20.0f, 300.5f }, near_key[3] = { 100.4f, -19.9f, 300.3f };
    const uint8_t *e; FxgInst in; int ok_m = 1, x, z;
    s_pack_present = 1; s_pack_path = PACK_GOOD; s_masks.state = -1; s_masks.level = -1;
    fxg_gm_load(7);
    e = fxg_gm_find(near_key);
    ok(s_masks.state == 1 && s_masks.nentry == 3 && e != NULL, "the pack opens (cart id, table CRC) and the level's blob loads");
    ok(e && fx_rdf(e + 12) == 42.5f && (fx_rd32(e + 28) & 3u) == 3u, "the entry's visible water and flags read back");
    ok(fxg_gm_find(key) == e && !fxg_gm_find((const float[3]) { 100.25f, -20.0f, 301.0f }), "the key matches within 0.25, not beyond");
    memset(&in, 0, sizeof in);
    if (e) fxg_mask_attach(&in, e);
    for (z = 0; z < 64; z++) for (x = 0; x < 64; x++) {
      const int want = (x >= 10 && x < 30 && z >= 5 && z < 9) ? 0 : ((x == 40 && z == 40) ? 77 : 255);
      if (s_tex[s_ntex - 1][(z * 64 + x) * 4 + 3] != want) ok_m = 0; }
    ok(in.mask != TGFX_NULL && ok_m, "the mask decodes to the bytes the encoder was given (stored, empty and full tiles)");
    ok(in.gm_ent == (uint32_t) (e - s_masks.blob) + 1u, "the instance keeps its entry, so an idle-released mask can be remade");
    { /* a 128 x 128 mask (flag 8: the 900-unit floors), stored, empty and full tiles at the far corner too */
      static const float k128[3] = { 2000.0f, 5.0f, 3000.0f };
      const uint8_t *e2 = fxg_gm_find(k128);
      FxgInst i2; int ok2 = 1;
      memset(&i2, 0, sizeof i2);
      ok(e2 && (fx_rd32(e2 + 28) & 10u) == 10u, "a 128 x 128 entry carries flag 8");
      if (e2) fxg_mask_attach(&i2, e2);
      for (z = 0; z < 128; z++) for (x = 0; x < 128; x++) {
        const int want = (x >= 100 && x < 124 && z >= 70 && z < 73) ? 0 : ((x == 127 && z == 127) ? 9 : ((z >= 8 && z < 16) ? 0 : 255));
        if (s_tex[s_ntex - 1][(z * 128 + x) * 4 + 3] != want) ok2 = 0; }
      ok(i2.mask != TGFX_NULL && s_texw[s_ntex - 1] == 128 && ok2, "the 128 x 128 mask decodes to the encoder's bytes");
      /* idle release: an instance unseen for FXG_MASK_IDLE frames loses its mask texture at the sweep, keeps its entry */
      s_ground.inst[5] = i2; s_ground.inst[5].seen = 0u; s_ground.frame = FXG_MASK_IDLE + 2u; g_cfg_fx_grass = 1;
      { int f; const int r0 = s_released; for (f = 0; f < FXG_INST_N + 4; f++) turok_fx_grass_end_frame();
        ok(s_ground.inst[5].mask == TGFX_NULL && s_ground.inst[5].gm_ent == i2.gm_ent && s_released > r0,
           "an idle mask is released (two frame boundaries later) and its entry kept for the next sight"); }
      g_cfg_fx_grass = 0; }
    fxg_gm_load(8);
    ok(s_masks.nentry == 0, "a level the pack does not hold has no entries");
    fclose(s_masks.fp); s_masks.fp = NULL; free(s_masks.block); s_masks.block = NULL;
    s_pack_path = PACK_OTHER; s_masks.state = -1;
    fxg_gm_load(7);
    ok(s_masks.state == 0 && s_masks.nentry == 0, "a pack baked from another cart is refused (no masks, the look without the pack)");
    s_pack_present = 0; }
  puts(fail ? "test_fx_grass(c): FAIL" : "test_fx_grass(c): PASS");
  return fail; }
'''
prog = prog.replace("%E%", str(fxdir))
sys.path.insert(0, str(repo / "tools/ground"))
import build_ground_pack as GP
def fake_pack(path, cart):
    m = bytearray(b"\xff" * 4096)
    for z in range(5, 9):
        for x in range(10, 30):
            m[z * 64 + x] = 0
    m[40 * 64 + 40] = 77
    m2 = bytearray(b"\xff" * (128 * 128))
    for z in range(70, 73):
        for x in range(100, 124):
            m2[z * 128 + x] = 0
    for z in range(8, 16):
        m2[z * 128:(z + 1) * 128] = b"\x00" * 128
    m2[127 * 128 + 127] = 9
    inst = [dict(mn=(100.25, -20.0, 300.5), mx=(200, 0, 400), cy=-1e6, wy=42.5, x0=90.0, z0=290.0, size=128.0,
                 nontrivial=1, w=64, mask=bytes(m)),
            dict(mn=(500, 0, 500), mx=(600, 10, 600), cy=-1e6, wy=-1e6, x0=0, z0=0, size=1, nontrivial=0, w=64, mask=b""),
            dict(mn=(700, 0, 700), mx=(800, 10, 800), cy=5.0, wy=6.0, x0=0, z0=0, size=1, nontrivial=0, w=64, mask=b""),
            dict(mn=(2000, 5, 3000), mx=(2900, 5, 3900), cy=-1e6, wy=-1e6, x0=1990.0, z0=2990.0, size=920.0,
                 nontrivial=1, w=128, mask=bytes(m2))]
    pak, _, _ = GP.build([dict(level=7, inst=inst)], cart)
    Path(path).write_bytes(pak)
    assert GP.decode_mask(GP.encode_mask(bytes(m))) == bytes(m)
    assert GP.decode_mask(GP.encode_mask(bytes(m2), 128), 128) == bytes(m2)
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    fake_pack(d + "/good.pak", 0xC0FFEE)
    fake_pack(d + "/other.pak", 0xBADCAFE)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        '-DPACK_GOOD="%s/good.pak"' % d, '-DPACK_OTHER="%s/other.pak"' % d,
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_grass: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1

# ---- the PICA program on the host interpreter: the grass block's ramp t and shade = the GL formula = the true world
# distance / range, for a rotated, scaled, translated instance (tools/pica_vsh_equiv.py, IEEE single precision) ----
import math, os, shutil
sys.path.insert(0, str(repo / "tools"))
picasso = os.environ.get("PICASSO") or shutil.which("picasso") or "/opt/devkitpro/tools/bin/picasso"
try:
    import numpy as np
    import pica_vsh_equiv as P
    with tempfile.TemporaryDirectory() as d:
        sb = d + "/n.shbin"
        subprocess.run([picasso, "-o", sb, str(repo / "port/fast3d/shaders/tgfx_native.v.pica")], check=True,
                       capture_output=True)
        sh = P.Shader(sb)
    F = np.float32
    rng = np.random.default_rng(3)
    c_, s_, sc = math.cos(0.7), math.sin(0.7), 0.35
    M = np.array([[c_ * sc, 0, s_ * sc, 1234.5], [0, sc, 0, 40.0], [-s_ * sc, 0, c_ * sc, -2210.25]], F)
    eye = np.array([1300.0, 95.0, -2150.0], F); WY, TILE, RANGE = 10.0, 20.0, 480.0
    fx = np.zeros((8, 4), F)
    fx[2] = M[0] / TILE; fx[3] = M[2] / TILE; fx[4] = M[1]
    n0, n1 = math.floor(fx[2][3]), math.floor(fx[3][3]); fx[2][3] -= n0; fx[3][3] -= n1; fx[4][3] -= WY
    fx[0] = [0, 1 / sc, 0, 1]; fx[1] = [0.3, 0, 0.2, 0]
    fx[5] = [eye[0] / TILE - n0, eye[2] / TILE - n1, eye[1] - WY, -0.3]
    fx[6] = [4.0, 0.64 - 1.0, 0.6, 0.58]; fx[7] = [0.05, 0.1, 0.2, 1.0 / RANGE]
    tc1 = [o for o in sh.outs if o[0] == 5][0][1]; clr = [o for o in sh.outs if o[0] == 2][0][1]
    worst = [0.0, 0.0, 0.0]; steps = 0
    for i in range(300):
        p = np.array([rng.uniform(-2000, 2000), rng.uniform(-50, 50), rng.uniform(-2000, 2000), 1], F)
        col = rng.integers(0, 256, 4).astype(F)
        at = np.zeros((16, 4), F); at[0] = p; at[2] = col
        cnt = []
        o = sh.run(at, dict(mvp=list(np.eye(4, dtype=F)), fx=list(fx), uvx=[[1, 1, 0, 0]] * 4, eye=[[0] * 4], fogv=[[0] * 4]),
                   dict(water_en=1, grass_en=1, fog_en=1, eye3d=1), cnt)
        steps = cnt[0]
        gs, gt, gh = fx[2] @ p, fx[3] @ p, fx[4] @ p          # the GL program's formula
        gd = math.sqrt(((gs - fx[5][0]) * 20) ** 2 + ((gt - fx[5][1]) * 20) ** 2 + (gh - fx[5][2]) ** 2) * fx[7][3]
        gg = min(1.0, max(0.0, (0.85 - gd) * 1.7857143))
        shade = (col[:3] / 255.0 * fx[0][3] + fx[1][3]) * (fx[6][1] * gg + 1)
        # the vertex program clamps the ramp uv to [0,1] before packing outtc1 (the PICA sampler
        # returns 0 for out-of-range float coords where GL clamps to the edge) -- compare the clamp
        worst[0] = max(worst[0], abs(float(o[tc1][1]) - min(1.0, max(0.0, 1.0 - gd))))
        worst[1] = max(worst[1], abs(gd - float(np.linalg.norm(M @ p - eye)) / RANGE))
        worst[2] = max(worst[2], float(np.max(np.abs(o[clr][:3] - shade))))
    print("  (PICA grass vertex: %d instructions; |t PICA - t GL| %.1e, |t GL - world distance/range| %.1e, shade %.1e)"
          % (steps, worst[0], worst[1], worst[2]))
    ok(worst[0] < 1e-5 and worst[1] < 1e-5 and worst[2] < 1e-5,
       "PICA program == GL formula (clamped to the sampler's [0,1]) == the world distance (ramp t) "
       "and the faded shade, sampled vertices")
except (OSError, subprocess.CalledProcessError, ImportError) as ex:
    ok(False, "the PICA program could not be assembled/interpreted (%s)" % ex)
print("test_fx_grass: FAIL" if fail else "test_fx_grass: PASS")
sys.exit(1 if fail else 0)
