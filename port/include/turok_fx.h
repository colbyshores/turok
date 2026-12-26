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
 *      heat warp) read the same block.
 *   2. The water-surface flag (TGFX_MF_WATER in the material key) and its per-draw model side table.
 *      Set at ONE place (the common stage), consumed by both backends' draw.
 *   3. The per-frame source list (TurokFxSource): bright emitters gathered from the staged particle draws,
 *      nearest first and capped. Glow halos read it; heat warp is a consumer (TURFX_SRC_HEAT);
 *      TURFX_SRC_LIGHT stays reserved — the ground light pools were removed 2026-12-22 (owner bug 3).
 *   4. The overlay point: turok_fx_stage_overlays(), called once per frame after the world, particles and
 *      fx and before the weapon's depth reset. Every overlay draw is staged there as an ordinary dynamic
 *      draw, so it replays in stream order and the right eye resubmits it like any other draw.
 *   5. Per-level render-side lighting (port/src/common/09_sunlight.inc): latched once per level load from the
 *      level's own light and sun data; adjusts only render copies (a section's mesh vertices, the actor
 *      light record), never the cached level data. Zero per-frame work.
 *   6. The scene-colour copy (tgfx_native_stage_scene_copy, turok_gfx.h): ONE copy of the eye's picture per
 *      eye, staged at the overlay point, for the distortion effects that sample the frame under them. The
 *      heat warp is its first consumer (TGFX_MF_HEAT draws + their per-draw side table); a later distortion
 *      effect (laser shimmer, water refraction) stages its draws after the same copy and takes no second one.
 *
 * Plain C types only (included by the game and by both backends, like turok_gfx.h).
 */
#ifndef TUROK_FX_H
#define TUROK_FX_H

#include "turok_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- ARM11 cost helpers for the effects' per-frame code (CLAUDE.md 9c R2/R3) ----
 * The VFP11 has no cheap float compare-and-branch (vcmp + vmrs stalls the pipeline) and its float->int
 * conversion (vcvt) is expensive, so the effects' per-frame code compares and converts through these instead.
 * tools/check_fx_arm_ops.sh counts the ops in the 3DS objects and fails when they come back.
 *   turok_fx_fkey(f)   an integer with the same order as f (any sign, not NaN): a < b  <=>  fkey(a) < fkey(b),
 *                      so a float compare becomes one register move and an integer compare. Exact.
 *   turok_fx_f2i(f)    round-to-nearest of |f| < 2^22 without vcvt: f + 1.5 * 2^23 puts the integer in the
 *                      low mantissa bits (one vadd, one register move). Not a truncation: callers that need
 *                      one subtract 0.5 first or tolerate the half-unit difference. */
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

/* The draws of each effect in one frame: the size of its table in the stager (common/) and of the 3DS backend's own. */
#define TURFX_WATER_MAX 64
#define TURFX_WREFL_MAX 96
#define TURFX_HEAT_MAX  48
#define TURFX_LIGHT_MAX 288      /* the flames' lights and the shadows */
#define TURFX_GRASS_CAND 128     /* grass sections noted in one view: a dense one (warp 1007) has about 95 */
#if defined(PLATFORM_3DS)
#define TURFX_GRASS_MAX 48
#else
#define TURFX_GRASS_MAX TURFX_GRASS_CAND    /* the PC's range grows with the resolution (fxg_res_scale): every one */
#endif

/* Player toggles (config.c rows, CC_PLAYER, every platform). 0 = off everywhere by default. */
/* What the water reflects: nothing, the sky plane (seam 2), the surroundings from baked maps laid over the sky, or the
 * scene itself through a mirrored camera (seam 2b, port/src/common/09_fxwater.inc). The values are what turok.cfg stores:
 * 2 has been the mirror since release 2.2.0. The menu and the presets go by cost (turok_fx_water_next). */
