/* === 08_fx.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The graphics-effects seams (port/include/turok_fx.h): the player toggles, the per-frame FX input
 * block, the water-surface classification and its per-draw side table, the source list and the overlay
 * point. Every entry point returns at once while its toggle is 0, and nothing here writes game state.
 * Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"
#include <math.h>

/* The toggles themselves are config.c's (the fx_* rows). */

static int turok_fx_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
void turok_fx_sanitize(void)
{
    g_cfg_fx_water   = turok_fx_clampi(g_cfg_fx_water, 0, 1);
    g_cfg_fx_glow    = turok_fx_clampi(g_cfg_fx_glow, 0, 2);
    g_cfg_fx_rays    = turok_fx_clampi(g_cfg_fx_rays, 0, 2);
    g_cfg_fx_shadows = turok_fx_clampi(g_cfg_fx_shadows, 0, 1);
}

TurokFxFrame g_turok_fx;
/* The sky stays valid for one frame boundary: a frame's draws can replay before that frame's DrawSky has
 * published (the game submits several tasks per frame), and they then reflect the previous frame's sky. */
static int s_fx_sky_fresh;
const TurokFxWaterDraw *g_turok_fx_water_cur;

/* ============================ seam 1: the per-frame input block ============================
 * The sky plane lives in CScene__DrawSky's statics, so the game hands it over once per frame from the
 * end of DrawSky (only while an effect that reads it is on). The world projection is taken here, where
 * the sky's identity modelview makes the composed MP the projection itself. */
void turok_fx_sky_publish(const TGfxMaterial *mat, float scroll_x, float scroll_z, float height, float far_clip)
{
    TurokFxFrame *f = &g_turok_fx;
    if (!mat || mat->tex == TGFX_NULL || !(far_clip > 0.0f)) return;
    f->sky_tex = mat->tex;
    f->sky_ts = mat->tex_scale_s;
    f->sky_tt = mat->tex_scale_t;
    f->sky_h = height;
    f->sky_scroll[0] = scroll_x;
    f->sky_scroll[1] = scroll_z;
    f->sky_k = 16384.0f / far_clip;
    /* G_CC_MODULATERGB draws the texel times a white shade; the intensity skies (PSEUDOCOLOR) colour the
     * texel by ENV over a black base, so ENV is the colour a reflection of them carries. */
    if (mat->key.combine == TGFX_CC_MODULATERGB) {
        f->sky_tint[0] = f->sky_tint[1] = f->sky_tint[2] = 1.0f;
    } else {
        f->sky_tint[0] = (float) mat->env[0] * (1.0f / 255.0f);
        f->sky_tint[1] = (float) mat->env[1] * (1.0f / 255.0f);
        f->sky_tint[2] = (float) mat->env[2] * (1.0f / 255.0f);
    }
    memcpy(f->proj, s_nmtx_proj, sizeof f->proj);
    if (!f->view_valid) { turok_fx_game_view(f); f->view_valid = 1; }
    f->sky_valid = 1;
    s_fx_sky_fresh = 1;
}

/* The sky texcoord of a world point on the top sky layer, as CScene__DrawSky builds it:
 *   raw = (p.xz - 0.5 * eye.xz + scroll) * sky_k,   uv = raw * sky_ts (the material's scale)
 * so uv = p.xz * a + b. The integer part of the eye's own uv is removed from b: the texture repeats, and
 * it keeps the numbers a vertex shader handles small (f24 on the PICA). */
void turok_fx_sky_affine(float pad_s, float pad_t, int flip_v, float out[4])
{
    const TurokFxFrame *f = &g_turok_fx;
    float as = f->sky_k * f->sky_ts * pad_s, at = f->sky_k * f->sky_tt * pad_t;
    float bs = (f->sky_scroll[0] - 0.5f * f->eye[0]) * as;
    float bt = (f->sky_scroll[1] - 0.5f * f->eye[2]) * at;
    float es = f->eye[0] * as + bs, et = f->eye[2] * at + bt;   /* the eye's own uv */
    bs -= floorf(es);
    bt -= floorf(et);
    if (flip_v) { at = -at; bt = 1.0f - bt; }
    out[0] = as; out[1] = at; out[2] = bs; out[3] = bt;
}

