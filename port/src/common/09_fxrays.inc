/* === 09_fxrays.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The sun's light shafts (port/include/turok_fx.h, seam 8; fx_rays), after TurokEX: where the drawn frame still
 * shows open sky round the sun, that light is smeared away from the sun over a small image and laid over the
 * picture. The backends do the drawing (tgfx_rays_mask, tgfx_rays_draw); this file decides whether, where and how
 * strongly. Not a header; the include order in the host file is load-bearing. */

#define FXR_GAIN      0.75f         /* the light at full strength (the overlay is a screen blend: it never burns out) */
#define FXR_OPEN_MIN  0.12f         /* an open sky keeps this much: the shafts belong to foliage and cracks */
#define FXR_OFF_FADE  0.7f          /* NDC past the screen's edge at which the sun's light is gone */
#define FXR_EASE      0.12f         /* how much of a change of strength a frame takes over */
static float       s_fxr_gain;      /* eased; 0 = nothing to stage */
static int         s_fxr_staged;

static float fxr_clamp01(float v) { return TURFX_LT(v, 0.0f) ? 0.0f : (TURFX_LT(1.0f, v) ? 1.0f : v); }

/* How strong the shafts are for a share `open` (0..1) of clear sky round the sun: nothing when it is shut, little under
 * an open sky, full from the point where about a third of the ring is covered. */
static float fxr_strength(float open)
{
    float g = fxr_clamp01((1.0f - open) * (1.0f / 0.35f));
    if (TURFX_LT(g, FXR_OPEN_MIN)) g = FXR_OPEN_MIN;
    return g * fxr_clamp01(open * (1.0f / 0.12f));
}

/* First at the overlay point: the open-sky mask goes into the frame before any overlay and before the scene copy. */
static __attribute__((noinline)) void turok_fx_rays_mask(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const float *m, *d;
    float want = 0.0f, w;
    int k;
    s_fxr_staged = 0;
    turok_fx_view_now();
    m = f->proj; d = f->sun_dir;
    w = d[0] * m[3] + d[1] * m[7] + d[2] * m[11];               /* the sun is a direction: no translation */
    if (f->sun_on && TURFX_LT(0.05f, w)) {
        float off = 0.0f;
        for (k = 0; k < 2; k++) {
            const float c = (d[0] * m[k] + d[1] * m[4 + k] + d[2] * m[8 + k]) / w;
            const float o = __builtin_fabsf(c) - 1.0f;
            s_fxr_sun[k] = c;
            if (TURFX_LT(off, o)) off = o;
        }
        want = FXR_GAIN * fxr_strength(f->sun_open) * fxr_clamp01(1.0f - off * (1.0f / FXR_OFF_FADE));
    }
    s_fxr_gain += (want - s_fxr_gain) * FXR_EASE;
    if (!TURFX_LT(0.01f, s_fxr_gain) || !TURFX_LT(0.05f, w)) return;
    s_fxr_color[0] = s_fxr_gain; s_fxr_color[1] = 0.92f * s_fxr_gain; s_fxr_color[2] = 0.76f * s_fxr_gain;
    s_fxr_staged = turok_native_stage_op(TGFX_STAGE_RAYS_MASK) != 0;
}

/* Last at the overlay point. The PICA builds the image from the scene copy's alpha: the copy covers the columns the
 * mask can count in (TURFX_RAYS_REACH either side of the sun). */
static __attribute__((noinline)) void turok_fx_rays_draw(void)
{
    if (!s_fxr_staged) return;
#if defined(PLATFORM_3DS)
    {   const float x0 = s_fxr_sun[0] - TURFX_RAYS_REACH, x1 = s_fxr_sun[0] + TURFX_RAYS_REACH;
        if (!s_scene_copy_n) tgfx_native_stage_scene_copy(x0, x1);
        else {
            if (TURFX_LT(x0, s_scene_copy_x[0])) s_scene_copy_x[0] = TURFX_LT(x0, -1.0f) ? -1.0f : x0;
            if (TURFX_LT(s_scene_copy_x[1], x1)) s_scene_copy_x[1] = TURFX_LT(1.0f, x1) ? 1.0f : x1;
        } }
#endif
    turok_native_stage_op(TGFX_STAGE_RAYS_DRAW);
}
