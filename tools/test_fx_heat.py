#!/usr/bin/env python3
"""The heat warp and the shared scene-copy seam (turok_fx.h seam 6): the REAL port/src/effects/
heat_volume.c + fx_heat.c (with fx_sources, fx_glow, fx) compiled on the host with stubbed neighbours (the stage, the mesh API, the game's lava read),
plus source scans of the stage/replay path and both backends.

Classes guarded:
  * one seam         - tgfx_native_stage_scene_copy stages one copy a frame, whoever asks; the replay executes
                       TGFX_STAGE_SCENE_COPY in one place; each backend defines tgfx_scene_copy_apply once; the
                       PICA replay takes the copy per eye (left/mono at the cmd, the right eye between the two
                       parts of the resubmitted list).
  * off == absent    - every heat call site is gated by fx_heat; with fx_heat 0 the overlay point stages nothing.
  * only with heat   - no heat source and no lava in view: no copy, no draw. A source: exactly one copy, staged
                       BEFORE the heat draws, once per frame.
  * census           - the heat table names the census rows (946/947 lava; the torch, fire and energy-shot particle
                       types) and nothing else: the walkers' dust (0x400b on 913, the first table's "torch") and
                       the muzzle flash are not heat; a lava row also tags the pool evidence; a shot carries its
                       velocity; the tags never reach a backend (stripped at stage). The shot types are the game's
                       own PARTICLE_TYPE_* numbers (parttype.h).
  * the patch shapes - a torch's plume covers the flame and rises well above it, wider than the flame, opaque with
                       a tapered displacement, clamped on screen, gone when tiny; a shot's trail runs back along
                       its flight; shots never merge with flames; at most FXH_SHOT_MAX trails; lava's own
                       displacement is unchanged (its weight scale x the batch's).
  * the cull range   - a plume is built only while it moves at least FXH_CULL_PX target pixels; its weight is 0
                       exactly at the cull (no pop); the range scales with the render target (400x240, 640x480,
                       1280x1024, 3840x2160); past it there is no patch and no copy. Lava patches: the same
                       rule on their own ramp, unchanged at close range.
  * the volume       - a damage floor (no lava material) builds nothing until a lava emitter is seen over it; a
                       molten pool builds curtains at medium and the combined mesh at high; chunks are drawn only
                       while lava emitters are staged over the pool (no per-section work); a tier change releases the other mesh set; a level
                       change (new collision signature) releases everything (two frames late)."""
import subprocess, sys, tempfile, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fxdir = repo / "port/src/effects"
fx = fxdir / "fx.c"
heat = fxdir / "fx_heat.c"
stage = (repo / "port/src/common/07_stage_replay.inc").read_text()
c3d = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()

fail = 0
def ok(c, what):
    global fail
    print("%-78s %s" % (what, "ok" if c else "FAIL"))
    if not c: fail = 1

# --- source scans: the one seam ---
def grep(pat, globs):
    out = []
    for g in globs:
        for p in repo.glob(g):
            for i, l in enumerate(p.read_text(errors="ignore").splitlines()):
                if re.search(pat, l): out.append((p.relative_to(repo).as_posix(), l.strip()))
    return out
src_globs = ["port/src/**/*.c", "port/src/**/*.inc", "port/fast3d/*.cpp", "port/fast3d/*.c", "src/PR/tengine/*.c"]
callers = [x for x in grep(r"tgfx_native_stage_scene_copy\(", src_globs) if not x[1].startswith("uint32_t tgfx_native_stage_scene_copy")]
# the heat warp, the water reflection and the light shafts ask for it; the first one stages it, the others widen it
seam = (repo / "port/src/common/07_stage_replay.inc").read_text()
ok(sorted(c[0] for c in callers) == ["port/src/effects/fx_heat.c", "port/src/effects/fx_rays.c", "port/src/effects/fx_water.c"]
   and "return s_scene_copy_op = turok_native_stage_op(TGFX_STAGE_SCENE_COPY);" in seam and seam.count("turok_native_stage_op(TGFX_STAGE_SCENE_COPY)") == 1,
   "the scene-copy seam: three effects ask, one copy is staged: %s" % [c[0] for c in callers])
execs = [x for x in grep(r"tgfx_scene_copy_apply\(", src_globs) if not x[1].startswith("void tgfx_scene_copy_apply")]
ok(len(execs) == 1 and execs[0][0] == "port/src/common/07_stage_replay.inc", "ONE executor call (the replay of the op)")
defs = grep(r"^void tgfx_scene_copy_apply\(", ["port/src/gl/*.inc", "port/src/c3d/*.inc", "port/src/effects/**/*.inc", "port/src/effects/**/*.c"])
ok(sorted(d[0] for d in defs) == ["port/src/c3d/02_shader_init.inc", "port/src/effects/gl/fx_gl.c"],
   "each backend realises the copy once (GL, PICA)")
ok(stage.count("case TGFX_STAGE_SCENE_COPY: tgfx_scene_copy_apply(") == 1, "the replay dispatches the op by kind")
ok("if (s_native_draws[idx - 1].mat.key.flags & TURFX_DRAW_FLAGS) {" in stage and "if (f & TGFX_MF_HEAT) turok_fx_heat_use(d->fx);" in fx.read_text(), "the heat side table is reached only for a flagged record")
ok(re.search(r"mat\.key\.flags &= ~\(uint32_t\) \(TGFX_MF_HEATSRC \| TGFX_MF_HEATLAVA \| TGFX_MF_HEATSHOT \| TGFX_MF_NOGLOW \| TGFX_MF_GLOWFORCE\)", stage) is not None,
   "the particle tags are stripped before the record is stored (no backend sees them)")
