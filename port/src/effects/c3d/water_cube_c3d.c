/* water_cube_c3d.c -- the baked surroundings in the water's overlay draw on the PICA. */
#include "water_c3d.h"

int c3d_fx_cube_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3])
{
    const TurokFxWaterCube *q = &w->of.cube;
    const void *t = NULL;
    float us, vs;
    int i;
    if (!tgfx_c3d_tex_gpu(q->map, &t, &us, &vs) || !t) return 0;
    e->program = C3D_FX_CUBE;
    e->map = *(const C3D_Tex *) t;
    e->map.param = (e->map.param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
    C3D_TexSetWrap(&e->map, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    c3d_tex_hold(q->map);
    e->fx[2][0] = 2.0f * w->ripple; e->fx[2][2] = w->strength;
    e->fx[5][3] = q->clear[0];
    e->fx[6][2] = q->lid[0] - org[1] * q->lid[1]; e->fx[6][3] = q->lid[1];
    for (i = 0; i < 4; i++) e->fx[7][i] = q->box[i] - org[(i & 1) * 2];
    for (i = 0; i < 3; i++) e->fx[8][i] = q->cap[i] - org[i];
    e->fx[8][3] = q->clear[1];
    return 1;
}
