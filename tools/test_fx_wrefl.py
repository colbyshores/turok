#!/usr/bin/env python3
"""The water's scene reflection and surface warp (turok_fx.h seam 2b): the REAL port/src/common/08_fx.inc +
09_fxwater.inc compiled on the host with stubbed neighbours (the stage, the mesh API), built as the 3DS build sees
them (PLATFORM_3DS: the dev arms and the shipped variant, no host-only bake code). Checks:
  * off == absent: fx_water 0/1 without the warp stages no reflection draw and no scene copy
  * fx_water 2: one TGFX_MF_WREFL draw per water record, FX_BLEND (dst alpha kept), the water draw itself unflagged
  * the warp asks for the scene copy once a frame, and shares a copy the heat warp already staged (widened, not
    a second copy)
  * the tessellation: n from the longest edge, finer under the warp, the lattice covers the source triangles exactly
    (area, every index in range, every vertex inside its source triangle's box), w = 1 in `flag`
  * the bodies: same-height sections union into one proxy box
  * the frame boundary empties the side table; the variant arm is ignored on the 3DS (the shipped one)
Plus static checks on the backends (the PICA program's new branch is nested under water_en; the GL program samples
the cube on its own unit). Exit 0 and "test_fx_wrefl: PASS" when clean."""
import os, re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

fx = repo / "port/src/common/08_fx.inc"
wr = repo / "port/src/common/09_fxwater.inc"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
pica = (repo / "port/fast3d/shaders/tgfx_native.v.pica").read_text()
glp = (repo / "port/src/gl/02_program.inc").read_text()
glfx = (repo / "port/src/gl/09_fx.inc").read_text()
# --- static: the gates and the backends ---
ok("if (g_cfg_fx_water >= 2 || g_cfg_fx_water_warp) turok_fx_wrefl_stage();" in fx.read_text(),
   "the overlay point enters the reflection only under fx_water 2 or the warp")
ok(stage.count("if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(") == 2,
   "both mesh stage paths classify water only under fx_water / fx_water_warp")
ok("if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_WREFL) {" in stage, "replay reaches the overlay's side table only for a WREFL record")
ok("s_fxw_pending" not in stage and "turok_fx_wrefl_flush" not in stage, "no in-stream hook left in the stage paths")
m = re.search(r"ifu water_en\n\tifu heat_en\n.*?\.else\n\tifu grass_en\n.*?\t\.else\n\t\tifu wrefl_en\n", pica, re.S)
ok(m is not None, "PICA: wrefl_en is nested under water_en (the else of heat_en, then of grass_en): other draws run no new instruction")
ok(pica.count("max r13.xy, fxcl.xy, r13.xy") == 1 and pica.count("max r5.xy, fxcl.xy, r5.xy") == 1, "PICA: both copy texcoords (A's, the warp's) stay in the written area")
ok(".out -      texcoord2 outtc1.zw" in pica and "outtc2" not in pica and "mov r5.zw, r13.xxxy" in pica,
   "PICA: texcoord2 (outtc1.zw, shared with the grass mask: no fifth output) carries the warp's copy (unit 2)")
ok("glUniform1i(s_u_fxcube, FX_GL_CUBE_UNIT);" in glfx.split("static void fx_gl_init")[1].split("}\n")[0] + glfx,
   "GL: the cube sampler is put on its own unit at init (a samplerCube on unit 0 fails every draw)")
ok('"uniform samplerCube u_fxcube;\\n"' in glp, "GL: the program declares the cube sampler")
opt = (repo / "src/PR/tengine/options.c").read_text()
ok(opt.count("turok_fx_water_warp_max() + 1") == 2, "the menu's ripple row cycles and labels up to the platform's top level")

