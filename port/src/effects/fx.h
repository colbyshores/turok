/* fx.h -- what the effects offer each other and the stage (common/07_stage_replay.inc). Private to tgfx_common.c; the
 * engine and the backends see port/include/turok_fx.h. */
#ifndef FX_H
#define FX_H
#include "turok_fx.h"
#include <math.h>

/* ---- the stage calls these for the draws it records ---- */
/* the water classifier's first test, inline at the call: one shift and a mask for every staged mesh while fx_water is on */
#define turok_fx_water_cand(rm) ((rm) < 32u && ((TURFX_XLU_WORLD_MASK >> (rm)) & 1u))
static void turok_fx_water_stage(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv);
static void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim);
static void turok_fx_grass_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2);
static void turok_fx_light_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv);
static void turok_fx_shadow_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv);
static void turok_fx_shadow_stretch(float mp[16]);
/* What the stage tests for every world draw; each effect opens and closes its own. */
static struct {
    int light;       /* fx_lights: flames light the world, and their pieces are not staged yet */
    int shadow;      /* fx_shadows 2: an enemy is being drawn, or the last frame had shadows and the world's pieces are wanted */
    int mirror;      /* fx_water 2: the mirrored walk is staging: no effect takes its draws */
} s_fx_gate;

/* ---- at replay: a flagged record's parameters go into g_turok_fx_*_cur ---- */
static void turok_fx_water_replay(uint32_t idx1);
static void turok_fx_wrefl_replay(uint32_t idx1);
static void turok_fx_heat_replay(uint32_t idx1);
static void turok_fx_grass_replay(uint32_t idx1);
static void turok_fx_light_replay(uint32_t idx1);
/* ... and the stream ops */
static void turok_fx_mirror_replay(int on);
static void turok_fx_rays_replay(int draw);        /* 0 = the mask, 1 = the shafts */
#if !defined(PLATFORM_3DS)
static void turok_fx_wbake_apply(void);
#endif

/* ---- what the stage offers the effects ---- */
static uint32_t turok_native_stage_op(uint8_t kind);
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim, const TGfxDrawState *st, const float *mp);
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float *mp);

/* ---- fx.inc: the frame ---- */
static void  turok_fx_view_now(void);                         /* the frame's eye, axes and sun, read once */
static float turok_fx_fog_at(const float p[3], float *w_out);

/* ---- fx.inc calls the effects at the overlay point, at the end of a frame and when a level loads ---- */
static void turok_fx_heat_stage(void);
static void turok_fx_rays_mask(void);
static void turok_fx_rays_draw(void);
static void turok_fx_light_update(void);
static void turok_fx_wrefl_stage(void);
static void turok_fx_build_halos(void);
#if !defined(PLATFORM_3DS)
static void turok_fx_wbake_stage(void);
#endif
static void turok_fx_heat_end_frame(void);
static void turok_fx_grass_end_frame(void);
static void turok_fx_wrefl_end_frame(void);
static void turok_fx_light_end_frame(void);
static void turok_fx_shadow_end_frame(void);
static void turok_fx_round_end_frame(void);
static void turok_fx_water_end_frame(void);
static void turok_fx_sources_end_frame(void);
static void turok_fx_water_level(int level);
static void turok_fx_light_level(void);
static void turok_fx_grass_level(int level);
static void turok_sunlight_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3]);

/* ---- from one effect to another ---- */
static void turok_fx_sources_finish(void);                    /* fx_sources: radii and order of the frame's list */
static TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv);   /* fx_ground: the floor of a piece that grows grass */
static int  fxgm_lum(const uint8_t *p);

#endif /* FX_H */
