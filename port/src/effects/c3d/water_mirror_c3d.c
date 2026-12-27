/* water_mirror_c3d.c -- the mirror image in the water's overlay draw on the PICA. The image itself is drawn by gfx_citro3d.cpp (drawMirror). */
#include "water_c3d.h"

/* The image fills its 128 x 256 texture, the view in the middle; the rest is the margin for the shifts past the view's edge: the ripple's,
 * and in 3D the eyes'. At half the screen's density it is 56 screen pixels left and right, 8 up and down. Water near the eye needs more
 * (150 and 50 for a swimmer who looks down): the density gives way, up to these margins, of the half view. */
#define MIRROR_SIDE_MAX 1.0f
#define MIRROR_UP_MAX   0.5f
static float s_scale[2];     /* this frame's */
void tgfx_mirror_scale(const float water[2], float ripple, float k[2])
{
    float s[4], t[4], lines, columns, dz, dw, side, up;
    c3d_fx_screen_rows(s, t, &lines, &columns);
    side = 2.0f * ripple;
    up = side * columns / lines;
    if (gfx_citro3d_eye_shear(&dz, &dw, 0)) side += fabsf(dz * 0.5f * (water[0] - water[1]) + dw * water[1]) / water[1];
    if (TURFX_LT(MIRROR_SIDE_MAX, side)) side = MIRROR_SIDE_MAX;
    if (TURFX_LT(MIRROR_UP_MAX, up)) up = MIRROR_UP_MAX;
    if (TURFX_LT(side, 512.0f / columns - 1.0f)) side = 512.0f / columns - 1.0f;
    if (TURFX_LT(up, 256.0f / lines - 1.0f)) up = 256.0f / lines - 1.0f;
    s_scale[0] = k[0] = 1.0f / (1.0f + side);
    s_scale[1] = k[1] = 1.0f / (1.0f + up);
}
/* Also the draw without any reflection image: the sky plane alone. */
void c3d_fx_mirror_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w)
{
    float vw, vh;
    e->program = C3D_FX_MIRROR;
    e->image = w->method == TURFX_OVER_MIRROR && w->of.mirror.image;
    c3d_fx_screen_rows(e->fx[3], e->fx[4], &vw, &vh);
    e->fx[2][0] = w->ripple * vh / vw * s_scale[1];
    e->fx[2][1] = -w->ripple * s_scale[0];
    e->fx[3][0] = 0.5f * s_scale[1]; e->fx[4][1] = 0.5f * s_scale[0];
    e->fx[3][3] = e->fx[4][3] = 0.5f;    /* the view is in the image's middle */
}
/* The eye's shift, taken back out of the image's place (gfx_citro3d.cpp buildTransform; 0 = none). */
void c3d_fx_mirror_parallax(C3dFxWrefl *e, const C3D_Mtx *tf) { e->fx[7][2] = tf->r[1].z; e->fx[7][3] = tf->r[1].w; }
