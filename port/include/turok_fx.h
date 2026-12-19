/*
 * turok_fx.h -- the graphics-effects seams shared by the game, the common stage/replay layer and both
 * backends (design: run-data/gfx_fx_study_2026-12-18/DESIGN.md, report: run-data/gfx_effects_2026-12-18/).
 *
 * Every effect is a renderer-only addition behind its own player toggle (turok.cfg `fx_*`, the EFFECTS
 * submenu). With a toggle at 0 its code path is never entered: no per-frame work, no extra draw, no state
 * change. No effect writes game state, draws a random number or touches the cart cache.
 *
 * The seams (one each, used by every effect of the class):
 *   1. The per-frame FX input block (TurokFxFrame): eye, camera axes, the sky plane, the sun. Written once
 *      per frame on the build side, read by the backends at replay. Later effects (sun-lighting slider,
 *      heat warp, light pools) read the same block.
 *   2. The water-surface flag (TGFX_MF_WATER in the material key) and its per-draw model side table.
 *      Set at ONE place (the common stage), consumed by both backends' draw.
 *   3. The per-frame source list (TurokFxSource): bright emitters gathered from the staged particle draws,
 *      nearest first and capped. Glow halos and light blobs read it; heat warp and light pools are the
 *      reserved consumers (TURFX_SRC_HEAT / TURFX_SRC_LIGHT).
 *   4. The overlay point: turok_fx_stage_overlays(), called once per frame after the world, particles and
 *      fx and before the weapon's depth reset. Every overlay draw is staged there as an ordinary dynamic
 *      draw, so it replays in stream order and the right eye resubmits it like any other draw.
 *   5. Per-level render-side lighting (port/src/common/09_sunlight.inc): latched once per level load from the
 *      level's own light and sun data; adjusts only render copies (a section's mesh vertices, the actor
 *      light record), never the cached level data. Zero per-frame work.
 *
 * Plain C types only (included by the game and by both backends, like turok_gfx.h).
 */
#ifndef TUROK_FX_H
#define TUROK_FX_H

#include "turok_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Player toggles (config.c rows, CC_PLAYER, every platform). 0 = off everywhere by default. */
extern int g_cfg_fx_water;     /* 0 off, 1 sky reflection on water surfaces */
extern int g_cfg_fx_glow;      /* 0 off, 1 halos around bright emitters, 2 halos + light blobs on the ground */
extern int g_cfg_fx_rays;      /* 0 off, 1 sun streak overlay, 2 the same with a wider second streak layer */
extern int g_cfg_fx_shadows;   /* 0 off, 1 blob shadows stretched away from the sun */
extern int g_cfg_fx_sunlight;  /* 0 stock N64 lighting, 1..TURFX_SUNLIGHT_MAX a stronger sun, baked at level load (seam 5) */
extern int g_cfg_fx_rays_force; /* DEV (turok.dev.cfg): streaks at the screen centre, full opacity (cost arm) */
void turok_fx_sanitize(void);  /* clamp the toggles to their ranges (config load) */

/* ---- seam 1: the per-frame input block ---- */
typedef struct {
    int      sky_valid;       /* CScene__DrawSky published the sky plane this frame */
    TGfxTex  sky_tex;         /* the sky's current frame texture */
    float    sky_ts, sky_tt;  /* the sky material's raw-texcoord scale */
    float    sky_h;           /* height of the top sky layer */
    float    sky_scroll[2];   /* the cloud scroll (x, z) */
    float    sky_k;           /* raw texcoord units per world unit (16384 / far) */
    float    sky_tint[3];     /* 0..1: the colour the sky's combiner multiplies its texel by */
    float    proj[16];        /* the world projection (camera included) the sky was staged with */
    int      view_valid;      /* the game published eye / axes this frame */
    float    eye[3];          /* camera position, world */
    float    fwd[3], right[3], up[3];   /* unit camera axes, world */
    int      sun_visible;     /* the sun state, read directly from the game (never CSun__GetSunData) */
    float    sun_x, sun_y;    /* N64 screen pixels */
    float    sun_opacity;     /* 0..1, the S12 probe result */
    float    sun_dir[3];      /* unit, toward the sun */
} TurokFxFrame;
extern TurokFxFrame g_turok_fx;

/* The game hook in CScene__DrawSky: the values that live in DrawSky's own statics. */
void turok_fx_sky_publish(const TGfxMaterial *mat, float scroll_x, float scroll_z, float height, float far_clip);
/* fxgame.c: eye, camera axes and the sun, read from the game once per frame (read-only). */
void turok_fx_game_view(TurokFxFrame *f);
/* sun.c: the ground under a world point, from the player's region (the light blobs' floor). *ok = 0 when
 * the player has no region. */
