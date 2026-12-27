/* grass.h -- what the ground detail's three files share (fx_ground, grass_mesh, grass_masks). */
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
