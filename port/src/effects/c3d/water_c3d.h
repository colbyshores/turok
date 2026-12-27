/* water_c3d.h -- one overlay draw of the water on the PICA (water_c3d.c), and what a reflection adds to it: the mirror (water_mirror_c3d.c) and
 * the cube (water_cube_c3d.c) do not know each other. */
#ifndef WATER_C3D_H
#define WATER_C3D_H
#include "fx_c3d.h"

typedef struct {
    C3dFxRows   fx;
    const void *sky;             /* unit 1 */
    uint8_t     program;         /* C3D_FX_MIRROR, _CUBE or _WOBBLE */
    uint8_t     image;           /* MIRROR: unit 0 is the mirror image */
    int           nrun;
    TurokFxTriRun run[TURFX_WRUN_MAX];   /* one draw packet each */
    C3D_Tex     map;             /* CUBE: unit 0, the map with a projective header */
} C3dFxWrefl;
void c3d_fx_mirror_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w);
void c3d_fx_mirror_parallax(C3dFxWrefl *e, const C3D_Mtx *tf);
int  c3d_fx_cube_stage(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3]);   /* 0 = the map has no image */

#endif /* WATER_C3D_H */
