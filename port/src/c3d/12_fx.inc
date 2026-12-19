/* === 12_fx.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The PICA realisation of the graphics effects (port/include/turok_fx.h): the water draw's per-draw
 * record (built at stage time, applied at replay) and the unit-1 sky binding. Included after
 * 09_retained_material (it reads C3dLitSet and c3d_tex_hold); 09 declares what it calls from here. Nothing here runs for a draw without TGFX_MF_WATER, and a frame
 * without one never binds unit 1 here.
 * Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"

/* One entry per water draw of the frame, named by the draw's record (C3dNatMat.fx_i). */
typedef struct {
    float       fx[C3D_FX_ROWS][4];   /* the vertex program's fx block (see tgfx_native.v.pica); row 6 unused */
    uint32_t    wlit;            /* the draw's shade as an ABGR constant (C3D_S_WLIT) */
    const void *sky;             /* the sky's C3D_Tex */
} C3dFxWater;
#define C3D_FX_WATER_MAX 64
static C3dFxWater s_fx_wd[C3D_FX_WATER_MAX];
static int        s_fx_wd_n;
static const void *s_fx_u1;      /* what this file last bound to unit 1 (NULL = unknown / not ours) */
static int        s_fx_u1_sky;   /* unit 1 holds the sky: put the small white texture back after the run */
static C3D_Tex    s_fx_white;
static int        s_fx_white_ok;

static int        s_fx_hd_n;     /* the heat draws of the frame (below) */
static void c3d_fx_frame_reset(void) { s_fx_wd_n = 0; s_fx_hd_n = 0; s_fx_u1 = NULL; }
static void c3d_fx_u1_foreign(void) { s_fx_u1 = NULL; s_fx_u1_sky = 0; }   /* the glyph path bound unit 1 */

/* The shade the vertex program would have produced for the first vertex (the section is flat, so every
 * vertex has the same normal), from the draw's frozen light set: ambient + sum max(n.dir/127, 0) * col. */
static uint32_t c3d_fx_water_shade(const C3dLitSet *lit, uint32_t flags, const TGfxVtxN64 *v0)
{
    float c[3];
    int i, k;
    if ((flags & TGFX_MF_LIGHTING) && lit->n > 1) {
        const float n0 = (float) v0->cn.nrm[0] * (1.0f / 127.0f);
        const float n1 = (float) v0->cn.nrm[1] * (1.0f / 127.0f);
        const float n2 = (float) v0->cn.nrm[2] * (1.0f / 127.0f);
        int ndir = lit->n - 1;
        if (ndir > 4) ndir = 4;
        for (k = 0; k < 3; k++) c[k] = lit->amb[k];
        for (i = 0; i < ndir; i++) {
            float d = lit->dir[i][0] * n0 + lit->dir[i][1] * n1 + lit->dir[i][2] * n2;
            if (TURFX_LT(0.0f, d)) for (k = 0; k < 3; k++) c[k] += d * lit->col[i][k];
        }
    } else {
        for (k = 0; k < 3; k++) c[k] = (float) v0->cn.rgba[k];
    }
    {   int32_t q[3];   /* clamp after the conversion, in integers: no vcmp/vmrs, no vcvt (9c R2/R3) */
        for (k = 0; k < 3; k++) {
            q[k] = turok_fx_f2i(c[k]);   /* nearest (the old cast truncated: at most 1/255 brighter) */
            if (q[k] < 0) q[k] = 0;
            if (q[k] > 255) q[k] = 255;
        }
        return 0xFF000000u | ((uint32_t) q[2] << 16) | ((uint32_t) q[1] << 8) | (uint32_t) q[0];
    }
}

/* Stage time, before the plan is chosen: can this water draw take the reflection now? The canonical
 * material loses TGFX_MF_WATER when it cannot (no side-table entry, sky not published, sky texture not
 * resident), so the plan and the draw stay the ordinary ones. */
static void c3d_fx_water_admit(TGfxMaterial *m)
{
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f;
    if (!g_turok_fx_water_cur || !g_turok_fx.sky_valid || s_fx_wd_n >= C3D_FX_WATER_MAX
        || !tgfx_c3d_tex_gpu(g_turok_fx.sky_tex, &sky, &us, &vs) || !sky)
        m->key.flags &= ~(uint32_t) TGFX_MF_WATER;
}

/* Stage time, after the plan: fill the draw's entry. Returns its index, -1 when the plan took no
 * reflection (the water flag is then inert for this draw). */
