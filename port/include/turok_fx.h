/*
 * turok_fx.h -- the graphics effects as the game sees them: the settings, the calls it makes while it builds a frame, and what the
 * effects read of the game. The effects themselves are port/src/effects/, one file each.
 *
 * Every effect is a renderer-only addition behind its own setting (turok.cfg `fx_*`, the EFFECTS menu). At 0 its code is never entered: no
 * per-frame work, no extra draw, no state change. No effect writes game state, draws a random number or touches the cart cache.
 *
 * Plain C types only (the game and the backends include it, like turok_gfx.h).
 */
#ifndef TUROK_FX_H
#define TUROK_FX_H

#include "turok_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- ARM11 cost helpers for per-frame code (CLAUDE.md 9c R2/R3) ----
 * The VFP11 has no cheap float compare-and-branch (vcmp + vmrs stalls the pipeline) and its float->int conversion (vcvt) is expensive, so
 * the effects' per-frame code compares and converts through these. tools/check_fx_arm_ops.sh counts the ops in the 3DS objects.
 *   turok_fx_fkey(f)   an integer with the same order as f (any sign, not NaN): a < b  <=>  fkey(a) < fkey(b). Exact.
 *   turok_fx_f2i(f)    round-to-nearest of |f| < 2^22 without vcvt: f + 1.5 * 2^23 puts the integer in the low mantissa bits. Not a
 *                      truncation: callers that need one subtract 0.5 first or tolerate the half-unit difference. */
static inline int32_t turok_fx_fkey(float f)
{
    union { float f; int32_t i; } u;
    u.f = f;
    return u.i ^ ((u.i >> 31) & 0x7FFFFFFF);
}
static inline int32_t turok_fx_f2i(float f)
{
    union { float f; int32_t i; } u;
    u.f = f + 12582912.0f;
    return u.i - 0x4B400000;
}
#define TURFX_LT(a, b) (turok_fx_fkey(a) < turok_fx_fkey(b))
#define TURFX_LE(a, b) (turok_fx_fkey(a) <= turok_fx_fkey(b))

/* ============================ the settings ============================
 * g_cfg_fx_*, each explained in config.c; 0 = off, the default everywhere. */
#include "turok_config.h"
/* What the water reflects: nothing, the sky plane, the surroundings from baked maps laid over the sky, or the scene itself through a mirrored
 * camera. The values are what turok.cfg stores: 2 has been the mirror since release 2.2.0. The menu and the presets go by cost. */
enum { TURFX_WATER_OFF = 0, TURFX_WATER_SKY = 1, TURFX_WATER_MIRROR = 2, TURFX_WATER_BAKED = 3 };
int turok_fx_water_next(void);           /* the setting after this one, by cost */
#if defined(PLATFORM_3DS)
#define TURFX_WARP_MAX 1                 /* the top fx_water_warp level this platform draws: the 3DS has no glints */
#else
#define TURFX_WARP_MAX 2
#endif
#define TURFX_SUNLIGHT_MAX 3
/* The EFFECTS preset row: derived from the rows, never stored (turok.cfg keeps the rows). Any combination that is no preset reads as custom.
 * Sunlight and ground detail are made at a level load, so a change to them shows from the next one on. */
enum { TURFX_PRESET_OFF, TURFX_PRESET_LOW, TURFX_PRESET_MEDIUM, TURFX_PRESET_HIGH, TURFX_PRESET_CUSTOM };
int  turok_fx_preset_get(void);          /* the preset the rows match, else TURFX_PRESET_CUSTOM */
void turok_fx_preset_apply(int preset);  /* set every row to the preset (OFF..HIGH; others ignored) */
int  turok_fx_preset_next(void);         /* the menu's activate: the next preset (custom -> off), applied */

/* ============================ while a level loads ============================ */
/* CScene__LevelInfoReceived, before the real-time light is set up: every effect's per-level data. The light is the level's own; fx_sunlight's
 * step is latched here until a different level loads (one curve for all its sections). */
