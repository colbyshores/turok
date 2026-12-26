/* === 12_fx.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The PICA realisation of the graphics effects (port/include/turok_fx.h): the water draw's per-draw
 * record (built at stage time, applied at replay) and the unit-1 sky binding. Included after
 * 09_retained_material (it reads C3dLitSet and c3d_tex_hold); 09 declares what it calls from here. Nothing here runs for a draw without TGFX_MF_WATER, and a frame
 * without one never binds unit 1 here.
 * Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"

/* One entry per water draw of the frame, named by the draw's record (C3dNatMat.fx_i). */
typedef struct {
    float       fx[C3D_FX_ROWS][4];   /* the vertex program's fx block (see tgfx_native.v.pica); rows 6 to 8 unused */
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

/* The sky as the water reflects it: the game's texture with a mip chain. On far water the reflected uv runs through many
 * texels a pixel, and without smaller levels every one of them misses the texture cache (Old 3DS: most of the cost of a
 * reflecting pixel). The game's own image has one level; a pack's has its chain and is used as it is. */
static struct { C3D_Tex t; uint64_t of; } s_fx_sky[2];   /* this sky's and the last one's (a queued frame may still name it) */
static int s_fx_sky_at;
static int c3d_fx_sky(const void **sky, float *us, float *vs)
{
    const uint64_t of = tgfx_tex_hash(g_turok_fx.sky_tex);
    const C3D_Tex *s;
    int i, l = 0;
    if (!tgfx_c3d_tex_gpu(g_turok_fx.sky_tex, sky, us, vs) || !*sky) return 0;
    s = (const C3D_Tex *) *sky;
    if (s->maxLevel || s->fmt != GPU_RGBA8 || !of) return 1;
    for (i = 0; i < 2; i++) if (s_fx_sky[i].of == of) { *sky = &s_fx_sky[i].t; return 1; }
    while ((s->width >> (l + 1)) >= 8 && (s->height >> (l + 1)) >= 8) l++;
    if (!l) return 1;
    {   const C3D_TexInitParams prm = { s->width, s->height, (u8) l, GPU_RGBA8, GPU_TEX_2D, false };
        i = s_fx_sky_at ^ 1;
        if (s_fx_sky[i].of) C3D_TexDelete(&s_fx_sky[i].t);
        s_fx_sky[i].of = 0;
        if (!C3D_TexInitWithParams(&s_fx_sky[i].t, NULL, prm)) return 1; }
    memcpy(s_fx_sky[i].t.data, s->data, s->size);
    C3D_TexGenerateMipmap(&s_fx_sky[i].t, GPU_TEXFACE_2D);
    C3D_TexFlush(&s_fx_sky[i].t);
    C3D_TexSetFilterMipmap(&s_fx_sky[i].t, GPU_LINEAR);
    s_fx_sky[i].of = of;
    s_fx_sky_at = i;
    *sky = &s_fx_sky[i].t;
    return 1;
}

static int        s_fx_hd_n;     /* the heat draws of the frame (below) */
static int        s_fx_u2;       /* unit 2 holds a grass mask (seam 7) or the water warp's copy (seam 2b): unbound by the
                                  * next ordinary draw */
static int        s_fx_rd_n;     /* the water reflection overlays of the frame (below) */
static int        s_fx_ld_n;     /* the flames' lit pieces of the frame (below) */
static void c3d_fx_grass_reset(void);
static void c3d_fx_frame_reset(void) { s_fx_wd_n = 0; s_fx_hd_n = 0; s_fx_rd_n = 0; s_fx_ld_n = 0; s_fx_u1 = NULL; s_bind1_tex = NULL; c3d_fx_grass_reset(); }
static void c3d_fx_u1_foreign(void) { s_fx_u1 = NULL; s_fx_u1_sky = 0; }   /* the material's second texture took unit 1 */
static int  c3d_fx_u1_taken(void) { return s_fx_u1 != NULL; }
/* Drop the shadow of the stencil state: something else wrote it, or a draw needs it re-sent. */
#define C3D_FX_STEN_UNKNOWN 0x100
void tgfx_mat_invalidate_stencil(void) { s_fx_sten = C3D_FX_STEN_UNKNOWN; }
/* A quad drawn outside the native apply (depth clear, light shafts) must not meet a flame's or a shadow's test. */
void tgfx_c3d_stencil_off(void) { if (s_fx_sten) c3d_fx_stencil_off(); }

/* The shade the vertex program would have produced for the first vertex (the section is flat, so every
 * vertex has the same normal), from the draw's frozen light set: ambient + sum max(n.dir/127, 0) * col. */
static uint32_t c3d_fx_water_shade(const C3dLitSet *lit, uint32_t flags, const TGfxVtxN64 *v0)
{
    float c[3];
    int i, k;
    if ((flags & TGFX_MF_LIGHTING) && lit->n > 1) {
        int nr[3];
        for (k = 0; k < 3; k++) {            /* a baked colour lit as a normal is clamped, as in the vertex program */
            nr[k] = (flags & TGFX_MF_LITBAKED) ? v0->cn.rgba[k] : v0->cn.nrm[k];
            if (nr[k] > 127) nr[k] = 127;
        }
        const float n0 = (float) nr[0] * (1.0f / 127.0f);
        const float n1 = (float) nr[1] * (1.0f / 127.0f);
        const float n2 = (float) nr[2] * (1.0f / 127.0f);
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
        || !c3d_fx_sky(&sky, &us, &vs))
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
    if (!c3d_fx_sky(&e->sky, &us, &vs)) return -1;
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
 * the memory column, s = x / 256. The portrait viewport is applyViewport's, from the same logical rect. With 2x
 * antialiasing or 800 columns target and texture both double along that axis, so s and t stay. */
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
    /* A unit with a texture bound is sampled by every fragment after it: leave a small one. Never NULL on units 1
     * and 2: the vendored citro3d's C3D_TexBind reads the texture's type there (lib/citro3d/source/texture.c,
     * `unitId > 0 && C3D_TexGetType(tex)`), so a NULL is a read of address 12: a data abort on the console (Mandarine
     * reads 0 and carries on; it logged one "unmapped Read32 @ 0x0000000C" per frame from this line, effects on or
     * off, because the list begin marks unit 2 unknown). Unit 2 held a white texture before the effects used it
     * (gfx_citro3d.cpp setupPipeline, sWhiteTex), so white is also the state the rest of the frame had. */
    if ((s_fx_u2 || s_fx_u1_sky) && !s_fx_white_ok && C3D_TexInit(&s_fx_white, 8, 8, GPU_RGBA8)) {
        memset(s_fx_white.data, 0xFF, s_fx_white.size);
        GSPGPU_FlushDataCache(s_fx_white.data, s_fx_white.size);
        s_fx_white_ok = 1;
    }
    if (s_fx_u2) { if (s_fx_white_ok) C3D_TexBind(2, &s_fx_white); s_fx_u2 = 0; }
    if (s_fx_u1_sky) {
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
    c3d_bool_put(s_nat_u.grass_en, 0);
    c3d_bool_put(s_nat_u.wrefl_en, 0);
    c3d_bool_put(s_nat_u.wbaked_en, 0);
    s_upl_fx_wrefl = 0;
    s_fx_sten = C3D_FX_STEN_UNKNOWN;   /* likewise the stencil test */
    s_upl_fx_on = 0;
    s_upl_fx_heat = 0;
    s_upl_fx_grass = 0;
    s_fx_u1 = NULL; s_bind1_tex = NULL;
    s_fx_u2 = 1;          /* unknown before the list: the first other draw unbinds unit 2 */
}

/* ============================ the shell grass (turok_fx.h seam 7) ============================
 * ONE record per grass section, drawn as several draw packets: per shell, the chunk runs near enough for it.
 * Between shells only the fx block's row 6 (one vec4) and the alpha-test reference change, so a shell after
 * the first costs 8 + 2 command words plus 22 per run: no material apply, no MVP compose, no queued command.
 * The record's own apply (c3d_fx_grass_apply) binds the ramp on unit 1 (the noise is the material's texture on
 * unit 0), uploads the block with shell 0's row and sets shell 0's reference; tgfx_c3d_native_draw_arrays
 * then sees the pending grass and emits the packets (c3d_fx_grass_draws). Both eyes: the packets are inside
 * the left eye's list, which the right eye resubmits with its own delta, so the shells cost CPU once. */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    float       shell[TURFX_GRASS_SHELLS_MAX][4];
    int32_t     ref[TURFX_GRASS_SHELLS_MAX];        /* the alpha references, 0..255 (made at stage time) */
    int         nshell, nck;
    uint16_t    ck[TURFX_GRASS_CK_MAX * 3];         /* (first triangle, triangles, shells) per chunk */
    const void *ramp;                               /* the ramp's C3D_Tex */
    const void *mask;                               /* the baked mask's C3D_Tex (unit 2), NULL without */
} C3dFxGrass;
#define C3D_FX_GRASS_MAX 48
static C3dFxGrass s_fx_gd[C3D_FX_GRASS_MAX];
static int        s_fx_gd_n;
static const C3dFxGrass *s_fxg_pend;               /* applied, not drawn yet */
static void c3d_fx_grass_reset(void) { s_fx_gd_n = 0; s_fxg_pend = NULL; }

/* Stage time: copy the draw's side-table entry (the common pool is reset before the eyes replay). */
static __attribute__((noinline)) int c3d_fx_grass_stage(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    C3dFxGrass *e;
    float us = 1.0f, vs = 1.0f;
    TGfxTex ramp;
    int k;
    if (!g || s_fx_gd_n >= C3D_FX_GRASS_MAX || g->nck > TURFX_GRASS_CK_MAX || g->nshell < 1
        || g->nshell > TURFX_GRASS_SHELLS_MAX) return -1;
    ramp = turok_fx_grass_ramp_tex();
    e = &s_fx_gd[s_fx_gd_n];
    if (ramp == TGFX_NULL || !tgfx_c3d_tex_gpu(ramp, &e->ramp, &us, &vs) || !e->ramp) return -1;
    e->mask = NULL;
    if ((m->key.flags & TGFX_MF_GRASSMASK)
        && (g->mask == TGFX_NULL || !tgfx_c3d_tex_gpu(g->mask, &e->mask, &us, &vs) || !e->mask)) return -1;
    if (e->mask) c3d_tex_hold(g->mask);
    memcpy(e->fx, g->fx, sizeof e->fx);
    memcpy(e->shell, g->shell, sizeof e->shell);
    for (k = 0; k < TURFX_GRASS_SHELLS_MAX; k++) {
        int32_t r = turok_fx_f2i(g->shell[k][3] * 255.0f);   /* no vcvt (9c R2) */
        e->ref[k] = r < 0 ? 0 : (r > 255 ? 255 : r);
    }
    e->nshell = g->nshell;
    e->nck = g->nck;
    memcpy(e->ck, g->ck, (size_t) g->nck * 3 * sizeof e->ck[0]);
    memcpy(e->fx[6], e->shell[0], sizeof e->fx[6]);
    c3d_tex_hold(ramp);
    return s_fx_gd_n++;
}

/* Replay time, after the plan is applied: unit 1 = the ramp (clamped), the fx block with shell 0, its reference. */
static void c3d_fx_stencil_off(void)
{
    C3D_StencilTest(false, GPU_ALWAYS, 0, 0xFF, 0);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_KEEP);
    s_fx_sten = 0;
}
/* The grass marks its pixels (bit TURFX_GRASS_BIT); a light or a shadow takes each pixel once by its own bit, `over`: of those
 * the grass marked. Once per run of draws, not per draw: every stencil call makes citro3d re-send its whole effect block (alpha
 * test, blend, depth), and an unchanged one re-sent per draw is what turns transparent texels opaque on the console
 * (06_material_apply.inc). */
