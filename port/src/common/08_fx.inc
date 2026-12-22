/* === 08_fx.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The graphics-effects seams (port/include/turok_fx.h): the player toggles, the per-frame FX input
 * block, the water-surface classification and its per-draw side table, the source list and the overlay
 * point. Every entry point returns at once while its toggle is 0, and nothing here writes game state.
 * Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"
#include <math.h>

/* The toggles themselves are config.c's (the fx_* rows). */

static int turok_fx_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
/* The glints (fx_water_warp 2) exist on the GL program only: the PICA has no path for them, so the 3DS menu and
 * settings stop at 1 (a PC turok.cfg with 2 reads as 1 there). */
int turok_fx_water_warp_max(void)
{
#if defined(PLATFORM_3DS)
    return 1;
#else
    return 2;
#endif
}
void turok_fx_sanitize(void)
{
    g_cfg_fx_water   = turok_fx_clampi(g_cfg_fx_water, 0, 2);
    g_cfg_fx_glow    = turok_fx_clampi(g_cfg_fx_glow, 0, 2);
    g_cfg_fx_shadows = turok_fx_clampi(g_cfg_fx_shadows, 0, 1);
    g_cfg_fx_sunlight = turok_fx_clampi(g_cfg_fx_sunlight, 0, TURFX_SUNLIGHT_MAX);
    g_cfg_fx_heat    = turok_fx_clampi(g_cfg_fx_heat, 0, 3);
    g_cfg_fx_grass   = turok_fx_clampi(g_cfg_fx_grass, 0, 2);
    g_cfg_fx_water_warp = turok_fx_clampi(g_cfg_fx_water_warp, 0, turok_fx_water_warp_max());
}

/* The presets, one row each: water, glow, shadows, heat, sunlight, grass, water warp. Sunlight is a load-time
 * bake (seam 5): a preset that changes it shows from the next level load on, like the row itself; grass builds its
 * shell meshes as the cart decompresses sections, so it is complete from the next level load on too. Grass is off at
 * low (the low preset is the Old-3DS-safe set: grass adds a record per grass section and up to four shells of fill),
 * low at medium (2 shells, near), high at high (4 shells, the wider range, wind). Water is the sky plane (1) at medium
 * and the scene reflection (2, C+A) with the near-field warp (1) at high; the glints (warp 2) are PC-only and in no
 * preset. */
#define TURFX_PRESET_COLS 7
static const signed char s_fx_preset_rows[4][TURFX_PRESET_COLS] = {
    { 0, 0, 0, 0, 0, 0, 0 },                       /* off */
    { 0, 0, 1, 1, 0, 0, 0 },                       /* low: sun shadows + heat patches */
    { 1, 0, 1, 2, 1, 1, 0 },                       /* medium: low + water + heat curtains + sunlight low + grass low */
    { 2, 2, 1, 3, TURFX_SUNLIGHT_MAX, 2, 1 },      /* high: every effect at its top level (water: the scene + the warp) */
};
int turok_fx_preset_get(void)
{
    const int cur[TURFX_PRESET_COLS] = { g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows,
                                         g_cfg_fx_heat, g_cfg_fx_sunlight, g_cfg_fx_grass, g_cfg_fx_water_warp };
    int p, k;
    for (p = 0; p < 4; p++) {
        for (k = 0; k < TURFX_PRESET_COLS && cur[k] == s_fx_preset_rows[p][k]; k++) {}
        if (k == TURFX_PRESET_COLS) return p;
    }
    return TURFX_PRESET_CUSTOM;
}
void turok_fx_preset_apply(int p)
{
    if (p < TURFX_PRESET_OFF || p > TURFX_PRESET_HIGH) return;
    g_cfg_fx_water    = s_fx_preset_rows[p][0];
    g_cfg_fx_glow     = s_fx_preset_rows[p][1];
    g_cfg_fx_shadows  = s_fx_preset_rows[p][2];
    g_cfg_fx_heat     = s_fx_preset_rows[p][3];
    g_cfg_fx_sunlight = s_fx_preset_rows[p][4];
    g_cfg_fx_grass    = s_fx_preset_rows[p][5];
    g_cfg_fx_water_warp = s_fx_preset_rows[p][6];
}
int turok_fx_preset_next(void)
{
    const int cur = turok_fx_preset_get();
    const int next = (cur == TURFX_PRESET_CUSTOM || cur == TURFX_PRESET_HIGH) ? TURFX_PRESET_OFF : cur + 1;
    turok_fx_preset_apply(next);
    return next;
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
    if (!mat || mat->tex == TGFX_NULL || !TURFX_LT(0.0f, far_clip)) return;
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
    bs -= (float) turok_fx_f2i(es);   /* whole repeats removed (nearest, not floor: the texture repeats, and */
    bt -= (float) turok_fx_f2i(et);   /* the eye's own uv lands in [-0.5, 0.5]); no floorf, no vcvt (9c R2/R6) */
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
static float            s_fx_water_box[TURFX_WATER_MAX][5]; /* world x0, z0, x1, z1 and the water height (seam 2b) */
static int              s_fx_water_n, s_fx_water_cursor;
static unsigned         s_fx_water_drawn, s_fx_water_refused;

_Static_assert(TGFX_RM_COUNT <= 32, "the render-mode masks are one word");
static int turok_fx_wrefl_assign(int entry, TGfxMesh m, const float b[5], const float *mv);   /* common/09_fxwater.inc */
static int turok_fx_is_xlu_world(unsigned rm) { return rm < 32u && ((TURFX_XLU_WORLD_MASK >> rm) & 1u); }

/* Called for a staged (not culled) mesh draw while fx_water is on. `mv` is the draw's modelview (object ->
 * world: the projection carries the camera) in the interpreter's row-vector layout, M[i][j] = mv[i*4+j]. */
static __attribute__((noinline)) void turok_fx_water_stage(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv)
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
    big = TURFX_LT(wz, wx) ? wx : wz;
    if (TURFX_LT(big, 64.0f) || TURFX_LT(0.05f * big + 2.0f, wy)) return;   /* small, or not flat: not water */
    if (s_fx_water_n >= TURFX_WATER_MAX) { s_fx_water_refused++; return; }
    for (i = 0; i < 3; i++) {
        s_fx_water[s_fx_water_n].model[i][0] = mv[0 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][1] = mv[1 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][2] = mv[2 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][3] = mv[3 * 4 + i];
    }
    memcpy(s_fx_water[s_fx_water_n].proj, s_nmtx_proj, sizeof s_nmtx_proj);
    s_fx_water_idx[s_fx_water_n] = idx1;
    if (g_cfg_fx_water >= 2 || g_cfg_fx_water_warp) {
        /* the scene reflection / the surface warp (seam 2b): the box and height of the surface; the draw itself stays
         * plain, its group's reflection is one draw staged at the overlay point (09_fxwater.inc) */
        const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
        const float px = cx * mv[0] + cy * mv[4] + cz * mv[8] + mv[12];
        const float py = cx * mv[1] + cy * mv[5] + cz * mv[9] + mv[13];
        const float pz = cx * mv[2] + cy * mv[6] + cz * mv[10] + mv[14];
        float *b = s_fx_water_box[s_fx_water_n];
        b[0] = px - 0.5f * wx; b[1] = pz - 0.5f * wz; b[2] = px + 0.5f * wx; b[3] = pz + 0.5f * wz; b[4] = py;
        if (!turok_fx_wrefl_assign(s_fx_water_n, m, b, mv)) return;   /* no water pool under it: not water */
        s_fx_water_n++;
        return;
    }
    s_fx_water_n++;
    mat->key.flags |= TGFX_MF_WATER;
}