enum { TURFX_WATER_OFF = 0, TURFX_WATER_SKY = 1, TURFX_WATER_MIRROR = 2, TURFX_WATER_BAKED = 3 };
int turok_fx_water_next(void);
extern int g_cfg_fx_water;     /* TURFX_WATER_* */
extern int g_cfg_fx_water_warp; /* 0 off, 1 the water surface wobbles (refraction through the scene copy), 2 + sun glints */
extern int g_cfg_fx_lights;    /* 0 off, 1 flames light the world round them (seam 9); needs fx_glow */
extern int g_cfg_fx_rays;      /* 0 off, 1 the sun's light shafts (seam 8) */
extern int g_cfg_fx_glow;      /* 0 off, 1 halos around bright emitters, 2 the wider/softer halo tier */
extern int g_cfg_fx_shadows;   /* 0 off, 1 blob shadows stretched away from the sun */
extern int g_cfg_fx_sunlight;  /* 0 stock N64 lighting, 1..TURFX_SUNLIGHT_MAX a stronger sun, baked at level load (seam 5) */
extern int g_cfg_fx_heat;      /* 0 off, 1 low: warp patches over flames and embers, 2 medium: + the heat curtains
                                * standing on the lava shores, 3 high: + the heat sheets over the lava + a warm grade */
extern int g_cfg_fx_grass;     /* 0 off, 1 on: 4 shells of grass over the grassy ground, swaying (seam 7) */
#if defined(PLATFORM_3DS)
#define TURFX_WARP_MAX 1       /* the top fx_water_warp level this platform draws: the 3DS has no glints */
#else
#define TURFX_WARP_MAX 2
#endif
/* The EFFECTS preset row: derived from the rows above, never stored (turok.cfg keeps the rows, the single
 * source of truth). off = everything 0; low = shadows + heat 1; medium = low + water 1 + heat 2 +
 * sunlight 1; high = every effect at its top level (sunlight TURFX_SUNLIGHT_MAX). Any other combination reads
 * as custom. Sunlight is a load-time bake, so a preset change to it shows from the next level load on. */
enum { TURFX_PRESET_OFF, TURFX_PRESET_LOW, TURFX_PRESET_MEDIUM, TURFX_PRESET_HIGH, TURFX_PRESET_CUSTOM };
int  turok_fx_preset_get(void);          /* the preset the rows match, else TURFX_PRESET_CUSTOM */
void turok_fx_preset_apply(int preset);  /* set every row to the preset (OFF..HIGH; others ignored) */
int  turok_fx_preset_next(void);         /* the menu's activate: the next preset (custom -> off), applied */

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
    int      sun_on;          /* a level the sun shines on (seam 5), and no cinema runs */
    float    sun_open;        /* 0..1: how much of a ring round the sun showed clear sky (fx_rays' probe points) */
    float    sun_dir[3];      /* unit, toward the sun */
    uint32_t heat_fields;     /* the heat warp's clock: 60 Hz fields of unpaused game time (frozen while paused) */
    float    heat_sub;        /* + the render interpolation inside the current step, in fields (0..step) */
} TurokFxFrame;
extern TurokFxFrame g_turok_fx;

/* ---- seam 9: flames light the world (common/09_fxlight.inc) ----
 * A world piece near a flame drawn once more (TGFX_MF_GLOWLIGHT, TGFX_RM_FX_LIGHT). The rows are the shell grass's
 * (seam 7), so its vertex program serves: [1] (0, 0, 0, 1), [2] [3] the disc's s and t, [4] the strip's
 * coordinate through the height ramp, the others 0. Valid during the record's replay. */
