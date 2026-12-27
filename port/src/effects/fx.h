/* fx.h -- what the effects' common parts offer each other, and what the renderer's stage and replay (common/07_stage_replay.inc) ask of
 * them. The game sees turok_fx.h, the backends fx_draw.h.
 *
 * An effect is a file here with one struct of state; its draw parts are effects/gl/ and effects/c3d/. fx.c calls the effects: when a level
 * loads, at the overlay point and at the end of a frame. The calls are plain calls in one order each: an effect comes in at different points of
 * the frame (before the world, after it, after the actors, at the overlay point), so a table of functions would say less than the lists do. */
#ifndef FX_H
#define FX_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fx_draw.h"
#include "../tgfx_stage.h"
#include "turok_dev.h"
#include "turok_env.h"
#include "turok_host.h"
#include "turok_log.h"
#include "fx_util.h"

/* ============================ the stage: a world draw is recorded ============================ */
/* What it tests for every world draw; each effect opens and closes its own. Defined in the stage's own file, beside what it reads there. */
typedef struct {
    int light;       /* fx_lights: flames light the world, and their pieces are not staged yet */
    int shadow;      /* fx_shadows 2: an enemy is being drawn, or the last frame had shadows and the world's pieces are wanted */
    int mirror;      /* fx_water 2: the mirrored walk is staging: no effect takes its draws */
} FxGate;
extern FxGate g_fx_gate;
/* The translucent world render modes a water surface can use: the water classifier's first test, one shift and a mask. */
#define TURFX_XLU_WORLD_MASK ((1u << TGFX_RM_PASS_XLU_SURF) | (1u << TGFX_RM_FOG_SHADE_A_XLU_SURF) \
                              | (1u << TGFX_RM_PASS_ZB_XLU_SURF) | (1u << TGFX_RM_FOG_SHADE_A_XLU_SURF_ZUPD) \
                              | (1u << TGFX_RM_XLU_INTER) | (1u << TGFX_RM_XLU_SURF))
#define turok_fx_water_cand(rm) ((rm) < 32u && ((TURFX_XLU_WORLD_MASK >> (rm)) & 1u))
void turok_fx_water_stage(TGfxNativeDraw *d, uint32_t idx1, const float *mv);
void turok_fx_grass_collect(const TGfxNativeDraw *d, const float *mv);
void turok_fx_light_collect(const TGfxNativeDraw *d, const float *mv);
void turok_fx_shadow_collect(const TGfxNativeDraw *d, const float *mv);
/* What the effects take from a world draw as it is staged (record idx1, not culled); mv = its modelview (object -> world: the projection carries
 * the camera), row vectors, M[i][j] = mv[i * 4 + j]. */
static inline void turok_fx_world_draw(TGfxNativeDraw *d, uint32_t idx1, const float *mv)
{
    if (g_fx_gate.mirror) return;
    if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(d->mat.key.render)) turok_fx_water_stage(d, idx1, mv);
    if (g_cfg_fx_grass) turok_fx_grass_collect(d, mv);
    if (g_fx_gate.light) turok_fx_light_collect(d, mv);
    if (g_fx_gate.shadow) turok_fx_shadow_collect(d, mv);
}
/* Every dynamic draw while fx_glow or fx_heat is on, mv as above (fx_sources). */
void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim, const float *mv);
/* A round shadow's matrix, before the cull, while fx_shadows is on (shadow_round). */
void turok_fx_shadow_stretch(float mp[16], const float *mv);

/* ============================ the replay ============================ */
#define TURFX_DRAW_FLAGS (TGFX_MF_GRASS | TGFX_MF_GLOWLIGHT | TGFX_MF_WREFL | TGFX_MF_HEAT)   /* the effects' own draws */
int  turok_fx_params(const TGfxNativeDraw *d);     /* the draw's parameters into its g_turok_fx_*_cur; 0 = it has none */
void turok_fx_params_done(void);
void turok_fx_grass_use(int i);                    /* entry i of the effect's table */
void turok_fx_heat_use(int i);
void turok_fx_water_use(int i);
void turok_fx_overlay_use(int i);
/* the steps of the frame that are an effect's */
void turok_fx_mirror_replay(int on);
void turok_fx_rays_replay(int draw);               /* 0 = the mask, 1 = the shafts */
void turok_fx_wbake_apply(void);                   /* PC */