/* Replay side: the side-table entry of water record `idx1`. Records replay in index order and entries
 * were appended in index order, so a cursor finds it; a record with no entry gets NULL. */
static __attribute__((noinline)) void turok_fx_water_replay(uint32_t idx1)
{
    while (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] < idx1) s_fx_water_cursor++;
    if (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] == idx1) {
        g_turok_fx_water_cur = &s_fx_water[s_fx_water_cursor];
        s_fx_water_drawn++;
    } else {
        g_turok_fx_water_cur = NULL;
    }
}

/* ============================ seam 3: the per-frame source list ============================
 * Bright emitters gathered from the frame's staged particle billboards (the one place every particle,
 * near or far, passes through), merged per emitter, nearest first, capped. Classification is data, not
 * behaviour bits: the torch and brazier flames carry no emissive flag (DESIGN census), so a particle is a
 * source when its colour pair is bright and saturated. A particle's colour runs from ENV (texel 0) to
 * PRIM (texel 1) under G_CC_ROB_PSEUDOCOLOR_PRIMALPHA; the flames measured at warps 2046/2766 draw
 * PRIM 255,255,255 over ENV 247,203,0, the smoke and dust 173,173,156 / 140,139,113 and 215,210,174 /
 * 114,114,86. Fire, plasma and energy pass; smoke, dust, blood (dark) and grey debris do not. */
static TurokFxSource s_fx_src[TURFX_SRC_MAX];
static float         s_fx_src_r2[TURFX_SRC_MAX];   /* squared radius while merging */
static float         s_fx_src_p2[TURFX_SRC_MAX];   /* the largest single particle's squared radius */
static int           s_fx_src_n;
static unsigned      s_fx_src_seen, s_fx_src_dropped;
/* The velocity of the shot particle being staged: the heat table (turok_fx_heat_particle, 09_fxheat.inc) writes
 * it when it tags a shot, and the gather of that same particle's draw, the next thing particle.c does, reads it
 * (only for a TGFX_MF_HEATSHOT material, which only that table call sets). */
static float         s_fx_shot_vel[3];

static __attribute__((noinline)) void turok_fx_view_now(void)
{
    if (g_turok_fx.view_valid) return;
    memcpy(g_turok_fx.proj, s_nmtx_proj, sizeof g_turok_fx.proj);
    turok_fx_game_view(&g_turok_fx);
    g_turok_fx.view_valid = 1;
}

/* Blood never glows (owner: killing an enemy must not light up the room). The particle draw tags a blood
 * particle's material while fx_glow is on (particle.c); the gather below skips tagged draws; the stage strips
 * the tag like the heat tags, so no backend sees it. The type numbers are parttype.h's PARTICLE_TYPE_* — the
 * same census discipline as the heat table, cross-checked by tools/test_fx_glow.py — and the flag is
 * parttype.h's PARTICLE_BEHAVIOR_BLOODEFFECT (1 << 25), which marks the effects that follow the blood option
 * (red or green). Red blood is usually too dark for the emissive test anyway; GREEN blood is not: a bright
 * green passes it exactly like a flame, which is why the exclusion is by identity, not by colour. */
enum { FXG_PT_BLOOD = 9, FXG_PT_GREENBLOOD = 48,
       FXG_PT_SPURT_BLOOD = 51, FXG_PT_GUSH_BLOOD = 52, FXG_PT_FOUNTAIN_BLOOD = 53,
       FXG_PT_ARTERIAL_BLOOD = 55, FXG_PT_SPURT_GBLOOD = 56, FXG_PT_GUSH_GBLOOD = 57,
       FXG_PT_FOUNTAIN_GBLOOD = 58, FXG_PT_ARTERIAL_GBLOOD = 59,
       FXG_PT_KNIFE_L_BLOOD = 60, FXG_PT_KNIFE_L_GBLOOD = 61,
       FXG_PT_KNIFE_R_BLOOD = 63, FXG_PT_KNIFE_R_GBLOOD = 64,
       FXG_PT_KNIFE_F_BLOOD = 66, FXG_PT_KNIFE_F_GBLOOD = 67,
       FXG_PT_TOMAHAWK_L_BLOOD = 69, FXG_PT_TOMAHAWK_L_GBLOOD = 70,
       FXG_PT_TOMAHAWK_R_BLOOD = 72, FXG_PT_TOMAHAWK_R_GBLOOD = 73,
       FXG_PT_TOMAHAWK_F_BLOOD = 75, FXG_PT_TOMAHAWK_F_GBLOOD = 76,
       FXG_PT_KT_FATAL_BLOOD = 78, FXG_PT_KT_FATAL_GBLOOD = 79,
       FXG_PT_PLAYER_IMPACT_BLOOD = 304 };
#define FXG_BLOOD_EFFECT_FLAG (1u << 25)     /* parttype.h PARTICLE_BEHAVIOR_BLOODEFFECT */
uint32_t turok_fx_glow_particle(uint32_t fl, int type)
{
    if (fl & FXG_BLOOD_EFFECT_FLAG) return TGFX_MF_NOGLOW;
    switch (type) {
    case FXG_PT_BLOOD: case FXG_PT_GREENBLOOD:
    case FXG_PT_SPURT_BLOOD: case FXG_PT_GUSH_BLOOD: case FXG_PT_FOUNTAIN_BLOOD: case FXG_PT_ARTERIAL_BLOOD:
    case FXG_PT_SPURT_GBLOOD: case FXG_PT_GUSH_GBLOOD: case FXG_PT_FOUNTAIN_GBLOOD: case FXG_PT_ARTERIAL_GBLOOD:
    case FXG_PT_KNIFE_L_BLOOD: case FXG_PT_KNIFE_L_GBLOOD: case FXG_PT_KNIFE_R_BLOOD: case FXG_PT_KNIFE_R_GBLOOD:
    case FXG_PT_KNIFE_F_BLOOD: case FXG_PT_KNIFE_F_GBLOOD:
    case FXG_PT_TOMAHAWK_L_BLOOD: case FXG_PT_TOMAHAWK_L_GBLOOD: case FXG_PT_TOMAHAWK_R_BLOOD: case FXG_PT_TOMAHAWK_R_GBLOOD:
    case FXG_PT_TOMAHAWK_F_BLOOD: case FXG_PT_TOMAHAWK_F_GBLOOD:
    case FXG_PT_KT_FATAL_BLOOD: case FXG_PT_KT_FATAL_GBLOOD:
    case FXG_PT_PLAYER_IMPACT_BLOOD:
        return TGFX_MF_NOGLOW;
    default:
        return 0;
    }
}

