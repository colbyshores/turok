/* water_mirror_c3d.c -- the mirror image in the water's overlay draw on the PICA. The image itself is drawn by gfx_citro3d.cpp (drawMirror). */
#include "water_c3d.h"

/* The image is half the scene copy's size in a texture half as large, so both share the screen's rows. Also the draw without any reflection image:
 * the sky plane alone. */
void c3d_fx_mirror_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w)
{
    float vw, vh;
    e->program = C3D_FX_MIRROR;
    e->image = w->method == TURFX_OVER_MIRROR && w->of.mirror.image;
    c3d_fx_screen_rows(e->fx[3], e->fx[4], &vw, &vh);
    e->fx[2][0] = w->ripple * vh * (1.0f / 256.0f);
    e->fx[2][1] = w->ripple * vh * (1.0f / 512.0f);
    e->fx[2][2] = -112.0f / 512.0f;
}
/* The eye's shift, taken back out of the image's place (gfx_citro3d.cpp buildTransform; 0 = none). */
void c3d_fx_mirror_parallax(C3dFxWrefl *e, const C3D_Mtx *tf) { e->fx[7][2] = tf->r[1].z; e->fx[7][3] = tf->r[1].w; }