ok("turok_fx_heat" not in stage and "heat" not in (fxdir / "fx.h").read_text().split("turok_fx_world_draw(TGfxNativeDraw *d")[1].split("\n}\n")[0], "the mesh stage paths carry no heat work (the volume's cull reads the source list)")
ok("if ((g_cfg_fx_glow || g_cfg_fx_heat) && !g_fx_gate.mirror) turok_fx_gather(" in stage, "the source gather runs only for glow or heat, and not for the mirror's copy of a draw")
fxs = fx.read_text()
ok("if (g_cfg_fx_heat) turok_fx_heat_stage();" in fxs, "the overlay point enters the heat warp only under fx_heat")
part = (repo / "src/PR/tengine/particle.c").read_text()
ok("if (g_cfg_fx_heat && pThis->m_pEffect)" in part, "the particle tag is asked only under fx_heat")
pt = (repo / "src/PR/tengine/parttype.h").read_text()
hs0 = heat.read_text()
for name in ["PLASMA1", "PLASMA2", "EYEFIRE", "ENEMY_PLASMA1", "HULK_BLASTER", "ENEMY_PLASMA2", "LHGUN_PULSE"]:
    a = re.search(r"#define\s+PARTICLE_TYPE_%s\s+(\d+)" % name, pt)
    b = re.search(r"FXH_PT_%s = (\d+)" % name, hs0)
    ok(a is not None and b is not None and a.group(1) == b.group(1), "shot type %s = parttype.h's PARTICLE_TYPE_%s" % (name, name))
ok("turok_fx_heat_particle((uint32_t) pThis->m_pEffect->m_dwFlags, (int) pThis->m_pEffect->m_nTextureSet," in part
   and "(int) pThis->ah.ih.m_nObjType, &pThis->ah.m_vVelocity.x)" in part, "the particle hook passes the type and the velocity")
# --- the PICA transport: once per eye ---
ok("if (cmd->fxOp == FXOP_COPY) {" in c3d and "sceneCopyExec(cmd);" in c3d, "the PICA replay executes the copy cmd at its position")
m = re.search(r"if \(sCopyInList\) \{(.*?)\}\s*GX_ProcessCommandList\(sEyeList, eyeWords \* 4, 0\);", c3d, re.S)
ok(m is not None and m.group(1).index("GX_ProcessCommandList(sEyeSegA") < m.group(1).index("copyRows(right"),
   "right eye: list part one, then ITS OWN copy, then part two")
ok(c3d.count("copyRows(") == 3, "copyRows: defined once, called for the left/mono eye and for the right eye")
ok(re.search(r"c3d_ctx_gx_room\(\) < \(sReplayListRec \? 14 : 6\)", c3d) is not None, "GX queue room checked before a copy (skip, never block)")
# --- the copy, run on host memory: the picture's own tiles, and at each open edge its last 16 PHYSICAL rows/columns
#     again (32 rows in the 800px wide mode, issue #8), no letterbox bar ---
sim = r"""
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef unsigned int u32; typedef unsigned char u8;
typedef struct { struct { void *colorBuf; } frameBuf; } C3D_RenderTarget;
static struct { void *data; } sCopyTex; static int sAa;
#define TOP_H 400
static int sTopH = 400;   /* the runtime landscape height (gfx_citro3d.cpp); the driver runs 400 and 800 */
#define __noinline__
#define GX_BUFFER_DIM(w, h) (((h) << 16) | ((w) & 0xFFFF))
#define GX_TRANSFER_RAW_COPY(x) 0
static void GX_TextureCopy(u32 *in, u32 id, u32 *out, u32 od, u32 n, u32 f) { u8 *a = (u8 *) in, *b = (u8 *) out; const u32 w = (id & 0xFFFF) * 16; u32 k; (void) f;
  for (k = 0; k < n; k += w) { memcpy(b, a, w); a += w + (id >> 16) * 16; b += w + (od >> 16) * 16; } }
%s
int main(void) { static const int C[3][2] = { { 0, 240 }, { 48, 192 }, { 8, 232 } }; int k, bad = 0, md;
  for (md = 0; md < 2; md++) {          /* 0: the 400-row panel; 1: the 800-row wide panel (issue #8) */
    sTopH = md ? 800 : 400;
    const int rows = sTopH / 8, edgeTiles = COPY_EDGE * (sTopH / 400) / 8, texRows = md ? 128 : 64;
    for (sAa = 1; sAa < 3; sAa++) for (k = 0; k < 3; k++) {
      const int fw = 30 * sAa, tw = 32 * sAa; int r, c; C3D_RenderTarget t;
      int *fb = malloc((size_t)rows * fw * 256), *tx = calloc((size_t)texRows * tw, 256);
      for (r = 0; r < rows * fw * 64; r++) fb[r] = r / 64;   /* a tile = 256 bytes, holding its own number */
      t.frameBuf.colorBuf = fb; sCopyTex.data = tx; sCopyCols[0] = C[k][0]; sCopyCols[1] = C[k][1]; copyRows(&t, 0, rows);
      /* the picture's rows, then the ROW edge repeat: 16 rows normal, 32 wide — a 16-row repeat in wide
       * would leave the last two tile rows of the repeat region empty (the heat reaches 19.2 wide rows) */
      for (r = 0; r < rows + edgeTiles; r++) for (c = C[k][0] - (C[k][0] >= 16 ? 16 : 0); c < C[k][1] + 16; c += 8) { int a;
        const int row = r < rows ? r : r - edgeTiles, col = c < C[k][0] ? c + 16 : c >= C[k][1] ? c - 16 : c;
        for (a = 0; a < sAa; a++) if (tx[(r * tw + (c / 8) * sAa + a) * 64 + 63] != row * fw + (col / 8) * sAa + a) bad++; }
      free(fb); free(tx); } }
  printf("%%d wrong tiles\n", bad); return bad != 0; }
"""
fn = c3d[c3d.index("#define COPY_EDGE 16"):]; fn = "static int sCopyCols[2];\n" + fn[:fn.index("\n}\n") + 3]
with tempfile.TemporaryDirectory() as td:
    open(td + "/s.c", "w").write(sim % fn)
    b = subprocess.run(["gcc", "-std=gnu11", "-w", td + "/s.c", "-o", td + "/s"], capture_output=True, text=True)
    r = subprocess.run([td + "/s"], capture_output=True, text=True) if b.returncode == 0 else b
    ok(r.returncode == 0, "the scene copy: the picture and its repeated edges (16 rows normal, 32 wide), with and without letterbox bars, 1x and 2x: " + (r.stdout.strip() or r.stderr[-300:]))
# --- the overlay keeps the framebuffer's alpha (2026-12-18: SRC_ALPHA on the alpha pipe rewrote ~95 % of it,
#     which every capture and compositor read as a grey smear with the sheet seams drawn in) ---
hs = heat.read_text()
ok(re.search(r"fx_overlay\(&m, &st, TGFX_CC_MODULATERGBA, TGFX_RM_FX_BLEND, TGFX_MF_HEAT, TGFX_ZMODE_INTER\);", hs) is not None and hs.count("TGFX_RM_") == 1,
   "the heat draws use TGFX_RM_FX_BLEND and no other render mode")