static void c3d_fx_stencil_on(int bit, int over)
{
    const int want = bit | (over << 8);
    if (s_fx_sten == want) return;
    if (over) C3D_StencilTest(true, GPU_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit, bit);
    else C3D_StencilTest(true, bit == TURFX_GRASS_BIT ? GPU_ALWAYS : GPU_NOTEQUAL, bit, bit, bit);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, over ? GPU_STENCIL_INVERT : GPU_STENCIL_REPLACE);
    s_fx_sten = want;
}
static __attribute__((noinline)) void c3d_fx_grass_apply(int fxg_i)
{
    if (turok_fx_grass_marks()) c3d_fx_stencil_on(TURFX_GRASS_BIT, 0); else if (s_fx_sten) c3d_fx_stencil_off();
    const C3dFxGrass *e = &s_fx_gd[fxg_i];
    if (s_fx_u1 != e->ramp) {
        C3D_TexSetWrap((C3D_Tex *) e->ramp, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexSetFilter((C3D_Tex *) e->ramp, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) e->ramp);
        s_fx_u1 = e->ramp;
    }
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    if (e->mask) {
        C3D_TexSetWrap((C3D_Tex *) e->mask, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexSetFilter((C3D_Tex *) e->mask, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(2, (C3D_Tex *) e->mask);
        s_fx_u2 = 1;
    }
    c3d_fx_upload(3, (const float (*)[4]) e->fx);
    if (s_st.aten != 1 || s_st.atref != e->ref[0]) {
        C3D_AlphaTest(true, GPU_GREATER, e->ref[0]);
        s_st.aten = 1; s_st.atref = e->ref[0];
    }
    s_fxg_pend = e;
}

static int c3d_fx_grass_pending(void) { return s_fxg_pend != NULL; }

/* Between two shells: row 6 of the fx block and the alpha-test reference, as direct command words when the
 * buffer has room and citro3d has nothing pending (else through citro3d: its next draw sends them). citro3d's own
 * records follow (C3D_FVUnif holds the row written; the alpha record is put back after the last shell). */
static int c3d_fx_grass_shell(const C3dFxGrass *e, int k)
{
    const int reg = s_nat_u.fx + 6;
    C3D_FVec *row = &C3D_FVUnif[GPU_VERTEX_SHADER][reg];
    const u32 at = 1u | ((u32) GPU_GREATER << 4) | ((u32) e->ref[k] << 8);
    *row = FVec4_New(e->shell[k][0], e->shell[k][1], e->shell[k][2], e->shell[k][3]);
    memcpy(s_upl_fx[6], e->shell[k], sizeof s_upl_fx[6]);
    if (!(*g_c3d_ctx.flags & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) && gpuCmdBuf
        && gpuCmdBufOffset + 10 <= gpuCmdBufSize) {
        const u32 *src = (const u32 *) row;
        u32 *d = &gpuCmdBuf[gpuCmdBufOffset];
        d[0] = 0x80000000u | (u32) reg;                                  /* float uniform config: 32-bit, register */
        d[1] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_CONFIG, 0xF);
        d[2] = src[0];
        d[3] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_DATA, 0xF) | (3u << 20);
        d[4] = src[1]; d[5] = src[2]; d[6] = src[3];
        d[7] = 0;
        d[8] = at;                                                       /* alpha test: on, GREATER, reference */
        d[9] = C3D_HDR(GPUREG_FRAGOP_ALPHA_TEST, 0xF);
        gpuCmdBufOffset += 10;
        return 1;
    }
    C3D_FVUnifDirty[GPU_VERTEX_SHADER][reg] = true;
    C3D_AlphaTest(true, GPU_GREATER, e->ref[k]);
    return 0;                         /* the rest of this record goes through citro3d, which sends both */
}