/* ============================ seam 2: the water surface ============================
 * A water surface is a translucent world section that is flat in world space. The classification runs
 * where the draw is staged (the one place both backends' draws pass through), only while fx_water is on,
 * and marks the record's material with TGFX_MF_WATER. The section's object->world rows and the world
 * projection go to a small per-frame side table, read back in stream order at replay. */
#define TURFX_WATER_MAX 64
static TurokFxWaterDraw s_fx_water[TURFX_WATER_MAX];
static uint32_t         s_fx_water_idx[TURFX_WATER_MAX];   /* the record index each entry belongs to */
static int              s_fx_water_n, s_fx_water_cursor;
static unsigned         s_fx_water_drawn, s_fx_water_refused;

static int turok_fx_is_xlu_world(unsigned rm)
{
    switch (rm) {
        case TGFX_RM_PASS_XLU_SURF: case TGFX_RM_FOG_SHADE_A_XLU_SURF: case TGFX_RM_PASS_ZB_XLU_SURF:
        case TGFX_RM_FOG_SHADE_A_XLU_SURF_ZUPD: case TGFX_RM_XLU_INTER: case TGFX_RM_XLU_SURF:
            return 1;
        default:
            return 0;
    }
}

/* Called for a staged (not culled) mesh draw while fx_water is on. `mv` is the draw's modelview (object ->
 * world: the projection carries the camera) in the interpreter's row-vector layout, M[i][j] = mv[i*4+j]. */
static void turok_fx_water_stage(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv)
{
    const float *mn, *mx;
    float ex, ey, ez, wx, wy, wz, big;
    int i;
    if (!turok_fx_is_xlu_world(mat->key.render)) return;
    if (!tgfx_mesh_bounds(m, &mn, &mx)) return;
    ex = mx[0] - mn[0]; ey = mx[1] - mn[1]; ez = mx[2] - mn[2];
    /* the world-space extents of the object box (absolute row sums) */
    wx = fabsf(mv[0]) * ex + fabsf(mv[4]) * ey + fabsf(mv[8]) * ez;
    wy = fabsf(mv[1]) * ex + fabsf(mv[5]) * ey + fabsf(mv[9]) * ez;
    wz = fabsf(mv[2]) * ex + fabsf(mv[6]) * ey + fabsf(mv[10]) * ez;
    big = wx > wz ? wx : wz;
    if (big < 64.0f || wy > 0.05f * big + 2.0f) return;   /* small, or not flat: not a water surface */
    if (s_fx_water_n >= TURFX_WATER_MAX) { s_fx_water_refused++; return; }
    for (i = 0; i < 3; i++) {
        s_fx_water[s_fx_water_n].model[i][0] = mv[0 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][1] = mv[1 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][2] = mv[2 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][3] = mv[3 * 4 + i];
    }
    memcpy(s_fx_water[s_fx_water_n].proj, s_nmtx_proj, sizeof s_nmtx_proj);
    s_fx_water_idx[s_fx_water_n] = idx1;
    s_fx_water_n++;
    mat->key.flags |= TGFX_MF_WATER;
}

/* Replay side: the side-table entry of water record `idx1`. Records replay in index order and entries
 * were appended in index order, so a cursor finds it; a record with no entry gets NULL. */
static void turok_fx_water_replay(uint32_t idx1)
{
    while (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] < idx1) s_fx_water_cursor++;
    if (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] == idx1) {
        g_turok_fx_water_cur = &s_fx_water[s_fx_water_cursor];
        s_fx_water_drawn++;
    } else {
        g_turok_fx_water_cur = NULL;
    }
}

/* ============================ the frame boundary ============================ */
static void turok_fx_end_frame(void)
{
    g_turok_fx.sky_valid = s_fx_sky_fresh;
    s_fx_sky_fresh = 0;
    g_turok_fx.view_valid = 0;
    g_turok_fx_water_cur = NULL;
    s_fx_water_n = 0;
    s_fx_water_cursor = 0;
}

/* ============================ seam 3/4: sources and overlays ============================
 * (filled in by the glow, god-ray and shadow steps) */
int turok_fx_sources(const TurokFxSource **out) { if (out) *out = NULL; return 0; }
void turok_fx_stage_overlays(void) { }