glm = (repo / "port/src/gl/05_material.inc").read_text()
ok(re.search(r"case TGFX_RM_FX_BLEND:.*?glBlendFuncSeparate\(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE\)",
             glm, re.S) is not None, "GL: FX_BLEND blends colour, keeps destination alpha (ZERO, ONE)")
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
app = (repo / "port/src/c3d/06_material_apply.inc").read_text()
ok(re.search(r"case TGFX_RM_FX_BLEND:\s*(/\*.*?\*/)?\s*p->blend = 1; p->depth_write = 0; p->blend_keep_a = 1;", plan) is not None
   and "p->blend_keep_a ? GPU_ZERO" in app and "p->blend_keep_a ? GPU_ONE" in app and "s_st.bka != (p->blend_keep_a | s_mirror_pass)" in app,
   "PICA: FX_BLEND keeps destination alpha (ZERO, ONE), part of the deduped blend state")

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "../src/effects/fx.h"
static float s_nmtx_proj[16];
static float s_nmtx_stack[4][16];
static int s_nmtx_depth;
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_heat, g_cfg_fx_sunlight, g_cfg_fx_water_warp;
int g_cfg_fx_grass;
void turok_fx_grass_end_frame(void) {}   /* the grass (fx_ground.c) has its own fixture, test_fx_grass.py */
/* the water's scene reflection (fx_water.c) has its own fixture, tools/test_fx_wrefl.py */
void turok_fx_water_overlays(void) {}
int g_cfg_fx_rays; void turok_fx_rays_mask(void) {} void turok_fx_rays_draw(void) {}   /* tools/test_fx_rays.py */
int g_cfg_fx_lights; void turok_fx_light_update(void) {} void turok_fx_light_end_frame(void) {}   /* tools/test_fx_light.py */
void turok_fx_grass_use(int i) { (void) i; } void turok_fx_piece_use(int i) { (void) i; } void turok_fx_water_use(int i) { (void) i; } void turok_fx_overlay_use(int i) { (void) i; }
void turok_fx_shadow_end_frame(void) {} void turok_fx_piece_end_frame(void) {}   /* tools/test_fx_shadow.py */
void turok_fx_wbake_stage(void) {}
void turok_fx_water_level(int l) { (void) l; }
void turok_fx_round_end_frame(void) {} void turok_fx_water_end_frame(void) {}   /* shadow_round.c, fx_water.c */
void turok_fx_light_level(void) {} void turok_fx_grass_level(int l) { (void) l; }
void turok_sunlight_level(int l, const uint8_t a[3], const uint8_t d[3], const signed char v[3]) { (void) l; (void) a; (void) d; (void) v; }
static int turok_fx_wrefl_assign(int e, TGfxMesh m, const float *b, const float *mv) { (void)e;(void)m;(void)b;(void)mv; return 1; }
static TGfxDrawState s_frame_state;
static int s_tw = 400, s_th = 240;   /* the render target (tgfx_target_size) */
void tgfx_target_size(int *w, int *h) { if (w) *w = s_tw; if (h) *h = s_th; }
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float b_mn[3], b_mx[3];
static int s_mesh_flat;   /* tgfx_mesh_bounds: 1 = a flat 900 x 2 x 900 section, else unknown */
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) {
  (void) m; if (!s_mesh_flat) return 0;
  b_mn[0] = -450; b_mn[1] = -1; b_mn[2] = -450; b_mx[0] = 450; b_mx[1] = 1; b_mx[2] = 450; *mn = b_mn; *mx = b_mx; return 4; }
static int s_view_calls;
static uint32_t s_clk_f = 75; static float s_clk_s = 0.5f;   /* the heat clock (game time, 60 Hz fields) */
void turok_fx_game_view(TurokFxFrame *f) { s_view_calls++; f->eye[0] = 0; f->eye[1] = 100; f->eye[2] = 0;
  f->fwd[0] = 0; f->fwd[1] = 0; f->fwd[2] = 1; f->right[0] = 1; f->up[1] = 1; f->heat_fields = s_clk_f; f->heat_sub = s_clk_s; }

/* the stage, recorded in order: 'C' = a scene copy, 'D' = a dynamic heat draw, 'M' = a mesh heat draw */
static char s_log[256]; static int s_logn; static uint32_t s_idx;
static float s_copy_x[2];
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { s_log[s_logn++] = 'C'; s_copy_x[0] = x0; s_copy_x[1] = x1; return ++s_idx; }
static TGfxVtxDyn s_dv[1024]; static int s_dvn;
static int s_dyn_fx;
uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp, int fx) { (void)prim;(void)st;(void)mp; s_dyn_fx = fx;
  if (nv <= 1024) { memcpy(s_dv, v, sizeof(TGfxVtxDyn) * (size_t) nv); s_dvn = nv; }
  s_log[s_logn++] = (mat->key.flags & TGFX_MF_HEAT) ? 'D' : 'o'; return ++s_idx; }
static uint8_t s_mesh_prim[3]; static float s_mesh_disp;
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx) {
  (void)m;(void)st;(void)mp; memcpy(s_mesh_prim, mat->prim, 3); s_log[s_logn++] = (mat->key.flags & TGFX_MF_HEAT) ? 'M' : 'm'; return ++s_idx; }
static int s_tex_made;
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; s_tex_made++; return 7; }

/* the seam 3b mask cache is empty in this fixture (no decode happened): hash 0 finds no entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
void tgfx_tex_release(TGfxTex t) { (void)t; }
static int s_mesh_live, s_mesh_made, s_mesh_verts; static TGfxMesh s_mesh_next = 100;
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hsh) {
  int i; (void)idx;(void)ni;(void)hsh; s_mesh_live++; s_mesh_made++; s_mesh_verts += nv;
  for (i = 0; i < nv; i++) if (v[i].flag != 1) return TGFX_NULL;
  return s_mesh_next++; }
void tgfx_mesh_release(TGfxMesh m) { (void) m; s_mesh_live--; }
/* the game's lava: two pools of two triangles each (a 1000-unit square at y=-200 around x=0,z=1500, a damage
 * floor square at x=4000). Pool 0 has the lava material, pool 1 only the damage flag. */
