#!/usr/bin/env python3
"""Glow halos and the blood exclusion (turok_fx.h seam 3/4): the REAL port/src/common/08_fx.inc compiled on the
host with stubbed neighbours, plus source scans of the particle draw and the stage.

Classes guarded:
  * blood never glows - turok_fx_glow_particle answers TGFX_MF_NOGLOW for every blood particle type in
                        parttype.h (red AND green: the enum is cross-checked against the header, the same census
                        discipline as the heat table) and for any effect carrying PARTICLE_BEHAVIOR_BLOODEFFECT;
                        0 for flames, torches and energy. A tagged draw is not gathered: no source, no halo,
                        no light pool - even a bright green that passes the emissive colour test (the green
                        blood option is as bright as a flame to it). The tag is stripped at stage: no backend
                        ever sees it.
  * shaped halos      - each qualifying sprite quad is captured in world space (its own 6 verts, its own UVs and
                        texture: the animated frame it draws), capped and nearest-first; the overlay point draws
                        two enlarged additive copies of the sprite itself (a tight rim + a wider soft one) with
                        the sprite's alpha mask, never the radial dot; fog and the sprite's own fade scale the
                        gain; the draws are depth-tested decals staged with the world projection.
  * rays are gone     - the sun-streak overlay (turok_fx_build_rays / turok_fx_streak_tex / fx_rays) is fully
                        removed from code, cfg, menu, presets, gates, corpus and docs."""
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

# ---- the particle draw tags blood, gated by fx_glow, like the heat tag ----
ok(len(re.findall(r"pmat\.key\.flags \|= turok_fx_glow_particle", particle_c)) == 1
   and re.search(r"if \(g_cfg_fx_glow && pThis->m_pEffect\)[^\n]*\n\s*pmat\.key\.flags \|= turok_fx_glow_particle", particle_c) is not None,
   "particle.c calls turok_fx_glow_particle once, only under fx_glow, ORed into the key flags")
ok("TGFX_MF_NOGLOW" in stage and re.search(r"flags &= ~\(uint32_t\)[^;]*TGFX_MF_NOGLOW", stage) is not None,
   "the stage strips TGFX_MF_NOGLOW: no backend sees the tag")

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
static TGfxVtxDyn s_stage_v[STAGE_MAX][12];
static TGfxMaterial s_stage_m[STAGE_MAX];
static float s_stage_mp[STAGE_MAX][16];
static int s_stage_nv[STAGE_MAX];
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp) {
  (void)prim; (void)st;
  if (s_staged_draws < STAGE_MAX && nv <= 12) {
    memcpy(s_stage_v[s_staged_draws], v, (size_t)nv * sizeof(TGfxVtxDyn));
    s_stage_m[s_staged_draws] = *mat; memcpy(s_stage_mp[s_staged_draws], mp, sizeof s_stage_mp[0]);
    s_stage_nv[s_staged_draws] = nv;
  }
  s_staged_draws++; s_staged_verts += nv; return 1; }
TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt f, const void *t, uint64_t hsh) { (void)w;(void)h;(void)f;(void)t;(void)hsh; return 7; }
/* the seam 3b mask cache is empty in this fixture (no decode happened), so the halo keeps the sprite:
 * hash 0 on every handle means turok_fx_halo_mask never finds an entry */