/* 1 = an emissive particle; its source colour in rgb (a quarter PRIM, three quarters ENV). */
static int turok_fx_emissive(const TGfxMaterial *m, uint8_t rgb[3])
{
    int mx, mn, k;
    if (m->key.render != TGFX_RM_ZB_CLD_SURF || m->key.combine != TGFX_CC_PSEUDOCOLOR_PRIMALPHA) return 0;
    if (m->prim[3] < 24) return 0;                            /* a particle that has faded out */
    mx = mn = m->env[0];
    for (k = 1; k < 3; k++) { if (m->env[k] > mx) mx = m->env[k]; if (m->env[k] < mn) mn = m->env[k]; }
    if (mx < 160 || mx - mn < 96) return 0;                   /* dim, or grey: smoke, dust, debris */
    for (k = 0; k < 3; k++) rgb[k] = (uint8_t) (((int) m->prim[k] + 3 * (int) m->env[k]) >> 2);
    return 1;
}

/* The shaped halo of one glowing sprite (owner ruling 2026-12-22: the halo is the sprite's own silhouette
 * enlarged and feathered, additive through the sprite's alpha mask — never a radial blob). Captured at the
 * gather, the one place the sprite's own vertices, texture and texcoord mapping are in hand: the halo draws
 * the same sprite frame, so an animated flame gets an animated halo. World-space (the modelview applied),
 * capped and nearest-first like the sources; the sprite's own alpha (PRIM a) rides along as `fade`, so a
 * particle that fades out fades its halo with it. The halo is per SPRITE; the source list is per merged
 * emitter — one torch is one source but a halo per flame particle. */
typedef struct {
    TGfxVtxDyn v[6];              /* the sprite's own quad, world space, raw UVs kept */
    float   c[3];                 /* world centre */
    float   r2;                   /* squared world radius (the gather's, modelview scale applied) */
    float   dist2;                /* squared distance to the eye (the draw order and the cap's eviction key) */
    float   fade;                 /* the sprite's own alpha, 0..1 (PRIM a / 255) */
    TGfxTex tex;                  /* the sprite's own texture (its animated frame) */
    float   ts, tt, tq, tu;       /* the sprite's tex_scale / tex_q: the silhouette matches the sprite */
    uint8_t rgb[3];               /* the emitter colour (the emissive pair, as gathered) */
} TurokFxHalo;
#define TURFX_HALO_MAX 24
static TurokFxHalo  s_fx_halo[TURFX_HALO_MAX];
static int          s_fx_halo_n;
static unsigned     s_fx_halo_dropped;      /* overflow attempts since boot (the [fx] log line) */
static __attribute__((noinline)) void turok_fx_halo_capture(const TGfxVtxDyn *v, const float *M,
                                                            const TGfxMaterial *mat, const float w[3],
                                                            float r2, const uint8_t rgb[3])
{
    const float ex = w[0] - g_turok_fx.eye[0], ey = w[1] - g_turok_fx.eye[1], ez = w[2] - g_turok_fx.eye[2];
    const float d2 = ex * ex + ey * ey + ez * ez;
    TurokFxHalo *h;
    int i, far_i = 0;
    if (s_fx_halo_n < TURFX_HALO_MAX) {
        h = &s_fx_halo[s_fx_halo_n++];
    } else {                                                        /* full: replace the farthest if this is nearer */
        for (i = 1; i < TURFX_HALO_MAX; i++) if (TURFX_LT(s_fx_halo[far_i].dist2, s_fx_halo[i].dist2)) far_i = i;
        s_fx_halo_dropped++;
        if (TURFX_LE(s_fx_halo[far_i].dist2, d2)) return;
        h = &s_fx_halo[far_i];
    }
    for (i = 0; i < 6; i++) {
        const TGfxVtxDyn *p = &v[i];
        TGfxVtxDyn *o = &h->v[i];
        o->x = p->x * M[0] + p->y * M[4] + p->z * M[8]  + M[12];
        o->y = p->x * M[1] + p->y * M[5] + p->z * M[9]  + M[13];
        o->z = p->x * M[2] + p->y * M[6] + p->z * M[10] + M[14];
        o->u = p->u; o->v = p->v;                                   /* raw UVs: the same sprite frame is sampled */
    }
    h->c[0] = w[0]; h->c[1] = w[1]; h->c[2] = w[2];
    h->r2 = r2; h->dist2 = d2;
    h->fade = (float) mat->prim[3] * (1.0f / 255.0f);
    h->tex = mat->tex;
    h->ts = mat->tex_scale_s; h->tt = mat->tex_scale_t;
    h->tq = mat->tex_q_s; h->tu = mat->tex_q_t;
    h->rgb[0] = rgb[0]; h->rgb[1] = rgb[1]; h->rgb[2] = rgb[2];
}

/* ---- seam 3b: the halo mask cache (sprites whose shape is in RGB, not in alpha) ----
 * The shaped halo masks by the sprite's own alpha (MODULATERGBA). That is right for the graded-alpha
 * flames and wrong for the star/sparkle sprites: the boss-death sparkles (the +3 halo draws of the
 * warp 3490 cinecam capture, CAPF 1400) are 64x64 CI4_IA frames whose IA16 palette carries the
 * shape in the INTENSITY and leaves alpha a weak core (measured on the decoded bytes: alpha max 204,
 * mean 13/255, and NOT ONE texel with alpha more than 24 over its luminance -- alpha is a strict
 * subset of the RGB shape, and the RGB background is black: lmin == 0). Masking those halos by alpha
 * multiplied the star by ~0: the ON/OFF capture diff was pure black while the [fx] log counted the
 * draws. The union mask max(alpha, luminance) is the sprite's shape for those (soft, never a
 * rectangle -- the shape itself has soft edges on black), and it equals alpha for the graded-alpha
 * flames (their |a - lum| <= 24 everywhere), so a flame's soft alpha silhouette is untouched -- and
 * it keeps the existing path: no mask texture, no look change, the published flame captures hold.
 *
 * The mask is derived at texture creation -- the one place the CPU texels exist (the backends keep
 * only the GPU image): textload.c hands every decoded texture here (cold: once per unique content).
 * A texture whose RGB adds shape beyond alpha (frac(lum > a + 24) > 1/20 -- the star frames measure
 * 0.24, every graded-alpha sprite measured measures 0.000) gets its mask bytes cached, one byte per
 * texel (<= 4 KB); the GPU texture (white, the mask in alpha: MODULATERGBA then multiplies the tint
 * by the mask on the alpha pipe and by 1 on RGB) is uploaded lazily at the first halo that needs it
 * and pinned to this cache (owner NULL, like the dot). Entries are keyed by the source's content
 * hash and swept when the source dies -- a level reset releases its textures with their cart block,
 * and the next level's first texture decode sweeps the dead entries. No per-frame work, no
 * allocation on the halo path (the upload scratch is static). */
