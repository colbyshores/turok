#!/usr/bin/env python3
"""The water's mirror and surface warp (turok_fx.h seam 2b; the baked cubes: tools/test_fx_water.py): the REAL
port/src/effects/fx_water.c compiled on the host with stubbed neighbours (the stage, the mesh API), built as the 3DS build sees
them (PLATFORM_3DS). Checks:
  * off == absent: fx_water 0/1 without the warp stages no reflection draw, no scene copy and no mirror image
  * fx_water 2: one TGFX_MF_WREFL draw per grid cell, FX_BLEND (dst alpha kept), the water draw itself unflagged
  * the mirrored plane: pools a few units apart in height share it; it moves to other water only behind a fade; a
    reflection fades with the eye's height over it (owner, 2026-12-23: blocks of sky twitched in a pool of level 6)
  * the mirror image: the mirrored projection draws a point where the real
    one draws its mirror twin; the clip plane is the point's height over the cut, in game units; the projection is put back
  * the overlay lies just over the water with an ordinary depth test (a decal bias showed it through the banks)
  * the warp asks for the scene copy once a frame, and shares a copy the heat warp already staged (widened, not
    a second copy)
  * the tessellation: n from the longest edge, finer near the eye, the lattice covers the source triangles exactly
    (area, every index in range, every vertex inside its source triangle's box), w = 1 in `flag`
  * a frame draws the sections in view and no others, whatever the group has seen, and a section is cut once
  * water with waves is cut at one height, whenever its sections came into view
  * without memory for a mesh the builds stop asking for it every frame, and the water comes back with the memory
  * no wave jumps: over 2000 frames every phase the PICA program gets moves by its speed times the time, and the GL program takes
    its phases as they come (a multiple of a phase that starts over at 1 jumps there)
  * the frame boundary empties the side table
Plus static checks on the backends (the PICA program's branch is nested under water_en; the image has its own unit).
Exit 0 and "test_fx_wrefl: PASS" when clean."""
import os, re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fail = 0
def ok(c, what):
    global fail
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

fxdir = repo / "port/src/effects"
fx = fxdir / "fx.c"
wr = fxdir / "fx_water.c"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
pica = (repo / "port/fast3d/shaders/tgfx_native.v.pica").read_text()
glp = (repo / "port/src/gl/02_program.inc").read_text()
glfx = (repo / "port/src/effects/gl/water_mirror_gl.c").read_text()
# --- static: the gates and the backends ---
ok("if (g_cfg_fx_water >= TURFX_WATER_MIRROR || g_cfg_fx_water_warp) turok_fx_water_overlays();" in fx.read_text(),
   "the overlay point enters the reflection only under fx_water 2, 3 or the warp")
ok(stage.count("turok_fx_world_draw(d, ") == 2 and "if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(" in (fxdir / "fx.h").read_text(),
   "both mesh stage paths classify water only under fx_water / fx_water_warp")
ok("if (s_native_draws[idx - 1].mat.key.flags & TURFX_DRAW_FLAGS) {" in stage and "if (f & TGFX_MF_WREFL) turok_fx_overlay_use(d->fx);" in fx.read_text(),
   "replay reaches the overlay's table only for a WREFL record")
ok("s_fxw_pending" not in stage and "turok_fx_wrefl_flush" not in stage, "no in-stream hook left in the stage paths")
m = re.search(r"ifu water_en\n\tifu heat_en\n.*?\.else\n\tifu grass_en\n.*?\t\.else\n\t\tifu wrefl_en\n", pica, re.S)
ok(m is not None, "PICA: wrefl_en is nested under water_en (the else of heat_en, then of grass_en): other draws run no new instruction")
w = re.search(r"\tifu wcopy_en\n(.*?)\t\.else\n", pica, re.S)
ok(w is not None and "mov r6.zw, r0.ww" in w.group(1) and "outtc" not in w.group(1) and "rcp r14.x, r0.w" not in pica,
   "PICA: the wobble's copy texcoord is divided per pixel (unit 0, projective), never by the vertex program")
ok(".out -      texcoord2 outtc1.zw" in pica and "outtc2" not in pica, "PICA: texcoord2 rides outtc1.zw: no fifth output")
ok(len(set(re.findall(r"FX_GL_\w+_UNIT", (repo / "port/src/effects/gl/fx_gl.h").read_text()))) == 7 and "enum { FX_GL_SKY_UNIT = 3, FX_GL_COPY_UNIT," in (repo / "port/src/effects/gl/fx_gl.h").read_text()
   and "glUniform1i(s_mirror.u_map, FX_GL_MIRROR_UNIT);" in glfx, "GL: the mirror image is on its own unit")
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
ok("if (i == sMirFrom && sMirTo > i) { i = sMirTo - 1; continue; }" in c3d, "PICA: the eyes' replay steps over the mirrored draws")
ok(c3d.index("    drawMirror(&tf); ") < c3d.index("    C3D_RenderTargetClear(left, C3D_CLEAR_ALL"), "PICA: the image is drawn before the eyes, outside the resubmitted list")
ok("C3D_RenderTargetClear(sMirTarget, C3D_CLEAR_ALL, sMirClear," in c3d and "glClearColor(fog[0]" in glfx, "both backends start the image as the fog, as the frame starts")
scene = (repo / "src/PR/tengine/scene.c").read_text()
ok(scene.index("tgfx_native_stage_dyn_state(s_SkyMirror.v") < scene.index("CViewVolume__BuildFromVectors(&vol, &vC[0], &vC[2]"), "the game's own sky is the image's first draw")
ok(c3d.count("GPUREG_FRAGOP_CLIP") == 2 and "GPUCMD_AddWrite(GPUREG_FRAGOP_CLIP, 0);" in c3d, "PICA: the clip plane is switched off after the image")
opt = (repo / "src/PR/tengine/menu_effects.c").read_text()
ok(".value = &g_cfg_fx_water_warp, .values = TURFX_WARP_MAX + 1" in opt, "the menu's ripple row goes up to the platform's top level")