void turok_fx_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3]);
/* textload.c, once per texture decode, the only place the CPU has the texels: the glow's masks and brightness. */
void turok_fx_tex_created(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t content_hash);

/* fx_sunlight. A level counts as sunlit when at least 1 in TURFX_SUNLIGHT_SUN_SHARE of its collision regions carries the flag that shows the
 * sun disc (REGFLAG_SUN); interiors, caves and night levels have none or a handful. */
#define TURFX_SUNLIGHT_SUN_SHARE 10
int  turok_sunlight_is_sunlit(int sun_regions, int regions);
int  turok_sunlight_level_sunlit(void);  /* the sun shines on this level (whatever the setting) */
/* CScene__CollisionReceived: the level's region census (read through GetDataPtr: no cache age, no LRU move). */
void turok_sunlight_regions(int sun_regions, int regions);
/* CScene__SetupRealTimeLight: scale the actor light record (col and colc of the ambient and the directional light) for the latched step. */
void turok_sunlight_actor(uint8_t amb[3], uint8_t ambc[3], uint8_t dcol[3], uint8_t dcolc[3]);
/* CGeometry__Decompress, a PRELIT section, before the game bakes its colours over the normals: a render copy of the vertices (16-byte N64 Vtx)
 * coloured with the latched curve, or NULL (inactive: draw the game's own). Valid until the next call. `dir` = the game's own bake direction. */
const void *turok_sunlight_section(const void *vtx, int nv, const int dir[3]);

/* fx_ground. CGeometry__Decompress built a section's native mesh `ground` (content hash `hash`) from these vertices and indices: while the
 * setting is on and the section's texture set is a grass set, its floor mesh is built, owned by the same cart block. `rpset` is the set's
 * cart address. */
void turok_fx_grass_section(TGfxMesh ground, uint64_t hash, const TGfxVtxN64 *v, int nv, const uint16_t *idx,
                            int ni, int texset, const void *rpset);
/* textload.c, when the engine publishes a texture for (set address, bitmap): tag the handle when it is grass. Once per texture change. */
void turok_fx_grass_tex_note(TGfxTex tex, const void *rpset, int bitmap);

/* ============================ while a frame is built, in this order ============================ */
/* CScene__DrawSky: the values that live in its own statics. */
void turok_fx_sky_publish(const TGfxMaterial *mat, float scroll_x, float scroll_z, float height, float far_clip);
/* scene.c, after CScene__DrawEnvironment: the ground detail, after the opaque ground and before the actors and the translucent water ... */
void turok_fx_stage_grass(void);
/* ... and the pieces the flames light. */
void turok_fx_stage_lights(void);
/* fx_shadows 2: romstruc.c brackets an enemy's draw with _begin and _end; scene.c calls _stage once all actors are drawn. _begin returns how much
 * of his shadow is shaped, 0..256. */
int  turok_fx_shadow_begin(const void *who, const float foot[3], int sun, int dead, float shown);
void turok_fx_shadow_end(void);
void turok_fx_stage_shadows(void);
/* The particle draw asks this for every particle while fx_glow is on and ORs the answer into the material's key flags: TGFX_MF_NOGLOW for blood,
 * TGFX_MF_GLOWFORCE for the known flames, 0 = the colours decide. The stage strips both tags. */
uint32_t turok_fx_glow_particle(uint32_t effect_flags, int texture_set, int particle_type);
/* ... and this while fx_heat is on: TGFX_MF_HEATSRC for a heat source, with TGFX_MF_HEATLAVA for the lava's flames and TGFX_MF_HEATSHOT for an
 * energy shot (`vel` = the particle's world velocity, read only for a shot, by the gather of the same particle's draw). */
uint32_t turok_fx_heat_particle(uint32_t effect_flags, int texture_set, int particle_type, const float *vel);
/* fx_water 2: _begin picks the plane to mirror at and the part of the view the water can cover, +-1 = the view corner `ur` (0 = no water to
 * mirror for); the game stages the static scenery between the two calls (scene.c CScene__DrawMirrored). */