#define FXGM_MAX     24                              /* masked textures at once (each <= 4 KB of bits) */
#define FXGM_MARGIN  24                              /* |a - lum| within this is the same shape (9 % of 255) */
#define FXGM_TEXELS  4096                            /* particle sprites only (every retail texture is <= 64x64) */
#define FXGM_HASH_SALT 0x66785f6d61736b31ULL        /* "fx_mask1": the mask's hash, distinct from its source's */
typedef struct {
    uint64_t hash;                  /* the SOURCE texture's content hash (0 = free entry) */
    TGfxTex  src;                   /* the handle it was made for */
    TGfxTex  mask;                  /* the uploaded mask texture (TGFX_NULL until first use) */
    uint8_t *bits;                  /* w*h bytes: max(alpha, luminance) */
    uint16_t w, h;
} FxgMask;
static FxgMask  s_fxgm[FXGM_MAX];
static unsigned s_fxgm_dropped;     /* useful textures refused for want of a slot (the [fx] log) */
static unsigned s_fxgm_uploads;     /* mask textures uploaded (the [fx] log's masks=) */
static uint8_t  s_fxgm_rgba[FXGM_TEXELS * 4];   /* the upload scratch: cold path, main thread, not re-entered */

static int fxgm_lum(const uint8_t *p) { return (p[0] * 77 + p[1] * 150 + p[2] * 28) >> 8; }

/* The entry of a source content hash, or NULL. */
static FxgMask *fxgm_find(uint64_t hash)
{
    int i;
    for (i = 0; i < FXGM_MAX; i++) if (s_fxgm[i].hash == hash) return &s_fxgm[i];
    return NULL;
}

/* Retire an entry whose source outlived it (the level-reset path: textures die with their cart block). */
static void fxgm_drop(FxgMask *e)
{
    if (e->mask != TGFX_NULL) tgfx_tex_release(e->mask);
    free(e->bits);
    memset(e, 0, sizeof *e);
}

/* 1 when the decoded image carries shape in RGB that its alpha does not cover. Integer only
 * (9c R2/R3/R11: no float compare, no runtime divide -- the 5 % test is a multiply). */
static int fxgm_needs_mask(const uint8_t *rgba, int n)
{
    int i, over = 0;
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        if (fxgm_lum(p) > (int) p[3] + FXGM_MARGIN) over++;
    }
    return over * 20 > n;           /* > 5 % of the texels (the star frames: 24 %; flames: 0 %) */
}

void turok_fx_tex_created(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t content_hash)
{
    FxgMask *e;
    int i, n, slot;
    if (!tex || !rgba || content_hash == 0 || w <= 0 || h <= 0) return;
    for (i = 0; i < FXGM_MAX; i++) {          /* sweep: a level reset died its textures */
        FxgMask *x = &s_fxgm[i];
        if (x->hash && !(tgfx_tex_alive(x->src) && tgfx_tex_hash(x->src) == x->hash)) fxgm_drop(x);
    }
    n = w * h;
    if (n > FXGM_TEXELS) return;              /* particle sprites only */
    if (fxgm_find(content_hash)) return;      /* the same content again: the bits would be identical */
    if (!fxgm_needs_mask(rgba, n)) return;    /* alpha already carries the shape (the flames) */
    for (slot = 0; slot < FXGM_MAX; slot++) if (!s_fxgm[slot].hash) break;
    if (slot == FXGM_MAX) { s_fxgm_dropped++; return; }
    e = &s_fxgm[slot];
    e->bits = (uint8_t *) malloc((size_t) n);
    if (!e->bits) return;
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        int l = fxgm_lum(p);
        e->bits[i] = (uint8_t) (l > (int) p[3] ? l : p[3]);   /* the union mask: max(alpha, luminance) */
    }
    e->hash = content_hash; e->src = tex; e->mask = TGFX_NULL;
    e->w = (uint16_t) w; e->h = (uint16_t) h;
}

/* The halo mask texture of a source texture, or TGFX_NULL when the source's own alpha already shapes
 * the halo (then the halo keeps drawing the sprite itself). Cold on first use, a handle read after. */
static __attribute__((noinline)) TGfxTex turok_fx_halo_mask(TGfxTex src)
{
    uint64_t hash = tgfx_tex_hash(src);
    FxgMask *e = hash ? fxgm_find(hash) : NULL;
    const void *owner;
    int i, n;
    if (!e) return TGFX_NULL;
    if (!(tgfx_tex_alive(e->src) && tgfx_tex_hash(e->src) == e->hash)) { fxgm_drop(e); return TGFX_NULL; }
    if (e->mask == TGFX_NULL || !tgfx_tex_alive(e->mask)) {
        n = (int) e->w * (int) e->h;
        for (i = 0; i < n; i++) {               /* white with the mask in alpha */
            uint8_t *p = &s_fxgm_rgba[(size_t) i * 4];
            p[0] = p[1] = p[2] = 255; p[3] = e->bits[i];
        }
        owner = s_cur_owner;
        s_cur_owner = NULL;                     /* pinned to this cache, owned by no block (like the dot) */
        e->mask = tgfx_tex_create(e->w, e->h, TGFX_TF_RGBA32, s_fxgm_rgba, e->hash ^ FXGM_HASH_SALT);
        s_cur_owner = owner;
        if (e->mask != TGFX_NULL) s_fxgm_uploads++;
    }
    return e->mask;
}

/* 1/n (float) and ceil(2^32/n) for n = 2..255, made once: the gather's running means divide by a table.
 * floor(x * ceil(2^32/n) / 2^32) == x / n exactly for x < 2^16 (x * n < 2^32), which the colour sums are. */
static float    s_fx_inv[256];
static uint32_t s_fx_inv32[256];
static __attribute__((noinline)) void turok_fx_inv_init(void)
{
    int n;
    for (n = 1; n < 256; n++) {
        s_fx_inv[n] = 1.0f / (float) n;
        s_fx_inv32[n] = n > 1 ? (uint32_t) ((0x100000000ULL + (uint64_t) n - 1u) / (uint64_t) n) : 0xFFFFFFFFu;
    }
}

/* Called for every staged dynamic draw while fx_glow or fx_heat is on. A particle is one textured quad (6
 * vertices), drawn through the modelview on top of the native stack. Its kinds: GLOW|LIGHT for an emissive
 * colour pair (fx_glow), HEAT for a particle the game tagged from the heat table (fx_heat). Sources merge only
 * with sources that share a kind, so one effect's toggle never moves the other effect's sources. An emissive
 * quad is also captured for the shaped halo (turok_fx_halo_capture): the halo is per sprite, the source per
 * merged emitter. */