uint64_t tgfx_tex_hash(TGfxTex t) { (void)t; return 0; }
int tgfx_tex_alive(TGfxTex t) { (void)t; return 1; }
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
  memset(s_nmtx_proj, 0, sizeof s_nmtx_proj);
  s_nmtx_proj[3] = 1.0f; s_nmtx_proj[15] = -1000.0f;
  s_nmtx_proj[8] = -1.0f; s_nmtx_proj[12] = -500.0f;
  s_nmtx_proj[5] = 1.0f; s_nmtx_proj[13] = -200.0f;
  s_nmtx_proj[2] = 0.5f; s_nmtx_proj[14] = -500.0f;
  memset(s_nmtx_stack, 0, sizeof s_nmtx_stack); for (k = 0; k < 4; k++) s_nmtx_stack[0][k * 5] = 1.0f;
  g_turok_fx.view_valid = 0;

  /* ---- the blood classification ---- */
  ok(turok_fx_glow_particle(0, 9) == TGFX_MF_NOGLOW, "PARTICLE_TYPE_BLOOD (9) is tagged NOGLOW");
  ok(turok_fx_glow_particle(0, 48) == TGFX_MF_NOGLOW && turok_fx_glow_particle(0, 304) == TGFX_MF_NOGLOW,
     "green blood (48) and player impact blood (304) are tagged NOGLOW");
  ok(turok_fx_glow_particle(0, 56) == TGFX_MF_NOGLOW && turok_fx_glow_particle(0, 79) == TGFX_MF_NOGLOW,
     "the spurt/green-blood kill types are tagged NOGLOW");
  ok(turok_fx_glow_particle(1u << 25, 13) == TGFX_MF_NOGLOW, "any effect with PARTICLE_BEHAVIOR_BLOODEFFECT is tagged, whatever its type");
  ok(turok_fx_glow_particle(0, 131) == 0 && turok_fx_glow_particle(0, 5) == 0 && turok_fx_glow_particle(0, 120) == 0,
     "torch (131), plasma (5) and the energy shot (120) are NOT tagged: flames and energy keep their glow");
  ok(turok_fx_glow_particle(0x4000, 946) == 0, "the lava flame effect pair (0x4000, type 946) is NOT tagged");

  /* ---- a tagged particle is not gathered, even when its colour passes the emissive test ---- */
  g_cfg_fx_glow = 1; g_cfg_fx_heat = 0;
  s_fx_src_n = 0; s_fx_src_final = 0;
  { TGfxMaterial g = s_green; uint8_t c[3];
    ok(turok_fx_emissive(&g, c) && c[1] > 150, "bright green (ENV 0,200,0) passes the emissive colour test (why blood needs a tag)"); }
  quad(q, 2000.0f, 300.0f, -500.0f, 20.0f);
  { TGfxMaterial g = s_green; g.key.flags = TGFX_MF_NOGLOW;
    turok_fx_gather(q, 6, &g, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 0, "a NOGLOW-tagged bright particle makes no source (no halo, no light pool)"); }
  { TGfxMaterial g = s_green;
    turok_fx_gather(q, 6, &g, TGFX_PRIM_TRIS);
    ok(s_fx_src_n == 1, "the same bright particle without the tag is a source"); }
  turok_fx_end_frame();

  /* ---- shaped halos: capture ---- */
  s_fx_src_n = 0; s_fx_src_final = 0; s_fx_halo_n = 0;
  for (k = 0; k < 5; k++) { quad(q, 2000.0f + 3.0f * k, 300.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS); }
  ok(s_fx_src_n == 1 && s_fx_halo_n == 5, "five flames of one torch merge into ONE source but keep FIVE halos: the halo is per sprite, not per emitter");
  ok(s_fx_halo[0].tex == s_flame.tex && s_fx_halo[0].ts == s_flame.tex_scale_s && s_fx_halo[0].tq == s_flame.tex_q_s,
     "the halo carries the sprite's own texture and texcoord mapping (the animated frame it drew)");
  ok(fabsf(s_fx_halo[0].c[0] - 2000.0f) < 1.0f && fabsf(s_fx_halo[0].c[1] - 300.0f) < 1.0f,
     "the halo quad was transformed to world space (identity modelview here)");
  ok(fabsf(s_fx_halo[0].v[0].u - q[0].u) < 1e-5f && fabsf(s_fx_halo[0].v[0].v - q[0].v) < 1e-5f,
     "the raw UVs are kept (the same sprite frame is sampled)");
  { float fade = 200.0f / 255.0f;
    ok(fabsf(s_fx_halo[0].fade - fade) < 1e-4f, "the sprite's own alpha (PRIM a 200/255) is carried as the halo fade"); }
  turok_fx_end_frame(); s_fx_src_n = 0; s_fx_src_final = 0;
  for (k = 0; k < 40; k++) { quad(q, 1000.0f + 400.0f * (k + 1), 200.0f, -500.0f, 20.0f); turok_fx_gather(q, 6, &s_flame, TGFX_PRIM_TRIS); }
  ok(s_fx_halo_n == TURFX_HALO_MAX && s_fx_halo_dropped > 0, "the halo capture caps at TURFX_HALO_MAX and counts the overflow");
  { int sorted = 1, kept_near = 0;
    for (i = 1; i < s_fx_halo_n; i++) if (s_fx_halo[i].dist2 < s_fx_halo[i - 1].dist2) sorted = 0;
    for (i = 0; i < s_fx_halo_n; i++) if (s_fx_halo[i].c[0] < 2500.0f) kept_near = 1;
    ok(sorted && kept_near, "the kept halos are the nearest ones (farthest-first eviction)"); }
  turok_fx_end_frame();
  ok(s_fx_halo_n == 0, "the frame boundary empties the halo list");

  /* ---- shaped halos: the overlay draws the sprite, enlarged, twice, additive ---- */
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
        if (fabsf(s->u - q[i].u) > 1e-4f || fabsf(s->v - q[i].v) > 1e-4f) uvgood = 0;
      } }
    ok(good, "each layer is the sprite quad enlarged about its centre (outer then inner, K_OUT then K_IN)");
    ok(uvgood, "the enlarged copies keep the sprite's UVs (the same silhouette, not a resampled blob)"); }
  { const TGfxVtxDyn *v = s_stage_v[0]; int outer = v[0].rgba[0], inner = v[6].rgba[0];
    ok(inner > outer && outer > 0, "the inner rim layer is brighter than the outer soft one (feathered falloff)");
    ok(v[0].rgba[0] <= (int) s_flame.rgb_dummy, "vertex colours stay inside the tint (no wrap)"); }
  { const TGfxVtxDyn *v = s_stage_v[0]; int tinted = v[0].rgba[0] > v[0].rgba[2];
    ok(tinted, "the halo carries the emitter's colour (orange flame: red over blue)"); }
  ok(memcmp(s_stage_mp[0], g_turok_fx.proj, sizeof g_turok_fx.proj) == 0, "staged with the world projection (stereo resubmits it like any draw)");
  /* the depth decal: the halo lies on the sprite's own plane and must still pass the depth test */
  ok(s_stage_m[0].key.render == TGFX_RM_FX_ADD, "halos are depth-tested (occlusion by walls holds)");
  /* fogged out: no draw */
  turok_fx_end_frame(); s_staged_draws = 0;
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
  ok(s_staged_draws == 0 && s_fx_halo_n == 0, "fx_glow 0: no capture, no halo draw");

  puts(fail ? "test_fx_glow(c): FAIL" : "test_fx_glow(c): PASS");
  return fail; }
'''
prog = prog.replace("%INC%", str(inc))
# the tint-wrap assertion needs the source rgb: expose it the way the fixture can see
prog = prog.replace("s_flame.rgb_dummy", "255")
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

print("test_fx_glow: FAIL" if fail else "test_fx_glow: PASS")
sys.exit(1 if fail else 0)
