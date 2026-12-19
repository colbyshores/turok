#!/usr/bin/env python3
"""The heat warp and the shared scene-copy seam (turok_fx.h seam 6): the REAL port/src/common/08_fx.inc +
09_fxheat.inc compiled on the host with stubbed neighbours (the stage, the mesh API, the game's lava read),
plus source scans of the stage/replay path and both backends.

Classes guarded:
  * one seam         - tgfx_native_stage_scene_copy has ONE caller (the heat warp's staging); the replay executes
                       TGFX_STAGE_SCENE_COPY in one place; each backend defines tgfx_scene_copy_apply once; the
                       PICA replay takes the copy per eye (left/mono at the cmd, the right eye between the two
                       parts of the resubmitted list).
  * off == absent    - every heat call site is gated by fx_heat; with fx_heat 0 the overlay point stages nothing.
  * only with heat   - no heat source and no lava in view: no copy, no draw. A source: exactly one copy, staged
                       BEFORE the heat draws, once per frame.
  * census           - the heat table names the DESIGN rows (946/947 lava, 988/913 torches) and nothing else; a
                       lava row also tags the pool evidence; the tags never reach a backend (stripped at stage).
  * the volume       - a damage floor (no lava material) builds nothing until a lava emitter is seen over it; a
                       molten pool builds curtains at medium and the combined mesh at high; chunks are drawn only
                       while lava emitters are staged over the pool (no per-section work); a tier change releases the other mesh set; a level
                       change (new collision signature) releases everything (two frames late)."""
import subprocess, sys, tempfile, re
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
fx = repo / "port/src/common/08_fx.inc"
heat = repo / "port/src/common/09_fxheat.inc"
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
# the heat warp stages the copy; the water reflection (09_fxwater.inc) stages it only when no copy was staged this
# frame (else it widens the heat's): one copy per frame either way
ok(sorted(c[0] for c in callers) == ["port/src/common/09_fxheat.inc", "port/src/common/09_fxwater.inc"]
   and "if (!s_scene_copy_n) tgfx_native_stage_scene_copy(" in (repo / "port/src/common/09_fxwater.inc").read_text(),
   "the scene-copy seam: the heat warp's staging + the water's, which shares an already staged copy: %s" % [c[0] for c in callers])
execs = [x for x in grep(r"tgfx_scene_copy_apply\(", src_globs) if not x[1].startswith("void tgfx_scene_copy_apply")]
ok(len(execs) == 1 and execs[0][0] == "port/src/common/07_stage_replay.inc", "ONE executor call (the replay of the op)")
defs = grep(r"^void tgfx_scene_copy_apply\(", ["port/src/gl/*.inc", "port/src/c3d/*.inc"])
ok(sorted(d[0] for d in defs) == ["port/src/c3d/02_shader_init.inc", "port/src/gl/09_fx.inc"],
   "each backend realises the copy once (GL, PICA)")
ok("if (s_native_draws[idx - 1].kind == TGFX_STAGE_SCENE_COPY)" in stage, "the replay dispatches the op by kind")
ok("if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_HEAT)" in stage, "the heat side table is reached only for a flagged record")
ok(re.search(r"mat\.key\.flags &= ~\(uint32_t\) \(TGFX_MF_HEATSRC \| TGFX_MF_HEATLAVA\)", stage) is not None,
   "the particle tags are stripped before the record is stored (no backend sees them)")
ok("turok_fx_heat" not in stage.replace("turok_fx_heat_replay", "").replace("g_turok_fx_heat_cur", ""), "the mesh stage paths carry no heat work (the volume's cull reads the source list)")
ok("if (g_cfg_fx_glow || g_cfg_fx_heat) turok_fx_gather(" in stage, "the source gather runs only for glow or heat")
fxs = fx.read_text()
ok("if (g_cfg_fx_heat || g_cfg_fx_heat_force) turok_fx_heat_stage();" in fxs, "the overlay point enters the heat warp only under fx_heat")
part = (repo / "src/PR/tengine/particle.c").read_text()
ok("if (g_cfg_fx_heat && pThis->m_pEffect)" in part, "the particle tag is asked only under fx_heat")
# --- the PICA transport: once per eye ---
ok("if (cmd->sceneCopy) {" in c3d and "sceneCopyExec(cmd);" in c3d, "the PICA replay executes the copy cmd at its position")
m = re.search(r"if \(sCopyInList\) \{(.*?)\}\s*GX_ProcessCommandList\(sEyeList, eyeWords \* 4, 0\);", c3d, re.S)
ok(m is not None and m.group(1).index("GX_ProcessCommandList(sEyeSegA") < m.group(1).index("copyRows(right"),
   "right eye: list part one, then ITS OWN copy, then part two")