static __attribute__((noinline)) void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim)
{
    const float *M;
    float c[3], w[3], r2 = 0.0f, sc2, d2;
    uint8_t rgb[3], kinds = 0;
    int i, j, far_i;
    if (prim != TGFX_PRIM_TRIS || nv != 6 || !mat) return;
    if (!s_fx_inv32[2]) turok_fx_inv_init();
    if (g_cfg_fx_heat && (mat->key.flags & TGFX_MF_HEATSRC)) {
        /* a shot is its own kind: it never merges into a flame (it would drag the flame's plume along) */
        kinds = (mat->key.flags & TGFX_MF_HEATSHOT) ? TURFX_SRC_SHOT
              : (mat->key.flags & TGFX_MF_HEATLAVA) ? TURFX_SRC_HEAT | TURFX_SRC_LAVA : TURFX_SRC_HEAT;
        rgb[0] = mat->prim[0]; rgb[1] = mat->prim[1]; rgb[2] = mat->prim[2];
    }
    if (g_cfg_fx_glow && !(mat->key.flags & TGFX_MF_NOGLOW) && turok_fx_emissive(mat, rgb))
        kinds |= TURFX_SRC_GLOW | TURFX_SRC_LIGHT;
    if (!kinds) return;
    s_fx_src_seen++;
    turok_fx_view_now();
    M = s_nmtx_stack[s_nmtx_depth];
    c[0] = c[1] = c[2] = 0.0f;
    for (i = 0; i < 6; i++) { c[0] += v[i].x; c[1] += v[i].y; c[2] += v[i].z; }
    for (i = 0; i < 3; i++) c[i] *= (1.0f / 6.0f);
    for (i = 0; i < 6; i++) {
        const float dx = v[i].x - c[0], dy = v[i].y - c[1], dz = v[i].z - c[2], q = dx * dx + dy * dy + dz * dz;
        if (TURFX_LT(r2, q)) r2 = q;
    }
    sc2 = M[0] * M[0] + M[1] * M[1] + M[2] * M[2];            /* the modelview's scale, squared */
    r2 *= sc2;
    for (i = 0; i < 3; i++) w[i] = c[0] * M[0 * 4 + i] + c[1] * M[1 * 4 + i] + c[2] * M[2 * 4 + i] + M[3 * 4 + i];
    if (kinds & TURFX_SRC_GLOW) turok_fx_halo_capture(v, M, mat, w, r2, rgb);   /* the glow's own silhouette */
    /* merge into a source within twice the larger radius: one torch is many flame particles (a shot merges only
     * with shots: a burst is one trail, and a flame never takes a shot's velocity) */
    for (j = 0; j < s_fx_src_n; j++) {
        TurokFxSource *s = &s_fx_src[j];
        const float dx = w[0] - s->pos[0], dy = w[1] - s->pos[1], dz = w[2] - s->pos[2];
        const float big = TURFX_LT(r2, s_fx_src_r2[j]) ? s_fx_src_r2[j] : r2;
        d2 = dx * dx + dy * dy + dz * dz;
        if ((s->kinds & kinds) && !((s->kinds ^ kinds) & TURFX_SRC_SHOT) && TURFX_LE(d2, 4.0f * big)) {
            const float a = s_fx_inv[s->n < 255 ? s->n + 1 : 255];
            for (i = 0; i < 3; i++) s->pos[i] += (w[i] - s->pos[i]) * a;
            /* the running mean colour: a Q16 reciprocal of the count, not a runtime divide (9c R11) */
            if (s->n < 255)
                for (i = 0; i < 3; i++)
                    s->rgb[i] = (uint8_t) (((uint64_t) ((uint32_t) s->rgb[i] * (uint32_t) s->n + rgb[i]) * s_fx_inv32[s->n + 1]) >> 32);
            if (TURFX_LT(s_fx_src_r2[j], r2 + 0.25f * d2)) s_fx_src_r2[j] = r2 + 0.25f * d2;
            if (TURFX_LT(w[1], s->lowest)) s->lowest = w[1];
            if (TURFX_LT(s_fx_src_p2[j], r2)) s_fx_src_p2[j] = r2;
            s->kinds |= kinds;
            s->n++;
            return;
        }
    }
    {   const float ex = w[0] - g_turok_fx.eye[0], ey = w[1] - g_turok_fx.eye[1], ez = w[2] - g_turok_fx.eye[2];
        d2 = ex * ex + ey * ey + ez * ez; }
    if (s_fx_src_n < TURFX_SRC_MAX) {
        j = s_fx_src_n++;
    } else {                                                  /* full: replace the farthest if this is nearer */
        far_i = 0;
        for (j = 1; j < TURFX_SRC_MAX; j++) if (TURFX_LT(s_fx_src[far_i].dist2, s_fx_src[j].dist2)) far_i = j;
        s_fx_src_dropped++;
        if (TURFX_LE(s_fx_src[far_i].dist2, d2)) return;
        j = far_i;
    }
    for (i = 0; i < 3; i++) { s_fx_src[j].pos[i] = w[i]; s_fx_src[j].rgb[i] = rgb[i]; }
    s_fx_src_r2[j] = r2;
    s_fx_src_p2[j] = r2;
    s_fx_src[j].lowest = w[1];
    s_fx_src[j].kinds = kinds;
    s_fx_src[j].n = 1;
    s_fx_src[j].dist2 = d2;
    if (kinds & TURFX_SRC_SHOT) memcpy(s_fx_src[j].vel, s_fx_shot_vel, sizeof s_fx_src[j].vel);
    else memset(s_fx_src[j].vel, 0, sizeof s_fx_src[j].vel);
}

/* Finish the list for its consumers: radii, distances, nearest first (insertion sort, at most 24). */
static int s_fx_src_final;
static __attribute__((noinline)) void turok_fx_sources_finish(void)
{
    int i, j;
    if (s_fx_src_final) return;
    for (i = 0; i < s_fx_src_n; i++) {
        TurokFxSource *s = &s_fx_src[i];
        const float ex = s->pos[0] - g_turok_fx.eye[0], ey = s->pos[1] - g_turok_fx.eye[1], ez = s->pos[2] - g_turok_fx.eye[2];
        /* a cluster is at most twice its largest flame across: rising sparks must not inflate it */
        s->radius = sqrtf(TURFX_LT(s_fx_src_r2[i], 4.0f * s_fx_src_p2[i]) ? s_fx_src_r2[i] : 4.0f * s_fx_src_p2[i]);
        s->dist2 = ex * ex + ey * ey + ez * ez;
    }
    for (i = 1; i < s_fx_src_n; i++) {
        TurokFxSource t = s_fx_src[i];
        for (j = i; j > 0 && TURFX_LT(t.dist2, s_fx_src[j - 1].dist2); j--) s_fx_src[j] = s_fx_src[j - 1];
        s_fx_src[j] = t;
    }
    s_fx_src_final = 1;
}

int turok_fx_sources(const TurokFxSource **out)
{
    turok_fx_sources_finish();
    if (out) *out = s_fx_src;
    return s_fx_src_n;
}

/* ============================ seam 4: the overlay point ============================
 * The glow's overlays, staged with the world projection (identity model) after the world, particles and fx
 * and before the weapon's depth reset: one additive draw per glowing sprite for its shaped halo (the sprite's
 * own silhouette enlarged, turok_fx_build_halos), plus one batched dot draw for the ground light pools. The
 * dot is made once: white, alpha (1 - r^2)^2 — the halos stopped using it (2026-12-22, owner: a halo is the
 * sprite's shape, not a radial blob). */
