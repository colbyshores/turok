/* tgfx_stage.h -- one record of the staging list (common/04_transport.inc): a draw or a step of the frame, in the order the game made
 * them. Private to the renderer's common part and the effects. */
#ifndef TGFX_STAGE_H
#define TGFX_STAGE_H
#include "turok_gfx.h"

/* TGfxNativeDraw.kind */
enum {
    TGFX_STAGE_DRAW        = 0,
    TGFX_STAGE_DEPTH_CLEAR = 1,
    TGFX_STAGE_CULLED      = 2,    /* a mesh draw outside the view volume: never drawn */
    TGFX_STAGE_SUN_PROBE   = 3,    /* the depth at the sun, read between the world and the weapon */
    TGFX_STAGE_SCENE_COPY  = 4,    /* the picture so far, for the effects that sample it */
    TGFX_STAGE_MIRROR_ON   = 5,    /* the draws up to MIRROR_OFF go into the water's mirror image */
    TGFX_STAGE_MIRROR_OFF  = 6,
    TGFX_STAGE_RAYS_MASK   = 7,    /* the open-sky mask of the light shafts ... */
    TGFX_STAGE_RAYS_DRAW   = 8,    /* ... and the shafts over the picture */
    TGFX_STAGE_SIL_ON      = 9,    /* the draws up to SIL_OFF go into outline image `dyn_off` */
    TGFX_STAGE_SIL_OFF     = 10,
    TGFX_STAGE_WATER_BAKE  = 11    /* host build tool: the water bake's capture */
};

typedef struct {
    TGfxMesh mesh;      /* a mesh, or TGFX_NULL for a dynamic draw */
    TGfxMaterial mat;
    int dyn_off;        /* a dynamic draw's first vertex in the frame's pool (an offset: the pool moves as it grows); -1 = use `mesh` */
    int ndyn;
    int16_t prim;
    int16_t fx;         /* an effect's draw: its entry in that effect's table of parameters (effects/), -1 = none */
    uint8_t kind;       /* TGFX_STAGE_* */
    uint8_t tested;     /* 3DS: 1 = the stage cull ran the stereo X and near tests, replay skips them */
    uint8_t screen;     /* TGFX_SCREEN_*: the screen it was staged for */
    /* Everything below is captured as the draw is staged, never at replay: the matrix (modelview * projection, flat, row vectors), and
     * the lights, whose coefficients are a cache keyed to the modelview at their last change. */
    float    mp[16];
    uint8_t  st_fog[4]; int16_t st_fmul, st_foff;
    uint8_t  st_gf, st_df, st_cy2, st_dt, st_du, st_dc, st_dsp, st_zm;
    float    st_ao, st_asc, st_arat; int st_afb;
    uint32_t lit_i;     /* its light block in the side pool */
    uint32_t skin;      /* turok_skin.h: 1 + its entry in s_skins, 0 = not skinned */
} TGfxNativeDraw;

#endif /* TGFX_STAGE_H */