typedef struct {
    float   fx[8][4];
    uint8_t bit;              /* the light's stencil bit: a pixel two overlapping pieces cover is lit once by it (bit 0
                               * of the stencil is the PICA sun probe's) */
    uint8_t over;             /* 1 = the part on top of the grass, before the blades: only where they were drawn (TURFX_GRASS_BIT) */
    uint8_t sil;              /* 0 = a light; else a shadow (seam 10): the disc is the outline image sil - 1 */
    uint8_t reach;            /* 1 = drawn into the outline image itself, seen from the light: how far the light gets (seam 10) */
} TurokFxLightDraw;
extern const TurokFxLightDraw *g_turok_fx_light_cur;
#define TURFX_GRASS_BIT 64                /* the shell grass marks its pixels in the stencil, while turok_fx_grass_marks() */
int  turok_fx_grass_marks(void);
int  turok_fx_stencil_first(void);        /* the frame's first use of the stencil: GL clears it then, the PICA's goes with the depth */
void turok_fx_stage_lights(void);         /* scene.c, after the world and its grass, before the actors */

/* ---- seam 10: shadows in the enemy's shape (common/09_fxshadow.inc, fx_shadows 2) ----
 * The game brackets an enemy's draw with _begin and _end; _stage draws the outlines (records between tgfx_sil_on and
 * tgfx_sil_off go into outline image `i`) and the darkened world pieces, which are seam 9's lit pieces with `sil` set.
 * An image's rgb is the enemy's outline; its alpha is how far the light would get behind him: the nearest world piece's
 * place on the shadow's way (the strip's alpha, 0..255; the smallest wins, TGFX_MF_REACH). A piece is darkened
 * where its own place is no farther than that: TURFX_SHADE_BIAS steps of play, then gone within 255 / TURFX_SHADE_GAIN. */
#define TURFX_SHADE_BIAS 6
#define TURFX_SHADE_GAIN 16                /* the PICA's two stages of x 4 */
#define TURFX_SIL_MAX 4
int   turok_fx_shadow_begin(const void *who, const float foot[3], int sun, int dead, float shown);   /* -> how much of his shadow is shaped, 0..256 */
void  turok_fx_shadow_end(void);
void  turok_fx_stage_shadows(void);
void  tgfx_sil_on(int i);
void  tgfx_sil_off(void);

/* ---- seam 8: the sun's light shafts (common/09_fxrays.inc) ----
 * Two staged ops, valid between the world's draws and the weapon's: _mask records where the frame still shows the far
 * depth (open sky) before any overlay is drawn, `sun` = the sun in NDC of the world view (it may lie off the screen);
 * _draw lays the shafts made from it over the picture (a screen blend), `color` = the light at its brightest, 0..1. */
#define TURFX_RAYS_REACH 1.2f   /* the mask's radius (one screen height) in NDC x */
void tgfx_rays_mask(const float sun[2]);
void tgfx_rays_draw(const float color[3]);

/* The game hook in CScene__DrawSky: the values that live in DrawSky's own statics. */
void turok_fx_sky_publish(const TGfxMaterial *mat, float scroll_x, float scroll_z, float height, float far_clip);
/* fxgame.c: eye, camera axes and the sun, read from the game once per frame (read-only). */
void turok_fx_game_view(TurokFxFrame *f);
/* sun.c: the ground under a world point, from the player's region. *ok = 0 when the player has no region.
 * The ground light pools that used this (old fx_glow 2) are gone (owner bug 3, 2026-12-22); the seam stays. */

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