#define TURFX_OVL_MAX 64                          /* quads in the one overlay draw */
static TGfxTex s_fx_dot;
static __attribute__((noinline)) TGfxTex turok_fx_dot_tex(void)
{
    static uint8_t t[32 * 32 * 4];
    const void *owner = s_cur_owner;
    int x, y;
    if (s_fx_dot != TGFX_NULL) return s_fx_dot;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            const float dx = ((float) x + 0.5f) * (1.0f / 16.0f) - 1.0f, dy = ((float) y + 0.5f) * (1.0f / 16.0f) - 1.0f;
            float a = 1.0f - (dx * dx + dy * dy);
            uint8_t *p = &t[(y * 32 + x) * 4];
            if (a < 0.0f) a = 0.0f;
            p[0] = p[1] = p[2] = 255;
            p[3] = (uint8_t) (a * a * 255.0f);
        }
    s_cur_owner = NULL;                           /* a pinned texture of the effects, owned by no block */
    s_fx_dot = tgfx_tex_create(32, 32, TGFX_TF_RGBA32, t, 0x66785f646f743031ULL);
    s_cur_owner = owner;
    return s_fx_dot;
}

static TGfxVtxDyn s_fx_ovl[TURFX_OVL_MAX * 6];
static int        s_fx_ovl_n;                     /* vertices */

/* One quad, centre c, half axes a and b (world), uniform colour. */
static __attribute__((noinline)) void turok_fx_quad(const float c[3], const float a[3], const float b[3], const uint8_t rgba[4])
{
    static const float uv[4][2] = { {0, 0}, {1, 0}, {1, 1}, {0, 1} };
    static const int    ix[6]   = { 0, 1, 2, 0, 2, 3 };
    float p[4][3];
    int k;
    if (s_fx_ovl_n + 6 > TURFX_OVL_MAX * 6) return;
    for (k = 0; k < 3; k++) {                       /* the four corners: c -a -b, c +a -b, c +a +b, c -a +b */
        const float m = c[k] - b[k], n = c[k] + b[k];
        p[0][k] = m - a[k]; p[1][k] = m + a[k]; p[2][k] = n + a[k]; p[3][k] = n - a[k];
    }
    for (k = 0; k < 6; k++) {
        TGfxVtxDyn *o = &s_fx_ovl[s_fx_ovl_n++];
        const int q = ix[k];
        o->x = p[q][0]; o->y = p[q][1]; o->z = p[q][2];
        o->u = uv[q][0]; o->v = uv[q][1];
        memcpy(o->rgba, rgba, 4);
    }
}

/* The frame's fog factor at a world point (0 = clear, 1 = fully fogged), the native program's own
 * expression on the world projection; 0 when this frame does not fog. */
static __attribute__((noinline)) float turok_fx_fog_at(const float p[3], float *w_out)
{
    const float *P = g_turok_fx.proj;
    const TGfxDrawState *fs = tgfx_drawstate_get_frame();
    const float cz = p[0] * P[2] + p[1] * P[6] + p[2] * P[10] + P[14];
    const float cw = p[0] * P[3] + p[1] * P[7] + p[2] * P[11] + P[15];
    float f;
    *w_out = cw;
    if (!fs->gf || TURFX_LE(cw, 0.0f)) return 0.0f;
    f = (cz / cw) * (float) fs->fmul + (float) fs->foff;
    if (TURFX_LT(f, 0.0f)) f = 0.0f;
    if (TURFX_LT(255.0f, f)) f = 255.0f;
    return f * (1.0f / 255.0f);
}

static void turok_fx_overlay_material(TGfxMaterial *m, TGfxDrawState *st)
{
    memset(m, 0, sizeof *m);
    m->key.combine = (uint16_t) TGFX_CC_MODULATERGBA;        /* texel * vertex colour, both pipes */
    m->key.render  = (uint16_t) TGFX_RM_FX_ADD;              /* additive, depth-tested: occlusion holds */
    m->key.flags   = TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T;
    m->prim[0] = m->prim[1] = m->prim[2] = m->prim[3] = 255;
    m->env[0] = m->env[1] = m->env[2] = m->env[3] = 255;
    m->tex_scale_s = m->tex_scale_t = 1.0f;
    *st = *tgfx_drawstate_get_frame();
    st->gf = 0; st->df = 0; st->cy2 = 0;
    st->dt = 1; st->du = 0; st->dc = 1; st->dsp = 0;
    st->zm = (uint8_t) TGFX_ZMODE_DEC;                       /* the decal pull: blobs lie on the floor */
}

#define TURFX_HALO_AREA    2.0f       /* total halo area per eye, NDC units (the screen is 4) */
#define TURFX_BLOB_MAX     8
#define TURFX_BLOB_GAIN    0.35f
static unsigned s_fx_halos, s_fx_blobs;   /* drawn this frame (the device plan's activity counters) */
/* The shaped halos (owner ruling 2026-12-22: a halo is the glowing sprite's own silhouette slightly enlarged,
 * additive through the sprite's alpha mask with a feathered edge — never a radial blob). Each captured sprite
 * becomes ONE additive draw of two enlarged copies of itself: a tight bright rim (K_IN) under a wider soft
 * stroke (K_OUT) — two alpha-masked strokes give the feathered falloff the dot's gradient used to fake. The
 * copies are coplanar with the sprite and depth-tested DEC (the sprite drew there: equal passes), so occlusion
 * by walls holds without a camera pull. The area budget (NDC, nearest first) keeps a torch-lined corridor from
 * flooding the screen: a far halo trims its ENLARGEMENT first (the sprite itself always draws full size — only
 * the halo excess is trimmed), then stops. Fog and the sprite's own fade scale the gain; the gain stays under
 * 1 so the tinted vertex colour cannot wrap. */