static __attribute__((noinline)) int c3d_fx_water_stage(const C3dMatPlan *p, const C3dLitSet *lit, const TGfxMaterial *m, const void *v, int vf)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    C3dFxWater *e;
    float us = 1.0f, vs = 1.0f;
    int i;
    if (!p->water || !w || vf != TGFX3DS_VF_MESH || !v) return -1;
    e = &s_fx_wd[s_fx_wd_n];
    if (!tgfx_c3d_tex_gpu(f->sky_tex, &e->sky, &us, &vs) || !e->sky) return -1;
    for (i = 0; i < 3; i++) memcpy(e->fx[i], w->model[i], sizeof e->fx[i]);
    e->fx[3][0] = f->eye[0]; e->fx[3][1] = f->eye[1]; e->fx[3][2] = f->eye[2]; e->fx[3][3] = f->sky_h;
    turok_fx_sky_affine(us, vs, 1, e->fx[4]);
    e->fx[5][0] = TURFX_WATER_STRENGTH * f->sky_tint[0];
    e->fx[5][1] = TURFX_WATER_STRENGTH * f->sky_tint[1];
    e->fx[5][2] = TURFX_WATER_STRENGTH * f->sky_tint[2];
    e->fx[5][3] = 0.0f;
    memset(e->fx[6], 0, sizeof e->fx[6]);
    e->wlit = c3d_fx_water_shade(lit, m->key.flags, (const TGfxVtxN64 *) v);
    c3d_tex_hold(f->sky_tex);
    return s_fx_wd_n++;
}

/* Replay time, before the plan is applied: the WLIT constant the plan's stage reads. */
static void c3d_fx_water_preapply(int fx_i)
{
    if (fx_i >= 0) s_fx_wlit_abgr = s_fx_wd[fx_i].wlit;
}

/* ============================ the heat warp (turok_fx.h seam 6) ============================
 * A TGFX_MF_HEAT draw samples the scene copy (gfx_citro3d.cpp, unit 0 in projective mode) at its displaced
 * screen position and gates its alpha with the noise texture on unit 1 (texcoord1). The vertex program's fx
 * block for it is built at stage time from the draw's side-table entry and the viewport it is queued with. */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    const void *noise;           /* the noise texture's C3D_Tex */
} C3dFxHeat;
#define C3D_FX_HEAT_MAX 48
static C3dFxHeat s_fx_hd[C3D_FX_HEAT_MAX];
extern const void *gfx_citro3d_scene_copy_tex(void);   /* gfx_citro3d.cpp: the copy this eye took, NULL if none */

/* The scene copy is the 240x400 portrait target copied raw into a 256x512 texture. Its rows are the panel's
 * columns (c3d_top_fb_word): memory row r = landscape x, and a texture's memory row r is t = 1 - r/512 (the
 * native program's 1 - v), so viewport y (= 400 - landscape x) maps to t = (y + 112) / 512; viewport x is
 * the memory column, s = x / 256. The portrait viewport is applyViewport's, from the same logical rect. */
static __attribute__((noinline)) int c3d_fx_heat_stage(const TGfxMaterial *m)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    C3dFxHeat *e;
    float us = 1.0f, vs = 1.0f, vx = 0.0f, vy = 0.0f, vw = 240.0f, vh = 400.0f;
    TGfxTex noise;
    (void) m;
    if (!h || s_fx_hd_n >= C3D_FX_HEAT_MAX) return -1;
    noise = turok_fx_heat_noise_tex();
    e = &s_fx_hd[s_fx_hd_n];
    if (noise == TGFX_NULL || !tgfx_c3d_tex_gpu(noise, &e->noise, &us, &vs) || !e->noise) return -1;
    if (s_vp[2] > 0 && s_vp[3] > 0) {
        int lx = s_vp[0], ly = s_vp[1], lw = s_vp[2], lh = s_vp[3], py;
        if (lx + lw > 400) lw = 400 - lx;
        if (ly + lh > 240) lh = 240 - ly;
        py = 400 - (lx + lw);
        if (py < 0) py = 0;
        vx = (float) ly; vy = (float) py; vw = (float) lh; vh = (float) lw;
    }
    memset(e->fx, 0, sizeof e->fx);
    e->fx[0][0] = 0.5f * vw * (1.0f / 256.0f); e->fx[0][3] = (vx + 0.5f * vw) * (1.0f / 256.0f);
    e->fx[1][1] = 0.5f * vh * (1.0f / 512.0f); e->fx[1][3] = (vy + 0.5f * vh + 112.0f) * (1.0f / 512.0f);
    memcpy(e->fx[2], h->wave[0], sizeof e->fx[2]);
    memcpy(e->fx[3], h->wave[1], sizeof e->fx[3]);
    /* screen-up is +s over the portrait width, screen-right is -t over the portrait height */
    e->fx[4][0] = h->disp[0] * vw * (1.0f / 256.0f); e->fx[4][1] = -h->disp[1] * vh * (1.0f / 512.0f);
    e->fx[4][2] = h->disp[2] * vw * (1.0f / 256.0f); e->fx[4][3] = -h->disp[3] * vh * (1.0f / 512.0f);
    memcpy(e->fx[5], h->ramp, sizeof e->fx[5]);
    memcpy(e->fx[6], h->noise, sizeof e->fx[6]);
    c3d_tex_hold(noise);
    return s_fx_hd_n++;
}