float turok_fx_game_ground(float x, float z, int *ok);

/* ---- seam 2: water ---- */
/* The object->world rows of the water draw being replayed (3 rows of 4, row-major: world_i = dot(row_i,
 * (x,y,z,1))) and the world projection it was staged under. Valid only between the common replay's set and
 * the backend draw call for a TGFX_MF_WATER record; NULL otherwise. */
typedef struct { float model[3][4]; float proj[16]; } TurokFxWaterDraw;
extern const TurokFxWaterDraw *g_turok_fx_water_cur;
/* The sky-plane affine for a water vertex shader, shared by both backends so they compute one mapping:
 * uv = hit.xz * (a_s, a_t) + (b_s, b_t) in the bound sky texture's normalised space, with the PICA/GL v
 * convention applied by the caller. `pad_s`/`pad_t` are the texture's padded-size corrections (1 on GL). */
void turok_fx_sky_affine(float pad_s, float pad_t, int flip_v, float out[4]);
/* The translucent world render modes a water surface can use (the classifier's first, inline test). */
#define TURFX_XLU_WORLD_MASK ((1u << TGFX_RM_PASS_XLU_SURF) | (1u << TGFX_RM_FOG_SHADE_A_XLU_SURF) \
                              | (1u << TGFX_RM_PASS_ZB_XLU_SURF) | (1u << TGFX_RM_FOG_SHADE_A_XLU_SURF_ZUPD) \
                              | (1u << TGFX_RM_XLU_INTER) | (1u << TGFX_RM_XLU_SURF))
#define TURFX_WATER_STRENGTH 0.85f   /* the reflection weight at grazing angles */
#define TURFX_WATER_FRESNEL0 0.12f   /* the weight looking straight down */
#define TURFX_WATER_TMAX     12.0f   /* clamp of the ray parameter near the horizon */

/* ---- seam 3: the per-frame source list ---- */
enum { TURFX_SRC_GLOW = 1, TURFX_SRC_HEAT = 2, TURFX_SRC_LIGHT = 4 };   /* HEAT / LIGHT: reserved consumers */
typedef struct {
    float   pos[3];           /* world centre */
    float   radius;           /* world radius of the merged emitter */
    float   lowest;           /* lowest world y of the merged particles (light blob anchor) */
    uint8_t rgb[3];           /* the emitter's colour (its particles' PRIM) */
    uint8_t kinds;            /* TURFX_SRC_* */
    int     n;                /* particles merged */
    float   dist2;            /* squared distance to the eye */
} TurokFxSource;
#define TURFX_SRC_MAX 24
int  turok_fx_sources(const TurokFxSource **out);   /* this frame's list, nearest first */

/* ---- seam 4: the overlay point (game hook after CFxSystem__Draw) ---- */
void turok_fx_stage_overlays(void);

/* ---- seam 5: per-level render-side lighting (common/09_sunlight.inc) ---- */
#define TURFX_SUNLIGHT_MAX 3
/* A level counts as sunlit when at least 1 in TURFX_SUNLIGHT_SUN_SHARE of its collision regions carries the flag
 * that shows the sun disc (REGFLAG_SUN). Interiors, caves and night levels have none or a handful. */
#define TURFX_SUNLIGHT_SUN_SHARE 10
int  turok_sunlight_is_sunlit(int sun_regions, int regions);
/* CScene__CollisionReceived: the level's region census (read through GetDataPtr: no cache age, no LRU move). */
void turok_sunlight_regions(int sun_regions, int regions);
/* CScene__LevelInfoReceived, before the real-time light is set up: latch fx_sunlight for this level. The step
 * read here holds until a different level loads, so every section of one level is baked with one curve. */
void turok_sunlight_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3]);
/* CScene__SetupRealTimeLight: scale the actor light record (col and colc of the ambient and the directional
 * light) for the latched step. No-op while inactive. */
void turok_sunlight_actor(uint8_t amb[3], uint8_t ambc[3], uint8_t dcol[3], uint8_t dcolc[3]);
/* CGeometry__Decompress, a PRELIT section, BEFORE the game bakes its colours over the normals: a render copy of
 * the vertices (16-byte N64 Vtx) coloured with the latched curve, or NULL (inactive: draw the game's own).
 * The copy is valid until the next call. `dir` = the game's own bake direction for this block. */
const void *turok_sunlight_section(const void *vtx, int nv, const int dir[3]);
int  turok_sunlight_active(void);   /* the latched state: 1 = this level's world and actors are re-baked */

#ifdef __cplusplus
}
#endif
#endif /* TUROK_FX_H */
