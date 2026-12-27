/* water_c3d.c -- the water on the PICA: the sky in the game's own water draw (fx_water 1 and 3), and the draw laid over it, whose reflection is
 * the mirror's or the cube's, with the wobble as a draw of its own under it. */
#include "water_c3d.h"

/* One record per water draw of the frame. */
typedef struct {
    C3dFxRows   fx;              /* rows 6 to 8 unused */
    uint32_t    shade;
    const void *sky;             /* the sky's C3D_Tex */
} C3dFxWater;
static struct {
    C3dFxWater draw[TURFX_WATER_MAX];
    C3dFxWrefl over[TURFX_WREFL_MAX];
    int        ndraw, nover;
    const C3dFxWrefl *applied;   /* what c3d_fx_wrefl_draws draws */
} s_water;
void c3d_fx_water_reset(void) { s_water.ndraw = 0; s_water.nover = 0; }

/* The sky as the water reflects it: the game's texture with a mip chain. On far water the reflected uv runs through many texels a
 * pixel, and without smaller levels each one misses the texture cache. A pack's sky has its chain and is used as it is. */
static struct {
    struct { C3D_Tex t; uint64_t of; } tex[2];   /* this sky's and the last one's (a queued frame may still name it) */
    int at;
} s_sky;
static int water_sky_tex(const void **sky, float *us, float *vs)
{
    const uint64_t of = tgfx_tex_hash(g_turok_fx.sky_tex);
    const C3D_Tex *s;
    int i, l = 0;
    if (!tgfx_c3d_tex_gpu(g_turok_fx.sky_tex, sky, us, vs) || !*sky) return 0;
    s = (const C3D_Tex *) *sky;
    if (s->maxLevel || s->fmt != GPU_RGBA8 || !of) return 1;
    for (i = 0; i < 2; i++) if (s_sky.tex[i].of == of) { *sky = &s_sky.tex[i].t; return 1; }
    while ((s->width >> (l + 1)) >= 8 && (s->height >> (l + 1)) >= 8) l++;
    if (!l) return 1;
    {   const C3D_TexInitParams prm = { s->width, s->height, (u8) l, GPU_RGBA8, GPU_TEX_2D, false };
        i = s_sky.at ^ 1;
        if (s_sky.tex[i].of) C3D_TexDelete(&s_sky.tex[i].t);
        s_sky.tex[i].of = 0;
        if (!C3D_TexInitWithParams(&s_sky.tex[i].t, NULL, prm)) return 1; }
    memcpy(s_sky.tex[i].t.data, s->data, s->size);
    C3D_TexGenerateMipmap(&s_sky.tex[i].t, GPU_TEXFACE_2D);
    C3D_TexFlush(&s_sky.tex[i].t);
    C3D_TexSetFilterMipmap(&s_sky.tex[i].t, GPU_LINEAR);
    s_sky.tex[i].of = of;
    s_sky.at = i;
    *sky = &s_sky.tex[i].t;
    return 1;
}

/* ============================ the sky in the water's own draw ============================ */
int c3d_fx_water_admit(void)
{
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f;
    return g_turok_fx_water_cur && g_turok_fx.sky_valid && s_water.ndraw < TURFX_WATER_MAX && water_sky_tex(&sky, &us, &vs);
}

__attribute__((noinline)) int c3d_fx_water_stage(uint32_t shade)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    C3dFxWater *e;
    float us = 1.0f, vs = 1.0f;
    int i;
    if (!w) return -1;
    e = &s_water.draw[s_water.ndraw];
    if (!water_sky_tex(&e->sky, &us, &vs)) return -1;
    for (i = 0; i < 3; i++) memcpy(e->fx[i], w->model[i], sizeof e->fx[i]);
    e->fx[3][0] = f->eye[0]; e->fx[3][1] = f->eye[1]; e->fx[3][2] = f->eye[2]; e->fx[3][3] = f->sky_h;
    turok_fx_sky_affine(us, vs, 1, e->fx[4]);
    e->fx[5][0] = TURFX_WATER_STRENGTH * f->sky_tint[0];
    e->fx[5][1] = TURFX_WATER_STRENGTH * f->sky_tint[1];
    e->fx[5][2] = TURFX_WATER_STRENGTH * f->sky_tint[2];
    e->fx[5][3] = 0.0f;
    memset(e->fx[6], 0, sizeof e->fx[6]);
    e->shade = shade;
    c3d_tex_hold(f->sky_tex);
    return s_water.ndraw++;
}
uint32_t c3d_fx_water_shade(int i) { return s_water.draw[i].shade; }
__attribute__((noinline)) void c3d_fx_water_apply(int i)
{
    const C3dFxWater *e = &s_water.draw[i];
    c3d_fx_bind1(e->sky, GPU_REPEAT);
    c3d_fx_upload(C3D_FX_SKY, (const float (*)[4]) e->fx);
}

/* ============================ the overlay ============================
 * Unit 0, the only one that divides per pixel (the divisor rides texcoord0w) = the mirror image, the baked map, or, for the wobble's own draw
 * (WR_WARP), the scene copy; unit 1 = the sky plane. */