/* Replay time, before anything is touched: a heat draw without this eye's copy is not drawn. */
static int c3d_fx_heat_ready(int fxh_i)
{
    return fxh_i < 0 || gfx_citro3d_scene_copy_tex() != NULL;
}

/* Replay time, after the plan is applied: unit 0 = the copy, unit 1 = the noise, the fx block. */
static __attribute__((noinline)) void c3d_fx_heat_apply(int fxh_i)
{
    const C3dFxHeat *e = &s_fx_hd[fxh_i];
    C3D_Tex *copy = (C3D_Tex *) gfx_citro3d_scene_copy_tex();
    if (copy && s_bind0_tex != copy) {
        C3D_TexBind(0, copy);
        s_bind0_tex = copy; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
    }
    if (s_fx_u1 != e->noise) {
        C3D_TexSetWrap((C3D_Tex *) e->noise, GPU_REPEAT, GPU_REPEAT);
        C3D_TexSetFilter((C3D_Tex *) e->noise, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) e->noise);
        s_fx_u1 = e->noise;
    }
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    c3d_fx_upload(2, (const float (*)[4]) e->fx);
}

/* Replay time, after the plan is applied: unit 1 and the vertex program's fx block. For a draw that is
 * not water this only undoes what the last water draw left (and is two tests otherwise). */
static __attribute__((noinline)) void c3d_fx_water_apply(int fx_i)
{
    if (fx_i >= 0) {
        const C3dFxWater *e = &s_fx_wd[fx_i];
        if (s_fx_u1 != e->sky) {
            C3D_TexSetWrap((C3D_Tex *) e->sky, GPU_REPEAT, GPU_REPEAT);
            C3D_TexSetFilter((C3D_Tex *) e->sky, GPU_LINEAR, GPU_LINEAR);
            C3D_TexBind(1, (C3D_Tex *) e->sky);
            s_fx_u1 = e->sky;
        }
        s_fx_u1_sky = 1;
        c3d_fx_upload(1, (const float (*)[4]) e->fx);
        return;
    }
    if (s_upl_fx_on) c3d_fx_upload(0, NULL);
    if (s_fx_u1_sky) {
        /* A unit with a texture bound is sampled by every fragment after it: leave a small one. */
        if (!s_fx_white_ok && C3D_TexInit(&s_fx_white, 8, 8, GPU_RGBA8)) {
            memset(s_fx_white.data, 0xFF, s_fx_white.size);
            GSPGPU_FlushDataCache(s_fx_white.data, s_fx_white.size);
            s_fx_white_ok = 1;
        }
        if (s_fx_white_ok) { C3D_TexBind(1, &s_fx_white); s_fx_u1 = &s_fx_white; }
        s_fx_u1_sky = 0;
    }
}

/* The left eye's list must not depend on state set before it (tgfx_c3d_native_list_begin). */
static void c3d_fx_list_begin(void)
{
    s_upl_fx_valid = 0;
    c3d_bool_put(s_nat_u.water_en, 0);
    c3d_bool_put(s_nat_u.heat_en, 0);
    s_upl_fx_on = 0;
    s_upl_fx_heat = 0;
    s_fx_u1 = NULL;
}

/* ============================ the water's scene reflection (turok_fx.h seam 2b) ============================ */
int tgfx_fx_cube_create(int n, const uint8_t *rgba6) { (void) n; (void) rgba6; return 0; }   /* filled in by the PICA step */
void tgfx_fx_cube_release(int cube) { (void) cube; }