static uint32_t s_sig = 77; static int s_lava_calls, s_lava_loaded = 1;
int turok_fx_game_lava(float *tri, uint8_t *edge, uint16_t *pool, uint8_t *molten, int max, uint32_t *sig) {
  static const float sq[2][9] = { { -500,-200,1000,  500,-200,1000,  500,-200,2000 }, { -500,-200,1000,  500,-200,2000, -500,-200,2000 } };
  int p, t, k;
  if (!s_lava_loaded) return -1;
  if (sig) *sig = s_sig;
  if (!tri) return 0;
  s_lava_calls++;
  (void) max;
  for (p = 0; p < 2; p++) for (t = 0; t < 2; t++) {
    for (k = 0; k < 9; k++) tri[(p * 2 + t) * 9 + k] = sq[t][k] + ((k % 3) == 0 ? 4000.0f * p : 0.0f);
    edge[p * 2 + t] = t ? 6 : 3;   /* the diagonal (shared) edge is not a border */
    pool[p * 2 + t] = (uint16_t) p; }
  memset(molten, 0, 255); molten[0] = 1;
  return 4; }
#define FXH_A_MAX 8   /* the 3DS patch cap: the cap tests below run at the tight one */
#include "../../tools/fx_slots_stub.h"   /* beside port/include, on the include path */
#include "../../tools/fx_stage_stub.h"
#include "%E%/fx_sources.c"
#include "%E%/fx_glow.c"
#include "%E%/heat_volume.c"
#include "%E%/fx_heat.c"
#include "%E%/fx.c"
static int fail;
static void ok(int c, const char *w) { printf("%-78s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static void frame(void) { s_logn = 0; memset(s_log, 0, sizeof s_log); g_turok_fx.view_valid = 0; s_clk_f += 2; }   /* a 30 Hz frame */
static void billboard(uint32_t fl, int ts, int type, const float *vel, float x, float y, float z, float h) {   /* one billboard, staged like particle.c */
  TGfxMaterial pm; TGfxVtxDyn q[6]; int i;
  memset(&pm, 0, sizeof pm); pm.key.render = TGFX_RM_ZB_CLD_SURF; pm.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
  pm.prim[0] = 253; pm.prim[1] = 236; pm.prim[2] = 140; pm.prim[3] = 200;
  pm.key.flags = turok_fx_heat_particle(fl, ts, type, vel);
  for (i = 0; i < 6; i++) { q[i].x = x + ((i == 1 || i == 2 || i == 4) ? h : -h); q[i].y = y + ((i >= 2 && i != 3) ? h : -h); q[i].z = z; }
  turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS, s_nmtx_stack[s_nmtx_depth]); }
static void lava_flame(float x, float y, float z) { billboard(0x4000u, 946, 151, NULL, x, y, z, 20.0f); }
static void torch(float x, float y, float z, float h) { billboard(0x408au, 988, 286, NULL, x, y, z, h); }
static void shot(float x, float y, float z, float vx, float vy, float vz) { const float v[3] = { vx, vy, vz }; billboard(0x24040u, 968, 120, v, x, y, z, 3.0f); }
/* the staged patch draw's vertex extents and its largest displacement weight */
static float dv_min(int c) { float m = 1e30f; int i; for (i = 0; i < s_dvn; i++) { const float v = c == 0 ? s_dv[i].x : c == 1 ? s_dv[i].y : s_dv[i].z; if (v < m) m = v; } return m; }
static float dv_max(int c) { float m = -1e30f; int i; for (i = 0; i < s_dvn; i++) { const float v = c == 0 ? s_dv[i].x : c == 1 ? s_dv[i].y : s_dv[i].z; if (v > m) m = v; } return m; }
static int dv_wmax(void) { int m = 0, i; for (i = 0; i < s_dvn; i++) if (s_dv[i].rgba[0] > m) m = s_dv[i].rgba[0]; return m; }
int main(void) {
  int k;
  memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
  /* a camera at (0,100,0) looking down +z (row-vector clip = world * P): x = x, y = y - 100, w = z */
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
  s_nmtx_proj[0] = 1.0f; s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -100.0f; s_nmtx_proj[11] = 1.0f; s_nmtx_proj[10] = 1.0f; s_nmtx_proj[14] = -2.0f;
  /* ---- the census table ---- */
  { const float v[3] = { 3840.0f, 0.0f, 0.0f };
    ok(turok_fx_heat_particle(0x4000u, 946, 151, NULL) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA)
       && turok_fx_heat_particle(0x1004000u, 946, 144, NULL) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA)
       && turok_fx_heat_particle(0x5008u, 947, 145, NULL) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA), "lava flame licks and splats (946, 947) are lava heat sources");
    ok(turok_fx_heat_particle(0x408au, 988, 285, NULL) == TGFX_MF_HEATSRC && turok_fx_heat_particle(0x408au, 988, 286, NULL) == TGFX_MF_HEATSRC
       && turok_fx_heat_particle(0x4000u, 919, 191, NULL) == TGFX_MF_HEATSRC, "torches (285, 286) and fire niches (191) are heat sources, not lava");
    ok(!turok_fx_heat_particle(0x400bu, 913, 28, NULL) && !turok_fx_heat_particle(0x400bu, 913, 29, NULL),
       "the walkers' dust (0x400b on 913, types 28/29: the first table's 'torch flame') is NOT heat");
    ok(!turok_fx_heat_particle(0x4000u, 919, 291, NULL) && !turok_fx_heat_particle(0x4002u, 905, 271, NULL) && !turok_fx_heat_particle(0x4000u, 947, 0, NULL),
       "the title flames, sparkles and a wrong set are not");
    memset(s_src.shot_vel, 0, sizeof s_src.shot_vel);
    ok(turok_fx_heat_particle(0x24040u, 968, 120, v) == (TGFX_MF_HEATSRC | TGFX_MF_HEATSHOT) && s_src.shot_vel[0] == 3840.0f,
       "an energy shot (LHGUN_PULSE) is a shot heat source and hands its velocity to the gather");
    ok(turok_fx_heat_particle(0x08044040u, 914, 27, v) == (TGFX_MF_HEATSRC | TGFX_MF_HEATSHOT) && !turok_fx_heat_particle(0x4041u, 916, 27, v),
       "ENEMY_PLASMA1's bolt is a shot, its FADEOUT muzzle flash is not");
    ok(!turok_fx_heat_particle(0x4041u, 973, 26, v) && !turok_fx_heat_particle(0x26040u, 921, 116, v), "bullets and rockets are not shots"); }
  /* ---- off == absent ---- */
  g_cfg_fx_heat = 0; frame(); turok_fx_stage_overlays();
  ok(s_logn == 0 && s_tex_made == 0, "fx_heat 0: the overlay point stages nothing, makes nothing");
  lava_flame(0, -180, 900); ok(s_src.n == 0, "fx_heat 0: a tagged particle is not gathered");
  /* ---- tier 1 (A): only with a source; one copy BEFORE the draws ---- */
  g_cfg_fx_heat = 1; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_logn == 0, "fx_heat 1, no heat source on screen: no copy, no draw");
  turok_fx_end_frame(); frame();
  for (k = 0; k < 4; k++) lava_flame(3.0f * k, -180.0f + 5.0f * k, 900.0f);
  turok_fx_stage_overlays();
  ok(!strcmp(s_log, "CD"), "fx_heat 1, a flame cluster: exactly one copy, then one batched patch draw");
  ok(s_heat.ndraw == 1 && s_heat.draw[0].disp[1] > 0.0f, "the patch draw has its side-table entry");
  ok(s_copy_x[0] > -1.0f && s_copy_x[1] < 1.0f && s_copy_x[0] < 0.0f && s_copy_x[1] > 0.0f, "a sub-rect copy around the patch's columns");
  ok(s_lava_calls == 0 && s_mesh_made == 0, "fx_heat 1 reads no lava and builds no volume");
  ok(s_heat.ndraw == 1 && s_dyn_fx == 0, "the patch record names its entry");
  /* ---- tier 2 (A + curtains) ---- */
  g_cfg_fx_heat = 2; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_lava_calls == 1 && s_vol.npool == 2, "medium: the level's lava list is read once (two pools)");
  ok(s_logn == 0 && s_mesh_made == 0, "no lava emitter over the pool: idle (no copy, no draw, nothing built)");
  s_view_calls = 0; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_view_calls == 0 && s_logn == 0, "idle frames read nothing from the game (one scan of the source list)");
  turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
  ok(s_mesh_made > 0 && s_vol.nchunk > 0, "a lava emitter: the molten pool's curtains are built");
  { int only0 = 1, i; for (i = 0; i < s_vol.nchunk; i++) if (s_vol.chunk[i].pool != 0 || s_vol.chunk[i].kind != FXH_CURT) only0 = 0;
    ok(only0, "the damage floor (no lava material) builds nothing"); }
  ok(s_logn == 2 && !strcmp(s_log, "CD"), "first sight: the pool is built and its strength starts at 0 (patches only)");
  turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
  ok(s_log[0] == 'C' && s_logn > 2 && strspn(s_log + 1, "M") == (size_t) (s_logn - 2) && s_log[s_logn - 1] == 'D',
     "a lava emitter over the pool: ONE copy, the volume chunks (fading in), then the patches");
  turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_log[0] == 'C' && s_logn > 1 && strspn(s_log + 1, "M") == (size_t) (s_logn - 1),
     "the next frame without the emitter: the volume stays (hysteresis), no patch");
  for (k = 0; k < 60; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }   /* 2 s of game time: hold + fade out */
  turok_fx_end_frame();
  frame(); turok_fx_stage_overlays();
  ok(s_logn == 0, "held 1 s, faded over 0.5 s of game time: the volume is culled again");
  /* a lava emitter over the damage floor confirms it */
  turok_fx_end_frame(); frame(); lava_flame(4000.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
  { int has1 = 0, i; for (i = 0; i < s_vol.nchunk; i++) if (s_vol.chunk[i].pool == 1) has1 = 1;
    ok(s_vol.molten[1] == 2 && has1, "a lava emitter over the damage floor makes it molten (built)"); }
  /* ---- tier 3: the combined mesh set replaces the curtains ---- */
  { int live2 = s_mesh_live;
    g_cfg_fx_heat = 3; turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
    for (k = 0; k < 10; k++) { turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays(); }   /* faded in */
    { int all = 1, i, p0 = 0, p1 = 0; for (i = 0; i < s_vol.nchunk; i++) { if (s_vol.chunk[i].kind != FXH_ALL) all = 0; p0 |= s_vol.chunk[i].pool == 0; p1 |= s_vol.chunk[i].pool == 1; }
      ok(all && s_vol.nchunk > 0, "high: the combined (sheets + curtains) set is built");
      ok(s_mesh_prim[1] == 236 && s_mesh_prim[2] == 214, "high, no fog: the volume's warm grade is the first ship's (236, 214)");
      ok(p0 && !p1, "one pool is built per frame (the cold build is spread)"); }
    turok_fx_end_frame(); frame(); lava_flame(4000.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
    { int i, p1 = 0; for (i = 0; i < s_vol.nchunk; i++) p1 |= s_vol.chunk[i].pool == 1; ok(p1, "and the next seen pool the frame after"); }
    turok_fx_end_frame(); turok_fx_end_frame();
    ok(s_mesh_live < live2 + s_vol.nchunk + 1, "the medium set is released"); }
  /* ---- level change: a new collision signature releases everything ---- */
  s_sig = 78; for (k = 0; k < 32; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }
  ok(s_lava_calls >= 3, "a new signature re-reads the lava list (polled every 32nd frame)");
  s_lava_loaded = 0; for (k = 0; k < 32; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }
  turok_fx_end_frame(); turok_fx_end_frame(); turok_fx_end_frame();
  ok(s_vol.state == 0 && s_vol.nchunk == 0 && s_mesh_live == 0, "no collision: the volume is gone and every mesh released");
  /* ---- the patch shapes (tier 1, nothing else on screen) ---- */
  g_cfg_fx_heat = 1; s_lava_loaded = 1;
  { float r, top, bot, wid;
    s_heat.plumes = 0; turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, 1000.0f, 60.0f); turok_fx_stage_overlays();
    r = s_src.list[0].radius; top = dv_max(1) - 100.0f; bot = 100.0f - dv_min(1); wid = dv_max(0) - dv_min(0);
    ok(!strcmp(s_log, "CD") && s_heat.plumes == 1, "a torch: one copy, one patch draw (its plume)");
    ok(top > 2.5f * r && bot > 0.5f * r && bot < r && wid > 1.6f * r,
       "the plume covers the flame and rises > 2.5 r above it, wider than the flame");
    { int i, a0 = 1, edge0 = 1; for (i = 0; i < s_dvn; i++) { if (s_dv[i].rgba[3] != 255) a0 = 0;
        if ((s_dv[i].y > dv_max(1) - 0.5f || s_dv[i].y < dv_min(1) + 0.5f || s_dv[i].x > dv_max(0) - 0.5f || s_dv[i].x < dv_min(0) + 0.5f) && s_dv[i].rgba[0]) edge0 = 0; }
      ok(a0 && edge0 && dv_wmax() > 200, "opaque, the displacement 0 on the border (no seam) and full inside"); }
    turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, 150.0f, 60.0f); turok_fx_stage_overlays();
    { const float h = (dv_max(1) - dv_min(1)) / (150.0f - s_src.list[0].radius);   /* NDC height at the patch's own w */
      ok(h <= FXH_PLUME_HMAX * 1.01f && h > FXH_PLUME_HMAX * 0.99f, "a near torch: the plume is clamped on screen (no full-screen smear)"); }
    turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, 20000.0f, 60.0f); turok_fx_stage_overlays();
    ok(s_logn == 0, "a far torch (a speck): no plume, no copy"); }
  { float ahead, behind;
    s_heat.trails = 0; turok_fx_end_frame(); frame(); shot(0.0f, 100.0f, 800.0f, 3840.0f, 0.0f, 0.0f); turok_fx_stage_overlays();
    ahead = dv_max(0); behind = -dv_min(0);
    ok(!strcmp(s_log, "CD") && s_heat.trails == 1 && behind > 2.0f * ahead && behind > 150.0f,
       "a shot crossing the view: one trail, running back along its flight");
    turok_fx_end_frame(); frame(); shot(0.0f, 100.0f, 30.0f, 0.0f, 0.0f, 3840.0f); turok_fx_stage_overlays();
    ok(s_logn == 0, "a shot at the muzzle: no trail");
    turok_fx_end_frame(); frame(); shot(0.0f, 100.0f, 800.0f, 0.0f, 0.0f, 3840.0f); turok_fx_stage_overlays();
    ok(!strcmp(s_log, "CD") && dv_max(0) - dv_min(0) > 10.0f && dv_max(1) - dv_min(1) > 10.0f, "a shot flying straight away: a round warp around it");
    turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, 800.0f, 20.0f); shot(0.0f, 100.0f, 800.0f, 3840.0f, 0.0f, 0.0f); turok_fx_stage_overlays();
    ok(s_src.n == 2, "a shot through a flame does not merge with it");
    s_heat.trails = 0; turok_fx_end_frame(); frame();
    for (k = 0; k < 6; k++) shot(-300.0f + 120.0f * k, 100.0f, 800.0f, 3840.0f, 0.0f, 0.0f);
    turok_fx_stage_overlays();
    ok(s_dvn == FXH_SHOT_MAX * FXH_A_NV, "six shots appearing at once: FXH_SHOT_MAX trails drawn"); }
  /* lava keeps its first-ship displacement: its weight scale x the batch's = 0.012 at full weight */
  turok_fx_end_frame(); frame(); for (k = 0; k < 4; k++) lava_flame(3.0f * k, -180.0f + 5.0f * k, 300.0f); turok_fx_stage_overlays();
  { const float eff = s_heat.draw[s_heat.ndraw - 1].disp[1] * (float) dv_wmax() / 255.0f;
    ok(eff > 0.0105f && eff < 0.0125f, "lava's own displacement is unchanged (the first ship's 0.012 at full weight)"); }
  /* ---- the cull range: continuous, and scaled with the render target ---- */
  { static const int res[4][2] = { { 400, 240 }, { 640, 480 }, { 1280, 1024 }, { 3840, 2160 } };
    float zc[4]; int r, cont = 1, beyond = 1;
    for (r = 0; r < 4; r++) {
      float lo = 300.0f, hi = 1.0e6f; int it, wlast = 0;
      s_tw = res[r][0]; s_th = res[r][1];
      for (it = 0; it < 60; it++) {           /* bisect the farthest distance that still builds a plume */
        const float z = 0.5f * (lo + hi);
        turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, z, 60.0f); turok_fx_stage_overlays();
        if (s_logn) { lo = z; wlast = dv_wmax(); } else hi = z;
      }
      zc[r] = lo;
      {   /* the last built plume moves under 0.05 target px: its weight x the batch's displacement in px */
        const float pxfull = (FXH_A_DISP_R * (float) s_tw > FXH_A_DISP_U * (float) s_th) ? FXH_A_DISP_R * (float) s_tw : FXH_A_DISP_U * (float) s_th;
        if (wlast > 1) cont = 0;
        printf("  cull at %4dx%-4d: plume kept to z = %7.0f (h %.4f NDC), last weight %d/255 = %.3f px\n",
               s_tw, s_th, zc[r], s_heat.cull_h, wlast, (float) wlast / 255.0f * pxfull); }
      turok_fx_end_frame(); frame(); torch(0.0f, 100.0f, zc[r] * 1.01f, 60.0f); turok_fx_stage_overlays();
      if (s_logn != 0) beyond = 0;
    }
    ok(cont, "no pop: at the cull the last plume built has weight 1/255 (one 8-bit step), every resolution");
    ok(beyond, "past the cull: no patch and no copy");
    ok(zc[0] > 4000.0f && zc[0] < 7000.0f, "400x240: the plume of a 60-unit flame is culled at ~5.3k units (0.0588 NDC tall, 7 px)");
    ok(zc[2] / zc[0] > 3.0f && zc[2] / zc[0] < 4.5f && zc[3] / zc[0] > 7.5f && zc[3] / zc[0] < 10.0f && zc[1] > zc[0],
       "the range scales with the target: 1280x1024 ~3.6x, 3840x2160 ~8x the 400x240 range");
    { float lo = 300.0f, hi = 1.0e6f; int it, w1 = 0;   /* trails: the same rule on their half width */
      s_tw = 400; s_th = 240;
      for (it = 0; it < 60; it++) { const float z = 0.5f * (lo + hi);
        turok_fx_end_frame(); frame(); shot(0.0f, 100.0f, z, 3840.0f, 0.0f, 0.0f); turok_fx_stage_overlays();
        if (s_logn) { lo = z; w1 = dv_wmax(); } else hi = z; }
      ok(w1 <= 1, "a trail too: weight 1/255 at its cull (no pop)"); }
    s_tw = 400; s_th = 240; }
  /* ---- the lava patches: the same half-pixel rule on their own ramp ---- */
  { static const int res[4][2] = { { 400, 240 }, { 640, 480 }, { 1280, 1024 }, { 3840, 2160 } };
    float zc[4]; int r, cont = 1, beyond = 1, nearsame = 1;
    for (r = 0; r < 4; r++) {
      float lo = 100.0f, hi = 1.0e6f; int it, wlast = 0;
      s_tw = res[r][0]; s_th = res[r][1];
      for (it = 0; it < 60; it++) {
        const float z = 0.5f * (lo + hi);
        turok_fx_end_frame(); frame(); lava_flame(0.0f, 100.0f, z); turok_fx_stage_overlays();
        if (s_logn) { lo = z; wlast = dv_wmax(); } else hi = z;
      }
      zc[r] = lo;
      { const float pxl = ((FXH_A_DISP_R * (float) s_tw > FXH_A_DISP_U * (float) s_th) ? FXH_A_DISP_R * (float) s_tw : FXH_A_DISP_U * (float) s_th);
        if (wlast > 1) cont = 0;
        printf("  lava cull at %4dx%-4d: patch kept to z = %7.0f (h %.5f NDC), last weight %d/255 = %.3f px\n",
               s_tw, s_th, zc[r], s_heat.cull_lava, wlast, (float) wlast / 255.0f * pxl); }
      turok_fx_end_frame(); frame(); lava_flame(0.0f, 100.0f, zc[r] * 1.01f); turok_fx_stage_overlays();
      if (s_logn != 0) beyond = 0;
      /* close range: a patch at full size (>= 6 % of the screen) has the first ship's weight (128 = half the batch) */
      turok_fx_end_frame(); frame(); lava_flame(0.0f, 100.0f, 300.0f); turok_fx_stage_overlays();
      { int tmax = 0, q; for (q = 0; q < FXH_A_NL; q++) if (s_heat.taper[FXH_SH_LAVA][q] > tmax) tmax = s_heat.taper[FXH_SH_LAVA][q];
        if (dv_wmax() != (tmax * FXH_LAVA_Q) >> 8) nearsame = 0; }   /* the first ship's (251 x 256 >> 8) at half the scale */
    }
    ok(cont, "lava: no pop, the last patch kept has weight 1/255 at every resolution (was a 0.8 px step at 400x240)");
    ok(beyond, "lava: past its cull no patch and no copy");
    ok(nearsame, "lava at close range keeps the first ship's weight at every resolution");
    ok(zc[2] / zc[0] > 2.8f && zc[3] / zc[0] > 6.5f, "lava: the range scales with the target (~3x at 1280x1024, ~7x at 3840x2160)");
    s_tw = 400; s_th = 240; }
  /* ---- the volume's fog cut: half a target pixel, and the warm grade fades out before it ---- */
  { static const int res[4][2] = { { 400, 240 }, { 640, 480 }, { 1280, 1024 }, { 3840, 2160 } };
    int r, okc = 1;
    FxhChunk ck; float xr[2], fog[2], fd;
    memset(&ck, 0, sizeof ck); ck.ctr[2] = 1000.0f; ck.rad = 10.0f; fxh_frustum();
    for (r = 0; r < 4; r++) {
      float px;
      s_tw = res[r][0]; s_th = res[r][1]; s_vol.fog_cut = fxh_fog_cut();
      px = FXH_AMP * (float) s_th; if (px < 0.21f * FXH_AMP * (float) s_tw) px = 0.21f * FXH_AMP * (float) s_tw;
      if (s_vol.fog_cut * px < 0.499f || s_vol.fog_cut * px > 0.501f) okc = 0;
      /* a fog line whose fade at the chunk's nearest w is just under / just over the cut */
      fog[0] = 0.0f; fog[1] = s_vol.fog_cut * 0.999f; xr[0] = 2.0f; xr[1] = -2.0f;
      if (fxh_chunk_visible(&ck, fog, xr, &fd)) okc = 0;
      fog[1] = s_vol.fog_cut * 1.001f;
      if (!fxh_chunk_visible(&ck, fog, xr, &fd)) okc = 0;
      printf("  volume fog cut at %4dx%-4d: fade %.4f (full displacement %.1f px)\n", s_tw, s_th, s_vol.fog_cut, px);
    }
    ok(okc, "the volume's fog cut is where its full displacement moves half a target pixel, at every resolution");
    s_tw = 400; s_th = 240; s_heat.res_w = 0; }
  /* ---- the emitter gate fades in game time: continuous, the same at any FPS above the tick ---- */
  { /* an emitter over the pool for 30 fields (0.5 s), none after (held 60, faded over 30: gone at 120), seen again
     * from 130 to 142; the volume's displacement every frame, at 30 Hz frames (2 fields) and 120 Hz (0.5) */
    static const int ts[10] = { 0, 8, 30, 90, 100, 110, 120, 136, 146, 200 };
    float dmax_step[2] = { 0, 0 }, at[2][10]; int run, okt = 1;
    g_cfg_fx_heat = 2; s_lava_loaded = 1;
    for (run = 0; run < 2; run++) {
      const int sub = run ? 4 : 1;   /* render frames per 30 Hz tick */
      float prev = 0.0f; int fr, q;
      s_sig += 10; for (k = 0; k < 40; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }   /* a fresh level */
      s_heat.clk_ok = 0;
      for (fr = 0; fr <= 101 * sub; fr++) {
        const float t = (float) fr * 2.0f / (float) sub;       /* game time, fields */
        float d = 0.0f; int i2;
        turok_fx_end_frame(); s_logn = 0; memset(s_log, 0, sizeof s_log); g_turok_fx.view_valid = 0;
        s_clk_f = 1000u + 2u * (uint32_t) (fr / sub); s_clk_s = 2.0f * (float) (fr % sub) / (float) sub;   /* ticks + the render part */
        if (t < 30.0f || (t >= 130.0f && t < 142.0f)) lava_flame(0.0f, -180.0f, 1500.0f);
        turok_fx_stage_overlays();
        for (i2 = 0; i2 < s_heat.ndraw; i2++) if (s_heat.draw[i2].disp[0] > d) d = s_heat.draw[i2].disp[0];
        if (fabsf(d - prev) > dmax_step[run]) dmax_step[run] = fabsf(d - prev);
        prev = d;
        for (q = 0; q < 10; q++) if (fr == ts[q] * sub / 2) at[run][q] = d;
      }
    }
    for (k = 0; k < 10; k++) if (fabsf(at[0][k] - at[1][k]) > FXH_AMP * 2.0f / FXH_FADE_IN + 1e-5f) okt = 0;
    printf("  gate fade: largest per-frame step %.5f (30 Hz) / %.5f (120 Hz) of full %.3f\n  at fields", dmax_step[0], dmax_step[1], FXH_AMP);
    for (k = 0; k < 10; k++) printf(" %d:%.4f/%.4f", ts[k], at[0][k], at[1][k]);
    printf("\n");
    ok(dmax_step[0] <= FXH_AMP * 2.0f / FXH_FADE_IN + 1e-5f && dmax_step[1] <= FXH_AMP * 0.5f / FXH_FADE_IN + 1e-5f,
       "the gate fades in and out continuously (per frame at most dt / FADE_IN of full, 30 Hz and 120 Hz frames)");
    ok(okt, "the fades follow game time: 30 and 120 frames a second agree within one 30 Hz frame of fade");
    ok(at[0][0] < FXH_AMP * 0.2f && at[0][2] > 0.99f * FXH_AMP && at[0][3] > 0.9f * FXH_AMP && at[0][4] < at[0][3] && at[0][5] < at[0][4]
       && at[0][6] < 1e-6f && at[0][7] > 0.0f && at[0][7] < 0.5f * FXH_AMP && at[0][8] > at[0][7] && at[0][9] > 0.99f * FXH_AMP,
       "starts near 0, full while held, falls after the hold, gone at hold + fade, back up from 0 when seen again (held again)"); }
  /* ---- the laser's near ramp: 0 at FXH_SHOT_NEAR, full from twice it ---- */
  { int z, wprev = 0, jump = 0, w130 = 0, w250 = 0; g_cfg_fx_heat = 1;
    for (z = 100; z <= 300; z += 2) {
      int wv;
      turok_fx_end_frame(); frame(); shot(0.0f, 100.0f, (float) z, 3840.0f, 0.0f, 0.0f); turok_fx_stage_overlays();
      wv = s_logn ? dv_wmax() : 0;
      if (wv - wprev > 8) jump = 1;            /* 2 units of distance move the weight by at most ~4/255 */
      if (z == 130) w130 = wv;
      if (z == 250) w250 = wv;
      wprev = wv;
    }
    printf("  laser near ramp: weight %d/255 at 130 units, %d/255 at 250\n", w130, w250);
    ok(!jump && w130 > 0 && w130 < 40 && w250 > 200, "the laser trail grows in from 0 at 120 units (no pop at the near cut)"); }
  /* ---- the patch cap: nothing drops at strength ---- */
  { /* 20 torches, 10 walking toward the eye and 10 away, crossing; 6 more appear near the eye at frame 40;
     * per torch its drawn weight (its candidate's strength x full weight) frame to frame */
    float wprev[26], maxjump = 0.0f; int fr, t, maxdrawn = 0, okj = 1;
    g_cfg_fx_heat = 1; s_heat.soft = 0; s_heat.nlast = 0; s_tw = 400; s_th = 240; s_heat.res_w = 0; s_heat.capfades = 0;
    for (t = 0; t < 26; t++) wprev[t] = -1.0f;
    for (fr = 0; fr < 120; fr++) {
      int nd, c2;
      turok_fx_end_frame(); frame();
      for (t = 0; t < 26; t++) {
        float z;
        if (t >= 20 && fr < 40) continue;
        z = t < 10 ? 2400.0f - 12.0f * (float) fr - 60.0f * (float) t : (t < 20 ? 900.0f + 12.0f * (float) fr + 60.0f * (float) (t - 10) : 700.0f + 40.0f * (float) (t - 20));
        torch(-1000.0f + 100.0f * (float) t, 100.0f, z, 30.0f);
      }
      turok_fx_stage_overlays();
      nd = s_dvn / FXH_A_NV; if (!s_logn) nd = 0;
      if (nd > maxdrawn) maxdrawn = nd;
      for (t = 0; t < 26; t++) {   /* the torch's candidate: the one at its x */
        float w = -1.0f;
        for (c2 = 0; c2 < s_heat.nlast; c2++)
          if (fabsf(s_heat.last[c2].pos[0] - (-1000.0f + 100.0f * (float) t)) < 1.0f)
            w = s_heat.last_strength[c2] * (float) s_heat.last[c2].amp8 / 256.0f;
        if (w >= 0.0f && wprev[t] >= 0.0f) {
          const float jmp = fabsf(w - wprev[t]);
          /* allowed per 30 Hz frame: the fade (2 / FXH_FADE_CAP) plus the size ramp's own change */
          if (jmp > maxjump) maxjump = jmp;
          if (jmp > 2.0f / FXH_FADE_CAP + 0.05f) okj = 0;
        }
        wprev[t] = w;
      }
    }
    printf("  patch cap: at most %d drawn (cap %d), the largest per-frame change of a torch's weight %.3f of full\n", maxdrawn, FXH_A_MAX, maxjump);
    ok(maxdrawn <= FXH_A_MAX, "the cap holds: never more than FXH_A_MAX patches");
    ok(okj, "crossing the cap and newcomers in a full cap: every weight changes by at most one fade step a frame");
    ok(s_heat.capfades > 20, "(the cap was crossed: patches faded out past it instead of dropping)"); }
  /* ---- the noise gate texture ---- */
  { TGfxTex t = turok_fx_heat_noise_tex(); ok(t == 7 && s_tex_made == 1, "the noise texture is made once"); turok_fx_heat_noise_tex(); ok(s_tex_made == 1, "and reused"); }
  puts(fail ? "test_fx_heat(c): FAIL" : "test_fx_heat(c): PASS");
  return fail; }
'''
prog = prog.replace("%E%", str(fxdir))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-ffunction-sections", "-Wl,--gc-sections", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_heat: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1
print("test_fx_heat: FAIL" if fail else "test_fx_heat: PASS")
sys.exit(1 if fail else 0)