static __attribute__((noinline)) void c3d_fx_grass_draws(uint32_t first)
{
    const C3dFxGrass *e = s_fxg_pend;
    int k, c, drawn = 0, direct = 1;
    s_fxg_pend = NULL;
    for (k = 0; k < e->nshell; k++) {
        if (k && !c3d_fx_grass_shell(e, k)) direct = 0;
        for (c = 0; c < e->nck; c++) {
            const uint32_t f0 = e->ck[c * 3];
            uint32_t n = 0;
            while (c < e->nck && e->ck[c * 3 + 2] > k && e->ck[c * 3] == f0 + n) { n += e->ck[c * 3 + 1]; c++; }
            if (!n) continue;
            if (!drawn) c3d_native_draw_one(first + f0 * 3u, n * 3u);
            else if (direct) c3d_native_draw_again(first + f0 * 3u, n * 3u);
            else        { c3d_unif_to_citro(); C3D_DrawArrays(GPU_TRIANGLES, (int) (first + f0 * 3u), (int) (n * 3u)); }
            drawn = 1;
            c--;
        }
    }
    /* citro3d's alpha record still says shell 0 (C3D_AlphaTest above): put the GPU back to it, so a later
     * re-send and the GPU agree; the native shadow (s_st) says the same. */
    if (e->nshell > 1) {
        if (!(*g_c3d_ctx.flags & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) && gpuCmdBuf
            && gpuCmdBufOffset + 2 <= gpuCmdBufSize) {
            gpuCmdBuf[gpuCmdBufOffset] = 1u | ((u32) GPU_GREATER << 4) | ((u32) e->ref[0] << 8);
            gpuCmdBuf[gpuCmdBufOffset + 1] = C3D_HDR(GPUREG_FRAGOP_ALPHA_TEST, 0xF);
            gpuCmdBufOffset += 2;
        } else {
            C3D_AlphaTest(true, GPU_GREATER, e->ref[0]);
        }
    }
}