/* ============================ fx.c ============================ */
void  turok_fx_view_now(void);                     /* the frame's eye, axes and sun, read once */
float turok_fx_fog_at(const float p[3], float *w_out);   /* the frame's fog factor at a world point (0 = clear, 1 = fogged) and its clip w */
void  turok_fx_end_frame(void);

/* ============================ fx_sources.c: flames, shots and other emitters ============================ */
enum { TURFX_SRC_GLOW = 1, TURFX_SRC_HEAT = 2, TURFX_SRC_LIGHT = 4,   /* LIGHT: it lights the world */
       TURFX_SRC_LAVA = 8,     /* with HEAT: merged from lava emitters (the evidence of a molten pool) */
       TURFX_SRC_SHOT = 16,    /* an energy shot in flight; never merged with a flame */
       TURFX_SRC_TORCH = 32 }; /* with LIGHT: a known torch, niche or brazier: it burns on, where a burst is gone at once */
typedef struct {
    float   pos[3];           /* world centre */
    float   radius;           /* world radius of the merged emitter */
    float   lowest;           /* lowest world y of the merged particles */
    uint8_t rgb[3];           /* the emitter's colour (its particles' PRIM) */
    uint8_t kinds;            /* TURFX_SRC_* */
    int     n;                /* particles merged */
    float   dist2;            /* squared distance to the eye */
    float   vel[3];           /* SHOT: the shot's world velocity (units per second); 0 for every other kind */
} TurokFxSource;
/* Each emitter's largest sprite, for its halo: a torch is many particles, and one halo each would let a near torch take every slot. Chosen anew
 * each frame by area x alpha, so the halo follows the animation and the flicker. */
typedef struct {
    TGfxVtxDyn v[6];              /* the sprite's own quad, world space, raw UVs kept */
    float   c[3];                 /* world centre */
    float   r2;                   /* squared world radius */
    float   dist2;                /* squared distance to the eye */
    float   fade;                 /* the sprite's own alpha, 0..1 (PRIM a / 255) */
    float   score;                /* r2 * fade: the largest is the emitter's */
    TGfxTex tex;                  /* its texture (the animated frame) */
    float   ts, tt, tq, tu;       /* its tex_scale / tex_q */
    uint8_t rgb[3];               /* the emitter's colour */
    uint32_t wrap;                /* its CLAMP/MIRROR bits: the halo folds exactly like the sprite; and its SHOT bit */
    int      valid;
} TurokFxSprite;
#define TURFX_SRC_MAX 24
int  turok_fx_sources(const TurokFxSource **out);         /* this frame's list, finished: nearest first */
const TurokFxSprite *turok_fx_source_sprites(void);       /* their sprites, same index */
int  turok_fx_sources_any(int kinds);                     /* has the frame a source of these kinds? 0 kinds = any */
void turok_fx_sources_shot(const float *vel);             /* the velocity of the shot that is staged next */
void turok_fx_sources_tex(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t hash);   /* a decoded sprite's brightness */
void turok_fx_sources_end_frame(void);

/* ============================ the effects, as fx.c and each other call them ============================ */
void turok_fx_build_halos(void);                                      /* fx_glow.c */
void turok_fx_heat_stage(void);                                       /* fx_heat.c */
void turok_fx_heat_end_frame(void);
void turok_fx_grass_level(int level);                                 /* fx_ground.c */
void turok_fx_grass_end_frame(void);
TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv);           /* the floor of a world piece that grows grass (its object space), else TGFX_NULL */
void turok_fx_water_level(int level);                                 /* fx_water.c */
void turok_fx_water_overlays(void);
void turok_fx_water_end_frame(void);
void turok_fx_wbake_stage(void);                                      /* water_bake.c (PC) */
void turok_fx_rays_mask(void);                                        /* fx_rays.c */
void turok_fx_rays_draw(void);
void turok_fx_light_level(void);                                      /* fx_lights.c */
void turok_fx_light_update(void);
void turok_fx_light_end_frame(void);
typedef struct { float pos[3], reach, col[3]; uint8_t flame, burst, bit; } TurokFxLight;   /* flame: which one, from frame to frame */
int  turok_fx_lights(const TurokFxLight **out);                       /* the flames that light this frame */
void turok_fx_shadow_end_frame(void);                                 /* fx_shadows.c */
void turok_fx_round_end_frame(void);                                  /* shadow_round.c */
void turok_sunlight_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3]);   /* fx_sunlight.c */

#endif /* FX_H */