/* ---- seam 2b: the water reflects the scene (port/src/common/09_fxwater.inc) ----
 * The reflection is a second draw of the water's surface, staged at the overlay point with TGFX_MF_WREFL and
 * TGFX_RM_FX_BLEND, which blends it over the water by a Fresnel weight and keeps the framebuffer's alpha.
 *
 * fx_water 2, the mirror. The water draw itself is plain; the overlay shows the mirror image: the static scenery drawn by a
 * camera mirrored at the water, at half the screen's size, sampled at the vertex's own screen point plus a ripple. The image
 * starts as the fog and the game's own sky is its first draw, as in the frame itself, so no part of it is empty.
 * turok_fx_mirror_begin picks the plane and the part of the view the water can cover, +-1 = the view corner `ur` (0 = no water to mirror for), the game stages the scenery between the two calls
 * (scene.c CScene__DrawMirrored), and the backend draws those records into the image (tgfx_mirror_on / _off mark them).
 * `fog` is the colour the image starts as; `clip` is the water plane in the mirrored clip space: what has dot(clip, position) < 0 lies under it and is cut.
 *
 * fx_water 3, the baked surroundings. The water draw carries the sky exactly as at fx_water 1; the overlay lays the surroundings
 * over it, a map of all directions baked for the water's own grid cell (09_fxwater.inc, "the probes"), looked up where the
 * vertex's mirrored ray meets a box fitted to the walls around the cell. With F the Fresnel weight and k the map's alpha (0 =
 * sky) times the fade, colour = map - (1 - F) * sky and alpha = F * k: over the water's own F * sky that is
 * water * (1 - F k) + F * (k * map + (1 - k) * sky). At k = 0 what is left is fx_water 1's picture.
 *   The fade: the box has walls but no real lid. A ray that climbs over its walls meets open air there, and a lookup at the
 * lid folds the picture inward (the pinch). So k falls to 0 as the ray's height at the wall nears the box's top. Where the
 * box turns the lookup far from the ray itself (45 degrees and more: a wall close to the water, far from the capture point)
 * small errors of the box stretch the picture, and k falls to 0 by 75 degrees. It also falls with the fog at the wall's
 * distance along the ray, as the wall itself does in the mirror.
 *   Neighbouring cells overlap in a band. The mesh's vertex colour carries the cell's weight w (r) and the sum L of the
 * weights drawn after it (g); a draw's alpha a becomes a * w / (1 - a * L), so each ends up with a * w. A wobbling draw
 * replaces the pixel (a = 1): w / (1 - L). */
int  turok_fx_mirror_begin(const float ur[3], float *h, float rect[4]);
void turok_fx_mirror_end(void);
void tgfx_mirror_on(const float clip[4], const uint8_t fog[3]);
void tgfx_mirror_off(void);
int  tgfx_mirror_available(void);         /* 0 = the backend has no memory for the image: every pool shows the sky */
#define TURFX_WMAP_R 1.5f   /* the baked map's reach: 1 = the horizon, 1.5 = 22 degrees under it (the capture is 40 units up) */
typedef struct {
    const TurokFxWaterDraw *w;  /* the water draw's object->world rows and world projection */
    float plane[3];             /* water y, ripple amplitude (mirror: a shift of amplitude * render width / w pixels; baked: the
                                 * normal's tilt), ripple phase (periods) */
    float warp[4];              /* wobble amplitude (0 = none), 1 = the mirror's own picture (its image and the sky), glint
                                 * gain, the second phase */
    float sun[4];               /* unit direction toward the sun, w = 1 when the sun shines */
    float wfade[4];             /* the wobble's near field: amplitude x clamp((R - |eye - W|) * k), (R * k, k, R, 0) */
    int   mirror;               /* 1 = the mirror image is this pool's; 0 = the sky alone */
    TGfxTex map;                /* the baked surroundings, 0 = none; the fields below are theirs. Direction d (y up) is at
                                 * d.xz / (|d| + d.y) / (2 * TURFX_WMAP_R) + 0.5: homogeneous, so a vertex can compute it */
    float box[4];               /* the walls round the cell: x0, z0, x1, z1 (world) */
    float cap[3];               /* the capture point */
    float lid[2];               /* the fade: clamp(lid[0] - y * lid[1]) at the height y where the ray meets a wall ... */
    float clear[2];             /* ... x clamp(clear[0] + clear[1] / w), 1 - the fog, w the clip w of the whole path there
                                 * (the turn's part is a constant of the vertex programs) */
    float strength;             /* the reflection's strength after the group's fog fade (the PICA's vertex program) */
} TurokFxWreflDraw;
extern const TurokFxWreflDraw *g_turok_fx_wrefl_cur;   /* valid for one TGFX_MF_WREFL draw at replay */
/* Backend: a mesh's own vertices and indices (read-only, valid while the handle lives); 0 when unknown. */
int  tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **idx, int *ni);
/* Game side (sun.c), read-only like turok_fx_game_lava: the REGFLAG_HASWATER regions of the loaded collision, the
 * region set's water elevation per triangle and pools (regions joined across shared edges at one elevation). Returns
 * the triangle count (<= max), -1 when the collision is not loaded; with tri NULL only the signature is computed. */
