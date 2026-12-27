/* heat.h -- the heat warp's two files: fx_heat.c (the patches over flames and shots, the draws' table) and heat_volume.c (the air over lava). */
#ifndef HEAT_H
#define HEAT_H
#include "fx.h"

#define FXH_CULL_PX 0.5f     /* nothing is drawn whose largest displacement is under this many pixels of the target */
int  fxh_push(const TurokFxHeatDraw *h);             /* a draw's parameters into the table: its place there, -1 = full */

void heat_volume_poll(int again);                    /* cold: the level's lava, read when it changed; again: look now */
int  heat_volume_live(void);                         /* some pool's volume shows, or fades */
/* The frame's volume: which chunks are in view (counted), the screen's x extent xr grown by them. fog = the fog fade over clip w. */
int  heat_volume_cull(const float fog[2], float xr[2], float dt);
void heat_volume_draw(TGfxMaterial *m, const TGfxDrawState *st, const float fog[2]);
void heat_volume_release(void);

/* The world projection's clip of a world point. */
static inline void fxh_clip(const float *P, const float p[3], float c[4])
{
    int j;
    for (j = 0; j < 4; j++) c[j] = p[0] * P[j] + p[1] * P[4 + j] + p[2] * P[8 + j] + P[12 + j];
}
#endif /* HEAT_H */
