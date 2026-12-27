/* fx.c -- the effects as one: the presets, the frame's input block (eye, sky, sun), the point where the overlays are staged, the end of a frame
 * and the load of a level. The order in turok_fx_stage_overlays is the blend order. */
#include "fx.h"
#include "worldpiece.h"

/* The toggles themselves are config.c's (the fx_* rows). */

/* The presets, one row each: water, glow, shadows, heat, sunlight, ground detail, water warp, sun rays, flame lights. Sunlight and
 * ground detail are made as a level loads: a preset that changes them shows from the next load on. The glints (water warp 2) are
 * the PC's and in no preset. */
#define TURFX_PRESET_COLS 9
static const signed char s_fx_preset_rows[4][TURFX_PRESET_COLS] = {
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },                 /* off */
    { 0, 0, 1, 1, 0, 0, 0, 0, 0 },                 /* low: sun shadows + heat patches */
    { TURFX_WATER_BAKED, 0, 1, 2, 1, 0, 0, 0, 0 },              /* medium: low + baked water + heat curtains + sunlight low */
    { TURFX_WATER_MIRROR, 2, 2, 3, TURFX_SUNLIGHT_MAX, 1, 1, 1, 1 }, /* high: every effect at its top level (water: the scene + the warp) */
};
int turok_fx_preset_get(void)
{
    const int cur[TURFX_PRESET_COLS] = { g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows,
                                         g_cfg_fx_heat, g_cfg_fx_sunlight, g_cfg_fx_grass, g_cfg_fx_water_warp, g_cfg_fx_rays,
                                         g_cfg_fx_lights };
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
    g_cfg_fx_rays     = s_fx_preset_rows[p][7];
    g_cfg_fx_lights   = s_fx_preset_rows[p][8];
}
/* The setting after this one, by cost: off, the sky, the baked surroundings, the mirror. */
int turok_fx_water_next(void)
{
    static const signed char next[] = { TURFX_WATER_SKY, TURFX_WATER_BAKED, TURFX_WATER_OFF, TURFX_WATER_MIRROR };
    return next[g_cfg_fx_water & 3];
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

/* ============================ the frame's input ============================
 * The sky plane lives in CScene__DrawSky's statics, so the game hands it over once a frame, while an effect reads it. The world
 * projection is taken here, where the sky's identity modelview makes the composed matrix the projection itself. */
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
    memcpy(f->proj, turok_stage_projection(), sizeof f->proj);
    if (!f->view_valid) { turok_fx_game_view(f); f->view_valid = 1; }
    f->sky_valid = 1;
    s_fx_sky_fresh = 1;
}

__attribute__((noinline)) void turok_fx_view_now(void)
{
    if (g_turok_fx.view_valid) return;
    memcpy(g_turok_fx.proj, turok_stage_projection(), sizeof g_turok_fx.proj);
    turok_fx_game_view(&g_turok_fx);
    g_turok_fx.view_valid = 1;
}

/* The frame's fog factor at a world point (0 = clear, 1 = fully fogged), the native program's own
 * expression on the world projection; 0 when this frame does not fog. */
__attribute__((noinline)) float turok_fx_fog_at(const float p[3], float *w_out)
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

void turok_fx_stage_overlays(void)
{
#if !defined(PLATFORM_3DS)
    turok_fx_wbake_stage();   /* the cube bake's capture (host build tool, env-gated): before every overlay */
#endif
    if (g_cfg_fx_rays) turok_fx_rays_mask();                /* the light shafts' open-sky mask, before the scene copy */
    /* The heat warp first: its copy is the picture without the additive overlays, so a halo is not warped
     * twice and the copy holds the world as the effects found it. */
    if (g_cfg_fx_heat) turok_fx_heat_stage();
    /* the water's scene reflection (fx_water.c): after the heat warp's copy, so both sample one copy */
    if (g_cfg_fx_water >= TURFX_WATER_MIRROR || g_cfg_fx_water_warp) turok_fx_water_overlays();
    if (g_cfg_fx_glow && turok_fx_sources_any(0)) {
        turok_fx_view_now();
        turok_fx_build_halos();                             /* the sprites' own shapes, one additive draw each */
    }
    if (g_cfg_fx_glow && g_cfg_fx_lights) turok_fx_light_update();   /* the next frame's lights */
    if (g_cfg_fx_rays) turok_fx_rays_draw();
}

#if !defined(PLATFORM_3DS)
void turok_fx_stage_ink(int weapon) { turok_native_stage_op(weapon ? TGFX_STAGE_INK_WEAPON : TGFX_STAGE_INK); }
#endif

/* ============================ replay ============================
 * A draw's parameters are the backend's for that draw only. */
const TurokFxGrassDraw *g_turok_fx_grass_cur;
const TurokFxLightDraw *g_turok_fx_light_cur;
const TurokFxHeatDraw  *g_turok_fx_heat_cur;
const TurokFxWaterDraw *g_turok_fx_water_cur;
const TurokFxWaterOverlay *g_turok_fx_water_over;
int turok_fx_params(const TGfxNativeDraw *d)
{
    const uint32_t f = d->mat.key.flags;
    if (d->fx < 0) return 0;
    if (f & TGFX_MF_GRASS) turok_fx_grass_use(d->fx);
    else if (f & TGFX_MF_GLOWLIGHT) turok_fx_piece_use(d->fx);
    else if (f & TGFX_MF_WREFL) turok_fx_overlay_use(d->fx);
    else if (f & TGFX_MF_HEAT) turok_fx_heat_use(d->fx);
    else turok_fx_water_use(d->fx);
    return 1;
}
void turok_fx_params_done(void)
{
    g_turok_fx_grass_cur = NULL; g_turok_fx_light_cur = NULL; g_turok_fx_water_over = NULL; g_turok_fx_heat_cur = NULL; g_turok_fx_water_cur = NULL;
}

/* ============================ the frame boundary ============================ */
__attribute__((noinline)) void turok_fx_end_frame(void)
{
    turok_fx_heat_end_frame();
    turok_fx_grass_end_frame();
    turok_fx_piece_end_frame();
    turok_fx_light_end_frame();
    turok_fx_shadow_end_frame();
    turok_fx_round_end_frame();
    turok_fx_water_end_frame();
    turok_fx_sources_end_frame();
    g_turok_fx.sky_valid = s_fx_sky_fresh;
    s_fx_sky_fresh = 0;
    g_turok_fx.view_valid = 0;
}

/* ============================ a level loads ============================ */
void turok_fx_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3])
{
    turok_fx_water_level(level);
    turok_fx_light_level();
    turok_fx_grass_level(level);
    turok_sunlight_level(level, amb, dcol, dir);
}
