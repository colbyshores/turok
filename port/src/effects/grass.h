/* grass.h -- the ground detail's three files: grass_mesh.c (which ground is grass, its floor meshes, the noise and the ramp), grass_masks.c (the
 * baked masks) and fx_ground.c (the instances and the draws). */
#ifndef GRASS_H
#define GRASS_H
#include "fx.h"

#define FXG_CELL        128.0f              /* chunk grid, object units (the jungle ground instances are scaled 0.35: 45 world units) */
#define FXG_NOISE_TILE   20.0f              /* world units per noise tile (128 texels: 0.16 units each) */
#define FXG_DEPTH        28.0f              /* water depth at which the speckles are gone */
#define FXG_RAMP_LAND    0.8f               /* ramp s of the waterline: s = h * (0.8 / DEPTH) + 0.8 */
#define FXG_UP_COS2      0.5f               /* a floor triangle: its normal within 45 degrees of up (cos^2) */
/* The colour fade over the ramp's t (eye distance / range): the shells keep their colour up to FXG_G_T0 (the top
 * shell's chunk band, 140 of 480 units), then their colour variation and root darkening fade linearly to the
 * plain ground colour at FXG_G_T1, before the alpha fade ends at 1. The vertex program evaluates the same line
 * (tgfx_native.v.pica `fxgg`, the GL program's literal): change all three together. */
#define FXG_G_T0         0.29f
#define FXG_G_T1         0.85f

/* The per-instance constants (cold: first sight of an instance): the object -> noise / height rows, the object
 * vectors of world up and of the sway, and the water. Keyed by the shell mesh and the instance's matrix. */
typedef struct {
    TGfxMesh grass;
    uint32_t key;
    uint32_t seen;
    float    fx[5][4];
    uint8_t  tkey[12];           /* combine, cy2, bmp, prim, env: what the tint was evaluated for */
    uint8_t  tint[3];            /* the ground combiner's colour for the identity's mean texel, white shade */
    uint8_t  shade;              /* the combiner reads the shade colour: the blades take the vertex colour */
    TGfxTex  mask;               /* the baked mask (grass_masks.pak), TGFX_NULL without (or released while idle) */
    uint32_t gm_ent;             /* its pack entry (offset in the level blob + 1), 0 = none: a released mask is remade */
    float    ntile[2], wy;       /* the integer noise tiles the s, t rows dropped, and the water height: the eye's row */
    float    mrow[4];            /* its texcoord from the noise position: (k, u bias, v bias, 0) */
} FxgInst;

#define FXG_MASK_IDLE  600u               /* frames unseen before an instance's mask texture is released */

/* ---- grass_mesh.c ---- */
typedef struct { uint16_t set; uint8_t bmask; uint8_t rgb[8][3]; } FxgId;   /* a texture set, which of its bitmaps are grass, their mean colours */
extern const FxgId g_fxg_ids[];
typedef struct {
    TGfxMesh ground, grass;
    uint64_t ghash, grhash;
    uint8_t  id;                 /* g_fxg_ids index */
    uint8_t  nck;
    uint16_t ck[TURFX_GRASS_CK_MAX][2];   /* first triangle, triangle count */
    float    ckc[TURFX_GRASS_CK_MAX][4];  /* object-space centre, radius */
    float    all[4];                      /* one sphere round all of them */
} FxgMesh;
#define FXG_MAP_N 512                    /* power of two: open addressing on the ground handle */
extern FxgMesh *g_fxg_map;               /* NULL until the first floor mesh is made */
/* The entry of a ground mesh, NULL = it grows none. Asked for every world draw while the ground detail is on. */
static inline const FxgMesh *fxg_mesh_of(TGfxMesh ground)
{
    unsigned h = ((uint32_t) ground * 2654435761u) >> 23, k;
    for (k = 0; k < FXG_MAP_N; k++, h = (h + 1) & (FXG_MAP_N - 1)) {
        const FxgMesh *e = &g_fxg_map[h];
        if (e->ground == ground) return e;
        if (e->ground == TGFX_NULL) return NULL;
    }
    return NULL;
}
/* The entry's meshes are the ones it was made for: handles are used again, a content hash proves them. */
static inline int fxg_mesh_live(const FxgMesh *e) { return tgfx_mesh_hash(e->ground) == e->ghash && tgfx_mesh_hash(e->grass) == e->grhash; }
int fxg_texture(TGfxTex tex, int *bitmap);         /* the identity of a texture known to be grass, -1 = it is not */

/* ---- grass_masks.c ---- */
void fxg_masks_level(int level);                   /* a level loads: its masks are read while the ground detail is on ... */
void fxg_masks_late(void);                         /* ... or at its first staged frame, when it is turned on in the level */
void fxg_masks_attach(FxgInst *in, const float wmn[3], float *water_y);   /* an instance's mask, and the water drawn over it */
void fxg_masks_again(FxgInst *in);                 /* a mask that was let go while its instance was out of sight */

#endif /* GRASS_H */