#define TURFX_HALO_K_IN     1.15f     /* the tight rim: a quarter of the sprite over its own size */
#define TURFX_HALO_K_OUT    1.45f     /* the wider soft stroke around it */
#define TURFX_HALO_GAIN_IN  0.55f
#define TURFX_HALO_GAIN_OUT 0.22f
static __attribute__((noinline)) void turok_fx_build_halos(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const float *P = f->proj;
    const float sx = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
    TGfxMaterial m;
    TGfxDrawState st;
    float area = 0.0f;
    int i, j, L, k;
    if (!s_fx_halo_n) return;
    for (i = 1; i < s_fx_halo_n; i++) {              /* nearest first (insertion sort, at most TURFX_HALO_MAX) */
        TurokFxHalo t = s_fx_halo[i];
        for (j = i; j > 0 && TURFX_LT(t.dist2, s_fx_halo[j - 1].dist2); j--) s_fx_halo[j] = s_fx_halo[j - 1];
        s_fx_halo[j] = t;
    }
    turok_fx_overlay_material(&m, &st);
    for (i = 0; i < s_fx_halo_n; i++) {
        const TurokFxHalo *h = &s_fx_halo[i];
        TGfxVtxDyn q[12];
        float w, fog, r, a, trim, gain;
        fog = turok_fx_fog_at(h->c, &w);
        if (TURFX_LE(w, 1.0f) || TURFX_LT(0.97f, fog)) continue;   /* behind the eye, or fogged out */
        r = sqrtf(h->r2) * TURFX_HALO_K_OUT * sx / w;              /* the outer stroke's NDC half-width */
        if (TURFX_LT(r, 0.0075f)) continue;                        /* under ~1.5 px on the 400-wide panel */
        a = 3.14159265f * r * r;
        trim = 1.0f;
        if (TURFX_LT(TURFX_HALO_AREA, area + a)) {                 /* nearest first: the far ones shrink, then stop */
            const float left = TURFX_HALO_AREA - area;
            if (TURFX_LE(left, 0.0f)) break;
            trim = left / a;                                       /* trim the enlargement, not the sprite */
            a = left;
        }
        area += a;
        gain = (1.0f - fog) * h->fade;
        m.tex = h->tex;                                            /* the sprite's own frame, its own mapping */
        { TGfxTex mk = turok_fx_halo_mask(h->tex);                 /* the RGB-shape sprites (stars, sparkles) */
          if (mk != TGFX_NULL) m.tex = mk; }                       /* draw through their union mask (seam 3b) */
        m.tex_scale_s = h->ts; m.tex_scale_t = h->tt;
        m.tex_q_s = h->tq; m.tex_q_t = h->tu;
        for (L = 0; L < 2; L++) {                                  /* outer stroke first, the rim on top of it */
            const float kk = 1.0f + ((L == 0) ? TURFX_HALO_K_OUT - 1.0f : TURFX_HALO_K_IN - 1.0f) * trim;
            const float g = gain * ((L == 0) ? TURFX_HALO_GAIN_OUT : TURFX_HALO_GAIN_IN);
            for (k = 0; k < 6; k++) {
                const TGfxVtxDyn *p = &h->v[k];
                TGfxVtxDyn *o = &q[L * 6 + k];
                o->x = h->c[0] + (p->x - h->c[0]) * kk;
                o->y = h->c[1] + (p->y - h->c[1]) * kk;
                o->z = h->c[2] + (p->z - h->c[2]) * kk;
                o->u = p->u; o->v = p->v;                          /* the same sprite frame, sampled unchanged */
                o->rgba[0] = (uint8_t) turok_fx_f2i((float) h->rgb[0] * g);   /* g <= 0.55: in range */
                o->rgba[1] = (uint8_t) turok_fx_f2i((float) h->rgb[1] * g);
                o->rgba[2] = (uint8_t) turok_fx_f2i((float) h->rgb[2] * g);
                o->rgba[3] = 255;
            }
        }
        turok_fx_stage_dyn_mp(q, 12, &m, TGFX_PRIM_TRIS, &st, f->proj);
        s_fx_halos++;
    }
}

/* Ground light pools (fx_glow 2): a soft dot on the floor under the nearest sources — the one place the radial
 * dot is right, light on a surface has no silhouette of its own. The halos themselves are the sprites' own
 * shapes (turok_fx_build_halos). */
static __attribute__((noinline)) void turok_fx_build_glow(void)
{
    int i, nb = 0;
    for (i = 0; i < s_fx_src_n && nb < TURFX_BLOB_MAX; i++) {
        const TurokFxSource *s = &s_fx_src[i];
        float w, fog;
        int q;
        if (g_cfg_fx_glow < 2 || !(s->kinds & TURFX_SRC_GLOW)) continue;
        fog = turok_fx_fog_at(s->pos, &w);
        if (TURFX_LE(w, 1.0f) || TURFX_LT(0.97f, fog)) continue;   /* behind the eye, or fogged out */
        {
            int ok = 0;
            const float g = turok_fx_game_ground(s->pos[0], s->pos[2], &ok);
            const float above = s->lowest - g;
            const float lim = 12.0f * s->radius + 64.0f;       /* a lamp well above its floor lights nothing */
            if (ok && TURFX_LT(0.0f, above) && TURFX_LT(above, lim)) {
                float c[3], ax[3], bx[3], kb;
                uint8_t col[4];
                const float bs = 1.2f * s->radius + 0.25f * above;
                kb = TURFX_BLOB_GAIN * (1.0f - fog) * (1.0f - above / lim);
                c[0] = s->pos[0]; c[1] = g + 0.5f; c[2] = s->pos[2];
                ax[0] = bs; ax[1] = 0.0f; ax[2] = 0.0f;
                bx[0] = 0.0f; bx[1] = 0.0f; bx[2] = bs;
                for (q = 0; q < 3; q++) col[q] = (uint8_t) turok_fx_f2i((float) s->rgb[q] * kb);   /* kb <= 0.35 */
                col[3] = 255;
                turok_fx_quad(c, ax, bx, col);
                s_fx_blobs++;
                nb++;
            }
        }
    }
}

static void turok_fx_heat_stage(void);   /* common/09_fxheat.inc: the scene copy + the heat warp draws */
static void turok_fx_wrefl_stage(void);  /* common/09_fxwater.inc: the water's scene reflection */
#if !defined(PLATFORM_3DS)
static void turok_fx_wbake_stage(void);  /* common/09_fxwater.inc: the cube bake capture (host) */
#endif
void turok_fx_stage_overlays(void)
{
    TGfxMaterial m;
    TGfxDrawState st;
#if !defined(PLATFORM_3DS)
    turok_fx_wbake_stage();   /* the cube bake's capture (host build tool, env-gated): before every overlay */
#endif
    /* The heat warp first: its copy is the picture without the additive overlays, so a halo is not warped
     * twice and the copy holds the world as the effects found it. */
    if (g_cfg_fx_heat || g_cfg_fx_heat_force) turok_fx_heat_stage();
    /* the water's scene reflection (09_fxwater.inc): after the heat warp's copy, so both sample one copy */
    if (g_cfg_fx_water >= 2 || g_cfg_fx_water_warp) turok_fx_wrefl_stage();
    if (!g_cfg_fx_glow) return;                             /* the overlay toggle is off: nothing at all */
    turok_fx_view_now();
    s_fx_ovl_n = 0;
    if (s_fx_src_n) {
        turok_fx_sources_finish();
        turok_fx_build_halos();                             /* the sprites' own shapes, one additive draw each */
        turok_fx_build_glow();                              /* the ground pools, batched into the dot draw */
        if (s_fx_ovl_n && turok_fx_dot_tex() != TGFX_NULL) {
            turok_fx_overlay_material(&m, &st);
            m.tex = s_fx_dot;
            turok_fx_stage_dyn_mp(s_fx_ovl, s_fx_ovl_n, &m, TGFX_PRIM_TRIS, &st, g_turok_fx.proj);
        }
    }
}