/* Shifts are A * (panel columns) / w pixels along both axes, as the GL program's A * (target width) / w. */
static void wobble_rows(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3])
{
    float vw, vh;
    c3d_fx_screen_rows(e->fx[3], e->fx[4], &vw, &vh);
    e->fx[5][0] = w->wobble * vh * (1.0f / 256.0f);
    e->fx[5][1] = -w->wobble * vh * (1.0f / 512.0f);
    /* the waves run in world space: the program's fxq * the group's origin, so they pass from cell to cell */
    e->fx[5][2] = w->phase + org[0] * 0.0071f + org[2] * 0.0043f;
    e->fx[5][3] = -1.7f * w->phase - org[0] * 0.0049f + org[2] * 0.0062f;
    e->fx[6][0] = w->reach[0]; e->fx[6][1] = w->reach[1];
}

__attribute__((noinline)) int c3d_fx_wrefl_stage(const TGfxMaterial *m)
{
    const TurokFxWaterOverlay *w = g_turok_fx_water_over;
    const TurokFxFrame *f = &g_turok_fx;
    C3dFxWrefl *e;
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f, org[3], aff[4];
    int i;
    if (!w || !w->w || s_water.nover >= TURFX_WREFL_MAX) return -1;
    e = &s_water.over[s_water.nover];
    memset(e, 0, sizeof *e);
    if (f->sky_valid) water_sky_tex(&sky, &us, &vs);
    if (!sky) {   /* no sky this frame: a small white texture tinted by a zero sky tint */
        sky = tgfx_c3d_white_tex();
        if (!sky) return -1;
    }
    e->sky = sky;
    e->nrun = w->nrun;
    memcpy(e->run, w->run, (size_t) w->nrun * sizeof e->run[0]);
    /* the group's object space: world minus its origin (the rows are a translation) */
    for (i = 0; i < 3; i++) org[i] = w->w->model[i][3];
    e->fx[0][0] = f->eye[0] - org[0]; e->fx[0][1] = f->eye[1] - org[1]; e->fx[0][2] = f->eye[2] - org[2];
    if (m->key.flags & TGFX_MF_WR_WARP) {
        e->program = C3D_FX_WOBBLE;
        wobble_rows(e, w, org);
        return s_water.nover++;
    }
    e->fx[0][3] = f->sky_h - org[1];
    turok_fx_sky_affine(us, vs, 1, aff);           /* uv = world.xz * a + b = obj.xz * a + (b + org.xz * a) */
    e->fx[1][0] = aff[0]; e->fx[1][1] = aff[1]; e->fx[1][2] = aff[2] + org[0] * aff[0]; e->fx[1][3] = aff[3] + org[2] * aff[1];
    /* the ripple's waves, in world space like the wobble's: the program's fxk */
    e->fx[5][0] = w->phase + org[0] * 0.00137f + org[2] * 0.00083f;
    e->fx[5][1] = -1.37f * w->phase - org[0] * 0.00071f + org[2] * 0.00149f;
    if (w->method != TURFX_OVER_CUBE) c3d_fx_mirror_stage(e, w);
    else if (!c3d_fx_cube_stage(e, w, org)) return -1;
    if (f->sky_valid) c3d_tex_hold(f->sky_tex);
    return s_water.nover++;
}

int c3d_fx_wrefl_ready(int i)
{
    const C3dFxWrefl *e = &s_water.over[i];
    return (e->program != C3D_FX_WOBBLE || gfx_citro3d_scene_copy_tex() != NULL) && (!e->image || gfx_citro3d_mirror_tex() != NULL);
}

static void c3d_fx_wrefl_draws(uint32_t first);
__attribute__((noinline)) void c3d_fx_wrefl_apply(int i, const C3D_Mtx *tf)
{
    C3dFxWrefl *e = &s_water.over[i];
    if (e->program == C3D_FX_WOBBLE) c3d_fx_bind0(gfx_citro3d_scene_copy_tex());
    else if (e->program == C3D_FX_CUBE) c3d_fx_bind0(&e->map);
    else if (e->image) c3d_fx_bind0(gfx_citro3d_mirror_tex());
    if (e->program != C3D_FX_WOBBLE) c3d_fx_bind1(e->sky, GPU_REPEAT);       /* the wobble does not read unit 1 */
    if (e->program == C3D_FX_MIRROR) c3d_fx_mirror_parallax(e, tf);
    c3d_fx_upload(e->program, (const float (*)[4]) e->fx);
    s_water.applied = e;
    g_c3d_fx_draws = c3d_fx_wrefl_draws;
}

static void c3d_fx_wrefl_draws(uint32_t first)
{
    const C3dFxWrefl *e = s_water.applied;
    int i;
    for (i = 0; i < e->nrun; i++) (i ? c3d_native_draw_again : c3d_native_draw_one)(first + e->run[i].first * 3u, e->run[i].n * 3u);
}
