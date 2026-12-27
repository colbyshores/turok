/* water.h -- what the water's files share: fx_water.c (which draws are water, their groups, the overlay draws) knows the two
 * reflection methods; water_mirror.c and water_cube.c know nothing of each other. */
#ifndef WATER_H
#define WATER_H
#include "fx.h"

typedef struct { float elev, box[4]; } WaterPool;    /* one of the level's water regions: its height, its xz box (x0 z0 x1 z1) */

/* ---- fx_water ---- */
/* The next group of water in view this frame from *i on: its box and height. 0 = no more. */
int water_in_view(int *i, const float **box, float *h);
#define FXW_LIFT 1.0f                         /* the overlay lies this far over the water */
#define FXW_RIPPLE_AMP 1.5f                   /* the mirror's ripple: a shift of at most AMP * (render width) / w pixels, as the wobble's */
int water_level(void);                        /* the level loaded */
#define FXW_REG_MAX 4096                      /* water triangles read of one level */

/* ---- fx_water 2: the mirror (water_mirror.c) ---- */
int   water_mirror_image(void);               /* this frame has a mirror image */
float water_mirror_share(float h, int image); /* how much of its reflection water at height h shows; image: it shows the image */
void  water_mirror_end_frame(int drawn);      /* `drawn` reflections were staged */

/* ---- fx_water 3: the baked surroundings (water_cube.c) ---- */
#define WATER_PROBE_MAX 48
void  water_cube_load(int level, uint32_t sig, const WaterPool *pool, int npool);   /* the level's probes; none without a pack */
void  water_cube_release(void);
void  water_cube_frame(void);                 /* 3DS: the maps come in while the level runs */
int   water_cube_probes(void);                /* how many the level has */
const float *water_cube_cell(int probe);      /* the water it serves: x0 z0 x1 z1 */
/* The probes that can carry weight on a section of the pool with box b; 0 = the pool has none: the sky alone. */
int   water_cube_serving(int pool, const float b[4], uint8_t probe[WATER_PROBE_MAX]);
void  water_cube_weights(int pool, int self, float x, float z, float *w, float *later);
int   water_cube_ready(int probe);            /* its map is there */
void  water_cube_params(int probe, float h, const TGfxNativeDraw *water, const float proj[16], TurokFxWaterCube *c);

/* The squared horizontal distance of p to the box b (x0 z0 x1 z1), 0 inside. */
static inline float water_dist2(const float b[4], const float p[3])
{
    const float dx = TURFX_LT(p[0], b[0]) ? b[0] - p[0] : (TURFX_LT(b[2], p[0]) ? p[0] - b[2] : 0.0f);
    const float dz = TURFX_LT(p[2], b[1]) ? b[1] - p[2] : (TURFX_LT(b[3], p[2]) ? p[2] - b[3] : 0.0f);
    return dx * dx + dz * dz;
}
/* z = A * w + B of every clip position this projection makes: the matrix's columns 2 and 3 are parallel but for the eye. */
static inline void water_depth_line(const float m[16], const float eye[3], float *A, float *B)
{
    const float ww = 1.0f / (m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
    *A = (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) * ww;
    *B = eye[0] * m[2] + eye[1] * m[6] + eye[2] * m[10] + m[14];
}
#endif /* WATER_H */