float turok_fx_mirror_spread(const float corners[15]);   /* the eye and the view's four corners: how much wider the mirror's sky has to be than they reach */
int  turok_fx_mirror_begin(const float ur[3], float *h, float rect[4]);
void turok_fx_mirror_end(void);
/* After the world, the particles and the engine's own effects, before the weapon's depth reset: every overlay draw. */
void turok_fx_stage_overlays(void);
/* The "pen and ink" cheat: the picture so far becomes a line drawing (effects/gl/ink_gl.c). Once for the world, before the weapon's depth reset,
 * and once for the weapon. The PICA cannot look at the depth of the pixels beside one, so the 3DS shows the usual picture. */
#if defined(PLATFORM_3DS)
#define turok_fx_stage_ink(weapon) ((void) 0)
#else
void turok_fx_stage_ink(int weapon);
#endif
/* The crosshair (common/10_crosshair.inc): right after the overlays, before the weapon; onscrn.c decides when. */
void turok_crosshair_stage(int dot);

/* ============================ what the effects read of the game (sun.c) ============================
 * Read-only: the cart cache is peeked (CCacheEntry__GetDataPtr: no age, no LRU move). `sig` is a content signature of the collision block:
 * unchanged = the same level's data, even after a cart-cache move. -1 = the collision is not loaded. */
typedef struct {
    int      sky_valid;       /* CScene__DrawSky published the sky plane this frame */
    TGfxTex  sky_tex;         /* the sky's current frame texture */
    float    sky_ts, sky_tt;  /* the sky material's raw-texcoord scale */
    float    sky_h;           /* height of the top sky layer */
    float    sky_scroll[2];   /* the cloud scroll (x, z) */
    float    sky_k;           /* raw texcoord units per world unit (16384 / far) */
    float    sky_tint[3];     /* 0..1: the colour the sky's combiner multiplies its texel by */
    float    proj[16];        /* the world projection (camera included) */
    int      view_valid;      /* the game published eye / axes this frame */
    float    eye[3];          /* camera position, world */
    float    fwd[3], right[3], up[3];   /* unit camera axes, world */
    int      sun_visible;     /* the sun state, read directly from the game (never CSun__GetSunData) */
    float    sun_x, sun_y;    /* N64 screen pixels */
    float    sun_opacity;     /* 0..1, the sun probe's result */
    int      sun_on;          /* a level the sun shines on, and no cinema runs */
    float    sun_open;        /* 0..1: how much of a ring round the sun showed clear sky (the probe's points) */
    float    sun_dir[3];      /* unit, toward the sun */
    uint32_t heat_fields;     /* the effects' clock: 60 Hz fields of unpaused game time (frozen while paused) */
    float    heat_sub;        /* + the render interpolation inside the current step, in fields (0..step) */
} TurokFxFrame;
void turok_fx_game_view(TurokFxFrame *f);       /* the eye, the axes, the sun and the clock, once per frame */
void turok_fx_game_heat_clock(uint32_t *fields, float *sub);   /* the clock alone */
/* The lava regions: up to `max` triangles into `tri` (world xyz x3 each), `edge` bit c = corner c -> c+1 is a pool border, `pool` = the pool id,
 * `molten` per pool = its ground material is lava (a damage floor alone is not molten). Returns the count. */
int turok_fx_game_lava(float *tri, uint8_t *edge, uint16_t *pool, uint8_t *molten, int max, uint32_t *sig);
/* The water regions (REGFLAG_HASWATER): their triangles, the water's elevation per triangle and pools (regions joined across shared edges at
 * one elevation). Returns the count; with tri NULL only the signature is computed. */
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig);
/* ... and per region its world xz box (minx, maxx, minz, maxz) and the surface height. */
int turok_fx_game_water_boxes(float *box, float *elev, int max, uint32_t *sig);
/* Backend: a mesh's own vertices and indices (read-only, valid while the handle lives); 0 when unknown. */
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **idx, int *ni);

#ifdef __cplusplus
}
#endif
#endif /* TUROK_FX_H */