ok(c3d.count("copyRows(") == 3, "copyRows: defined once, called for the left/mono eye and for the right eye")
ok(re.search(r"c3d_ctx_gx_room\(\) < \(sReplayListRec \? 8 : 3\)", c3d) is not None, "GX queue room checked before a copy (skip, never block)")
# --- the overlay keeps the framebuffer's alpha (2026-12-18: SRC_ALPHA on the alpha pipe rewrote ~95 % of it,
#     which every capture and compositor read as a grey smear with the sheet seams drawn in) ---
hs = heat.read_text()
ok(re.search(r"m->key.render\s*= \(uint16_t\) TGFX_RM_FX_BLEND;", hs) is not None and hs.count("TGFX_RM_") == 1,
   "the heat draws use TGFX_RM_FX_BLEND and no other render mode")
glm = (repo / "port/src/gl/05_material.inc").read_text()
ok(re.search(r"case TGFX_RM_FX_BLEND:.*?glBlendFuncSeparate\(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE\)",
             glm, re.S) is not None, "GL: FX_BLEND blends colour, keeps destination alpha (ZERO, ONE)")
plan = (repo / "port/src/c3d/05_combiner_plan.inc").read_text()
app = (repo / "port/src/c3d/06_material_apply.inc").read_text()
ok(re.search(r"case TGFX_RM_FX_BLEND:\s*(/\*.*?\*/)?\s*p->blend = 1; p->depth_write = 0; p->blend_keep_a = 1;", plan) is not None
   and "p->blend_keep_a ? GPU_ZERO" in app and "p->blend_keep_a ? GPU_ONE" in app and "s_st.bka != p->blend_keep_a" in app,
   "PICA: FX_BLEND keeps destination alpha (ZERO, ONE), part of the deduped blend state")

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
int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_rays, g_cfg_fx_shadows, g_cfg_fx_rays_force, g_cfg_fx_heat, g_cfg_fx_heat_force, g_cfg_fx_sunlight, g_cfg_fx_water_warp;
/* the water's scene reflection (common/09_fxwater.inc) has its own fixture, tools/test_fx_wrefl.py */
static void turok_fx_wrefl_stage(void) {}
static void turok_fx_wrefl_end_frame(void) {}
static void turok_fx_wbake_stage(void) {}
static void turok_fx_water_level(int l) { (void) l; }
static int turok_fx_wrefl_assign(int e, TGfxMesh m, const float *b, const float *mv) { (void)e;(void)m;(void)b;(void)mv; return 1; }
static TGfxDrawState s_frame_state;
const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }
static float b_mn[3], b_mx[3];
static int s_mesh_flat;   /* tgfx_mesh_bounds: 1 = a flat 900 x 2 x 900 section, else unknown */
int tgfx_mesh_bounds(TGfxMesh m, const float **mn, const float **mx) {
  (void) m; if (!s_mesh_flat) return 0;
  b_mn[0] = -450; b_mn[1] = -1; b_mn[2] = -450; b_mx[0] = 450; b_mx[1] = 1; b_mx[2] = 450; *mn = b_mn; *mx = b_mx; return 4; }
static int s_view_calls;
void turok_fx_game_view(TurokFxFrame *f) { s_view_calls++; f->eye[0] = 0; f->eye[1] = 100; f->eye[2] = 0;
  f->fwd[0] = 0; f->fwd[1] = 0; f->fwd[2] = 1; f->right[0] = 1; f->up[1] = 1; f->heat_fields = 75; f->heat_sub = 0.5f; }
float turok_fx_game_ground(float x, float z, int *okp) { (void)x;(void)z; *okp = 0; return 0.0f; }
/* the stage, recorded in order: 'C' = a scene copy, 'D' = a dynamic heat draw, 'M' = a mesh heat draw */
static char s_log[256]; static int s_logn; static uint32_t s_idx;
static float s_copy_x[2];
static int s_fxh_npool;   /* declared by the stage slice (07) in the real TU */
uint32_t tgfx_native_stage_scene_copy(float x0, float x1) { s_log[s_logn++] = 'C'; s_copy_x[0] = x0; s_copy_x[1] = x1; return ++s_idx; }
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) { (void)v;(void)nv;(void)prim;(void)st;(void)mp;
  s_log[s_logn++] = (mat->key.flags & TGFX_MF_HEAT) ? 'D' : 'o'; return ++s_idx; }
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp) {
  (void)m;(void)st;(void)mp; s_log[s_logn++] = (mat->key.flags & TGFX_MF_HEAT) ? 'M' : 'm'; return ++s_idx; }