wc = (fxdir / "c3d/water_c3d.c").read_text()
for name, row, what in (("fxk", "[01]", "ripple's"), ("fxq", "[23]", "wobble's")):
    k = [float(x) for x in re.search(r"\.constf %s\(([^)]*)\)" % name, pica).group(1).split(",")]
    c = [float((a + b).replace(" ", "")) for l in re.findall(r"e->fx\[5\]\[%s\] = [^\n]*org[^\n]*" % row, wc) for a, b in re.findall(r"([+-] )org\[[02]\] \* ([\d.]+)f", l)]
    ok(c == k, "PICA: the %s waves pass from cell to cell: their phases carry the group's origin by the program's own numbers" % what)

phases = r"(?:u_fxpl\.[xz]|u_fxwp\.w|u_fxwf\.z|u_fxgs)"
ok(len(re.findall(phases, glp)) >= 5 and not re.search(r"\* *%s|%s(?:\.\w+)? *\*" % (phases, phases), glp), "GL: every wave is added its own phase, none a multiple of another's")

# the overlay's rows on the PICA: the real effects/c3d/water_c3d.c, over the few names it takes from the console's libraries
C3D_STUBS = {"gfx_citro3d.h": "", "tgfx_c3d.h": "", "citro3d.h": '''
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16;
typedef struct { uint16_t width, height; uint8_t maxLevel; int fmt; size_t size; void *data; uint32_t param; } C3D_Tex;
typedef struct { u16 width, height; u8 maxLevel; int format, type; bool onVram; } C3D_TexInitParams;
typedef struct { float r[4][4]; } C3D_Mtx;
typedef int GPU_TEXTURE_WRAP_PARAM;
enum { GPU_RGBA8, GPU_TEX_2D, GPU_TEXFACE_2D, GPU_LINEAR, GPU_REPEAT };
C3D_Tex *tgfx_c3d_white_tex(void); const void *gfx_citro3d_scene_copy_tex(void); const void *gfx_citro3d_mirror_tex(void);
bool C3D_TexInitWithParams(C3D_Tex *t, void *c, C3D_TexInitParams p);
'''}
C3D_PROG = r'''
#include "%E%/c3d/water_c3d.c"
void (*g_c3d_fx_draws)(uint32_t); static C3D_Tex s_white = { 8, 8 };
C3D_Tex *tgfx_c3d_white_tex(void) { return &s_white; }
int tgfx_c3d_tex_gpu(TGfxTex h, const void **t, float *u, float *v) { *t = &s_white; return 1; }
void c3d_tex_hold(TGfxTex h) {} void c3d_fx_bind0(const void *t) {} void c3d_fx_bind1(const void *t, GPU_TEXTURE_WRAP_PARAM w) {} void c3d_fx_upload(int p, const float fx[9][4]) {}
void c3d_native_draw_one(uint32_t f, uint32_t n) {} void c3d_native_draw_again(uint32_t f, uint32_t n) {}
bool C3D_TexInitWithParams(C3D_Tex *t, void *c, C3D_TexInitParams p) { return false; } void C3D_TexDelete(C3D_Tex *t) {} void C3D_TexFlush(C3D_Tex *t) {}
void C3D_TexGenerateMipmap(C3D_Tex *t, int f) {} void C3D_TexSetFilterMipmap(C3D_Tex *t, int f) {}
const void *gfx_citro3d_scene_copy_tex(void) { return &s_white; } const void *gfx_citro3d_mirror_tex(void) { return &s_white; }
void c3d_fx_screen_rows(float s[4], float t[4], float *l, float *c) { *l = 240; *c = 400; }
void c3d_fx_mirror_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w) { e->program = C3D_FX_MIRROR; }
void c3d_fx_mirror_parallax(C3dFxWrefl *e, const C3D_Mtx *tf) {}
int c3d_fx_cube_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3]) { return 0; }
/* the phases of the ripple's two waves and of the wobble's */
void c3d_waves(const TurokFxWaterOverlay *w, float phase[4]) {
  TGfxMaterial m; memset(&m, 0, sizeof m); g_turok_fx_water_over = w; c3d_fx_water_reset();
  c3d_fx_wrefl_stage(&m); m.key.flags = TGFX_MF_WR_WARP; c3d_fx_wrefl_stage(&m);
  memcpy(phase, &s_water.over[0].fx[5][0], 8); memcpy(phase + 2, &s_water.over[1].fx[5][2], 8); }
'''