int  turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig);

/* ---- seam 3: the per-frame source list ---- */
enum { TURFX_SRC_GLOW = 1, TURFX_SRC_HEAT = 2, TURFX_SRC_LIGHT = 4,   /* LIGHT: it lights the world (seam 9) */
       TURFX_SRC_LAVA = 8,     /* with HEAT: merged from lava emitters (the heat warp's molten-pool evidence) */
       TURFX_SRC_SHOT = 16,    /* an energy shot in flight (the heat warp's trail); never merged with a flame */
       TURFX_SRC_TORCH = 32 }; /* with LIGHT: a known torch, niche or brazier: it burns on, where a burst is gone at once */
typedef struct {
    float   pos[3];           /* world centre */
    float   radius;           /* world radius of the merged emitter */
    float   lowest;           /* lowest world y of the merged particles (light blob anchor) */
    uint8_t rgb[3];           /* the emitter's colour (its particles' PRIM) */
    uint8_t kinds;            /* TURFX_SRC_* */
    int     n;                /* particles merged */
    float   dist2;            /* squared distance to the eye */
    float   vel[3];           /* SHOT: the shot's world velocity (units per second); 0 for every other kind */
} TurokFxSource;
#define TURFX_SRC_MAX 24
int  turok_fx_sources(const TurokFxSource **out);   /* this frame's list, nearest first */
/* The glow's particle classification (the particle draw asks this while fx_glow is on and ORs the answer into
 * the material's key flags, like turok_fx_heat_particle does for heat). Blood never glows: the answer is
 * TGFX_MF_NOGLOW for a blood effect (PARTICLE_BEHAVIOR_BLOODEFFECT) or a blood particle type (parttype.h —
 * red AND green, the green option is as bright as a flame to the colour test). Known emitters answer
 * TGFX_MF_GLOWFORCE: the torch / pillar-torch / fire-niche / brazier types and the lava-lick effect pair, the
 * same identity census turok_fx_heat_particle proved — their flames glow whatever the sprite's colour pair
 * (a white-hot or blue-white flame fails the colour test but is still a flame; owner 2026-12-22). Everything
 * else answers 0 and is classified by the material (turok_fx_emissive). The gather skips a NOGLOW draw (no
 * source and no halo) and the stage strips both tags, so no backend ever sees them. */
uint32_t turok_fx_glow_particle(uint32_t effect_flags, int texture_set, int particle_type);

/* ---- seam 3b: the halo mask cache (textload.c, once per texture decode -- cold) ----
 * The shaped halo masks by the sprite's own alpha (MODULATERGBA). That is right for the graded-alpha
 * flames and wrong for the star/sparkle sprites: CI4_IA frames whose IA16 palette carries the shape
 * in the intensity and leaves alpha a weak core would multiply their halo by ~0 (measured on the
 * boss-death sparkles: alpha mean 13/255, no texel with alpha over its luminance). The union mask
 * max(alpha, luminance) is the shape for those and equals alpha for the flames, so the FX layer
 * caches it for the textures whose RGB carries shape the alpha does not cover (frac(lum > a + 24) >
 * 5 %; the flames measure 0 % and keep the alpha path, no look change). The bits are derived here --
 * the only place the CPU texels exist (the backends keep only the GPU image) -- keyed by the content
 * hash, capped, swept when the source texture dies (a level reset releases its textures with their
 * cart block). The GPU mask texture is uploaded lazily at the first halo that needs it. */
void turok_fx_tex_created(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t content_hash);

/* ---- seam 4: the overlay point (game hook after CFxSystem__Draw) ---- */
void turok_fx_stage_overlays(void);

