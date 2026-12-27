/* heat_c3d.c -- the heat warp on the PICA: a draw samples the scene copy (unit 0, projective) at its displaced screen position and gates its alpha
 * with the noise texture on unit 1. */
#include "fx_c3d.h"

typedef struct {
    C3dFxRows   fx;
    const void *noise;           /* the noise texture's C3D_Tex */
} C3dFxHeat;
static struct { C3dFxHeat draw[TURFX_HEAT_MAX]; int n; } s_heat;
void c3d_fx_heat_reset(void) { s_heat.n = 0; }

__attribute__((noinline)) int c3d_fx_heat_stage(void)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    const TGfxTex noise = turok_fx_heat_noise_tex();
    C3dFxHeat *e;
    float us = 1.0f, vs = 1.0f, vw, vh;
    if (!h || s_heat.n >= TURFX_HEAT_MAX) return -1;
    e = &s_heat.draw[s_heat.n];
    if (noise == TGFX_NULL || !tgfx_c3d_tex_gpu(noise, &e->noise, &us, &vs) || !e->noise) return -1;
    memset(e->fx, 0, sizeof e->fx);
    c3d_fx_screen_rows(e->fx[0], e->fx[1], &vw, &vh);
    memcpy(e->fx[2], h->wave[0], sizeof e->fx[2]);
    memcpy(e->fx[3], h->wave[1], sizeof e->fx[3]);
    /* screen-up is +s over the portrait width, screen-right is -t over the portrait height */
    e->fx[4][0] = h->disp[0] * vw * (1.0f / 256.0f); e->fx[4][1] = -h->disp[1] * vh * (1.0f / 512.0f);
    e->fx[4][2] = h->disp[2] * vw * (1.0f / 256.0f); e->fx[4][3] = -h->disp[3] * vh * (1.0f / 512.0f);
    memcpy(e->fx[5], h->ramp, sizeof e->fx[5]);
    memcpy(e->fx[6], h->noise, sizeof e->fx[6]);
    c3d_tex_hold(noise);
    return s_heat.n++;
}

__attribute__((noinline)) void c3d_fx_heat_apply(int i)
{
    const C3dFxHeat *e = &s_heat.draw[i];
    c3d_fx_bind0(gfx_citro3d_scene_copy_tex());
    c3d_fx_bind1(e->noise, GPU_REPEAT);
    c3d_fx_upload(C3D_FX_HEAT, (const float (*)[4]) e->fx);
}