/* ============================ the scene reflection (turok_fx.h seam 2b) ============================
 * The common code's group draw (TGFX_MF_WREFL): unit 0 = the mirror image or the group's baked map (both
 * projective: only unit 0 is; the divisor rides texcoord0w), unit 1 = the sky plane, unit 2 = the scene copy for the wobble. The copy's header carries unit 0's
 * projective mode, and a projective header samples white on units 1 and 2, so unit 2 binds a 2-D alias of it. */
extern const void *gfx_citro3d_mirror_tex(void);     /* gfx_citro3d.cpp: the frame's mirror image, NULL if none */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    const void *sky;             /* unit 1 */
    uint8_t     mirror, warp, baked;
    C3D_Tex     map;             /* unit 0 with `baked`: the map with a projective header */
} C3dFxWrefl;
#define C3D_FX_WREFL_MAX 96
static C3dFxWrefl s_fx_rd[C3D_FX_WREFL_MAX];

static __attribute__((noinline)) int c3d_fx_wrefl_stage(const TGfxMaterial *m)
{
    const TurokFxWreflDraw *w = g_turok_fx_wrefl_cur;
    const TurokFxFrame *f = &g_turok_fx;
    C3dFxWrefl *e;
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f, vx = 0.0f, vy = 0.0f, vw = 240.0f, vh = 400.0f, org[3], aff[4];
    int i;
    if (!w || !w->w || s_fx_rd_n >= C3D_FX_WREFL_MAX) return -1;
    e = &s_fx_rd[s_fx_rd_n];
    memset(e, 0, sizeof *e);
    if (f->sky_valid) c3d_fx_sky(&sky, &us, &vs);
    if (!sky) {   /* no sky this frame: a small white texture tinted by a zero sky tint */
        if (!s_fx_white_ok && C3D_TexInit(&s_fx_white, 8, 8, GPU_RGBA8)) {
            memset(s_fx_white.data, 0xFF, s_fx_white.size);
            GSPGPU_FlushDataCache(s_fx_white.data, s_fx_white.size);
            s_fx_white_ok = 1;
        }
        if (!s_fx_white_ok) return -1;
        sky = &s_fx_white;
    }
    e->sky = sky;
    /* the group's object space: world minus its origin (the rows are a translation) */
    for (i = 0; i < 3; i++) org[i] = w->w->model[i][3];
    e->fx[0][0] = f->eye[0] - org[0]; e->fx[0][1] = f->eye[1] - org[1]; e->fx[0][2] = f->eye[2] - org[2];
    e->fx[0][3] = f->sky_h - org[1];
    turok_fx_sky_affine(us, vs, 1, aff);           /* uv = world.xz * a + b = obj.xz * a + (b + org.xz * a) */
    e->fx[1][0] = aff[0]; e->fx[1][1] = aff[1]; e->fx[1][2] = aff[2] + org[0] * aff[0]; e->fx[1][3] = aff[3] + org[2] * aff[1];
    if (s_vp[2] > 0 && s_vp[3] > 0) {   /* the heat warp's portrait mapping of the copy */
        int lx = s_vp[0], ly = s_vp[1], lw = s_vp[2], lh = s_vp[3], py;
        if (lx + lw > 400) lw = 400 - lx;
        if (ly + lh > 240) lh = 240 - ly;
        py = 400 - (lx + lw);
        if (py < 0) py = 0;
        vx = (float) ly; vy = (float) py; vw = (float) lh; vh = (float) lw;
    }
    /* shifts of A * (panel size) / w pixels along both panel axes, as the GL program's A * (target width) / w; the image is
     * half the copy's size in a texture half as large, so both share the units: s along the panel's 240 lines (A * 400 / w
     * pixels over 256), t along its 400 columns (over 512) */
    e->fx[2][0] = w->plane[1] * vh * (1.0f / 256.0f);
    e->fx[2][1] = w->plane[1] * vh * (1.0f / 512.0f);
    e->fx[2][2] = -112.0f / 512.0f;
    e->fx[2][3] = w->plane[2];
    e->fx[3][0] = 0.5f * vw * (1.0f / 256.0f); e->fx[3][3] = (vx + 0.5f * vw) * (1.0f / 256.0f);
    e->fx[4][1] = 0.5f * vh * (1.0f / 512.0f); e->fx[4][3] = (vy + 0.5f * vh + 112.0f) * (1.0f / 512.0f);
    e->fx[5][0] = w->warp[0] * vh * (1.0f / 256.0f);
    e->fx[5][1] = w->warp[0] * vh * (1.0f / 512.0f);
    e->fx[5][2] = w->warp[3];
    e->fx[6][0] = w->wfade[0]; e->fx[6][1] = w->wfade[1];
    e->mirror = (m->key.flags & TGFX_MF_WR_MIRROR) != 0;
    if (w->map != TGFX_NULL) {
        const void *t = NULL;
        if (!tgfx_c3d_tex_gpu(w->map, &t, &us, &vs) || !t) return -1;   /* the plan expects it */
        e->map = *(const C3D_Tex *) t;
        e->map.param = (e->map.param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
        C3D_TexSetWrap(&e->map, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        e->baked = 1;
        c3d_tex_hold(w->map);
        e->fx[2][0] = 2.0f * w->plane[1]; e->fx[2][1] = (m->key.flags & TGFX_MF_WR_WARP) ? 0.0f : 1.0f; e->fx[2][2] = w->strength;
        e->fx[6][2] = w->lid[0] - org[1] * w->lid[1]; e->fx[6][3] = w->lid[1];
        for (i = 0; i < 4; i++) e->fx[7][i] = w->box[i] - org[(i & 1) * 2];
        for (i = 0; i < 3; i++) e->fx[8][i] = w->cap[i] - org[i];
        e->fx[5][3] = w->clear[0]; e->fx[8][3] = w->clear[1];
    }
    e->warp = (m->key.flags & TGFX_MF_WR_WARP) != 0;
    if (f->sky_valid) c3d_tex_hold(f->sky_tex);
    return s_fx_rd_n++;
}

static int c3d_fx_wrefl_ready(int fxw_i)
{
    return fxw_i < 0 || ((!s_fx_rd[fxw_i].warp || gfx_citro3d_scene_copy_tex() != NULL)
                         && (!s_fx_rd[fxw_i].mirror || gfx_citro3d_mirror_tex() != NULL));
}

static __attribute__((noinline)) void c3d_fx_wrefl_apply(int fxw_i, const C3D_Mtx *tf)
{
    static C3D_Tex copy2d;           /* the copy as a 2-D texture (see the section note) */
    C3dFxWrefl *e = &s_fx_rd[fxw_i];
    if (e->mirror || e->baked) {
        const void *t = e->baked ? (const void *) &e->map : gfx_citro3d_mirror_tex();
        if (s_bind0_tex != t) {
            C3D_TexBind(0, (C3D_Tex *) t);
            s_bind0_tex = t; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
        }
    }
    if (s_fx_u1 != e->sky) {
        C3D_TexSetWrap((C3D_Tex *) e->sky, GPU_REPEAT, GPU_REPEAT);
        C3D_TexSetFilter((C3D_Tex *) e->sky, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) e->sky);
        s_fx_u1 = e->sky;
    }
    if (e->warp) {
        const C3D_Tex *c = (const C3D_Tex *) gfx_citro3d_scene_copy_tex();
        if (c && (copy2d.data != c->data || copy2d.dim != c->dim)) {
            copy2d = *c;
            copy2d.param = (c->param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_2D);
        }
        C3D_TexBind(2, &copy2d);
        s_fx_u2 = 1;
    }
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    if (!e->baked) { e->fx[7][2] = tf->r[1].z; e->fx[7][3] = tf->r[1].w; }   /* the eye's parallax (gfx_citro3d.cpp buildTransform; 0 = none) */
    c3d_fx_upload(e->baked ? 5 : 4, (const float (*)[4]) e->fx);
}

/* ============================ the flames' light (turok_fx.h seam 9) ============================
 * The grass's vertex path with the light's rows; the two textures are the material's own (units 0 and 1). */
#define C3D_FX_LIGHT_MAX 288        /* FXL_DRAWS (common/09_fxlight.inc) */
extern const void *gfx_citro3d_sil_tex(int i);       /* gfx_citro3d.cpp: a shaped shadow's outline, NULL if none */
static struct { float fx[C3D_FX_ROWS][4]; uint8_t bit, sil, reach, over; } s_fx_ld[C3D_FX_LIGHT_MAX];
static __attribute__((noinline)) int c3d_fx_light_stage(void)
{
    const TurokFxLightDraw *d = g_turok_fx_light_cur;
    if (!d || s_fx_ld_n >= C3D_FX_LIGHT_MAX) return -1;
    memcpy(s_fx_ld[s_fx_ld_n].fx, d->fx, sizeof d->fx);
    s_fx_ld[s_fx_ld_n].bit = d->bit; s_fx_ld[s_fx_ld_n].sil = d->sil; s_fx_ld[s_fx_ld_n].reach = d->reach; s_fx_ld[s_fx_ld_n].over = d->over;
    return s_fx_ld_n++;
}
static int c3d_fx_light_ready(int fxl_i)
{
    return fxl_i < 0 || !s_fx_ld[fxl_i].sil || gfx_citro3d_sil_tex(s_fx_ld[fxl_i].sil - 1) != NULL;
}
static __attribute__((noinline)) void c3d_fx_light_apply(int fxl_i)
{
    const u32 bit = s_fx_ld[fxl_i].bit;
    if (s_fx_ld[fxl_i].sil) {        /* unit 0 = the outline */
        const void *t = gfx_citro3d_sil_tex(s_fx_ld[fxl_i].sil - 1);
        if (s_bind0_tex != t) {
            C3D_TexBind(0, (C3D_Tex *) t);
            s_bind0_tex = t; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
        }
    }
    if (s_fx_ld[fxl_i].reach) { if (s_fx_sten) c3d_fx_stencil_off(); }      /* the outline image has no stencil */
    else c3d_fx_stencil_on((int) bit, s_fx_ld[fxl_i].over);
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    c3d_fx_upload(3, (const float (*)[4]) s_fx_ld[fxl_i].fx);
}