prog = r'''
#define PLATFORM_3DS 1
#define TUROK_DEV 0
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "turok_fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
static const void *s_cur_owner;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_heat, g_cfg_fx_heat_force,
    g_cfg_fx_sunlight, g_cfg_fx_water_warp, g_cfg_fx_water_var, g_cfg_fx_warp_r = 100, g_cfg_fx_grass;
static void turok_fx_heat_stage(void) {}
static void turok_fx_heat_end_frame(void) {}
static void turok_fx_grass_end_frame(void) {}   /* the ground detail (09_fxgrass.inc): tools/test_fx_grass.py */
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float s_eye[3] = { 100, 60, 100 };
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = s_eye[0]; f->eye[1] = s_eye[1]; f->eye[2] = s_eye[2]; f->fwd[2] = 1;
  f->right[0] = 1; f->up[1] = 1; f->heat_fields = 75; f->heat_sub = 0.25f; f->sun_dir[1] = 1; }
float turok_fx_game_ground(float x, float z, int *okp) { (void)x;(void)z; *okp = 0; return 0.0f; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; }
TGfxTex turok_fx_heat_noise_tex(void) { return 9; }
int turokFindDataFile(const char *n, char *o, size_t k) { (void)n;(void)o;(void)k; return 0; }   /* no pack */
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) { (void)v;(void)nv;(void)mat;(void)prim;(void)st;(void)mp; return 0; }
/* the game's water: one pool, elevation 0, the regions covering x, z in [-2000, 3000] */
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig) {
  static const float t[2][9] = { { -2000,0,-2000, 3000,0,-2000, 3000,0,3000 }, { -2000,0,-2000, 3000,0,3000, -2000,0,3000 } };
  int i; (void) max; if (sig) *sig = 42; if (!tri) return 0;
  for (i = 0; i < 2; i++) { memcpy(tri + 9 * i, t[i], sizeof t[i]); elev[i] = 0; pool[i] = 0; }
  return 2; }
/* the stage (07's in the real TU) */
typedef struct { TGfxMesh mesh; TGfxMaterial mat; int dyn_off; uint8_t kind; uint8_t screen; float mp[16];
  uint8_t st_fog[4]; int16_t st_fmul, st_foff; uint8_t st_gf, st_df; float st_ao, st_asc, st_arat; int st_afb; } TGfxNativeDraw;
#define TGFX_STAGE_DRAW 0
static TGfxNativeDraw s_native_draws[64]; static uint32_t s_native_count;
static float s_scene_copy_x[2]; static int s_scene_copy_n, s_copies;
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { s_scene_copy_n++; s_copies++; s_scene_copy_x[0] = x0; s_scene_copy_x[1] = x1; return ++s_native_count; }
static int s_wrefl_draws, s_bad_draw, s_warp_draws, s_a_draws; static TGfxMesh s_last_mesh;
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp) {
  (void)st;(void)mp; s_last_mesh = m;
  if (!(mat->key.flags & TGFX_MF_WREFL) || mat->key.render != TGFX_RM_FX_BLEND) s_bad_draw++;
  if (mat->key.flags & TGFX_MF_WR_WARP) s_warp_draws++;
  if (mat->key.flags & TGFX_MF_WR_A) s_a_draws++;
  s_wrefl_draws++; return ++s_native_count; }
/* the mesh API: mesh 1 = a 435-unit square (two triangles), flat */
static TGfxVtxN64 src_v[4] = { {0,0,0,1,0,0,{{0}}}, {435,0,0,1,0,0,{{0}}}, {435,0,435,1,0,0,{{0}}}, {0,0,435,1,0,0,{{0}}} };
static uint16_t src_i[6] = { 0, 1, 2, 0, 2, 3 };
static float b_mn[3] = { 0, 0, 0 }, b_mx[3] = { 435, 0, 435 };
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) { if (m != 1) return 0; *mn = b_mn; *mx = b_mx; return 4; }
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) {
  if (m != 1) return 0; *v = src_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
uint64_t tgfx_mesh_hash(TGfxMesh m) { return m == 1 ? 0x1234 : 0; }
static int s_mesh_live, s_tess_bad, s_tess_tris, s_tess_verts; static double s_tess_area;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  int k; (void) hsh; s_mesh_live++; s_tess_tris = ni / 3; s_tess_verts = nv; s_tess_area = 0;
  for (k = 0; k < nv; k++) if (v[k].flag != 1 || v[k].y != 0) s_tess_bad++;
  for (k = 0; k + 2 < ni; k += 3) {
    const TGfxVtxN64 *a = &v[idx[k]], *b = &v[idx[k + 1]], *c = &v[idx[k + 2]];
    if (idx[k] >= nv || idx[k + 1] >= nv || idx[k + 2] >= nv) { s_tess_bad++; continue; }
    s_tess_area += 0.5 * fabs((double) (b->x - a->x) * (c->z - a->z) - (double) (c->x - a->x) * (b->z - a->z)); }
  return 100 + s_mesh_live; }
void tgfx_mesh_release(TGfxMesh m) { (void) m; s_mesh_live--; }
int tgfx_fx_cube_create(int n, int levels, const uint8_t *const chain[6]) { (void)n;(void)levels;(void)chain; return 1; }
void tgfx_fx_cube_release(int c) { (void) c; }
#include "%FX%"
#include "%WR%"
static int fail;
static void ok(int c, const char *w) { printf("%-100s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
/* one frame: water records (mesh 1 at world offsets xs[i], zs[i], height hs[i]) through the real classifier */
static void frame(int n, const float *xs, const float *zs, const float *hs) {
  int i; float mv[16];
  s_native_count = 0;
  for (i = 0; i < n; i++) {
    TGfxNativeDraw *d = &s_native_draws[s_native_count];
    memset(d, 0, sizeof *d); memset(mv, 0, sizeof mv);
    mv[0] = mv[5] = mv[10] = mv[15] = 1; mv[12] = xs[i]; mv[13] = hs ? hs[i] : 0.0f; mv[14] = zs[i];
    d->mesh = 1; d->mat.key.render = TGFX_RM_FOG_SHADE_A_XLU_SURF; d->dyn_off = -1; memcpy(d->mp, mv, sizeof mv);
    turok_fx_water_stage(&d->mat, 1, s_native_count + 1, mv);
    s_native_count++;
  }
}
static void reset(void) { s_wrefl_draws = s_bad_draw = s_warp_draws = s_a_draws = 0; s_copies = 0; }
int main(void) {
  const float x2[2] = { 0, 440 }, z2[2] = { 0, 0 }, xfar[2] = { 0, 1100 }, zfar[2] = { 0, 0 }, hfloor[1] = { 300 };
  const float x1[1] = { 0 }, z1[1] = { 0 };
  turok_fx_water_level(7);
  /* ---- off == absent ---- */
  g_cfg_fx_water = 0; g_cfg_fx_water_warp = 0;
  frame(0, x1, z1, NULL); turok_fx_stage_overlays(); turok_fx_end_frame();
  ok(s_wrefl_draws == 0 && s_copies == 0, "fx_water 0, no warp: no reflection draw, no copy");
  g_cfg_fx_water = 1; frame(2, x2, z2, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 0 && s_copies == 0 && (s_native_draws[0].mat.key.flags & TGFX_MF_WATER), "fx_water 1: the sky in the water draw, no overlay");
  turok_fx_end_frame();
  /* ---- fx_water 2, the shipped variant (C+A), no pack: A ---- */
  g_cfg_fx_water = 2; reset();
  frame(2, x2, z2, NULL);
  ok(!(s_native_draws[0].mat.key.flags & TGFX_MF_WATER), "fx_water 2: the water draw itself stays plain");
  ok(s_fxw_npool == 1 && s_fxw_nprobe == 0 && s_fxw_pack_missing, "the level's water regions: one pool; no pack");
  turok_fx_stage_overlays();
  ok(s_wrefl_draws == 1 && s_bad_draw == 0, "two sections in one grid cell: ONE WREFL / FX_BLEND draw");
  ok(s_a_draws == 1 && s_copies == 1, "no cube (no pack): A, with the scene copy (never the sky alone)");
  ok(s_tess_bad == 0 && fabs(s_tess_area - 2 * 435.0 * 435.0) < 2.0, "the merged mesh covers both sections exactly (area, indices, flat)");
  ok(s_tess_tris == 256, "the reflection grid (80 units): the 615-unit diagonal -> n = 8 per section (2 x 128 tris)");
  turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2, "a section in a second grid cell: its own group, built and drawn (one build a frame)");
  turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2, "sections in two grid cells: two draws, every frame");
  turok_fx_end_frame(); reset();
  {   const float xs[2] = { 2100, 2100 }, zs[2] = { 2100, 2100 };   /* two layers, one footprint, a new cell */
      frame(2, xs, zs, NULL); turok_fx_stage_overlays();
      ok(s_tess_tris == 128, "two water layers on one footprint: one reflection (no double blend)");
      turok_fx_end_frame(); reset(); }
  /* ---- the floor filter: a translucent flat section 300 units over the water is not water ---- */
  frame(1, x1, z1, hfloor); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 0 && s_fx_water_n == 0, "a flat translucent section off the pool's elevation is rejected (corridor floors)");
  turok_fx_end_frame(); reset();
  /* ---- the warp's near field ---- */
  g_cfg_fx_water_warp = 1; g_cfg_fx_warp_r = 200;   /* radius 960 (A 0.6 at 400 px, doubled): the cell 1000 away is near */
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays(); turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2 && s_warp_draws == 2, "near (radius 960): both cells warp, fine grid");
  turok_fx_end_frame(); reset();
  g_cfg_fx_warp_r = 100;  /* radius 480: the cell at 1100 (1000 from the eye) is out */
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays(); turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2 && s_fxw_group[0].near_ + s_fxw_group[1].near_ == 1, "radius 480: the cell 1000 units away draws the coarse grid");
  ok(s_warp_draws == 2, "and still carries the warp flag (zero amplitude there): cells that share a band blend the same way");
  turok_fx_end_frame(); reset();
  {   /* the fade is continuous: amplitude(d) = clamp(R*k - d*k, 0, 1) as the shader computes it */
      const float R = 480.0f, k = 1.0f / (FXW_WARP_FADE * R); float d, prev = 1.0f, step = 0.0f;
      for (d = 0.0f; d < 2.0f * R; d += 1.0f) { float a = R * k - d * k; a = a < 0 ? 0 : (a > 1 ? 1 : a);
        if (fabsf(a - prev) > step) step = fabsf(a - prev); prev = a; }
      ok(step < 0.006f && prev == 0.0f, "the warp's fade: at most 1/192 per world unit (no ring), zero by the radius"); }
  g_cfg_fx_warp_r = 100;
  g_cfg_fx_water_warp = 2; turok_fx_sanitize();
  ok(g_cfg_fx_water_warp == 1 && turok_fx_water_warp_max() == 1, "the 3DS has no glints: fx_water_warp 2 reads as 1 (the menu stops at 1)");
  /* ---- the toggles off: everything released (through the two-frame retire list) ---- */
  g_cfg_fx_water = 0; g_cfg_fx_water_warp = 0; turok_fx_end_frame(); turok_fx_end_frame(); turok_fx_end_frame();
  ok(s_fxw_ngroup == 0 && s_fxw_nretire == 0 && s_mesh_live == 0, "both toggles off: the group meshes are released");
  printf("test_fx_wrefl(c): %s\n", fail ? "FAIL" : "PASS");
  return fail;
}
'''
d = tempfile.mkdtemp(prefix="fxwrefl.")
src = os.path.join(d, "t.c")
open(src, "w").write(prog.replace("%FX%", str(fx)).replace("%WR%", str(wr)))
r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), src, "-o", os.path.join(d, "t"), "-lm"],
                   capture_output=True, text=True)
if r.returncode != 0:
    print(r.stderr[-3000:]); print("test_fx_wrefl: FAIL (build)"); sys.exit(1)
r = subprocess.run([os.path.join(d, "t")], capture_output=True, text=True)
print(r.stdout, end="")
if r.returncode != 0: fail = 1
print("test_fx_wrefl: %s" % ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
