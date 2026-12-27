/* fx_draw.h -- an effect's draws as the backends get them: the parameters that go with one staged draw, and the steps of a frame only a
 * backend can do. The common part of an effect (effects/<name>.c) fills the parameters in, its draw part (effects/gl/, effects/c3d/) and the
 * 3DS's replay (gfx_citro3d.cpp) read them. */
#ifndef FX_DRAW_H
#define FX_DRAW_H
#include "turok_fx.h"

#ifdef __cplusplus
extern "C" {
#endif

extern TurokFxFrame g_turok_fx;         /* the frame's inputs, written once a frame on the build side */

/* The draws of each effect in one frame: the size of its table and of the 3DS backend's own. */
#define TURFX_WATER_MAX 64
#define TURFX_WREFL_MAX 96
#define TURFX_HEAT_MAX  48
#define TURFX_LIGHT_MAX 288      /* the flames' lights and the shadows */
#define TURFX_GRASS_CAND 128     /* grass sections noted in one view: a dense one (warp 1007) has about 95 */
#if defined(PLATFORM_3DS)
#define TURFX_GRASS_MAX 48
#else
#define TURFX_GRASS_MAX TURFX_GRASS_CAND    /* the PC's range grows with the resolution: every one */
#endif

/* ============================ water ============================
 * The game's own water draw, fx_water 1 and 3: the sky plane reflected in it. The object->world rows (3 rows of 4, row-major: world_i =
 * dot(row_i, (x,y,z,1))) and the world projection it was staged under. */
typedef struct { float model[3][4]; float proj[16]; } TurokFxWaterDraw;
extern const TurokFxWaterDraw *g_turok_fx_water_cur;     /* set for one TGFX_MF_WATER draw at replay, else NULL */
/* The sky-plane affine, one mapping for both backends: uv = hit.xz * (a_s, a_t) + (b_s, b_t) in the bound sky texture's normalised space, the v
 * convention applied. `pad_s`/`pad_t` are the texture's padded-size corrections (1 on GL). */
void turok_fx_sky_affine(float pad_s, float pad_t, int flip_v, float out[4]);
#define TURFX_WATER_STRENGTH 0.85f   /* the reflection weight at grazing angles */

/* The overlay: a second draw of a water group's surface (TGFX_MF_WREFL, TGFX_RM_FX_BLEND) at the overlay point, blended over the water by a
 * Fresnel weight; it keeps the framebuffer's alpha.
 *
 * The mirror (fx_water 2). The water draw itself is plain; the overlay shows the mirror image, the static scenery drawn by a camera mirrored at
 * the water at half the screen's size, sampled at the vertex's own screen point plus a ripple.
 *
 * The cube (fx_water 3). The water draw carries the sky; the overlay lays the surroundings over it, a map of all directions baked for the
 * water's own grid cell, looked up where the vertex's mirrored ray meets a box fitted to the walls around the cell. With F the Fresnel weight
 * and k the map's alpha (0 = sky) times the fade, colour = map - (1 - F) * sky and alpha = F * k: over the water's own F * sky that is
 * water * (1 - F k) + F * (k * map + (1 - k) * sky). At k = 0 what is left is fx_water 1's picture.
 *   The fade: the box has walls but no lid. A ray that climbs over its walls meets open air there, and a lookup at the lid folds the picture
 * inward. So k falls to 0 as the ray's height at the wall nears the box's top. Where the box turns the lookup far from the ray itself (45 degrees
 * and more: a wall close to the water, far from the capture point) small errors of the box stretch the picture, and k falls to 0 by 75 degrees.
 * It also falls with the fog at the wall's distance along the ray, as the wall itself does in the mirror.
 *   Neighbouring cells overlap in a band. The mesh's vertex colour carries the cell's weight w (r) and the sum L of the weights drawn after it
 * (g); a draw's alpha a becomes a * w / (1 - a * L), so each ends up with a * w. A wobbling draw replaces the pixel (a = 1): w / (1 - L).
 *
 * The wobble (fx_water_warp): the scene copy at the pixel's own place, moved by two waves. */
#if defined(PLATFORM_3DS)
#define TURFX_WARP_PASS 1      /* the wobble is a draw of its own under the reflection: the PICA divides per pixel on one unit only */
#else
#define TURFX_WARP_PASS 0
#endif
#define TURFX_WMAP_R 1.5f      /* the baked map's reach: 1 = the horizon, 1.5 = 22 degrees under it (the capture is 40 units up) */
/* What only the cube's draws have. Direction d (y up) is in the map at d.xz / (|d| + d.y) / (2 * TURFX_WMAP_R) + 0.5: homogeneous, so a vertex can
 * compute it. */
typedef struct {
    TGfxTex map;                /* the baked surroundings */
    float box[4];               /* the walls round the cell: x0, z0, x1, z1 (world) */
    float cap[3];               /* the capture point */
    float lid[2];               /* the fade: clamp(lid[0] - y * lid[1]) at the height y where the ray meets a wall ... */
    float clear[2];             /* ... x clamp(clear[0] + clear[1] / w), 1 - the fog, w the clip w of the whole path there
                                 * (the turn's part is a constant of the vertex programs) */
} TurokFxWaterCube;
/* ... and what only the mirror's have. */
typedef struct {
    int image;                  /* the frame has a mirror image; without one the sky plane shows */
} TurokFxWaterMirror;
/* Triangles of a mesh, one after the other. */
typedef struct { uint16_t first, n; } TurokFxTriRun;
#define TURFX_WRUN_MAX 24
enum { TURFX_OVER_NONE, TURFX_OVER_MIRROR, TURFX_OVER_CUBE };
typedef struct {
    const TurokFxWaterDraw *w;  /* the draw's object->world rows and the world projection */
    float phase[3];             /* of the waves (periods), a clock each: a phase starts over at every whole period, so a wave of another speed
                                 * cannot be a multiple of it. [0] the first wave of the ripple and of the wobble, [1] the ripple's second,
                                 * [2] the wobble's second */
    float ripple;               /* the reflection's ripple. Mirror: a shift of ripple * (render width) / w pixels; cube: the normal's tilt */
    float strength;             /* of the reflection, after the group's fog fade (the PICA) */
    float wobble;               /* the wobble's amplitude, 0 = none: its shift is as the mirror's ripple, x clamp(reach[0] - |eye - W| * reach[1]) */
    float reach[2];
    float glint;                /* the glints' gain (the PC) ... */
    float scroll[3];            /* ... and where their noise is (tiles) */
    float sun[4];               /* unit direction toward the sun, w = 1 when the sun shines */
    uint8_t method;             /* TURFX_OVER_*: what is laid over the water */
    int nrun;
    TurokFxTriRun run[TURFX_WRUN_MAX];   /* what of its mesh is drawn: the sections of water in view */
    union { TurokFxWaterMirror mirror; TurokFxWaterCube cube; } of;
} TurokFxWaterOverlay;
extern const TurokFxWaterOverlay *g_turok_fx_water_over;   /* valid for one TGFX_MF_WREFL draw at replay */
/* The mirror image. The records between _on and _off are drawn into it: it starts as the frame's fog colour, and the game's own sky is its first
 * draw. `clip` is the water plane in the mirrored clip space: what has dot(clip, position) < 0 lies under it and is cut. */
void tgfx_mirror_on(const float clip[4], const uint8_t fog[3]);
void tgfx_mirror_off(void);
/* The image is wider than the view: clip x and y are drawn into it times k (1 = no margin), so that no lookup leaves it. `water` = the clip z and w
 * of the nearest water in view, `ripple` = the ripple's largest shift there, of the view's width. Before _on. */
void tgfx_mirror_scale(const float water[2], float ripple, float k[2]);
int  tgfx_mirror_available(void);        /* 0 = the backend has no memory for the image: every pool shows the sky */

/* ============================ the heat warp ============================
 * A TGFX_MF_HEAT draw samples the frame's scene copy at its own projected screen position plus a displacement computed per vertex from two
 * triangle waves (the PICA has no fragment program and no dependent read), and blends that over the picture with alpha = noise gate x vertex
 * alpha. The vertex colour carries the displacement weight (r) and the alpha (a); the texcoords carry the noise position. The displacement is in
 * screen units (a full screen is 1), split into the screen-up and screen-right components of each wave. */
typedef struct {
    float wave[2][4];         /* phase_i = dot(wave[i].xyz, object position) + wave[i].w (one period = 1) */
    float disp[4];            /* (up per wave 0, right per wave 0, up per wave 1, right per wave 1) */
    float ramp[4];            /* k = clamp(w*ramp.x + ramp.y) * clamp(w*ramp.z + ramp.w): near ramp, fog fade */
    float noise[4];           /* noise uv = texcoord * noise.xy + noise.zw (texcoords carry noise-tile units) */
} TurokFxHeatDraw;
extern const TurokFxHeatDraw *g_turok_fx_heat_cur;
TGfxTex turok_fx_heat_noise_tex(void);   /* 64x64, alpha = clamp(2n - 0.5), tileable; made once */

/* ============================ ground detail ============================
 * The ground of a grass section is drawn as it always is; the grass is a few copies of its floor triangles lifted by a shell height,
 * alpha-tested against a tileable noise and a ramp texture (the height above the water and the distance). All shells of one section are one
 * record: the backend repeats the draw packet per shell with one changed uniform row and one alpha-test reference.
 *   fx[0]   object-space vector of one world unit up (the shell lift)
 *   fx[1]   object-space vector of one world unit of wind sway
 *   fx[2..4] object -> (noise s, noise t, height above the water in world units): rows dotted with (x, y, z, 1)
 *   fx[5]   (eye s, eye t, eye height above the water, wind phase): the eye in the rows' frame; the vertex's world distance from the eye,
 *           |((s, t) - eye st) * FXG_NOISE_TILE, h - eye h|, times fx[7].w is the ramp's t
 *   fx[6]   unused here: the backend writes each shell's row there (shell[k])
 *   fx[7]   (mask scale, mask u bias, mask v bias, ramp t per world unit of eye distance); the mask uv = noise (s, t) * scale + bias, read only
 *           with TGFX_MF_GRASSMASK
 *   shell[k] (lift in world units, shade - 1, sway weight, alpha reference 0..1): the vertex program fades the shade to 1 with the distance,
 *           (shade - 1) * g + 1
 * The ramp's s (the height above the water) is h * (0.8 / 28) + 0.8 in both programs (FXG_RAMP_LAND / FXG_DEPTH).
 *   ck      `nck` (first triangle, triangle count, shells) triples: shell k draws the chunks whose count > k. */
#define TURFX_GRASS_SHELLS_MAX 4
#define TURFX_GRASS_CK_MAX     64      /* chunks of one grass mesh (its floor cut on a grid, the distance LOD unit) */
typedef struct {
    float    fx[8][4];
    float    shell[TURFX_GRASS_SHELLS_MAX][4];
    int      nshell, nck;
    const uint16_t *ck;
    TGfxTex  mask;            /* the baked grass mask of this instance (grass_masks.pak), TGFX_NULL without the pack */
} TurokFxGrassDraw;
extern const TurokFxGrassDraw *g_turok_fx_grass_cur;
/* The noise (128x128 with mips, tileable; rgb a colour variation, alpha the blade height rank, uniform 0..1) and the ramp (64x64: s the height
 * above the water, t the eye distance / range; alpha the density, rgb the colour fade 1 -> 0). */
TGfxTex turok_fx_grass_noise_tex(void);
TGfxTex turok_fx_grass_ramp_tex(void);

/* ============================ a world piece under a light or a shadow ============================
 * A piece of the world drawn once more (TGFX_MF_GLOWLIGHT, TGFX_RM_FX_LIGHT). The rows are the ground detail's, so its vertex program serves:
 * [1] (0, 0, 0, 1), [2] [3] the disc's s and t, [4] the strip's coordinate through the height ramp, the others 0.
 * The stencil: bit 0 is the PICA sun probe's, 2 4 8 32 the lights', 16 the shadows', TURFX_GRASS_BIT the pixels where a blade was drawn. */
typedef struct {
    float   fx[8][4];
    uint8_t bit;              /* its stencil bit: a pixel two overlapping pieces cover is lit once by it */
    uint8_t over;             /* 1 = the part on top of the grass, before the blades: only where they were drawn (TURFX_GRASS_BIT) */
    uint8_t sil;              /* 0 = a light; else a shadow: the disc is the outline image sil - 1 */
    uint8_t reach;            /* 1 = drawn into the outline image itself, seen from the light: how far the light gets */
} TurokFxLightDraw;
extern const TurokFxLightDraw *g_turok_fx_light_cur;
#define TURFX_GRASS_BIT 64
int turok_fx_grass_marks(void);           /* the grass marks its pixels: something will ask */
int turok_fx_stencil_first(void);         /* the frame's first use of the stencil: GL clears it then, the PICA's goes with the depth */

/* The outline images of the shaped shadows. The records between _on and _off go into image `i`: its rgb is the enemy's outline; its alpha is how far
 * the light would get behind him: the nearest world piece's place on the shadow's way (the strip's alpha, 0..255; the smallest wins,
 * TGFX_MF_REACH). A piece is darkened where its own place is no farther than that: TURFX_SHADE_BIAS steps of play, then gone within
 * 255 / TURFX_SHADE_GAIN. */
#define TURFX_SHADE_BIAS 6
#define TURFX_SHADE_GAIN 16                /* the PICA's two stages of x 4 */
#define TURFX_SIL_MAX 4
#define TURFX_SIL_SIZE 128                 /* the images' width and height */
void tgfx_sil_on(int i);
void tgfx_sil_off(void);

/* ============================ the sun's light shafts ============================
 * _mask records where the frame still shows the far depth (open sky) before any overlay is drawn, `sun` = the sun in NDC of the world view (it may
 * lie off the screen); _draw lays the shafts made from it over the picture (a screen blend), `color` = the light at its brightest, 0..1. */
#define TURFX_RAYS_REACH 1.2f   /* the mask's radius (one screen height) in NDC x */
void tgfx_rays_mask(const float sun[2]);
void tgfx_rays_draw(const float color[3]);

/* The "pen and ink" cheat (PC): the picture so far becomes a line drawing. over: only what was drawn since the depth was cleared, over the rest. */
void tgfx_ink_draw(int over);

/* PC, build time: the picture, its depth and the world projection into a file (effects/water_bake.c). */
void tgfx_fx_bake_dump(const char *path, const float proj[16], const float eye[4]);

#ifdef __cplusplus
}
#endif
#endif /* FX_DRAW_H */