prog = r'''
#define PLATFORM_3DS 1
void tgfx_target_size(int *w, int *h) { *w = 400; *h = 240; }   /* the 3DS panel: the render width the water warp threshold reads (issue #8) */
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
#define TUROK_DEV 0
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "../src/effects/fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_heat,
    g_cfg_fx_sunlight, g_cfg_fx_water_warp, g_cfg_fx_grass;
void turok_fx_heat_stage(void) {}
int g_cfg_fx_rays; void turok_fx_rays_mask(void) {} void turok_fx_rays_draw(void) {}   /* tools/test_fx_rays.py */
int g_cfg_fx_lights; void turok_fx_light_update(void) {} void turok_fx_light_end_frame(void) {}   /* tools/test_fx_light.py */
void turok_fx_grass_use(int i) { (void) i; } void turok_fx_piece_use(int i) { (void) i; } void turok_fx_heat_use(int i) { (void) i; }
void turok_fx_shadow_end_frame(void) {} void turok_fx_piece_end_frame(void) {}   /* tools/test_fx_shadow.py */
void turok_fx_heat_end_frame(void) {}
void turok_fx_grass_end_frame(void) {}   /* the ground detail (fx_ground.c): tools/test_fx_grass.py */
void turok_fx_light_level(void) {} void turok_fx_grass_level(int l) { (void) l; }
void turok_sunlight_level(int l, const uint8_t a[3], const uint8_t d[3], const signed char v[3]) { (void) l; (void) a; (void) d; (void) v; }
void turok_fx_round_end_frame(void) {}   /* shadow_round.c */
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float s_eye[3] = { 100, 60, 100 };
static uint32_t s_fields = 75; static float s_sub = 0.25f; void c3d_waves(const TurokFxWaterOverlay *w, float phase[4]);
void turok_fx_game_view(TurokFxFrame *f) { f->eye[0] = s_eye[0]; f->eye[1] = s_eye[1]; f->eye[2] = s_eye[2]; f->fwd[2] = 1;
  f->right[0] = 1; f->up[1] = 1; f->heat_fields = s_fields; f->heat_sub = s_sub; f->sun_dir[1] = 1; }

TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; }
TGfxTex turok_fx_heat_noise_tex(void) { return 9; }
int turokFindDataFile(const char *n, char *o, size_t k) { (void)n;(void)o;(void)k; return 0; }
uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp, int fx) { (void)v;(void)nv;(void)mat;(void)prim;(void)st;(void)mp; return 0; }
/* the game's water: one pool, elevation 0, the regions covering x, z in [-2000, 3000] */
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig) {
  static const float t[2][9] = { { -2000,0,-2000, 3000,0,-2000, 3000,0,3000 }, { -2000,0,-2000, 3000,0,3000, -2000,0,3000 } };
  int i; (void) max; if (sig) *sig = 42; if (!tri) return 0;
  for (i = 0; i < 2; i++) { memcpy(tri + 9 * i, t[i], sizeof t[i]); elev[i] = 0; pool[i] = 0; }
  return 2; }
/* the stage (07's in the real TU) */
static TGfxNativeDraw s_native_draws[64]; static uint32_t s_native_count;
static int s_copies;
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { (void) x0; (void) x1; s_copies++; return ++s_native_count; }
int tgfx_mirror_available(void) { return 1; }
static float s_wide[2] = { 400.0f / 512, 240.0f / 256 }; void tgfx_mirror_scale(const float water[2], float ripple, float k[2]) { k[0] = s_wide[0]; k[1] = s_wide[1]; }
static int s_nat_mp_valid; static int s_ops[8]; static int s_strength;
uint32_t turok_native_stage_op(uint8_t kind) { s_ops[kind]++; return ++s_native_count; }
static int s_wrefl_draws, s_bad_draw, s_warp_draws, s_mir_draws, s_bad_depth; static float s_last_ty; static TGfxMesh s_drawn_mesh[TURFX_WREFL_MAX];
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) {
  s_drawn_mesh[fx] = m; s_last_ty = mp[13]; s_strength = mat->prim[3];
  if (st->zm == TGFX_ZMODE_DEC || !st->dt || !st->dc || st->du) s_bad_depth++;
  if (!(mat->key.flags & TGFX_MF_WREFL) || mat->key.render != TGFX_RM_FX_BLEND) s_bad_draw++;
  if (mat->key.flags & TGFX_MF_WR_WARP) s_warp_draws++;
  if (mat->key.flags & TGFX_MF_WR_MIRROR) s_mir_draws++;
  s_wrefl_draws++; return ++s_native_count; }
/* the mesh API: mesh 1 = a 435-unit square (two triangles), flat */
static TGfxVtxN64 src_v[4] = { {0,0,0,1,0,0,{{0}}}, {435,0,0,1,0,0,{{0}}}, {435,0,435,1,0,0,{{0}}}, {0,0,435,1,0,0,{{0}}} };
static uint16_t src_i[6] = { 0, 1, 2, 0, 2, 3 };
static float b_mn[3] = { 0, 0, 0 }, b_mx[3] = { 435, 0, 435 };
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) { if (m != 1) return 0; *mn = b_mn; *mx = b_mx; return 4; }
#include "../../tools/fx_mesh_stub.h"
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) {
  if (m != 1) return mesh_kept(m, v, nv, i, ni); *v = src_v; *nv = 4; *i = src_i; *ni = 6; return 1; }
uint64_t tgfx_mesh_hash(TGfxMesh m) { return m == 1 ? 0x1234 : mesh_kept_hash(m); }
static int s_waves; int tgfx_mesh_is_dynamic(TGfxMesh m) { return m == 1 && s_waves; }
static int s_creates, s_nomem, s_mesh_live, s_tess_bad, s_tess_tris, s_tess_verts; static double s_tess_area;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  int k; s_creates++; if (s_nomem) return 0; s_mesh_live++; s_tess_tris = ni / 3; s_tess_verts = nv; s_tess_area = 0;
  for (k = 0; k < nv; k++) if (v[k].flag != 1 || v[k].y != v[0].y || (v[k].y != 0 && !s_waves)) s_tess_bad++;
  for (k = 0; k + 2 < ni; k += 3) {
    const TGfxVtxN64 *a = &v[idx[k]], *b = &v[idx[k + 1]], *c = &v[idx[k + 2]];
    if (idx[k] >= nv || idx[k + 1] >= nv || idx[k + 2] >= nv) { s_tess_bad++; continue; }
    s_tess_area += 0.5 * fabs((double) (b->x - a->x) * (c->z - a->z) - (double) (c->x - a->x) * (b->z - a->z)); }
  return mesh_keep(v, nv, idx, ni, hsh); }
void tgfx_mesh_release(TGfxMesh m) { (void) m; s_mesh_live--; }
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
#include "%E%/fx.c"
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
    d->fx = -1; turok_fx_water_stage(d, s_native_count + 1, mv);
    s_native_count++;
  }
}
/* what the frame's overlay k draws: triangles, and their box and area in the world */
static int drawn(int k, double box[4], double *area) {
  const TurokFxWaterOverlay *e = &s_water.over[k]; const TGfxVtxN64 *v; const uint16_t *ix; int nv, ni, r, t, j, n = 0;
  box[0] = box[1] = 1e9; box[2] = box[3] = -1e9; *area = 0;
  if (!tgfx_mesh_geometry(s_drawn_mesh[k], &v, &nv, &ix, &ni)) return -1;
  for (r = 0; r < e->nrun; r++) for (t = e->run[r].first; t < e->run[r].first + e->run[r].n; t++, n++) {
    const TGfxVtxN64 *p[3]; if (t * 3 + 2 >= ni) return -1;
    for (j = 0; j < 3; j++) { double x, z; p[j] = &v[ix[t * 3 + j]]; x = p[j]->x + e->w->model[0][3]; z = p[j]->z + e->w->model[2][3];
      if (x < box[0]) box[0] = x; if (z < box[1]) box[1] = z; if (x > box[2]) box[2] = x; if (z > box[3]) box[3] = z; }
    *area += 0.5 * fabs((double) (p[1]->x - p[0]->x) * (p[2]->z - p[0]->z) - (double) (p[2]->x - p[0]->x) * (p[1]->z - p[0]->z)); }
  return n; }
static void reset(void) { s_wrefl_draws = s_bad_draw = s_warp_draws = s_mir_draws = s_bad_depth = 0; s_copies = 0; s_tess_tris = 0; }
#define FINE_TRIS(len) (2 * 2 * tess_n(len) * tess_n(len))
static int tess_n(float len) { int n = (int) ceilf(len / FXW_TESS_LEN_WARP); return n > 8 ? 8 : n; }
/* a camera at s_eye like the game's: rotation (pitch, yaw), 60-degree lens, near 4, far 4000 (row vectors) */
static float s_cam[16], s_ur[3];   /* s_ur: the view's up-right corner, 1.25 times the screen's */
static void camera(float pitch, float yaw) {
  const double cp = cos(pitch), sp = sin(pitch), cy = cos(yaw), sy = sin(yaw), n = 4, f = 4000, sx = 1.04, sY = 1.73;
  const double R[3] = { cy, 0, -sy }, U[3] = { sy * sp * -1, cp, cy * sp * -1 }, F[3] = { sy * cp, sp, cy * cp };
  const double A = (f + n) / (f - n), B = -2 * f * n / (f - n); int i;
  for (i = 0; i < 3; i++) { s_cam[4*i] = sx * R[i]; s_cam[4*i+1] = sY * U[i]; s_cam[4*i+2] = A * F[i]; s_cam[4*i+3] = F[i]; }
  {   const double d[3] = { s_eye[0]*R[0]+s_eye[1]*R[1]+s_eye[2]*R[2], s_eye[0]*U[0]+s_eye[1]*U[1]+s_eye[2]*U[2], s_eye[0]*F[0]+s_eye[1]*F[1]+s_eye[2]*F[2] };
      s_cam[12] = -sx * d[0]; s_cam[13] = -sY * d[1]; s_cam[14] = B - A * d[2]; s_cam[15] = -d[2]; }
  for (i = 0; i < 3; i++) s_ur[i] = s_eye[i] + 1000 * (F[i] + 1.25 / sx * R[i] + 1.25 / sY * U[i]);
  memcpy(s_nmtx_proj, s_cam, sizeof s_cam); }
static void xf(const float *m, const float *p, double *o) { int k; for (k = 0; k < 4; k++) o[k] = (double) p[0]*m[k] + (double) p[1]*m[4+k] + (double) p[2]*m[8+k] + m[12+k]; }
static void mirror_checks(void) {
  int i, k, bad_twin = 0; double worst = 0;
  srand(3);
  for (i = 0; i < 2000; i++) {
    const float p[3] = { rand() % 6000 - 3000, rand() % 1200 - 200, rand() % 6000 - 3000 }, q[3] = { p[0], -p[1], p[2] };
    double a[4], b[4], d = 0;
    xf(s_nmtx_proj, p, a); xf(s_cam, q, b);
    for (k = 0; k < 4; k++) if (fabs(a[k] - b[k] * (k < 2 ? s_wide[k] : 1)) > 0.01) bad_twin++;
    for (k = 0; k < 4; k++) d += a[k] * s_mirror.clip[k];
    d = fabs(d - (p[1] + MIRROR_SINK)); if (d > worst) worst = d; }
  ok(!bad_twin, "a point lands where the real camera puts its twin across the water, on the image's scale");
  printf("   the clip plane against the point's height over the cut: worst %.3f units\n", worst);
  ok(worst < 1.0, "the clip plane measures the height over the cut in game units"); }
int main(void) {
  const float x2[2] = { 0, 440 }, z2[2] = { 0, 0 }, xfar[2] = { 0, 1100 }, zfar[2] = { 0, 0 }, hfloor[1] = { 300 };
  const float x1[1] = { 0 }, z1[1] = { 0 };
  float mh = -1, mr[4];
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj); s_nmtx_proj[0] = s_nmtx_proj[5] = s_nmtx_proj[10] = s_nmtx_proj[15] = 1;
  turok_fx_water_level(7);
  /* ---- off == absent ---- */
  g_cfg_fx_water = 0; g_cfg_fx_water_warp = 0;
  frame(0, x1, z1, NULL); turok_fx_stage_overlays(); turok_fx_end_frame();
  ok(s_wrefl_draws == 0 && s_copies == 0, "fx_water 0, no warp: no reflection draw, no copy");
  g_cfg_fx_water = 1; frame(2, x2, z2, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 0 && s_copies == 0 && (s_native_draws[0].mat.key.flags & TGFX_MF_WATER), "fx_water 1: the sky in the water draw, no overlay");
  turok_fx_end_frame();
  /* ---- fx_water 2 ---- */
  g_cfg_fx_water = TURFX_WATER_MIRROR; reset();
  frame(2, x2, z2, NULL);
  ok(!(s_native_draws[0].mat.key.flags & TGFX_MF_WATER), "fx_water 2: the water draw itself stays plain");
  ok(s_water.npool == 1, "the level's water regions: one pool");
  camera(-0.5f, 1.0f);
  ok(turok_fx_mirror_begin(s_ur, &mh, mr) == 1 && mh == 0.0f && g_fx_gate.mirror == 1, "water in view under the eye: a mirror image at its height");
  mirror_checks();
  ok(fabsf(mr[0] + 1.024f) < 1e-3f && fabsf(mr[2] - 1.024f) < 1e-3f, "the walk goes sideways to the image's edge: 1.28 screens, the game's corner here at 1.25");
  ok(mr[3] < 0.8f, "the walk is limited to the part of the view the water covers (under the horizon)");
  turok_fx_mirror_end();
  ok(s_ops[TGFX_STAGE_MIRROR_ON] == 1 && s_ops[TGFX_STAGE_MIRROR_OFF] == 1 && !g_fx_gate.mirror && !memcmp(s_nmtx_proj, s_cam, sizeof s_cam),
     "the image's draws are bracketed and the projection is put back");
  turok_fx_stage_overlays();
  ok(s_wrefl_draws == 1 && s_bad_draw == 0, "two sections in one grid cell: ONE WREFL / FX_BLEND draw");
  ok(s_mir_draws == 1 && s_copies == 0, "it samples the mirror image, and without the warp no scene copy");
  ok(s_bad_depth == 0 && s_water.over[0].w->model[1][3] == 0.0f, "an ordinary depth test, no decal bias, no depth write");
  ok(s_tess_bad == 0 && fabs(s_tess_area - 2 * 435.0 * 435.0) < 2.0, "the merged mesh covers both sections exactly (area, indices, flat)");
  ok(s_tess_tris == FINE_TRIS(615.2f), "the fine near grid: n from the longest edge over its step, at most 8");
  turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2, "a section in a second grid cell: its own group, built and drawn (one build a frame)");
  turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 2, "sections in two grid cells: two draws, every frame");
  turok_fx_end_frame(); reset();
  {   const float xs[2] = { 2100, 2100 }, zs[2] = { 2100, 2100 };   /* two layers, one footprint, a new cell */
      frame(2, xs, zs, NULL); turok_fx_stage_overlays();
      ok(s_tess_tris == 2 * 4 * 4, "two water layers on one footprint, far: one reflection (no double blend), the coarse 160-unit grid");
      turok_fx_end_frame(); reset(); }
  /* ---- the floor filter: a translucent flat section 300 units over the water is not water ---- */
  frame(1, x1, z1, hfloor); turok_fx_stage_overlays();
  ok(s_wrefl_draws == 0 && s_water.n == 0, "a flat translucent section off the pool's elevation is rejected (corridor floors)");
  turok_fx_end_frame(); reset();
  /* ---- the eye under the water, and no water in view: no image ---- */
  s_eye[1] = -50; frame(2, x2, z2, NULL); camera(-0.5f, 1.0f);
  ok(!turok_fx_mirror_begin(s_ur, &mh, mr) && s_ops[TGFX_STAGE_MIRROR_ON] == 1, "the eye under the water: no mirror image");
  turok_fx_stage_overlays(); ok(s_mir_draws == 0 && s_strength == 0, "and the overlay shows nothing (not a sky that comes and goes)");
  s_eye[1] = 60; turok_fx_end_frame(); reset();
  frame(0, x1, z1, NULL); ok(!turok_fx_mirror_begin(s_ur, &mh, mr), "no water drawn this frame: no mirror image");
  turok_fx_stage_overlays(); turok_fx_end_frame(); reset();
  /* ---- the warp's near field ---- */
  g_cfg_fx_water_warp = 1;   /* radius 480 (A 0.6 at 400 px): the cell at 1100 (1000 from the eye) is out */
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays(); turok_fx_end_frame(); reset();
  frame(2, xfar, zfar, NULL); turok_fx_stage_overlays();
  ok(s_water.group[0].near_ + s_water.group[1].near_ == 1 && s_warp_draws == 1 && s_copies == 1, "radius 480: the cell 1000 units away draws no wobble");
  ok(s_wrefl_draws == 3 && s_water.over[0].wobble > 0.0f && !s_water.over[1].wobble && !s_water.over[2].wobble, "the wobble is drawn first, the two reflections over it");
  turok_fx_end_frame(); reset();
  {   /* the fade is continuous: amplitude(d) = clamp(R*k - d*k, 0, 1) as the shader computes it */
      const float R = 480.0f, k = 1.0f / (FXW_WARP_FADE * R); float d, prev = 1.0f, step = 0.0f;
      for (d = 0.0f; d < 2.0f * R; d += 1.0f) { float a = R * k - d * k; a = a < 0 ? 0 : (a > 1 ? 1 : a);
        if (fabsf(a - prev) > step) step = fabsf(a - prev); prev = a; }
      ok(step < 0.006f && prev == 0.0f, "the warp's fade: at most 1/192 per world unit (no ring), zero by the radius"); }
  {   /* the shift stays inside what the scene copy holds past the picture's edge: a point of the water in view, `up` under
       * the eye, has w >= up * cos(48 degrees), the corner of a 60-degree view */
      float up, worst = 0.0f;
      for (up = 0.5f; up < 100.0f; up += 0.5f) { const float a = FXW_WARP_AMP * (up < FXW_WARP_LOW ? up / FXW_WARP_LOW : 1.0f) * 400.0f / (up * 0.665f); if (a > worst) worst = a; }
      printf("   the largest shift: %.1f pixels\n", worst); ok(worst <= %EDGE%.0f, "the shift never passes COPY_EDGE pixels"); }
  ok(TURFX_WARP_MAX == 1, "the 3DS has no glints: the config and the menu stop at 1");
  /* ---- the waves' clocks, as the PICA's rows carry them ---- */
  {   static const float hz[4] = { 1.2f, -1.2f * 1.37f, 1.2f, -1.2f * 1.7f }; float ph[4], last[4]; double t, t0 = 0, worst = 0; int i, k;
      for (i = 0; i < 2000; i++) {
        s_fields += 1 + i % 3; s_sub = 0.25f * (i % 4); t = (s_fields + (double) s_sub) / 60;
        frame(1, x1, z1, NULL); turok_fx_stage_overlays(); c3d_waves(&s_water.over[0], ph); turok_fx_end_frame();
        for (k = 0; k < 4; k++) { double d = ph[k] - last[k] - hz[k] * (t - t0); d = fabs(d - floor(d + 0.5)); if (i && d > worst) worst = d; last[k] = ph[k]; }
        t0 = t; }
      printf("   the waves against their speeds: worst step off by %.5f periods\n", worst);
      ok(worst < 0.001, "PICA: no wave of the ripple or the wobble jumps"); reset(); }
  /* ---- a walk past the water of one group: what was in view before costs nothing ---- */
  {   const float hs[2] = { 0, 0 }; float xs[24], zs[2] = { 0, 0 }, two[2]; double box[4], area; int k, lap, n = 0, first = 0, bad = 0, cut, at;
      const TGfxVtxN64 *v; const uint16_t *ix; int nv, ni, last = 0;
      g_cfg_fx_water = TURFX_WATER_MIRROR; g_cfg_fx_water_warp = 0; fxw_groups_release(); reset();
      for (k = 0; k < 24; k++) xs[k] = 8.0f * k;
      for (lap = 0, cut = 0; lap < 2; lap++) for (k = 0; k < 24; k++) {
        at = s_creates; two[0] = xs[k]; frame(1, two, zs, hs); turok_fx_stage_overlays();
        n = s_water.nover == 1 ? drawn(0, box, &area) : -1; if (!first) first = n;
        if (n != first || fabs(area - 435.0 * 435.0) > 1 || fabs(box[0] - xs[k]) > 1 || fabs(box[2] - xs[k] - 435) > 1) bad++;
        tgfx_mesh_geometry(s_drawn_mesh[0], &v, &nv, &ix, &ni);
        if (s_creates - at != !lap || (!lap && nv - last != first / 64 * 45)) cut++;   /* n = 8: 45 corners to 64 triangles */
        last = nv; turok_fx_end_frame(); }
      ok(!bad && first == FINE_TRIS(615.2f) / 2, "24 sections seen one after the other, twice: every frame draws its own section, whole, and nothing else");
      ok(!cut, "a new section adds its own vertices and no others; on the second round nothing is built");
      two[0] = xs[3]; two[1] = xs[4]; frame(2, two, zs, hs); turok_fx_stage_overlays();
      ok(s_water.over[0].nrun == 1 && drawn(0, box, &area) == 2 * first, "two sections that lie together in the mesh: one run"); turok_fx_end_frame();
      two[1] = xs[9]; frame(2, two, zs, hs); turok_fx_stage_overlays();
      ok(s_water.over[0].nrun == 2 && drawn(0, box, &area) == 2 * first, "two that do not: two runs, one draw"); turok_fx_end_frame();
      two[0] = -350; two[1] = 0; frame(1, two + 1, zs, hs);
      ok(s_water.group[0].box[0] == 0 && s_water.group[0].box[2] == 435, "the group's box is that of its water in view"); turok_fx_end_frame();
      /* no memory */
      fxw_groups_release(); reset(); s_nomem = 1; at = s_creates;
      for (k = 0; k < 1000; k++) { frame(1, xs, zs, hs); turok_fx_stage_overlays(); if (s_water.nover) bad++; turok_fx_end_frame(); }
      ok(s_creates - at == 6 && !bad, "no memory for the mesh: six tries in 1000 frames, no draw");
      s_nomem = 0; for (k = 0; k < 1100; k++) { frame(1, xs, zs, hs); turok_fx_stage_overlays(); n = s_water.nover; turok_fx_end_frame(); if (n) break; }
      ok(n == 1, "the memory is back: the water is drawn again");
      two[0] = xs[1]; s_nomem = 1; for (k = 0; k < 3; k++) { frame(1, two, zs, hs); turok_fx_stage_overlays(); turok_fx_end_frame(); }
      s_nomem = 0; two[1] = xs[0]; for (k = 0; k < 40; k++) { frame(2, two, zs, hs); turok_fx_stage_overlays(); n = s_water.nover ? drawn(0, box, &area) : 0; turok_fx_end_frame(); }
      ok(n == 2 * first, "a mesh lost while it grew is cut again whole");
      /* waves: the source's vertices move from frame to frame */
      fxw_groups_release(); reset(); s_waves = 1; s_tess_bad = 0; at = s_creates;
      for (k = 0; k < 24; k++) { int j; for (j = 0; j < 4; j++) src_v[j].y = (short) ((k * 5 + j * 3) % 9); b_mn[1] = 0; b_mx[1] = 9 - k % 2;
        frame(1, xs + k, zs, hs); turok_fx_stage_overlays(); turok_fx_end_frame(); }
      ok(!s_tess_bad && s_creates - at == 24, "water with waves: sections first seen at different moments are cut at one height");
      for (k = 0; k < 4; k++) src_v[k].y = 0; b_mn[1] = b_mx[1] = 0; s_waves = 0; fxw_groups_release(); reset(); }
  /* ---- the mirrored plane (hand-made groups: 67 and 72 side by side, 300 farther off) ---- */
  {   static FxwGroup keep[3]; const int kn = s_water.ngroup; int i, bad = 0, moved = 0; float last, k0, worst = 0;
      memcpy(keep, s_water.group, sizeof keep);
      g_cfg_fx_water = TURFX_WATER_MIRROR; s_water.ngroup = 3; s_mirror.set = 0; s_mirror.k = 1.0f;
      for (i = 0; i < 3; i++) { static const float hs[3] = { 67, 72, 300 }; FxwGroup *G = &s_water.group[i];
        memset(G, 0, sizeof *G); G->org[1] = hs[i]; G->box[0] = 300.0f * i + (i == 2 ? 2000 : 0); G->box[2] = G->box[0] + 300; G->box[1] = 0; G->box[3] = 300; }
#define SEE(a, b, c) (s_water.group[0].seen = (a) ? s_water.frame + 1 : 0, s_water.group[1].seen = (b) ? s_water.frame + 1 : 0, s_water.group[2].seen = (c) ? s_water.frame + 1 : 0)
      g_turok_fx.eye[1] = 400; g_turok_fx.eye[2] = 150; s_mirror.shown = 3;
      for (i = 0; i <= 600; i++) {     /* walk along the sheet, its two pools going out of view in turn */
        g_turok_fx.eye[0] = (float) i; g_turok_fx.heat_fields += 2; SEE(i % 7 < 5, i % 5 < 3, 0);
        mirror_plane_pick(); if (s_mirror.h != 67 || water_mirror_share(67, 1) != 1 || water_mirror_share(72, 1) != 1) bad++; }
      ok(!bad, "two pools 5 units apart are one sheet: one plane, whole, whichever is nearer or in view");
      last = 1; bad = 0;
      for (i = 0; i < 60; i++) {       /* at the far water: the plane moves */
        const float h0 = s_mirror.h; g_turok_fx.eye[0] = 2700; g_turok_fx.heat_fields += 2; SEE(1, 1, 1);
        mirror_plane_pick(); k0 = water_mirror_share(300, 1); if (fabsf(k0 - last) > worst) worst = fabsf(k0 - last); last = k0;
        if (s_mirror.h != h0) { moved++; if (k0 != 0.0f) bad++; } }
      ok(moved == 1 && !bad && s_mirror.h == 300 && last == 1.0f, "clearly nearer water takes the mirror once, while no reflection shows, and is whole after");
      ok(worst < 0.17f, "no frame changes a reflection by more than a sixth");
      bad = 0; g_turok_fx.eye[0] = 1600; for (i = 0; i < 20; i++) { g_turok_fx.eye[0] += (i & 1) ? 40 : -40; g_turok_fx.heat_fields += 2; SEE(1, 1, 1); mirror_plane_pick(); if (s_mirror.h != 300 || s_mirror.k != 1.0f) bad++; }
      ok(!bad, "halfway between two waters nothing swaps back and forth");
      worst = 0; last = -1; bad = 0;
      for (i = -40; i <= 160; i++) { g_turok_fx.eye[1] = 300 + i * 0.25f; k0 = water_mirror_share(300, 1); if (last >= 0 && fabsf(k0 - last) > worst) worst = fabsf(k0 - last); last = k0; if (i <= 0 && k0 != 0) bad++; }
      ok(worst < 0.03f && last == 1.0f && !bad, "the eye coming up through the surface: the reflection grows from nothing, 2 % a quarter unit");
      memcpy(s_water.group, keep, sizeof keep); s_water.ngroup = kn; s_mirror.set = 0; s_mirror.k = 1.0f; }
  /* ---- the toggles off: everything released ---- */
  g_cfg_fx_water = 0; g_cfg_fx_water_warp = 0; turok_fx_end_frame(); turok_fx_end_frame(); turok_fx_end_frame();
  ok(s_water.ngroup == 0 && s_mesh_live == 0, "both toggles off: the group meshes are released");
  printf("test_fx_wrefl(c): %s\n", fail ? "FAIL" : "PASS");
  return fail;
}
'''
d = tempfile.mkdtemp(prefix="fxwrefl.")
src = os.path.join(d, "t.c")
edge = re.search(r"#define COPY_EDGE (\d+)", c3d).group(1)
open(src, "w").write(prog.replace("%EDGE%", edge).replace("%E%", str(fxdir)))
open(os.path.join(d, "3ds.h"), "w").close()   # its types are the fixture's
for h, text in C3D_STUBS.items(): Path(d, h).write_text(text)
Path(d, "c.c").write_text(C3D_PROG.replace("%E%", str(fxdir)))
r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", d, "-I", str(repo / "port/include"), src, d + "/c.c", "-o", os.path.join(d, "t"), "-lm"],
                   capture_output=True, text=True)
if r.returncode != 0:
    print(r.stderr[-3000:]); print("test_fx_wrefl: FAIL (build)"); sys.exit(1)
r = subprocess.run([os.path.join(d, "t")], capture_output=True, text=True)
print(r.stdout, end="")
if r.returncode != 0: fail = 1
print("test_fx_wrefl: %s" % ("FAIL" if fail else "PASS"))
sys.exit(1 if fail else 0)
