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
    TGFX_STAGE_WATER_BAKE  = 11,   /* host build tool: the water bake's capture */
    TGFX_STAGE_INK         = 12,   /* PC: the picture so far becomes a line drawing ... */
    TGFX_STAGE_INK_WEAPON  = 13    /* ... and the weapon over it, if the depth was cleared for one */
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

/* ============================ what the effects ask of it ============================ */
/* The projection the next draws are staged under (the camera included), row vectors. */
const float    *turok_stage_projection(void);
void            turok_stage_set_projection(const float m[16]);
TGfxNativeDraw *turok_stage_record(uint32_t idx1);         /* a record of this frame, 1-based; NULL = there is none */
/* The posed actor's box and the matrix it was made under (turok_skin.h), for the skinned draw being staged. */
const float    *turok_stage_skin_box(const float **mn, const float **mx);
uint32_t turok_native_stage_op(uint8_t kind);              /* a step of the frame at this place in the stream; its record, 0 = no room */
/* An effect's draw under its own matrix (the world projection for world-space quads): the modelview stack is not touched. `fx`: the draw's entry in
 * the effect's table, handed back at replay; -1 = none. Not culled. Returns the record, 0 = no room. */
uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim, const TGfxDrawState *st, const float *mp, int fx);
uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp, int fx);

/* What an effect makes for itself lives in a slot (a static of its own) and is owned by the slot's address (common/02_ownership.inc). */
void     slot_mesh_drop(TGfxMesh *slot);
void     slot_tex_drop(TGfxTex *slot);
TGfxMesh slot_mesh_create(TGfxMesh *slot, const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hash);
TGfxTex  slot_tex_create(TGfxTex *slot, int w, int h, const void *rgba, uint64_t hash);
/* A texture without an owner: made once and kept for good in the caller's static (the ramps, noise, strips). */
TGfxTex  pinned_tex_create(int w, int h, const void *rgba, uint64_t hash);
TGfxTex  pinned_tex_create_hd(const TGfxHdImage *im, uint64_t hash);

#endif /* TGFX_STAGE_H */
