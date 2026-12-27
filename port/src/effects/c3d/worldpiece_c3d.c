/* worldpiece_c3d.c -- a world piece under a flame's light or a shadow, on the PICA: the ground detail's vertex program with the light's rows. Its two
 * textures are the material's own. */
#include "fx_c3d.h"

typedef struct { C3dFxRows fx; uint8_t bit, sil, reach, over; } C3dFxPiece;
static struct { C3dFxPiece draw[TURFX_LIGHT_MAX]; int n; } s_piece;
void c3d_fx_light_reset(void) { s_piece.n = 0; }

__attribute__((noinline)) int c3d_fx_light_stage(void)
{
    const TurokFxLightDraw *d = g_turok_fx_light_cur;
    C3dFxPiece *e;
    if (!d || s_piece.n >= TURFX_LIGHT_MAX) return -1;
    e = &s_piece.draw[s_piece.n];
    memcpy(e->fx, d->fx, sizeof d->fx);
    e->bit = d->bit; e->sil = d->sil; e->reach = d->reach; e->over = d->over;
    return s_piece.n++;
}
int c3d_fx_light_ready(int i) { return !s_piece.draw[i].sil || gfx_citro3d_sil_tex(s_piece.draw[i].sil - 1) != NULL; }
__attribute__((noinline)) void c3d_fx_light_apply(int i)
{
    const C3dFxPiece *e = &s_piece.draw[i];
    if (e->sil) c3d_fx_bind0(gfx_citro3d_sil_tex(e->sil - 1));
    if (e->reach) c3d_fx_stencil_off();          /* the outline image has no stencil */
    else c3d_fx_stencil_on(e->bit, e->over);
    c3d_fx_unit1_used();
    c3d_fx_upload(C3D_FX_SHELLS, (const float (*)[4]) e->fx);
}