static int s_tex_made;
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; s_tex_made++; return 7; }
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
#include "%FX%"
#include "%HEAT%"
static int fail;
static void ok(int c, const char *w) { printf("%-78s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
static void frame(void) { s_logn = 0; memset(s_log, 0, sizeof s_log); g_turok_fx.view_valid = 0; }
static void lava_flame(float x, float y, float z) {   /* one tagged lava-flame billboard, staged like particle.c */
  TGfxMaterial pm; TGfxVtxDyn q[6]; int i;
  memset(&pm, 0, sizeof pm); pm.key.render = TGFX_RM_ZB_CLD_SURF; pm.key.combine = TGFX_CC_PSEUDOCOLOR_PRIMALPHA;
  pm.prim[0] = 253; pm.prim[1] = 236; pm.prim[2] = 140; pm.prim[3] = 200;
  pm.key.flags = turok_fx_heat_particle(0x4000u, 946);
  for (i = 0; i < 6; i++) { q[i].x = x + ((i == 1 || i == 2 || i == 4) ? 20.0f : -20.0f); q[i].y = y + ((i >= 2 && i != 3) ? 20.0f : -20.0f); q[i].z = z; }
  turok_fx_gather(q, 6, &pm, TGFX_PRIM_TRIS); }
int main(void) {
  int k;
  memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
  /* a camera at (0,100,0) looking down +z (row-vector clip = world * P): x = x, y = y - 100, w = z */
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
  s_nmtx_proj[0] = 1.0f; s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -100.0f; s_nmtx_proj[11] = 1.0f; s_nmtx_proj[10] = 1.0f; s_nmtx_proj[14] = -2.0f;
  /* ---- the census table ---- */
  ok(turok_fx_heat_particle(0x4000u, 946) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA)
     && turok_fx_heat_particle(0x1004000u, 946) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA)
     && turok_fx_heat_particle(0x5008u, 947) == (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA), "lava flame licks and splats (946, 947) are lava heat sources");
  ok(turok_fx_heat_particle(0x408au, 988) == TGFX_MF_HEATSRC && turok_fx_heat_particle(0x400bu, 913) == TGFX_MF_HEATSRC,
     "pillar torches (988, 913) are heat sources, not lava");
  ok(!turok_fx_heat_particle(0x4002u, 905) && !turok_fx_heat_particle(0x4000u, 947) && !turok_fx_heat_particle(0x25021u, 968),
     "sparkles, a wrong set, and the (unverified) laser rows are not");
  /* ---- off == absent ---- */
  g_cfg_fx_heat = 0; frame(); turok_fx_stage_overlays();
  ok(s_logn == 0 && s_tex_made == 0, "fx_heat 0: the overlay point stages nothing, makes nothing");
  lava_flame(0, -180, 900); ok(s_fx_src_n == 0, "fx_heat 0: a tagged particle is not gathered");
  /* ---- tier 1 (A): only with a source; one copy BEFORE the draws ---- */
  g_cfg_fx_heat = 1; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_logn == 0, "fx_heat 1, no heat source on screen: no copy, no draw");
  turok_fx_end_frame(); frame();
  for (k = 0; k < 4; k++) lava_flame(3.0f * k, -180.0f + 5.0f * k, 900.0f);
  turok_fx_stage_overlays();
  ok(!strcmp(s_log, "CD"), "fx_heat 1, a flame cluster: exactly one copy, then one batched patch draw");
  ok(s_fxh_draw_n == 1 && s_fxh_draw[0].disp[1] > 0.0f, "the patch draw has its side-table entry");
  ok(s_copy_x[0] > -1.0f && s_copy_x[1] < 1.0f && s_copy_x[0] < 0.0f && s_copy_x[1] > 0.0f, "a sub-rect copy around the patch's columns");
  ok(s_lava_calls == 0 && s_mesh_made == 0, "fx_heat 1 reads no lava and builds no volume");
  turok_fx_heat_replay(1); ok(g_turok_fx_heat_cur == NULL, "the copy op has no side-table entry");
  turok_fx_heat_replay(2); ok(g_turok_fx_heat_cur == &s_fxh_draw[0], "the patch record finds its entry");
  /* ---- tier 2 (A + curtains) ---- */
  g_cfg_fx_heat = 2; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_lava_calls == 1 && s_fxh_npool == 2, "medium: the level's lava list is read once (two pools)");
  ok(s_logn == 0 && s_mesh_made == 0, "no lava emitter over the pool: idle (no copy, no draw, nothing built)");
  s_view_calls = 0; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_view_calls == 0 && s_logn == 0, "idle frames read nothing from the game (one scan of the source list)");
  turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
  ok(s_mesh_made > 0 && s_fxh_nck > 0, "a lava emitter: the molten pool's curtains are built");
  { int only0 = 1, i; for (i = 0; i < s_fxh_nck; i++) if (s_fxh_ck[i].pool != 0 || s_fxh_ck[i].kind != FXH_CURT) only0 = 0;
    ok(only0, "the damage floor (no lava material) builds nothing"); }
  ok(s_log[0] == 'C' && s_logn > 2 && strspn(s_log + 1, "M") == (size_t) (s_logn - 2) && s_log[s_logn - 1] == 'D',
     "a lava emitter over the pool: ONE copy, the volume chunks, then the patches");
  turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(s_log[0] == 'C' && s_logn > 1 && strspn(s_log + 1, "M") == (size_t) (s_logn - 1),
     "the next frame without the emitter: the volume stays (hysteresis), no patch");
  for (k = 0; k < 60; k++) turok_fx_end_frame();
  frame(); turok_fx_stage_overlays();
  ok(s_logn == 0, "45+ frames without lava emitters: the volume is culled again");
  /* a lava emitter over the damage floor confirms it */
  turok_fx_end_frame(); frame(); lava_flame(4000.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
  { int has1 = 0, i; for (i = 0; i < s_fxh_nck; i++) if (s_fxh_ck[i].pool == 1) has1 = 1;
    ok(s_fxh_molten[1] == 2 && has1, "a lava emitter over the damage floor makes it molten (built)"); }
  /* ---- tier 3: the combined mesh set replaces the curtains ---- */
  { int live2 = s_mesh_live;
    g_cfg_fx_heat = 3; turok_fx_end_frame(); frame(); lava_flame(0.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
    { int all = 1, i, p0 = 0, p1 = 0; for (i = 0; i < s_fxh_nck; i++) { if (s_fxh_ck[i].kind != FXH_ALL) all = 0; p0 |= s_fxh_ck[i].pool == 0; p1 |= s_fxh_ck[i].pool == 1; }
      ok(all && s_fxh_nck > 0, "high: the combined (sheets + curtains) set is built");
      ok(p0 && !p1, "one pool is built per frame (the cold build is spread)"); }
    turok_fx_end_frame(); frame(); lava_flame(4000.0f, -180.0f, 1500.0f); turok_fx_stage_overlays();
    { int i, p1 = 0; for (i = 0; i < s_fxh_nck; i++) p1 |= s_fxh_ck[i].pool == 1; ok(p1, "and the next seen pool the frame after"); }
    turok_fx_end_frame(); turok_fx_end_frame();
    ok(s_mesh_live < live2 + s_fxh_nck + 1 && s_fxh_nretire == 0, "the medium set is released (two frames late)"); }
  /* ---- level change: a new collision signature releases everything ---- */
  s_sig = 78; for (k = 0; k < 32; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }
  ok(s_lava_calls >= 3, "a new signature re-reads the lava list (polled every 32nd frame)");
  s_lava_loaded = 0; for (k = 0; k < 32; k++) { turok_fx_end_frame(); frame(); turok_fx_stage_overlays(); }
  turok_fx_end_frame(); turok_fx_end_frame(); turok_fx_end_frame();
  ok(s_fxh_state == 0 && s_fxh_nck == 0 && s_mesh_live == 0, "no collision: the volume is gone and every mesh released");
  /* ---- the force arm: the copy alone ---- */
  g_cfg_fx_heat = 0; g_cfg_fx_heat_force = 1; turok_fx_end_frame(); frame(); turok_fx_stage_overlays();
  ok(!strcmp(s_log, "C") && s_copy_x[0] == -1.0f && s_copy_x[1] == 1.0f, "fx_heat_force (DEV H0): one full copy, no draw");
  g_cfg_fx_heat_force = 0;
  /* ---- the noise gate texture ---- */
  { TGfxTex t = turok_fx_heat_noise_tex(); ok(t == 7 && s_tex_made == 1, "the noise texture is made once"); turok_fx_heat_noise_tex(); ok(s_tex_made == 1, "and reused"); }
  puts(fail ? "test_fx_heat(c): FAIL" : "test_fx_heat(c): PASS");
  return fail; }
'''
prog = prog.replace("%FX%", str(fx)).replace("%HEAT%", str(heat))
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-unused-function",
                        "-I" + str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:4000]); print("test_fx_heat: FAIL (build)"); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode: fail = 1
print("test_fx_heat: FAIL" if fail else "test_fx_heat: PASS")
sys.exit(1 if fail else 0)