/* ============================ blob shadows along the sun (fx_shadows) ============================
 * DESIGN S1. The actor's blob is a 2x2 quad (object x,z in [-1,1]) under the modelview the game builds
 * from the ground normal, the radius and the actor's ground point (romstruc.c). The stretch is applied in
 * the quad's OWN plane, in front of that modelview, so the shadow stays on the ground slope it already
 * lies on: scale by k along the sun's ground direction expressed in object space, and shift by (k - 1) so
 * the edge under the actor stays put and the rest falls away from the sun. k follows the sun's elevation
 * (1 + 0.9 * horizontal / vertical, capped at 2.5): the disc's ~47 degrees give ~1.8. */
static unsigned s_fx_shadows_drawn;
static float    s_fx_sh_g[2], s_fx_sh_k;   /* this frame's shadow direction (ground) and stretch */
static int      s_fx_sh_ok = -1;           /* -1 = not computed this frame, 0 = no stretch, 1 = valid */
static __attribute__((noinline)) void turok_fx_shadow_frame(void)
{
    const float *sd = g_turok_fx.sun_dir;
    float gx = -sd[0], gz = -sd[2], hz;            /* the shadow falls away from the sun */
    s_fx_sh_ok = 0;
    if (!TURFX_LT(0.05f, sd[1])) return;           /* no sun direction (or a sun at the horizon) */
    hz = sqrtf(gx * gx + gz * gz);
    if (TURFX_LT(hz, 1.0e-3f)) return;             /* sun overhead: the round blob is right */
    s_fx_sh_g[0] = gx / hz; s_fx_sh_g[1] = gz / hz;
    s_fx_sh_k = 1.0f + 0.9f * hz / sd[1];
    if (TURFX_LT(2.5f, s_fx_sh_k)) s_fx_sh_k = 2.5f;
    s_fx_sh_ok = 1;
}
/* mp = mv * proj on entry. The pre-transform P (object space, row-vector) touches only x and z, so
 * P * mv * proj = P * mp is three row combinations of mp: no second matrix product. */
static __attribute__((noinline)) void turok_fx_shadow_stretch(float mp[16])
{
    const float *mv = s_nmtx_stack[s_nmtx_depth];
    float ax, az, l0, l2, ex, ez, m, k1, p0, p2, p8, p10, p12, p14, r0[4], r2[4];
    int i;
    turok_fx_view_now();
    if (s_fx_sh_ok < 0) turok_fx_shadow_frame();
    if (!s_fx_sh_ok) return;
    /* the ground direction in object units: dot with the object's x and z axes (rows 0 and 2) */
    l0 = mv[0] * mv[0] + mv[1] * mv[1] + mv[2] * mv[2];
    l2 = mv[8] * mv[8] + mv[9] * mv[9] + mv[10] * mv[10];
    if (TURFX_LT(l0, 1.0e-6f) || TURFX_LT(l2, 1.0e-6f)) return;
    ax = (s_fx_sh_g[0] * mv[0] + s_fx_sh_g[1] * mv[2]) / l0;
    az = (s_fx_sh_g[0] * mv[8] + s_fx_sh_g[1] * mv[10]) / l2;
    m = ax * ax + az * az;
    if (TURFX_LT(m, 1.0e-12f)) return;
    m = 1.0f / sqrtf(m);
    ex = ax * m; ez = az * m;
    /* P: S = I + (k-1) e e^T on x,z, then translate by (k-1) e (object units; the blob spans [-1,1]) */
    k1 = s_fx_sh_k - 1.0f;
    p0 = 1.0f + k1 * ex * ex; p2 = k1 * ex * ez;
    p8 = p2;                  p10 = 1.0f + k1 * ez * ez;
    p12 = k1 * ex;            p14 = k1 * ez;
    for (i = 0; i < 4; i++) { r0[i] = mp[i]; r2[i] = mp[8 + i]; }
    for (i = 0; i < 4; i++) {
        mp[i]      = p0 * r0[i] + p2 * r2[i];
        mp[8 + i]  = p8 * r0[i] + p10 * r2[i];
        mp[12 + i] = p12 * r0[i] + p14 * r2[i] + mp[12 + i];
    }
    s_fx_shadows_drawn++;
}

/* ============================ the frame boundary ============================ */
#if TUROK_DEV
/* The device plan's activity counters: an effect arm whose cost reads zero must show it was active. One
 * line per 120 frames under `debug 1` while any effect is on (totals since the previous line). */
extern int g_cfg_debug;
static unsigned s_fxc_frames, s_fxc_water, s_fxc_halos, s_fxc_blobs, s_fxc_shadows, s_fxc_src;
static void turok_fx_count_frame(void)
{
    static unsigned water_seen;
    s_fxc_frames++;
    s_fxc_water += s_fx_water_drawn - water_seen; water_seen = s_fx_water_drawn;
    s_fxc_halos += s_fx_halos; s_fxc_blobs += s_fx_blobs;
    s_fxc_shadows += s_fx_shadows_drawn; s_fxc_src += (unsigned) s_fx_src_n;
    if (s_fxc_frames >= 120) {
        char b[256];
        snprintf(b, sizeof b, "[fx] frames=%u water_draws=%u halos=%u blobs=%u shadows=%u sources=%u "
                 "(src seen=%u dropped=%u halo dropped=%u mask dropped=%u masks=%u water refused=%u)", s_fxc_frames, s_fxc_water, s_fxc_halos, s_fxc_blobs,
                 s_fxc_shadows, s_fxc_src, s_fx_src_seen, s_fx_src_dropped, s_fx_halo_dropped, s_fxgm_dropped, s_fxgm_uploads, s_fx_water_refused);
#if defined(PLATFORM_3DS)
        { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
        fprintf(stderr, "%s\n", b);
#endif
        s_fxc_frames = s_fxc_water = s_fxc_halos = s_fxc_blobs = s_fxc_shadows = s_fxc_src = 0;
    }
}
#endif
static void turok_fx_heat_end_frame(void);   /* common/09_fxheat.inc */
static void turok_fx_grass_end_frame(void);  /* common/09_fxgrass.inc */
static void turok_fx_wrefl_end_frame(void);  /* common/09_fxwater.inc */
static void turok_fx_water_level(int level);  /* common/09_fxwater.inc: 09_sunlight.inc's level hook */
static __attribute__((noinline)) void turok_fx_end_frame(void)
{
#if TUROK_DEV
    if (g_cfg_debug && (g_cfg_fx_water | g_cfg_fx_glow | g_cfg_fx_shadows)) turok_fx_count_frame();
#endif
    turok_fx_heat_end_frame();
    turok_fx_grass_end_frame();
    turok_fx_wrefl_end_frame();
    g_turok_fx.sky_valid = s_fx_sky_fresh;
    s_fx_sky_fresh = 0;
    g_turok_fx.view_valid = 0;
    g_turok_fx_water_cur = NULL;
    s_fx_water_n = 0;
    s_fx_water_cursor = 0;
    s_fx_src_n = 0;
    s_fx_src_final = 0;
    s_fx_halo_n = 0;
    s_fx_halos = s_fx_blobs = 0;
    s_fx_shadows_drawn = 0;
    s_fx_sh_ok = -1;
}
