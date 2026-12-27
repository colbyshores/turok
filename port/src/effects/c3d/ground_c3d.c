/* ground_c3d.c -- the ground detail on the PICA. One record per grass section, drawn as several draw packets: per shell, the chunk runs near enough
 * for it. Between shells only the fx block's row 6 and the alpha-test reference change, so a shell after the first costs 8 + 2 command words plus
 * 22 per run: no material, no matrix, no queued command. The right eye resubmits them, so the shells cost CPU once. */
#include "fx_c3d.h"

typedef struct {
    C3dFxRows   fx;
    float       shell[TURFX_GRASS_SHELLS_MAX][4];
    int32_t     ref[TURFX_GRASS_SHELLS_MAX];        /* the alpha references, 0..255 (made at stage time) */
    int         nshell, nck;
    uint16_t    ck[TURFX_GRASS_CK_MAX * 3];         /* (first triangle, triangles, shells) per chunk */
    const void *ramp;                               /* unit 1; the noise is the material's texture */
    const void *mask;                               /* unit 2, the baked mask; NULL without */
} C3dFxGrass;
static struct {
    C3dFxGrass draw[TURFX_GRASS_MAX];
    int        n;
    const C3dFxGrass *applied;                      /* the one g_c3d_fx_shells is about */
} s_ground;
int g_c3d_fx_shells;
void c3d_fx_grass_reset(void) { s_ground.n = 0; g_c3d_fx_shells = 0; }

/* Stage time: copy the draw's side-table entry (the common one is reset before the eyes replay). */
__attribute__((noinline)) int c3d_fx_grass_stage(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    C3dFxGrass *e;
    float us = 1.0f, vs = 1.0f;
    TGfxTex ramp;
    int k;
    if (!g || s_ground.n >= TURFX_GRASS_MAX || g->nck > TURFX_GRASS_CK_MAX || g->nshell < 1
        || g->nshell > TURFX_GRASS_SHELLS_MAX) return -1;
    ramp = turok_fx_grass_ramp_tex();
    e = &s_ground.draw[s_ground.n];
    if (ramp == TGFX_NULL || !tgfx_c3d_tex_gpu(ramp, &e->ramp, &us, &vs) || !e->ramp) return -1;
    e->mask = NULL;
    if ((m->key.flags & TGFX_MF_GRASSMASK)
        && (g->mask == TGFX_NULL || !tgfx_c3d_tex_gpu(g->mask, &e->mask, &us, &vs) || !e->mask)) return -1;
    if (e->mask) c3d_tex_hold(g->mask);
    memcpy(e->fx, g->fx, sizeof e->fx);
    memcpy(e->shell, g->shell, sizeof e->shell);
    for (k = 0; k < TURFX_GRASS_SHELLS_MAX; k++) {
        int32_t r = turok_fx_f2i(g->shell[k][3] * 255.0f);   /* no vcvt */
        e->ref[k] = r < 0 ? 0 : (r > 255 ? 255 : r);
    }
    e->nshell = g->nshell;
    e->nck = g->nck;
    memcpy(e->ck, g->ck, (size_t) g->nck * 3 * sizeof e->ck[0]);
    memcpy(e->fx[6], e->shell[0], sizeof e->fx[6]);
    c3d_tex_hold(ramp);
    return s_ground.n++;
}

/* Shell 0's row and reference go with the state. */
__attribute__((noinline)) void c3d_fx_grass_apply(int i)
{
    const C3dFxGrass *e = &s_ground.draw[i];
    if (turok_fx_grass_marks()) c3d_fx_stencil_on(TURFX_GRASS_BIT, 0); else c3d_fx_stencil_off();
    c3d_fx_bind1(e->ramp, GPU_CLAMP_TO_EDGE);
    if (e->mask) c3d_fx_bind2(e->mask);
    c3d_fx_upload(C3D_FX_SHELLS, (const float (*)[4]) e->fx);
    c3d_fx_alpha_ref(e->ref[0]);
    s_ground.applied = e;
    g_c3d_fx_shells = 1;
}

__attribute__((noinline)) void c3d_fx_grass_draws(uint32_t first)
{
    const C3dFxGrass *e = s_ground.applied;
    int k, c, drawn = 0, direct = 1;
    g_c3d_fx_shells = 0;
    for (k = 0; k < e->nshell; k++) {
        if (k && !c3d_fx_next_shell(e->shell[k], e->ref[k])) direct = 0;
        for (c = 0; c < e->nck; c++) {
            const uint32_t f0 = e->ck[c * 3];
            uint32_t n = 0;
            while (c < e->nck && e->ck[c * 3 + 2] > k && e->ck[c * 3] == f0 + n) { n += e->ck[c * 3 + 1]; c++; }
            if (!n) continue;
            if (!drawn) c3d_native_draw_one(first + f0 * 3u, n * 3u);
            else if (direct) c3d_native_draw_again(first + f0 * 3u, n * 3u);
            else c3d_native_draw_slow(first + f0 * 3u, n * 3u);
            drawn = 1;
            c--;
        }
    }
    if (e->nshell > 1) c3d_fx_last_shell(e->ref[0]);
}