/* The crosshair (common/10_crosshair.inc): right after the overlays, before the weapon; onscrn.c decides when. */
void turok_crosshair_stage(int dot);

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
int  turok_sunlight_level_sunlit(void);   /* the sun shines on this level (whatever the setting) */
int  turok_sunlight_active(void);   /* the latched state: 1 = this level's world and actors are re-baked */
/* ---- seam 6: the scene copy and the heat warp ---- */
/* The game's particle draw asks this for every billboard while fx_heat is on: TGFX_MF_HEATSRC when the
 * effect (its flags and texture set) or the particle's type is a heat source, else 0. The table (census
 * run-data/heat_torch_laser_2026-12-19): the lava flame licks 0x4000/0x1004000 on set 946 and splats 0x5008
 * on 947 (+ TGFX_MF_HEATLAVA); the torches and the fire niches / braziers by particle type; the energy shots
 * by particle type (+ TGFX_MF_HEATSHOT; `vel` = the particle's world velocity, read only for a shot, by the
 * source gather the same draw reaches next). */
uint32_t turok_fx_heat_particle(uint32_t effect_flags, int texture_set, int particle_type, const float *vel);
/* The per-draw parameters of a TGFX_MF_HEAT draw, read by the backends between the common replay's set and
 * the draw call (like the water side table). The displacement is in SCREEN units (a full screen is 1), split
 * into the screen-up and screen-right components of each of the two waves; each backend maps them onto its
 * copy texture's axes (the PICA's portrait copy turns them). */
typedef struct {
    float wave[2][4];         /* phase_i = dot(wave[i].xyz, object position) + wave[i].w (one period = 1) */
    float disp[4];            /* (up per wave 0, right per wave 0, up per wave 1, right per wave 1), screen units */
    float ramp[4];            /* k = clamp(w*ramp.x + ramp.y) * clamp(w*ramp.z + ramp.w): near ramp, fog fade */
    float noise[4];           /* noise uv = texcoord * noise.xy + noise.zw (texcoords carry noise-tile units) */
} TurokFxHeatDraw;
extern const TurokFxHeatDraw *g_turok_fx_heat_cur;
/* The noise texture the heat draws gate their alpha with (64x64, alpha = clamp(2n - 0.5), tileable), made
 * once by the common code; both backends sample it on their second unit. */
TGfxTex turok_fx_heat_noise_tex(void);
/* Game side (sun.c), read-only: the lava regions of the loaded collision, peeked (CCacheEntry__GetDataPtr,
 * never GetData: draw-only effects must not touch the cart-cache LRU). Returns the triangle count written
 * to `tri` (world xyz x3 each), `edge` bit c = corner c -> c+1 is a pool border, `pool` = the pool id,
 * `molten` per pool = its ground material is lava (a damage floor alone is not molten). `sig` is a content
 * signature of the collision block (unchanged = the same level's data, even after a cart-cache move);
 * returns -1 when the collision is not loaded. Capped at `max` triangles. */
int turok_fx_game_lava(float *tri, uint8_t *edge, uint16_t *pool, uint8_t *molten, int max, uint32_t *sig);
/* Game side: the clock the heat warp runs on, integer fields of game time stopped while paused, plus the
 * render-interpolation part of the current step (fields, float): no float -> int conversion per frame. */
void turok_fx_game_heat_clock(uint32_t *fields, float *sub);

/* ---- seam 7: shell grass (common/09_fxgrass.inc; design run-data/grass_2026-12-18/DESIGN.md) ----
 * The ground of a grass section is drawn as it always is; the grass is a few copies of its floor triangles lifted
 * by a shell height, alpha-tested against a tileable noise and a ramp texture (the height above the water and the
 * distance). All shells of one section are ONE recorded draw: the backend repeats the draw packet per shell with
 * one changed uniform row and one alpha-test reference, so a shell costs command words, not a draw.
 * Everything here is render side: the meshes are copies, the game's data and the cart cache are only peeked. */
#define TURFX_GRASS_SHELLS_MAX 4
#define TURFX_GRASS_CK_MAX     64      /* chunks of one grass mesh (its floor cut on a grid, the distance LOD unit) */
/* The per-draw parameters of a TGFX_MF_GRASS draw (the record's side-table entry), read by the backends between
 * the common replay's set and the draw call.
 *   fx[0]   object-space vector of one world unit up (the shell lift)
 *   fx[1]   object-space vector of one world unit of wind sway
 *   fx[2..4] object -> (noise s, noise t, height above the water in world units): rows dotted with (x, y, z, 1)
 *   fx[5]   (eye s, eye t, eye height above the water, wind phase): the eye in the rows' frame; the vertex's world
 *           distance from the eye, |((s, t) - eye st) * FXG_NOISE_TILE, h - eye h|, times fx[7].w is the ramp's t
 *   fx[6]   unused here: the backend writes each shell's row there (shell[k])
 *   fx[7]   (mask scale, mask u bias, mask v bias, ramp t per world unit of eye distance); the mask uv = noise
 *           (s, t) * scale + bias, read only with TGFX_MF_GRASSMASK
 *   shell[k] (lift in world units, shade - 1, sway weight, alpha reference 0..1): the vertex program fades the shade
 *           to 1 with the distance, (shade - 1) * g + 1
 * The ramp's s (the height above the water) is h * (0.8 / 28) + 0.8 in both programs (FXG_RAMP_LAND / FXG_DEPTH).
 *   ck      `nck` (first triangle, triangle count, shells) triples: shell k draws the chunks whose count > k. */
typedef struct {
    float    fx[8][4];
    float    shell[TURFX_GRASS_SHELLS_MAX][4];
    int      nshell, nck;
    const uint16_t *ck;
    TGfxTex  mask;            /* the baked grass mask of this instance (grass_masks.pak), TGFX_NULL without the pack */
} TurokFxGrassDraw;
extern const TurokFxGrassDraw *g_turok_fx_grass_cur;
/* CGeometry__Decompress built a section's native mesh `ground` (content hash `hash`) from these vertices and
 * indices: while fx_grass is on and the section's texture set is a grass set, build its shell mesh (the floor
 * triangles, cut into chunks), owned by the same cart block. `rpset` is the set's cart address. */
void turok_fx_grass_section(TGfxMesh ground, uint64_t hash, const TGfxVtxN64 *v, int nv, const uint16_t *idx,
                            int ni, int texset, const void *rpset);
/* textload.c, when the engine publishes a texture for (set address, bitmap): tag the handle when it is a grass
 * identity. Called once per texture change, not per draw. */
void turok_fx_grass_tex_note(TGfxTex tex, const void *rpset, int bitmap);
/* The level being loaded (09_sunlight.inc's turok_sunlight_level, called from CScene__LevelInfoReceived): the grass
 * flushes its per-instance cache and reads the level's baked masks (grass_masks.pak) while it is on. */
void turok_fx_grass_level(int level);
/* scene.c, after CScene__DrawEnvironment: stage the frame's grass (one record per grass section in range), so the
 * shells draw after the opaque ground and before the actors and the translucent water. */
void turok_fx_stage_grass(void);
/* The two textures the grass draws sample: the noise (128x128 with mips, tileable; rgb a colour variation, alpha the
 * blade height rank, uniform 0..1) and the ramp (64x64: s the height above the water, t the eye distance / range;
 * alpha the density, rgb the colour fade 1 -> 0). */
TGfxTex turok_fx_grass_noise_tex(void);
TGfxTex turok_fx_grass_ramp_tex(void);
/* Game side (sun.c), read-only: the water regions of the loaded collision, peeked (no cart-cache age or LRU move):
 * per region its world xz box (minx, maxx, minz, maxz) and the water surface height. Returns the count written
 * (capped at `max`), -1 when the collision is not loaded; `sig` as turok_fx_game_lava. */
int turok_fx_game_water_boxes(float *box, float *elev, int max, uint32_t *sig);

#ifdef __cplusplus
}
#endif
#endif /* TUROK_FX_H */
