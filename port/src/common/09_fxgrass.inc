/* === 09_fxgrass.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * Shell grass (turok_fx.h seam 7; design run-data/grass_2026-12-18/DESIGN.md).
 *
 * What is drawn: the ground of a grass section is drawn as it always is (the N64 texture, the baked light). Over it,
 * a SHELL MESH (a copy of the section's floor triangles, cut into chunks on a grid) is drawn 4 times, each copy
 * lifted a little higher along world up. Each copy keeps a fragment only where a tileable blade-noise beats that
 * shell's threshold, so the stacked copies read as blades: dense at the bottom, sparse at the top, darker low down
 * (the baked-looking occlusion). The threshold also takes a RAMP texture, sampled at (height above the water,
 * distance), whose coordinates are interpolated per pixel: the waterline cuts a big N64 triangle exactly where it
 * crosses the water plane, under the water only the highest noise peaks survive (speckles, thinning with depth),
 * and the shells dissolve with distance before the chunk LOD drops them (the distance fade, below).
 *
 * The distance fade (the far edge must not show): the vertex program measures each vertex's world DISTANCE from the
 * eye (the same radial metric as the chunk LOD, not the clip depth: off-axis the depth is shorter than the distance,
 * so a depth fade left shells standing at the screen sides where the radial LOD dropped their chunks). That distance
 * is the ramp's t, interpolated per pixel: the ramp's alpha raises every shell's threshold until the noise keeps
 * nothing (a per-pixel dissolve, no ring), and the ramp's rgb fades the noise's colour variation to the plain ground
 * colour over the same band (the vertex shade fades the shell's root darkening the same way), so the tone does not
 * jump either. A chunk drops a shell only where every one of its vertices is beyond that shell's band, and the ramp
 * has thinned the shell to nothing at its band (the guard test proves both: tools/test_fx_grass.py).
 *
 * Where the work goes (CLAUDE.md 9c; the cost model in the design):
 *   load    the shell mesh is built when the cart decompresses the section (CGeometry__Decompress -> the native
 *           mesh build), owned by the same cart block, so it lives and dies with the ground mesh. Cold.
 *   stage   a staged world draw whose mesh has a shell mesh and whose texture is a grass identity is noted (one
 *           probe of a small table per staged draw while the toggle is on); after the environment, each noted
 *           section in range stages ONE record carrying every shell; the per-chunk LOD is integer compares on float
 *           keys. No float->int, no float compare-and-branch, no double, no divide, no libm per frame.
 *   replay  the backend draws the record once per shell with one changed uniform row and alpha reference (a shell
 *           is a draw packet, not a recorded draw).
 * Nothing here writes game state; the game reads (sun.c) peek the cart cache. Every entry returns at once while
 * fx_grass is 0. Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"
#if defined(PLATFORM_3DS)
#include "tgfx_pica_tile.h"
#endif

const TurokFxGrassDraw *g_turok_fx_grass_cur;
#if TUROK_DEV && !defined(PLATFORM_3DS)
#include "turok_grassbake.h"   /* the mask bake (host developer builds): port/host/grass_bake.c */
#endif

/* ============================ the grass identities ============================
 * (texture set, bitmap mask, tint). The census (run-data/grass_2026-12-18/census): every world section's texture set
 * and its floor triangles over one warp per level, the floor textures put on a contact sheet with their levels,
 * and the green grass grounds picked by eye. The bitmap matters: a set holds variants (set 1021 is grass, dirt and
 * dark earth) and the instance picks one. The tint is the identity's mean texel colour (N64 decode): the blades
 * take the ground's colour, the noise only varies it. Leaves, ferns and moss on rock are not grass. */
typedef struct { uint16_t set; uint8_t bmask; uint8_t rgb[8][3]; } FxgId;
static const FxgId s_fxg_ids[] = {
    /* the jungle grass, levels 1-12, 14-19, 21-22, 26-27, 36-39, 42-48: bmp 0 green grass, bmp 2 the dark grassy
     * earth; bmp 1 (brown dirt) is not grass */
    { 1021, 0x05, { { 50, 60, 38 }, { 0 }, { 39, 39, 27 } } },
    /* the grass verge strips: bmp 0, 2, 3 green; 1 and 4 brown, 5 grey stone are not grass */
    {  136, 0x0D, { { 59, 60, 47 }, { 0 }, { 56, 58, 49 }, { 46, 48, 37 } } },
    /* the clump grass, 16x16: all three palettes green */
    {  131, 0x07, { { 50, 53, 38 }, { 58, 53, 42 }, { 49, 53, 42 } } },
    /* the dark forest-floor grass, 16x16 (levels 4, 7, 12, 15, 16, 18) */
    {  738, 0x01, { { 37, 36, 28 } } },
};
#define FXG_NIDS ((int) (sizeof s_fxg_ids / sizeof s_fxg_ids[0]))
static int fxg_id_of_set(int set)
{
    int i;
    for (i = 0; i < FXG_NIDS; i++) if (s_fxg_ids[i].set == set) return i;
    return -1;
}

/* ============================ the look ============================
 * World units (SCALING_FACTOR 10.24 per foot: the player is ~60 tall). `band` is the distance below which a chunk
 * draws more than k shells; the ramp's distance end is `range` (clip w). Shell rows: (lift, shade, sway, alpha ref).
 * The refs are fractions of the noise's rank (uniform 0..1), so 1 - ref is the shell's coverage on land. */
typedef struct {
    int   nshell;
    float range;
    float band[TURFX_GRASS_SHELLS_MAX];
    float shell[TURFX_GRASS_SHELLS_MAX][4];
    float sway;                              /* world units of sway at weight 1 */
} FxgLook;
/* The shades stay <= 1 (the vertex colour clamps on the PICA); the lightening comes from the noise rgb and the x2 tint:
 * roots ~0.6 x the ground's colour, the top shell's tips ~1.4 x. Each shell's reference is set just above the distance
 * ramp's value at that shell's chunk band (see the ramp), so a shell has faded out before its chunks stop drawing it. */
static const FxgLook s_fxg_look = {
    4, 480.0f, { 480.0f, 330.0f, 220.0f, 140.0f },
    { { 2.0f, 0.48f, 0.10f, 0.40f }, { 4.0f, 0.64f, 0.30f, 0.58f }, { 6.0f, 0.80f, 0.60f, 0.72f },
      { 8.0f, 0.97f, 1.00f, 0.84f } }, 2.0f,
};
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

/* ============================ the noise and the ramp (cold, made once) ============================ */
static TGfxTex s_fxg_noise, s_fxg_ramp;
static uint32_t fxg_hash(uint32_t x, uint32_t y) { uint32_t h = x * 374761393u + y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
/* tileable value noise, period `period` cells over 64 texels, 0..1 */
static float fxg_vnoise(int x, int y, int period, uint32_t seed)
{
    const int cell = 64 / period, gx = x / cell, gy = y / cell;
    const float fx = (float) (x % cell) / (float) cell, fy = (float) (y % cell) / (float) cell;
    const float sx = fx * fx * (3.0f - 2.0f * fx), sy = fy * fy * (3.0f - 2.0f * fy);
    const float a = (float) (fxg_hash((uint32_t) (gx % period), (uint32_t) (gy % period) + seed) & 255u) * (1.0f / 255.0f);
    const float b = (float) (fxg_hash((uint32_t) ((gx + 1) % period), (uint32_t) (gy % period) + seed) & 255u) * (1.0f / 255.0f);
    const float c = (float) (fxg_hash((uint32_t) (gx % period), (uint32_t) ((gy + 1) % period) + seed) & 255u) * (1.0f / 255.0f);
    const float d = (float) (fxg_hash((uint32_t) ((gx + 1) % period), (uint32_t) ((gy + 1) % period) + seed) & 255u) * (1.0f / 255.0f);
    const float ab = a + (b - a) * sx, cd = c + (d - c) * sx;
    return ab + (cd - ab) * sy;
}
/* Rank `n` values into alpha bytes (uniform: every value 0..255 the same number of times, ties by index): a shell's
 * reference is then exactly the share of the ground its blades leave bare, at every mip level. A counting sort on a
 * 16-bit key (no qsort: the port renames it for the game). Cold. Returns 0 when the scratch is refused. */
static void fxg_rank(const float *v, int n, uint8_t *rgba, uint32_t *cnt, uint16_t *key)
{
    int i;
    memset(cnt, 0, 65537 * sizeof *cnt);
    for (i = 0; i < n; i++) {
        const float x = v[i] * 50000.0f;
        key[i] = (uint16_t) (TURFX_LT(x, 0.0f) ? 0 : (TURFX_LT(65535.0f, x) ? 65535 : (int) x));
        cnt[key[i] + 1]++;
    }
    for (i = 1; i <= 65536; i++) cnt[i] += cnt[i - 1];
    for (i = 0; i < n; i++) rgba[i * 4 + 3] = (uint8_t) (((uint64_t) cnt[key[i]]++ * 256u) / (uint64_t) n);
}

/* The blade noise: 128 x 128 over FXG_NOISE_TILE world units (0.16 units a texel), five mip levels down to 8 x 8.
 *   alpha  the blade rank. Level 0: ~2600 tileable tufts, each a small cone (radius 1-2.2 texels, its own height) over a
 *          low random floor, so a higher shell keeps fewer and smaller tips (the cone's cross-section shrinks with height).
 *          Every smaller level is the 2x2 average of the level above, RE-RANKED: coverage-preserving mips (a box-filtered
 *          alpha drifts to 0.5 and would turn every shell into all-or-nothing in the distance: the clumping).
 *   rgb    the colour variation at HALF scale (the draw's constant carries twice the tint): roots ~0.5-0.6 x, tips up to
 *          ~0.85 x the stored range, i.e. ~1.1-1.7 x the ground's mean colour after the gain; patches and a slight
 *          yellowing at world scale.
 * Made once, uploaded as a mip chain (tgfx_tex_create_hd: RGBA8, PICA-tiled on the 3DS) so the far ground does not
 * shimmer. Cold: one scratch block (the heights, the levels, the 3DS's tiled chain, the rank's counters), freed at once. */
#define FXG_NW  128
#define FXG_NLV 5
TGfxTex turok_fx_grass_noise_tex(void)
{
    const void *owner = s_cur_owner;
    float *v;
    uint8_t *lv[FXG_NLV], *blk;
    uint32_t *chain, *cnt;
    uint16_t *key;
    size_t total = 0;
    int i, l, x, y, w;
    if (s_fxg_noise != TGFX_NULL) return s_fxg_noise;
    for (l = 0, w = FXG_NW; l < FXG_NLV; l++, w >>= 1) total += (size_t) w * w * 4;
    /* the levels are stored back to back: on the PC they ARE the chain; the 3DS tiles them into its own copy */
    blk = (uint8_t *) malloc(FXG_NW * FXG_NW * sizeof *v + 65537 * sizeof *cnt + FXG_NW * FXG_NW * sizeof *key + 2 * total);
    if (!blk) return TGFX_NULL;
    v = (float *) blk;
    cnt = (uint32_t *) (v + FXG_NW * FXG_NW);
    key = (uint16_t *) (cnt + 65537);
    lv[0] = (uint8_t *) (key + FXG_NW * FXG_NW);
    for (l = 1, w = FXG_NW; l < FXG_NLV; l++, w >>= 1) lv[l] = lv[l - 1] + (size_t) w * w * 4;
    chain = (uint32_t *) (lv[0] + total);
    /* level 0: the tufts */
    for (i = 0; i < FXG_NW * FXG_NW; i++) v[i] = 0.10f * (float) (fxg_hash((uint32_t) i, 7u) & 1023u) * (1.0f / 1023.0f);
    for (i = 0; i < 2600; i++) {
        const uint32_t h = fxg_hash((uint32_t) i, 1234u), h2 = fxg_hash((uint32_t) i, 4321u);
        const int cx = (int) (h & 127u), cy = (int) ((h >> 7) & 127u);
        const float rad = 1.0f + (float) ((h >> 14) & 15u) * (1.2f / 15.0f);
        const float top = 0.40f + (float) (h2 & 255u) * (0.60f / 255.0f);
        int dx, dy;
        for (dy = -3; dy <= 3; dy++)
            for (dx = -3; dx <= 3; dx++) {
                const float r = __builtin_sqrtf((float) (dx * dx + dy * dy));
                const float hv = top * (1.0f - r / rad);
                float *pv = &v[((cy + dy) & (FXG_NW - 1)) * FXG_NW + ((cx + dx) & (FXG_NW - 1))];
                if (TURFX_LT(*pv, hv)) *pv = hv;
            }
    }
    fxg_rank(v, FXG_NW * FXG_NW, lv[0], cnt, key);
    for (y = 0; y < FXG_NW; y++)
        for (x = 0; x < FXG_NW; x++) {
            uint8_t *p = &lv[0][(y * FXG_NW + x) * 4];
            const float patch = fxg_vnoise(x >> 1, y >> 1, 4, 37u), dry = fxg_vnoise(x >> 1, y >> 1, 2, 41u);
            const float rk = (float) p[3] * (1.0f / 255.0f);
            const float br = 0.50f + 0.12f * patch + 0.30f * rk * rk;     /* stored at half: x2 in the tint */
            float r = br * (0.94f + 0.12f * dry), g = br, b = br * (0.92f - 0.12f * dry);
            p[0] = (uint8_t) (TURFX_LT(1.0f, r) ? 255 : (int) (r * 255.0f));
            p[1] = (uint8_t) (TURFX_LT(1.0f, g) ? 255 : (int) (g * 255.0f));
            p[2] = (uint8_t) (TURFX_LT(1.0f, b) ? 255 : (int) (b * 255.0f));
        }
    /* the mips: 2x2 average (rgb and the ranked alpha), then the alpha re-ranked */
    for (l = 1, w = FXG_NW / 2; l < FXG_NLV; l++, w >>= 1) {
        const uint8_t *u = lv[l - 1];
        const int uw = w * 2;
        for (y = 0; y < w; y++)
            for (x = 0; x < w; x++) {
                const uint8_t *q[4] = { &u[((2 * y) * uw + 2 * x) * 4], &u[((2 * y) * uw + 2 * x + 1) * 4],
                                        &u[((2 * y + 1) * uw + 2 * x) * 4], &u[((2 * y + 1) * uw + 2 * x + 1) * 4] };
                int c;
                for (c = 0; c < 3; c++) lv[l][(y * w + x) * 4 + c] = (uint8_t) ((q[0][c] + q[1][c] + q[2][c] + q[3][c] + 2) >> 2);
                v[y * w + x] = (float) (q[0][3] + q[1][3] + q[2][3] + q[3][3]) * (1.0f / 1020.0f)
                             + (float) (fxg_hash((uint32_t) (y * w + x), 77u + (uint32_t) l) & 63u) * (1.0f / 1.0e6f);
            }
        fxg_rank(v, w * w, lv[l], cnt, key);
    }
    {   TGfxHdImage im;
        uint32_t *d = chain;
        memset(&im, 0, sizeof im);
        for (l = 0, w = FXG_NW; l < FXG_NLV; l++, w >>= 1) {
#if defined(PLATFORM_3DS)
            c3d_tile_rgba8((const uint32_t *) lv[l], d, (uint32_t) w, (uint32_t) w, (uint32_t) w, (uint32_t) w);
#else
            memcpy(d, lv[l], (size_t) w * w * 4);
#endif
            d += w * w;
        }
        im.w = im.h = FXG_NW; im.alpha = 1; im.levels = FXG_NLV; im.fmt = 6;   /* RGBA8 */
        im.data = chain; im.bytes = (uint32_t) total; im.bias_w = im.bias_h = FXG_NW;
#if defined(PLATFORM_3DS)
        im.rgba = 0;
#else
        im.rgba = 1;
#endif
        s_cur_owner = NULL;                   /* a pinned texture of the effects, owned by no block */
        s_fxg_noise = tgfx_tex_create_hd(&im, 0x66785f6772617333ULL);
        s_cur_owner = owner;
    }
    free(blk);
    return s_fxg_noise;
}
TGfxTex turok_fx_grass_ramp_tex(void)
{
    static uint8_t t[64 * 64 * 4];
    const void *owner = s_cur_owner;
    int x, y;
    if (s_fxg_ramp != TGFX_NULL) return s_fxg_ramp;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            /* s (x): FXG_RAMP_LAND is the waterline; above it land (1); below it the speckle density falls from 0.62
             * at the waterline to 0 at FXG_DEPTH. t (y): the eye distance / the range: full to 0.15 of the range, then
             * down to just under each shell's reference at that shell's chunk band, so no shell is cut by its band
             * (no ring at the LOD edges). rgb: the colour fade over t (FXG_G_T0..FXG_G_T1, 1 = the shell's own colour,
             * 0 = the plain ground colour); it reaches 0 before the alpha does, so the last thin speckles carry no
             * contrast. */
            const float s = ((float) x + 0.5f) * (1.0f / 64.0f), tt = ((float) y + 0.5f) * (1.0f / 64.0f);
            float h, d, q;
            if (TURFX_LE(FXG_RAMP_LAND, s)) h = 1.0f;
            else { q = 1.0f - s * (1.0f / FXG_RAMP_LAND); h = 0.62f * (1.0f - q) * __builtin_sqrtf(1.0f - q); }
            {   /* piecewise linear through (t, L): just under each shell's reference at that shell's chunk band */
                static const float kt[6] = { 0.0f, 0.15f, 0.29f, 0.458f, 0.6875f, 1.0f };
                static const float kl[6] = { 1.0f, 1.0f, 0.80f, 0.67f, 0.54f, 0.36f };
                int j = 1;
                while (j < 5 && TURFX_LT(kt[j], tt)) j++;
                d = kl[j - 1] + (kl[j] - kl[j - 1]) * ((tt - kt[j - 1]) / (kt[j] - kt[j - 1]));
                if (TURFX_LT(1.0f, tt)) d = kl[5];
            }
            if (TURFX_LT(d, 0.0f)) d = 0.0f;
            {   /* rgb: the colour fade (FXG_G_T0 .. FXG_G_T1), the same line the vertex program evaluates for the shade */
                float g = (FXG_G_T1 - tt) * (1.0f / (FXG_G_T1 - FXG_G_T0));
                g = TURFX_LT(g, 0.0f) ? 0.0f : (TURFX_LT(1.0f, g) ? 1.0f : g);
                t[(y * 64 + x) * 4 + 0] = t[(y * 64 + x) * 4 + 1] = t[(y * 64 + x) * 4 + 2] = (uint8_t) (g * 255.0f + 0.5f);
            }
            t[(y * 64 + x) * 4 + 3] = (uint8_t) (h * d * 255.0f + 0.5f);
        }
    s_cur_owner = NULL;
    s_fxg_ramp = tgfx_tex_create(64, 64, TGFX_TF_RGBA32, t, 0x66785f6772617332ULL);
    s_cur_owner = owner;
    return s_fxg_ramp;
}

/* ============================ the shell meshes (cold: section decompress) ============================ */
typedef struct {
    TGfxMesh ground, grass;
    uint64_t ghash, grhash;
    uint8_t  id;                 /* s_fxg_ids index */
    uint8_t  nck;
    uint16_t ck[TURFX_GRASS_CK_MAX][2];   /* first triangle, triangle count */
    float    ckc[TURFX_GRASS_CK_MAX][4];  /* object-space centre, radius */
    float    all[4];                      /* one sphere round all of them */
} FxgMesh;
#define FXG_MAP_N 512                    /* power of two: open addressing on the ground handle */
static FxgMesh *s_fxg_map;
static unsigned s_fxg_built, s_fxg_tris, s_fxg_refused;
static const void *s_fxg_rp[16];         /* the cart addresses of the grass sets seen (the texture note's key) */
static int16_t     s_fxg_rp_id[16];
static int         s_fxg_nrp;

static FxgMesh *fxg_slot(TGfxMesh ground, int insert)
{
    unsigned h = ((uint32_t) ground * 2654435761u) >> 23, k;
    if (!s_fxg_map) {
        if (!insert) return NULL;
        s_fxg_map = (FxgMesh *) calloc(FXG_MAP_N, sizeof *s_fxg_map);
        if (!s_fxg_map) return NULL;
    }
    for (k = 0; k < FXG_MAP_N; k++, h = (h + 1) & (FXG_MAP_N - 1)) {
        FxgMesh *e = &s_fxg_map[h];
        if (e->ground == ground) return e;
        if (e->ground == TGFX_NULL) return insert ? e : NULL;
        /* a slot whose meshes were released is free for an insert (handles are proven by their content hash) */
        if (insert && (tgfx_mesh_hash(e->ground) != e->ghash || tgfx_mesh_hash(e->grass) != e->grhash)) return e;
    }
    return NULL;
}

/* One clipped polygon vertex: position, texcoord, colour, as floats while cutting. */
typedef struct { float p[3], tc[2], c[4]; } FxgV;
static int fxg_clip(const FxgV *in, int n, FxgV *out, int axis, float k, float sign)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        const FxgV *a = &in[i], *b = &in[(i + 1) % n];
        const float da = (a->p[axis] - k) * sign, db = (b->p[axis] - k) * sign;
        const int ia = !TURFX_LT(da, 0.0f), ib = !TURFX_LT(db, 0.0f);
        if (ia) out[m++] = *a;
        if (ia != ib) {
            const float t = da / (da - db);
            FxgV *o = &out[m++];
            int j;
            for (j = 0; j < 3; j++) o->p[j] = a->p[j] + (b->p[j] - a->p[j]) * t;
            for (j = 0; j < 2; j++) o->tc[j] = a->tc[j] + (b->tc[j] - a->tc[j]) * t;
            for (j = 0; j < 4; j++) o->c[j] = a->c[j] + (b->c[j] - a->c[j]) * t;
        }
    }
    return m;
}
static void fxg_refused(void)
{
    s_fxg_refused++;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    turok_grassbake_refused();
#endif
}
static int16_t fxg_s16(float v) { return (int16_t) (v < -32767.0f ? -32767 : (v > 32767.0f ? 32767 : (int) (v < 0.0f ? v - 0.5f : v + 0.5f))); }
static uint8_t fxg_u8(float v) { return (uint8_t) (v <= 0.0f ? 0 : (v >= 255.0f ? 255 : (int) (v + 0.5f))); }

/* A floor triangle: its object normal within 45 degrees of up. The floors wind so that the cross product of the edges
 * points DOWN (the census: 0 up / 3672 down for the jungle grass). Floats: s16 extremes overflow an int64 square. */
static int fxg_floor(const TGfxVtxN64 *a, const TGfxVtxN64 *b, const TGfxVtxN64 *c)
{
    const float e1[3] = { (float) (b->x - a->x), (float) (b->y - a->y), (float) (b->z - a->z) };
    const float e2[3] = { (float) (c->x - a->x), (float) (c->y - a->y), (float) (c->z - a->z) };
    const float n0 = e1[1] * e2[2] - e1[2] * e2[1], n1 = e1[2] * e2[0] - e1[0] * e2[2], n2 = e1[0] * e2[1] - e1[1] * e2[0];
    return TURFX_LT(n1, 0.0f) && TURFX_LE(FXG_UP_COS2 * (n0 * n0 + n1 * n1 + n2 * n2), n1 * n1);
}

void turok_fx_grass_section(TGfxMesh ground, uint64_t hash, const TGfxVtxN64 *v, int nv, const uint16_t *idx,
                            int ni, int texset, const void *rpset)
{
    const int id = fxg_id_of_set(texset);
    FxgMesh *e;
    FxgV poly[3], tmp[2][12];
    TGfxVtxN64 *ov = NULL;
    uint16_t *oi = NULL;
    int *cell = NULL;
    int nt = 0, t, k, i, n, cap, gx0, gz0, gx1, gz1, ncx, ncz, nout = 0;
    float mn[2] = { 1.0e9f, 1.0e9f }, mx[2] = { -1.0e9f, -1.0e9f }, csz = FXG_CELL;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    if (turok_grassbake_on()) turok_grassbake_section(ground, hash, texset, v, idx, ni, fxg_floor);   /* every set */
#endif
    if (id < 0 || ground == TGFX_NULL || !v || !idx || ni < 3) return;
    /* the set's cart address, for the texture note (a handful of sets: a linear list) */
    for (i = 0; i < s_fxg_nrp && s_fxg_rp[i] != rpset; i++) {}
    if (i == s_fxg_nrp && s_fxg_nrp < 16) { s_fxg_rp[s_fxg_nrp] = rpset; s_fxg_rp_id[s_fxg_nrp++] = (int16_t) id; }
    /* the floor triangles and their box */
    for (t = 0; t + 2 < ni; t += 3) {
        const TGfxVtxN64 *a = &v[idx[t]], *b = &v[idx[t + 1]], *c = &v[idx[t + 2]];
        if (fxg_floor(a, b, c)) {
            for (k = 0; k < 3; k++) {
                const TGfxVtxN64 *q = &v[idx[t + k]];
                if (TURFX_LT((float) q->x, mn[0])) mn[0] = (float) q->x;
                if (TURFX_LT(mx[0], (float) q->x)) mx[0] = (float) q->x;
                if (TURFX_LT((float) q->z, mn[1])) mn[1] = (float) q->z;
                if (TURFX_LT(mx[1], (float) q->z)) mx[1] = (float) q->z;
            }
            nt++;
        }
    }
    if (!nt) return;
    /* the chunk grid: FXG_CELL, doubled until the section has at most TURFX_GRASS_CK_MAX cells */
    for (;;) {
        gx0 = (int) floorf(mn[0] / csz); gx1 = (int) floorf(mx[0] / csz);
        gz0 = (int) floorf(mn[1] / csz); gz1 = (int) floorf(mx[1] / csz);
        ncx = gx1 - gx0 + 1; ncz = gz1 - gz0 + 1;
        if (ncx * ncz <= TURFX_GRASS_CK_MAX) break;
        csz *= 2.0f;
    }
    /* the output bound: a floor triangle cut by one cell's four planes is at most a heptagon (5 triangles), in every
     * cell its box spans */
    for (t = 0, cap = 0; t + 2 < ni; t += 3) {
        const TGfxVtxN64 *a = &v[idx[t]], *b = &v[idx[t + 1]], *c = &v[idx[t + 2]];
        const int x0 = (int) floorf((float) (a->x < b->x ? (a->x < c->x ? a->x : c->x) : (b->x < c->x ? b->x : c->x)) / csz);
        const int x1 = (int) floorf((float) (a->x > b->x ? (a->x > c->x ? a->x : c->x) : (b->x > c->x ? b->x : c->x)) / csz);
        const int z0 = (int) floorf((float) (a->z < b->z ? (a->z < c->z ? a->z : c->z) : (b->z < c->z ? b->z : c->z)) / csz);
        const int z1 = (int) floorf((float) (a->z > b->z ? (a->z > c->z ? a->z : c->z) : (b->z > c->z ? b->z : c->z)) / csz);
        cap += (x1 - x0 + 1) * (z1 - z0 + 1) * 15;
    }
    if (cap > 65535) cap = 65535;
    /* one scratch block for the build (the vertices, the cells, the index list), freed when the mesh is made */
    ov = (TGfxVtxN64 *) malloc((size_t) cap * sizeof *ov + (size_t) (cap / 3 + 1) * sizeof *cell + (size_t) cap * sizeof *oi);
    if (!ov) return;
    cell = (int *) (ov + cap);
    oi = (uint16_t *) (cell + cap / 3 + 1);
    for (t = 0; t + 2 < ni; t += 3) {
        const TGfxVtxN64 *a = &v[idx[t]], *b = &v[idx[t + 1]], *c = &v[idx[t + 2]];
        int cx, cz, tx0, tx1, tz0, tz1;
        if (!fxg_floor(a, b, c)) continue;
        for (k = 0; k < 3; k++) {
            const TGfxVtxN64 *q = &v[idx[t + k]];
            poly[k].p[0] = q->x; poly[k].p[1] = q->y; poly[k].p[2] = q->z;
            poly[k].tc[0] = q->s; poly[k].tc[1] = q->t;
            for (i = 0; i < 4; i++) poly[k].c[i] = q->cn.rgba[i];
        }
        tx0 = (int) floorf(fminf(poly[0].p[0], fminf(poly[1].p[0], poly[2].p[0])) / csz) - gx0;
        tx1 = (int) floorf(fmaxf(poly[0].p[0], fmaxf(poly[1].p[0], poly[2].p[0])) / csz) - gx0;
        tz0 = (int) floorf(fminf(poly[0].p[2], fminf(poly[1].p[2], poly[2].p[2])) / csz) - gz0;
        tz1 = (int) floorf(fmaxf(poly[0].p[2], fmaxf(poly[1].p[2], poly[2].p[2])) / csz) - gz0;
        for (cz = tz0; cz <= tz1; cz++)
            for (cx = tx0; cx <= tx1; cx++) {
                const float x0 = (float) (cx + gx0) * csz, z0 = (float) (cz + gz0) * csz;
                n = fxg_clip(poly, 3, tmp[0], 0, x0, 1.0f);
                n = fxg_clip(tmp[0], n, tmp[1], 0, x0 + csz, -1.0f);
                n = fxg_clip(tmp[1], n, tmp[0], 2, z0, 1.0f);
                n = fxg_clip(tmp[0], n, tmp[1], 2, z0 + csz, -1.0f);
                for (k = 1; k + 1 < n && nout + 3 <= cap && nout + 3 <= 65535; k++) {
                    const FxgV *tri[3] = { &tmp[1][0], &tmp[1][k], &tmp[1][k + 1] };
                    for (i = 0; i < 3; i++) {
                        TGfxVtxN64 *o = &ov[nout + i];
                        o->x = fxg_s16(tri[i]->p[0]); o->y = fxg_s16(tri[i]->p[1]); o->z = fxg_s16(tri[i]->p[2]);
                        o->flag = 1;
                        o->s = fxg_s16(tri[i]->tc[0]); o->t = fxg_s16(tri[i]->tc[1]);
                        o->cn.rgba[0] = fxg_u8(tri[i]->c[0]); o->cn.rgba[1] = fxg_u8(tri[i]->c[1]);
                        o->cn.rgba[2] = fxg_u8(tri[i]->c[2]); o->cn.rgba[3] = 255;
                    }
                    cell[nout / 3] = cz * ncx + cx;
                    nout += 3;
                }
            }
    }
    if (nout < 3) goto out;
    {   /* sort the triangles by cell (a counting sort into the index list), one chunk per non-empty cell */
        int cnt[TURFX_GRASS_CK_MAX + 1], pos[TURFX_GRASS_CK_MAX], c;
        const int ntri = nout / 3;
        uint64_t gh;
        TGfxMesh g;
        memset(cnt, 0, sizeof cnt);
        for (t = 0; t < ntri; t++) cnt[cell[t]]++;
        for (c = 0, n = 0; c < ncx * ncz; c++) { pos[c] = n; n += cnt[c]; }
        for (t = 0; t < ntri; t++) {
            const int p = pos[cell[t]]++;
            oi[p * 3] = (uint16_t) (t * 3); oi[p * 3 + 1] = (uint16_t) (t * 3 + 1); oi[p * 3 + 2] = (uint16_t) (t * 3 + 2);
        }
        gh = hash ^ 0x6772617373736831ULL;
        if (!gh) gh = 1;
        g = tgfx_mesh_create(ov, nout, oi, nout, gh);   /* under the section's owner: dies with the ground mesh */
        if (g == TGFX_NULL) { fxg_refused(); goto out; }
        e = fxg_slot(ground, 1);
        if (!e) { fxg_refused(); goto out; }
        memset(e, 0, sizeof *e);
        e->ground = ground; e->grass = g; e->ghash = hash; e->grhash = gh; e->id = (uint8_t) id;
        for (c = 0, n = 0; c < ncx * ncz; c++) {
            const int cx = c % ncx, cz = c / ncx;
            float ymn = 1.0e9f, ymx = -1.0e9f;
            if (!cnt[c]) continue;
            e->ck[e->nck][0] = (uint16_t) (pos[c] - cnt[c]);
            e->ck[e->nck][1] = (uint16_t) cnt[c];
            for (t = pos[c] - cnt[c]; t < pos[c]; t++)
                for (k = 0; k < 3; k++) {
                    const float y = (float) ov[oi[t * 3 + k]].y;
                    if (TURFX_LT(y, ymn)) ymn = y;
                    if (TURFX_LT(ymx, y)) ymx = y;
                }
            e->ckc[e->nck][0] = ((float) (cx + gx0) + 0.5f) * csz;
            e->ckc[e->nck][1] = 0.5f * (ymn + ymx);
            e->ckc[e->nck][2] = ((float) (cz + gz0) + 0.5f) * csz;
            e->ckc[e->nck][3] = __builtin_sqrtf(0.5f * csz * csz + 0.25f * (ymx - ymn) * (ymx - ymn));
            e->nck++;
        }
        for (k = 0; k < 3; k++) {
            for (c = 0; c < e->nck; c++) e->all[k] += e->ckc[c][k];
            e->all[k] /= (float) e->nck;
        }
        for (c = 0; c < e->nck; c++) {
            const float *q = e->ckc[c];
            const float dx = q[0] - e->all[0], dy = q[1] - e->all[1], dz = q[2] - e->all[2];
            const float d = __builtin_sqrtf(dx * dx + dy * dy + dz * dz) + q[3] + 1.0f;   /* 1: rounding */
            if (TURFX_LT(e->all[3], d)) e->all[3] = d;
        }
        s_fxg_built++;
        s_fxg_tris += (unsigned) ntri;
    }
out:
    free(ov);
}

/* ============================ the texture note (once per texture change) ============================ */
#define FXG_TEX_MAX 16
static TGfxTex s_fxg_tex[FXG_TEX_MAX];
static uint8_t s_fxg_tex_id[FXG_TEX_MAX], s_fxg_tex_bmp[FXG_TEX_MAX];
static int     s_fxg_ntex;
void turok_fx_grass_tex_note(TGfxTex tex, const void *rpset, int bitmap)
{
    int i, id = -1;
    if (tex == TGFX_NULL) return;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    turok_grassbake_texture(tex, rpset, bitmap);
#endif
    for (i = 0; i < s_fxg_nrp; i++)
        if (s_fxg_rp[i] == rpset) { id = s_fxg_rp_id[i]; break; }
    if (id >= 0 && !(bitmap >= 0 && bitmap < 8 && (s_fxg_ids[id].bmask >> bitmap) & 1u)) id = -1;
    for (i = 0; i < s_fxg_ntex && s_fxg_tex[i] != tex; i++) {}
    if (id < 0) {                         /* not grass (any more): drop the tag */
        if (i < s_fxg_ntex) {
            s_fxg_ntex--;
            s_fxg_tex[i] = s_fxg_tex[s_fxg_ntex]; s_fxg_tex_id[i] = s_fxg_tex_id[s_fxg_ntex]; s_fxg_tex_bmp[i] = s_fxg_tex_bmp[s_fxg_ntex];
        }
        return;
    }
    if (i == s_fxg_ntex) {
        if (s_fxg_ntex == FXG_TEX_MAX) i = 0;   /* full: the oldest goes (an untagged grass texture only loses shells) */
        else s_fxg_ntex++;
    }
    s_fxg_tex[i] = tex;
    s_fxg_tex_id[i] = (uint8_t) id;
    s_fxg_tex_bmp[i] = (uint8_t) bitmap;
}

/* ============================ stage: the candidates (per staged world draw) ============================ */
typedef struct {
    const FxgMesh *e;
    float          mp[16];
    float          mv[12];       /* object -> world rows: world_i = dot(mv[i*4..], (x, y, z, 1)) */
    TGfxMaterial   mat;
    uint8_t        bmp, cy2;     /* the ground texture's bitmap, the draw's 2-cycle flag */
} FxgCand;
#define FXG_CAND_MAX 128                 /* a dense view (warp 1007) notes ~95 grass sections */
static FxgCand s_fxg_cand[FXG_CAND_MAX];
static int     s_fxg_ncand;
static unsigned s_fxg_cand_drop;

#if TUROK_DEV && !defined(PLATFORM_3DS)
static void fxg_bake_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2);
#endif
/* The floor triangles are found in the piece's own space, and the levels also stand such pieces on their side: the jungle's
 * earth panels between two logs are ground slabs. Lifted along world up, a standing slab's shells stay in its own plane and
 * fight with it in upright stripes (owner report 2026-12-23). So a piece has a floor only as it is placed: its up axis within
 * 45 degrees of the world's. mv: object -> world, columns first. */
static int fxg_lies(const float *mv)
{
    return TURFX_LT(0.0f, mv[5]) && TURFX_LE(FXG_UP_COS2 * (mv[4] * mv[4] + mv[5] * mv[5] + mv[6] * mv[6]), mv[5] * mv[5]);
}
/* The flames' light (09_fxlight.inc): the floor of a ground piece that grows grass (its object space), else TGFX_NULL. */
static TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv)
{
    if (!fxg_lies(mv)) return TGFX_NULL;
    const FxgMesh *e = s_fxg_map ? fxg_slot(m, 0) : NULL;
    return e && e->grass != TGFX_NULL && tgfx_mesh_hash(m) == e->ghash && tgfx_mesh_hash(e->grass) == e->grhash ? e->grass : TGFX_NULL;
}
/* Called by the common stage for every visible staged mesh draw while fx_grass is on. */
static __attribute__((noinline)) void turok_fx_grass_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp,
                                                            const float *mv, int cy2)
{
    const FxgMesh *e;
    FxgCand *c;
    int i, t;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    if (turok_grassbake_touring()) { fxg_bake_collect(m, mat, mp, mv, cy2); return; }   /* the bake's tour: every draw */
#endif
    if (!s_fxg_map || !mat || mat->tex == TGFX_NULL) return;
    if (mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN | TGFX_MF_WATER)) return;
    e = fxg_slot(m, 0);
    if (!e || e->grass == TGFX_NULL || !fxg_lies(mv)) return;
    for (t = 0; t < s_fxg_ntex && s_fxg_tex[t] != mat->tex; t++) {}
    if (t == s_fxg_ntex || s_fxg_tex_id[t] != e->id) return;
    if (tgfx_mesh_hash(m) != e->ghash || tgfx_mesh_hash(e->grass) != e->grhash) return;
    if (s_fxg_ncand >= FXG_CAND_MAX) { s_fxg_cand_drop++; return; }
    c = &s_fxg_cand[s_fxg_ncand++];
    c->e = e;
    memcpy(c->mp, mp, sizeof c->mp);
    for (i = 0; i < 3; i++) {
        c->mv[i * 4 + 0] = mv[0 * 4 + i]; c->mv[i * 4 + 1] = mv[1 * 4 + i];
        c->mv[i * 4 + 2] = mv[2 * 4 + i]; c->mv[i * 4 + 3] = mv[3 * 4 + i];
    }
    c->mat = *mat;
    c->bmp = s_fxg_tex_bmp[t];
    c->cy2 = (uint8_t) cy2;
}

/* ============================ the level's water (cold: polled every 32nd staged frame) ============================ */
#define FXG_WATER_MAX 512
static float    *s_fxg_wbox, *s_fxg_welev;
static int       s_fxg_nw = -1;
static uint32_t  s_fxg_wsig;
static unsigned  s_fxg_frame;
static __attribute__((noinline)) void fxg_water_update(void)
{
    uint32_t sig = 0;
    if (turok_fx_game_water_boxes(NULL, NULL, 0, &sig) < 0) { s_fxg_nw = -1; return; }
    if (s_fxg_nw >= 0 && sig == s_fxg_wsig) return;
    if (!s_fxg_wbox) {   /* one block for the session: the boxes, then the heights */
        s_fxg_wbox = (float *) malloc(FXG_WATER_MAX * 5 * sizeof(float));
        if (!s_fxg_wbox) return;
        s_fxg_welev = s_fxg_wbox + FXG_WATER_MAX * 4;
    }
    s_fxg_nw = turok_fx_game_water_boxes(s_fxg_wbox, s_fxg_welev, FXG_WATER_MAX, &s_fxg_wsig);
}

/* The water surface under an instance's grass: the highest water region whose box meets the instance's world box,
 * else none (a very low plane: the ramp reads land everywhere). Per instance, cached (below). A region more than
 * FXG_DEPTH above the instance's TOP is ignored: there every blade would be under the speckle depth, and the full-game
 * bake found every such match to be another storey's water (a pool on a terrace above the jungle floor overlaps it in
 * x and z: 256 grass instances in 11 levels lost all their shells to it). */
static float fxg_water_y(const float wmn[3], const float wmx[3])
{
    float y = -1.0e6f;
    int i;
    for (i = 0; i < s_fxg_nw; i++) {
        const float *b = &s_fxg_wbox[i * 4];
        if (TURFX_LT(b[1], wmn[0] - 4.0f) || TURFX_LT(wmx[0] + 4.0f, b[0])
            || TURFX_LT(b[3], wmn[2] - 4.0f) || TURFX_LT(wmx[2] + 4.0f, b[2])) continue;
        if (TURFX_LT(wmn[1] - FXG_DEPTH - 8.0f, s_fxg_welev[i]) && TURFX_LE(s_fxg_welev[i], wmx[1] + FXG_DEPTH)
            && TURFX_LT(y, s_fxg_welev[i])) y = s_fxg_welev[i];
    }
    return y;
}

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
#define FXG_INST_N 128
static FxgInst s_fxg_inst[FXG_INST_N];
static uint8_t s_fxg_inst_at[256];     /* where a key was last found: tried before the search */
static uint32_t fxg_mv_key(const float *mv)
{
    uint32_t h = 2166136261u, b;
    int i;
    for (i = 0; i < 12; i++) { memcpy(&b, &mv[i], 4); h = (h ^ b) * 16777619u; }
    return h;
}
/* The ground's colour combiner (g_turok_cc_selectors: G_CCMUX ids, (a - b) * c + d per cycle) evaluated with the
 * identity's mean texel for TEXEL0/TEXEL1 and a white shade, so the blades take the ground's colour, tint and
 * night/fog-free brightness; the vertex shade is applied per vertex when the combiner reads it. Cold: evaluated when
 * an instance is first seen or its material colours change. */
static float fxg_cc_rgb(int m, int k, const float t[3], const TGfxMaterial *mt, const float cb[4])
{
    switch (m) {
    case 0:  return cb[k];
    case 1: case 2: return t[k];
    case 3:  return (float) mt->prim[k] * (1.0f / 255.0f);
    case 4: case 6: case 8: case 9: case 11: return 1.0f;
    case 5:  return (float) mt->env[k] * (1.0f / 255.0f);
    case 7:  return cb[3];
    case 10: return (float) mt->prim[3] * (1.0f / 255.0f);
    case 12: return (float) mt->env[3] * (1.0f / 255.0f);
    case 14: return (float) mt->prim_lod * (1.0f / 255.0f);
    default: return 0.0f;
    }
}
static void fxg_tint(FxgInst *in, const FxgCand *c)
{
    const unsigned char *sel = g_turok_cc_selectors[c->mat.key.combine < TGFX_CC_COUNT ? c->mat.key.combine : 0];
    const uint8_t *mean = s_fxg_ids[c->e->id].rgb[c->bmp & 7];
    float t[3], cb[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, o[3];
    int cyc, k, uses = 0;
    for (k = 0; k < 3; k++) t[k] = (float) mean[k] * (1.0f / 255.0f);
    for (cyc = 0; cyc < (c->cy2 ? 2 : 1); cyc++) {
        const unsigned char *r = &sel[cyc * 8];
        for (k = 0; k < 4; k++) uses |= (r[k] == 4);
        for (k = 0; k < 3; k++) {
            float v = (fxg_cc_rgb(r[0], k, t, &c->mat, cb) - fxg_cc_rgb(r[1], k, t, &c->mat, cb))
                      * fxg_cc_rgb(r[2], k, t, &c->mat, cb) + fxg_cc_rgb(r[3], k, t, &c->mat, cb);
            o[k] = TURFX_LT(v, 0.0f) ? 0.0f : (TURFX_LT(1.0f, v) ? 1.0f : v);
        }
        cb[0] = o[0]; cb[1] = o[1]; cb[2] = o[2];
    }
    for (k = 0; k < 3; k++) {   /* x2: the noise stores the colour at half, so tips can be lighter than the ground */
        const float g2 = 2.0f * o[k];
        in->tint[k] = (uint8_t) (TURFX_LT(1.0f, g2) ? 255 : (int) (g2 * 255.0f + 0.5f));
    }
    in->shade = (uint8_t) uses;
}
static void fxg_tint_key(uint8_t key[12], const FxgCand *c)
{
    key[0] = (uint8_t) c->mat.key.combine; key[1] = c->cy2; key[2] = c->bmp; key[3] = c->mat.prim_lod;
    memcpy(&key[4], c->mat.prim, 4);
    memcpy(&key[8], c->mat.env, 4);
}

/* The world box of a shell mesh under an instance's object -> world rows M (world_i = M[i*4..] . (x, y, z, 1)): the
 * mask pack's key. One function for the run time and the bake, so both compute it the same way. 0 = no bounds. */
static int fxg_world_box(TGfxMesh grass, const float *M, float wmn[3], float wmx[3])
{
    const float *mn, *mx;
    int i, j;
    if (!tgfx_mesh_bounds(grass, &mn, &mx)) return 0;
    for (i = 0; i < 3; i++) {
        float a = M[i * 4 + 3], b = M[i * 4 + 3];
        for (j = 0; j < 3; j++) {
            const float p = M[i * 4 + j] * mn[j], q = M[i * 4 + j] * mx[j];
            a += TURFX_LT(p, q) ? p : q;
            b += TURFX_LT(p, q) ? q : p;
        }
        wmn[i] = a; wmx[i] = b;
    }
    return 1;
}

/* ============================ the baked masks (grass_masks.pak: optional, cold) ============================
 * Made at build time by tools/ground/make_ground_pack.sh from the user's own ROM (a tour of every level by the host
 * build: port/host/grass_bake.c; never committed). One entry per grass instance whose mask is not all grass, plus
 * every instance with visible water, keyed by the cart level and the instance's world box minimum:
 *   - a 64 x 64 density mask over its world xz square (128 x 128 over the jungle's 900-unit floors: a texel stays
 *     5.6-7.5 units): 0 where a solid (a static or simple instance's opaque draw, or a device the level places: key
 *     floors, slabs, rocks, steps, gates) has a surface within the blades' reach over the grass, or where other ground
 *     lies on it (poke-through), feathered with noise toward ground that is not grass (no straight material cut),
 *     255 else;
 *   - the VISIBLE water surface over it (the water-surface draws, not the collision's region value).
 * Format, little endian:
 *   header (32)  "TUROKGM2", u32 version (2; 1 = 64 x 64 masks only, read too), u32 cart id (CRC-32 of the cart's
 *                texture-set index, turokHdCartId), u32 levels, u32 largest level blob, u32 CRC-32 of the level table,
 *                u32 file size
 *   table        levels x { u32 level, offset, size, entries, CRC-32 of the blob }, ascending level
 *   level blob   entries x { f32 min x, y, z, water y, x0, z0, size; u32 flags (1 water y valid, 2 mask, 4 no water
 *                plane: neither the visible nor the collision's: the water is in the mask texel by texel, 8 the mask is
 *                128 x 128), u32 mask offset in the blob }, then the masks: (W / 8)^2 2-bit tile codes (tiles of 8 x 8
 *                texels, row-major, four codes a byte, low bits first: 0 all 255, 1 all 0, 2 stored; 16 bytes at W 64,
 *                64 at 128), then 64 bytes per stored tile in code order.
 * Run time: the level table and ONE read buffer the size of the largest level blob are one allocation, made when the
 * pack is first needed; a level's blob is read into it when the level loads (one read per level load, CRC-checked: a
 * short or corrupt read = no masks in that level, the look without the pack); a mask is decoded into a static buffer
 * and made into a texture at its instance's first sight, and released when its instance has not been drawn for
 * FXG_MASK_IDLE frames (made again at its next sight), so the masks alive are the ones of the ground recently in
 * view. Nothing allocated per read or per mask; per frame, one instance's idle test. A pack built from another cart
 * is refused. */
#define FXG_MASK_W     64
#define FXG_MASK_MAX   128
#define FXG_MASK_IDLE  600u               /* frames unseen before an instance's mask texture is released */
#define FXG_GM_HDR     32u
#define FXG_GM_LEV     20u
#define FXG_GM_ENT     36u
#define FXG_GM_KEY_EPS 0.25f              /* the key's tolerance: the PC bake (x87) and the 3DS (VFP) round differently */
static FILE    *s_gm_fp;
static uint8_t *s_gm_block;               /* the level table, then the read buffer */
static uint32_t s_gm_nlev, s_gm_maxblob;
static int      s_gm_state = -1;          /* -1 not opened yet, 0 off, 1 open */
static int      s_gm_level = -1, s_gm_want = -1;
static uint32_t s_gm_nent;
static uint8_t *s_gm_blob;
extern int turokFindDataFile(const char *name, char *out, size_t n);
static uint32_t fxg_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static float fxg_rdf(const uint8_t *p) { const uint32_t u = fxg_rd32(p); float f; memcpy(&f, &u, 4); return f; }
static void fxg_gm_log(const char *m)
{
#if defined(PLATFORM_3DS)
    extern void plat3dsBootLog(const char *); plat3dsBootLog(m);
#else
    fprintf(stderr, "%s\n", m);
#endif
}
static void fxg_gm_open(void)
{
    char path[512];
    uint8_t h[FXG_GM_HDR];
    const uint32_t cart = turokHdCartId();
    long end;
    uint32_t n, maxblob;
    if (s_gm_state >= 0 || !cart) return;            /* opened, refused, or the cart's id is not known yet */
    s_gm_state = 0;
    if (!turokFindDataFile("grass_masks.pak", path, sizeof path)) return;
    s_gm_fp = fopen(path, "rb");
    if (!s_gm_fp) return;
    if (fread(h, 1, sizeof h, s_gm_fp) != sizeof h || memcmp(h, "TUROKGM2", 8) != 0
        || (fxg_rd32(h + 8) != 1u && fxg_rd32(h + 8) != 2u)) goto bad;
    if (fxg_rd32(h + 12) != cart) { fxg_gm_log("[ground] grass_masks.pak was baked from another cart - masks off"); goto off; }
    n = fxg_rd32(h + 16); maxblob = fxg_rd32(h + 20);
    if (n == 0 || n > 256 || maxblob == 0 || maxblob > (4u << 20)) goto bad;
    if (fseek(s_gm_fp, 0, SEEK_END) != 0 || (end = ftell(s_gm_fp)) < 0 || (uint32_t) end != fxg_rd32(h + 28)) goto bad;
    s_gm_block = (uint8_t *) malloc(n * FXG_GM_LEV + maxblob);
    if (!s_gm_block || fseek(s_gm_fp, (long) FXG_GM_HDR, SEEK_SET) != 0
        || fread(s_gm_block, 1, n * FXG_GM_LEV, s_gm_fp) != n * FXG_GM_LEV
        || hd_crc32(s_gm_block, n * FXG_GM_LEV) != fxg_rd32(h + 24)) goto bad;
    s_gm_nlev = n; s_gm_maxblob = maxblob;
    s_gm_blob = s_gm_block + n * FXG_GM_LEV;
    s_gm_state = 1;
    {   char b[128];
        snprintf(b, sizeof b, "[ground] grass_masks.pak: %u levels, read buffer %u KB (once)", (unsigned) n,
                 (unsigned) ((n * FXG_GM_LEV + maxblob + 1023u) >> 10));
        fxg_gm_log(b); }
    return;
bad:
    fxg_gm_log("[ground] grass_masks.pak is not a valid pack - masks off");
off:
    if (s_gm_fp) fclose(s_gm_fp);
    s_gm_fp = NULL;
    free(s_gm_block);
    s_gm_block = NULL;
}
/* The level's blob into the read buffer (a level load: cold). No blob for the level, or a bad read = no entries. */
static void fxg_gm_load(int level)
{
    uint32_t i;
    s_gm_level = level; s_gm_nent = 0;
    fxg_gm_open();
    if (s_gm_state != 1) { if (s_gm_state < 0) s_gm_level = -1; return; }   /* the cart id comes later: retry then */
    for (i = 0; i < s_gm_nlev; i++) {
        const uint8_t *t = s_gm_block + i * FXG_GM_LEV;
        const uint32_t off = fxg_rd32(t + 4), size = fxg_rd32(t + 8), cnt = fxg_rd32(t + 12);
        if ((int) fxg_rd32(t) != level) continue;
        if (size > s_gm_maxblob || cnt * FXG_GM_ENT > size || fseek(s_gm_fp, (long) off, SEEK_SET) != 0
            || fread(s_gm_blob, 1, size, s_gm_fp) != size || hd_crc32(s_gm_blob, size) != fxg_rd32(t + 16)) {
            fxg_gm_log("[ground] grass_masks.pak: a short or corrupt read - no masks in this level");
            return;
        }
        s_gm_nent = cnt;
        return;
    }
}
/* The entry of the instance whose shell mesh's world box starts at wmn, NULL without. */
static const uint8_t *fxg_gm_find(const float wmn[3])
{
    uint32_t i;
    for (i = 0; i < s_gm_nent; i++) {
        const uint8_t *e = s_gm_blob + i * FXG_GM_ENT;
        if (fabsf(fxg_rdf(e) - wmn[0]) <= FXG_GM_KEY_EPS && fabsf(fxg_rdf(e + 4) - wmn[1]) <= FXG_GM_KEY_EPS
            && fabsf(fxg_rdf(e + 8) - wmn[2]) <= FXG_GM_KEY_EPS) return e;
    }
    return NULL;
}
#if TUROK_DEV
/* The pack's per-instance census (developer builds, the [fxgrass] line): every instance built (a first sight) looks
 * its key up; how many hit an entry, got a mask, a visible water plane, or the texel-by-texel water. With debug on,
 * one [gm] line per instance (cold: a first sight) with its key and, on a miss, the nearest entry's key distance, so
 * a key that drifted (PC bake vs 3DS VFP) reads as a near miss, not as an all-grass instance. */
static unsigned s_gm_st_look, s_gm_st_hit, s_gm_st_mask, s_gm_st_plane, s_gm_st_noplane;
static void fxg_gm_note(const float wmn[3], const uint8_t *pe, int masked)
{
    extern int g_cfg_debug;
    const uint32_t fl = pe ? fxg_rd32(pe + 28) : 0u;
    s_gm_st_look++;
    s_gm_st_hit += pe != NULL;
    s_gm_st_mask += (unsigned) masked;
    s_gm_st_plane += (fl & 5u) == 1u;
    s_gm_st_noplane += (fl & 4u) != 0u;
    if (g_cfg_debug) {
        char b[200];
        float best = 1.0e9f;
        uint32_t i;
        if (!pe)
            for (i = 0; i < s_gm_nent; i++) {
                const uint8_t *e = s_gm_blob + i * FXG_GM_ENT;
                const float d = fmaxf(fabsf(fxg_rdf(e) - wmn[0]), fmaxf(fabsf(fxg_rdf(e + 4) - wmn[1]), fabsf(fxg_rdf(e + 8) - wmn[2])));
                if (TURFX_LT(d, best)) best = d;
            }
        /* thousandths as integers: no double on the 3DS (9c R4), even in a developer line */
        snprintf(b, sizeof b, "[gm] level=%d key_milli=%ld,%ld,%ld hit=%d flags=%u mask=%d nearest_milli=%ld entries=%u",
                 s_gm_level, (long) (wmn[0] * 1000.0f), (long) (wmn[1] * 1000.0f), (long) (wmn[2] * 1000.0f), pe != NULL,
                 (unsigned) fl, masked, pe ? 0L : (long) (fminf(best, 1.0e6f) * 1000.0f), (unsigned) s_gm_nent);
        fxg_gm_log(b);
    }
}
#endif
/* An entry's mask, decoded into a static buffer and made into the instance's texture (its first sight, or its first
 * sight after an idle release: cold). */
static void fxg_mask_attach(FxgInst *in, const uint8_t *e)
{
    static uint8_t rgba[FXG_MASK_MAX * FXG_MASK_MAX * 4];
    const uint32_t off = fxg_rd32(e + 32);
    const float x0 = fxg_rdf(e + 16), z0 = fxg_rdf(e + 20), size = fxg_rdf(e + 24), k = FXG_NOISE_TILE / size;
    const uint32_t w = (fxg_rd32(e + 28) & 8u) ? FXG_MASK_MAX : FXG_MASK_W, tw = w / 8u, ncode = tw * tw / 4u;
    const uint8_t *codes, *raw;
    uint32_t tile, used = 0;
    if (off + ncode > s_gm_maxblob || !(size > 1.0f)) return;
    codes = s_gm_blob + off;
    raw = codes + ncode;
    for (tile = 0; tile < tw * tw; tile++) {
        const uint32_t c = (codes[tile >> 2] >> ((tile & 3u) * 2u)) & 3u;
        const uint32_t tx = (tile % tw) * 8u, tz = (tile / tw) * 8u;
        uint32_t y, x;
        if (c == 2u && off + ncode + (used + 1u) * 64u > s_gm_maxblob) return;
        for (y = 0; y < 8u; y++) {
            uint8_t *row = &rgba[((tz + y) * w + tx) * 4u];
            for (x = 0; x < 8u; x++) {
                const uint8_t v = c == 2u ? raw[used * 64u + y * 8u + x] : (c == 1u ? 0 : 255);
                row[x * 4u] = row[x * 4u + 1] = row[x * 4u + 2] = row[x * 4u + 3] = v;
            }
        }
        used += c == 2u;
    }
    slot_tex_create(&in->mask, (int) w, (int) w, rgba, 0x67726d3200000000ULL ^ ((uint64_t) (uint32_t) s_gm_level << 24) ^ (uint64_t) off);
    in->gm_ent = (uint32_t) (e - s_gm_blob) + 1u;
    /* mask u = (world x - x0) / size = s * k + ((world x - x0 - s * TILE) / size), the integer tile the noise row
     * dropped put back: world x = (s + n) * TILE with n = the instance's ntile */
    in->mrow[0] = k;
    in->mrow[1] = (in->ntile[0] * FXG_NOISE_TILE - x0) / size;
    in->mrow[2] = (in->ntile[1] * FXG_NOISE_TILE - z0) / size;
    in->mrow[3] = 0.0f;
}

/* The level being loaded (turok_sunlight_level, CScene__LevelInfoReceived: cold). The instance cache is flushed (its
 * water and masks belong to the old level), and the level's mask blob is read while the ground detail is on (else at
 * its first staged frame). A respawn or a reload of the same level keeps everything. */
static int s_fxg_level = -1;
void turok_fx_grass_level(int level)
{
    int i;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    turok_grassbake_level(level);
#endif
    if (level == s_fxg_level) return;
    s_fxg_level = level;
    for (i = 0; i < FXG_INST_N; i++) {
        slot_tex_drop(&s_fxg_inst[i].mask);
        memset(&s_fxg_inst[i], 0, sizeof s_fxg_inst[i]);
    }
    s_gm_want = level;
    if (g_cfg_fx_grass) fxg_gm_load(level);
}

#if TUROK_DEV && !defined(PLATFORM_3DS)
/* The bake's tour (turok_grassbake_touring): every staged world draw, culled or not, goes to the bake with what the
 * grass collect makes of it; a grass identity's instance goes with its runtime key (fxg_world_box: the same function
 * fxg_instance keys the pack with) and the collision's water under it. No candidate list, no cap. */
static void fxg_bake_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2)
{
    const FxgMesh *e;
    float rows[12], wmn[3], wmx[3];
    int i, t, kind = 0, set = -1, bmp = -1;
    (void) mp; (void) cy2;
    if (!mat) return;
    for (i = 0; i < 3; i++) {
        rows[i * 4 + 0] = mv[0 * 4 + i]; rows[i * 4 + 1] = mv[1 * 4 + i];
        rows[i * 4 + 2] = mv[2 * 4 + i]; rows[i * 4 + 3] = mv[3 * 4 + i];
    }
    e = s_fxg_map ? fxg_slot(m, 0) : NULL;
    if (e && e->grass != TGFX_NULL && tgfx_mesh_hash(m) == e->ghash && tgfx_mesh_hash(e->grass) == e->grhash
        && mat->tex != TGFX_NULL && !(mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN | TGFX_MF_WATER))) {
        for (t = 0; t < s_fxg_ntex && s_fxg_tex[t] != mat->tex; t++) {}
        if (t < s_fxg_ntex && s_fxg_tex_id[t] == e->id) { kind = 1; bmp = s_fxg_tex_bmp[t]; }
        else if (turok_grassbake_texture_identity(mat->tex, &set, &bmp) && set == s_fxg_ids[e->id].set)
            kind = (bmp >= 0 && bmp < 8 && ((s_fxg_ids[e->id].bmask >> bmp) & 1u)) ? 3 : 2;   /* 3: grass, yet untagged */
        else
            kind = turok_grassbake_texture_identity(mat->tex, &set, &bmp) ? 2 : 3;
    }
    turok_grassbake_draw(m, mat, rows, kind);
    if (kind == 1 && fxg_world_box(e->grass, rows, wmn, wmx)) {
        if (s_fxg_nw < 0) fxg_water_update();
        turok_grassbake_instance(wmn, wmx, fxg_water_y(wmn, wmx), m, rows, s_fxg_ids[e->id].set, bmp);
    }
}
#endif

/* The largest stretch of an instance's 3x3 (its biggest row or column length: exact for a rotation times a scale, either
 * order), so a chunk's object radius times it bounds every vertex's world offset from the chunk centre (the drop rules
 * lean on it). */
static float fxg_stretch(const float *M)
{
    float s2 = 0.0f;
    int i;
    for (i = 0; i < 3; i++) {
        const float c2 = M[i] * M[i] + M[4 + i] * M[4 + i] + M[8 + i] * M[8 + i];
        const float r2 = M[i * 4] * M[i * 4] + M[i * 4 + 1] * M[i * 4 + 1] + M[i * 4 + 2] * M[i * 4 + 2];
        if (TURFX_LT(s2, c2)) s2 = c2;
        if (TURFX_LT(s2, r2)) s2 = r2;
    }
    return __builtin_sqrtf(s2);
}

static __attribute__((noinline)) const FxgInst *fxg_instance(const FxgCand *c)
{
    const uint32_t key = fxg_mv_key(c->mv);
    FxgInst *in = NULL;
    const float *M = c->mv;
    float wmn[3], wmx[3], inv[9], det, wy;
    int i, j, old = 0;
    uint8_t tk[12];
    uint8_t *at = &s_fxg_inst_at[(key ^ (uint32_t) c->e->grass) & 255u];
    fxg_tint_key(tk, c);
    i = *at;
    if (s_fxg_inst[i].grass != c->e->grass || s_fxg_inst[i].key != key) i = 0;
    for (; i < FXG_INST_N; i++) {
        if (s_fxg_inst[i].grass == c->e->grass && s_fxg_inst[i].key == key) {
            in = &s_fxg_inst[i];
            *at = (uint8_t) i;
            in->seen = s_fxg_frame;
            if (in->mask == TGFX_NULL && in->gm_ent && in->gm_ent - 1u + FXG_GM_ENT <= s_gm_nent * FXG_GM_ENT)
                fxg_mask_attach(in, s_gm_blob + in->gm_ent - 1u);   /* released while idle: made again (cold) */
            if (memcmp(in->tkey, tk, sizeof tk)) { memcpy(in->tkey, tk, sizeof tk); fxg_tint(in, c); }
            return in;
        }
        if (s_fxg_inst[i].seen < s_fxg_inst[old].seen) old = i;
    }
    in = &s_fxg_inst[old];
    slot_tex_drop(&in->mask);
    memset(in, 0, sizeof *in);        /* keyed only once complete: a failed build below leaves a free slot */
    in->seen = s_fxg_frame;
    /* the world box of the shell mesh (the mask pack's key), and the water under it */
    if (!fxg_world_box(c->e->grass, M, wmn, wmx)) return NULL;
    wy = fxg_water_y(wmn, wmx);
    /* world up and the sway direction in object space: the inverse of the instance's 3x3 (rows M) */
    inv[0] = M[5] * M[10] - M[6] * M[9];  inv[1] = M[2] * M[9] - M[1] * M[10]; inv[2] = M[1] * M[6] - M[2] * M[5];
    inv[3] = M[6] * M[8] - M[4] * M[10];  inv[4] = M[0] * M[10] - M[2] * M[8]; inv[5] = M[2] * M[4] - M[0] * M[6];
    inv[6] = M[4] * M[9] - M[5] * M[8];   inv[7] = M[1] * M[8] - M[0] * M[9];  inv[8] = M[0] * M[5] - M[1] * M[4];
    det = M[0] * inv[0] + M[1] * inv[3] + M[2] * inv[6];
    if (!TURFX_LT(1.0e-9f, fabsf(det))) return NULL;
    det = 1.0f / det;
    for (i = 0; i < 3; i++) {
        in->fx[0][i] = inv[i * 3 + 1] * det;                                    /* (0, 1, 0) */
        in->fx[1][i] = (inv[i * 3 + 0] * 0.8f + inv[i * 3 + 2] * 0.6f) * det;   /* the sway: world (0.8, 0, 0.6) */
    }

    /* noise s, t: world x, z per tile, the instance's offset reduced to one tile (cold, so floorf is fine) */
    for (j = 0; j < 4; j++) {
        in->fx[2][j] = M[0 * 4 + j] * (1.0f / FXG_NOISE_TILE);
        in->fx[3][j] = M[2 * 4 + j] * (1.0f / FXG_NOISE_TILE);
        in->fx[4][j] = M[1 * 4 + j];
    }
    in->ntile[0] = floorf(in->fx[2][3]);
    in->ntile[1] = floorf(in->fx[3][3]);
    in->fx[2][3] -= in->ntile[0];
    in->fx[3][3] -= in->ntile[1];
    {   /* the pack: the visible water instead of the collision's, and the mask */
        const uint8_t *pe = fxg_gm_find(wmn);
        if (pe && (fxg_rd32(pe + 28) & 1u)) wy = fxg_rdf(pe + 12);
        if (pe && (fxg_rd32(pe + 28) & 4u)) wy = -1.0e6f;   /* no plane: the mask carries the water texel by texel */
        if (pe && (fxg_rd32(pe + 28) & 2u)) fxg_mask_attach(in, pe);
#if TUROK_DEV
        fxg_gm_note(wmn, pe, in->mask != TGFX_NULL);
#endif
    }
    in->fx[4][3] -= wy;                                                         /* height above the water */
    in->wy = wy;
    memcpy(in->tkey, tk, sizeof tk);
    fxg_tint(in, c);
    in->grass = c->e->grass; in->key = key;
    return in;
}

/* ============================ stage: the records (after the environment) ============================ */
/* The squared distance from the eye to an object-space point of the candidate. */
static inline float fxg_eye_d2(const FxgCand *c, const float *q, const float *eye)
{
    float w[3];
    int j;
    for (j = 0; j < 3; j++)
        w[j] = c->mv[j * 4] * q[0] + c->mv[j * 4 + 1] * q[1] + c->mv[j * 4 + 2] * q[2] + c->mv[j * 4 + 3] - eye[j];
    return w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
}
typedef struct { TurokFxGrassDraw d; uint32_t idx1; } FxgDraw;
#if defined(PLATFORM_3DS)
#define FXG_DRAW_MAX 48
#else
#define FXG_DRAW_MAX FXG_CAND_MAX           /* the PC's range grows with the resolution (fxg_res_scale): every candidate */
#endif
#define FXG_CKPOOL   (FXG_DRAW_MAX * TURFX_GRASS_CK_MAX * 3)
static FxgDraw  s_fxg_draw[FXG_DRAW_MAX];
static int      s_fxg_ndraw, s_fxg_cursor;
static uint16_t s_fxg_ckpool[FXG_CKPOOL];
static int      s_fxg_nckpool;
static unsigned s_fxg_stat_draws, s_fxg_stat_shells, s_fxg_stat_chunks, s_fxg_stat_frames;
static unsigned s_fxg_stat_packets, s_fxg_stat_verts;

#define FXG_SWAY_HZ  0.23f
#define FXG_Q16_SWAY ((uint32_t) (FXG_SWAY_HZ * (65536.0f / 60.0f) + 0.5f))
/* -frac(speed * t) of the heat clock, as fxh_phase: Q16 fixed point on the integer fields (no float->int). */
static float fxg_phase(uint32_t speed_q16, float speed)
{
    const TurokFxFrame *f = &g_turok_fx;
    const uint32_t q = (f->heat_fields * speed_q16) & 0xFFFFu;
    return -((float) q * (1.0f / 65536.0f) + f->heat_sub * (speed * (1.0f / 60.0f)));
}

/* The distance bands scale with the render height: a blade's size on screen goes as height / distance, so a band
 * at H lines sits H / 240 times farther than the same band on the 3DS top screen and covers the same pixels (the
 * same mip levels of the noise, the same dissolve on screen). The 3DS keeps the values above (a constant 1: no work
 * per frame); the PC follows its target height, capped at FXG_RES_CAP (720 lines: farther costs fill for blades
 * too small to see through the fog). Every band, the range and the chunk LOD scale together, so the drop proof
 * (a chunk drops a shell only past its band) holds at every scale. */
#define FXG_RES_CAP 3.0f
static float fxg_res_scale(void)
{
#if defined(PLATFORM_3DS)
    return 1.0f;
#else
    int w = 0, h = 0;
    float k;
    tgfx_target_size(&w, &h);
    k = (float) h * (1.0f / 240.0f);
    return TURFX_LT(k, 1.0f) ? 1.0f : (TURFX_LT(FXG_RES_CAP, k) ? FXG_RES_CAP : k);
#endif
}

void turok_fx_stage_grass(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    TGfxDrawState st;
    float phase, rk, inv_range;
    int ci;
    if (!g_cfg_fx_grass) return;
    if (s_gm_want != s_gm_level && s_gm_want >= 0) fxg_gm_load(s_gm_want);   /* turned on mid-level (once) */
    if (!(s_fxg_frame & 31u) || s_fxg_nw < 0) fxg_water_update();
    if (!s_fxg_ncand) return;
    if (turok_fx_grass_noise_tex() == TGFX_NULL || turok_fx_grass_ramp_tex() == TGFX_NULL) return;
    rk = fxg_res_scale();
    inv_range = 1.0f / (s_fxg_look.range * rk);   /* once a frame (9c R7) */
    turok_fx_view_now();
    phase = fxg_phase(FXG_Q16_SWAY, FXG_SWAY_HZ);
    st = *tgfx_drawstate_get_frame();
    st.df = 0; st.cy2 = 0;
    st.dt = 1; st.du = 1; st.dc = 1; st.dsp = 0;
    st.zm = (uint8_t) TGFX_ZMODE_OPA;
    for (ci = 0; ci < s_fxg_ncand && s_fxg_ndraw < FXG_DRAW_MAX; ci++) {
        const FxgCand *c = &s_fxg_cand[ci];
        const FxgMesh *e = c->e;
        const FxgInst *in;
        FxgDraw *dr;
        TGfxMaterial m;
        uint32_t idx;
        int k, j, nsh = 0, nck = 0;
        const float scale = fxg_stretch(c->mv);
        if (s_fxg_nckpool + e->nck * 3 > FXG_CKPOOL) break;
        {   /* most ground in view is past the widest band (band[0]): one test instead of one per chunk, and before the
             * instance is made (its mask is a texture: a level's first frame made one for all the ground in sight) */
            const float b = s_fxg_look.band[0] * rk + e->all[3] * scale;
            if (!TURFX_LT(fxg_eye_d2(c, e->all, f->eye), b * b)) continue;
        }
        in = fxg_instance(c);
        if (!in) continue;
        /* the chunk LOD: shells per chunk from the distance of its sphere to the eye (float keys, integer compares);
         * the bands narrow with the shell, so the first one missed ends the count */
        for (k = 0; k < e->nck; k++) {
            const float *q = e->ckc[k];
            const float d2 = fxg_eye_d2(c, q, f->eye);
            int s = 0;
            for (j = 0; j < s_fxg_look.nshell; j++) {
                const float b = s_fxg_look.band[j] * rk + q[3] * scale;
                if (!TURFX_LT(d2, b * b)) break;
                s = j + 1;
            }
            if (!s) continue;
            s_fxg_ckpool[s_fxg_nckpool + nck * 3] = e->ck[k][0];
            s_fxg_ckpool[s_fxg_nckpool + nck * 3 + 1] = e->ck[k][1];
            s_fxg_ckpool[s_fxg_nckpool + nck * 3 + 2] = (uint16_t) s;
            if (s > nsh) nsh = s;
            nck++;
        }
        if (!nck) continue;
        /* the record: the shell mesh with the ground's matrix; the noise texture, tinted by the identity */
        m = c->mat;
        m.key.flags = (c->mat.key.flags & (TGFX_MF_FOG | TGFX_MF_CULL_BACK)) | TGFX_MF_GRASS
                      | (in->mask != TGFX_NULL ? TGFX_MF_GRASSMASK : 0u);
        m.tex = turok_fx_grass_noise_tex();
        m.tex1 = TGFX_NULL;
        m.prim[0] = in->tint[0]; m.prim[1] = in->tint[1]; m.prim[2] = in->tint[2];
        m.prim[3] = 255;
        m.env[0] = m.env[1] = m.env[2] = 128; m.env[3] = 255;   /* the noise colour's fade target (0.5, x2 = the tint) */
        m.tex_scale_s = m.tex_scale_t = 1.0f;
        m.tex_q_s = m.tex_q_t = 0.0f;
        idx = turok_fx_stage_mesh_mp(e->grass, &m, &st, c->mp);
        if (!idx) continue;
        dr = &s_fxg_draw[s_fxg_ndraw];
        memcpy(dr->d.fx, in->fx, sizeof in->fx);
        dr->d.fx[0][3] = in->shade ? 1.0f : 0.0f;          /* colour = vertex * w0 + w1 (the shade, or white) */
        dr->d.fx[1][3] = in->shade ? 0.0f : 1.0f;
        /* the eye in the instance's noise frame (s, t in noise tiles, height above its water): the vertex program's
         * distance is |(s, t, h) - this| with s, t scaled back to world units. Three multiply-adds per record. */
        dr->d.fx[5][0] = f->eye[0] * (1.0f / FXG_NOISE_TILE) - in->ntile[0];
        dr->d.fx[5][1] = f->eye[2] * (1.0f / FXG_NOISE_TILE) - in->ntile[1];
        dr->d.fx[5][2] = f->eye[1] - in->wy;
        dr->d.fx[5][3] = phase;
        memset(dr->d.fx[6], 0, sizeof dr->d.fx[6]);
        memcpy(dr->d.fx[7], in->mrow, sizeof dr->d.fx[7]);
        dr->d.fx[7][3] = inv_range;                         /* ramp t per world unit of eye distance */
        dr->d.mask = in->mask;
        for (k = 0; k < TURFX_GRASS_SHELLS_MAX; k++) {
            memcpy(dr->d.shell[k], s_fxg_look.shell[k], sizeof dr->d.shell[k]);
            dr->d.shell[k][1] -= 1.0f;                      /* the row carries shade - 1: the vertex program fades it */
            dr->d.shell[k][2] *= s_fxg_look.sway;
        }
        dr->d.nshell = nsh;
        dr->d.nck = nck;
        dr->d.ck = &s_fxg_ckpool[s_fxg_nckpool];
        dr->idx1 = idx;
        s_fxg_nckpool += nck * 3;
        s_fxg_ndraw++;
        s_fxg_stat_draws++;
        s_fxg_stat_shells += (unsigned) nsh;
        s_fxg_stat_chunks += (unsigned) nck;
#if TUROK_DEV
        {   /* the backends' packets: per shell, the runs of adjacent chunks near enough for it (the cost model) */
            extern int g_cfg_debug;
            const uint16_t *q = dr->d.ck;
            int kk, cc;
            if (g_cfg_debug)
                for (kk = 0; kk < nsh; kk++)
                    for (cc = 0; cc < nck; cc++) {
                        const int f0 = q[cc * 3];
                        int nn = 0;
                        while (cc < nck && q[cc * 3 + 2] > kk && q[cc * 3] == f0 + nn) { nn += q[cc * 3 + 1]; cc++; }
                        if (nn) { s_fxg_stat_packets++; s_fxg_stat_verts += (unsigned) nn * 3u; cc--; }
                    }
        }
#endif
    }
}

/* Replay side: the side-table entry of grass record `idx1` (records and entries are both in index order). */
static __attribute__((noinline)) void turok_fx_grass_replay(uint32_t idx1)
{
    while (s_fxg_cursor < s_fxg_ndraw && s_fxg_draw[s_fxg_cursor].idx1 < idx1) s_fxg_cursor++;
    g_turok_fx_grass_cur = (s_fxg_cursor < s_fxg_ndraw && s_fxg_draw[s_fxg_cursor].idx1 == idx1)
                           ? &s_fxg_draw[s_fxg_cursor].d : NULL;
}

static void turok_fx_grass_end_frame(void)
{
    if (!(g_cfg_fx_grass | s_fxg_ncand | s_fxg_ndraw)) return;   /* off and nothing left over: no work */
#if TUROK_DEV
    { extern int g_cfg_debug;
      if (g_cfg_debug && g_cfg_fx_grass && ++s_fxg_stat_frames >= 120) {
          char b[384];
          snprintf(b, sizeof b, "[fxgrass] frames=%u draws=%u shells=%u chunks=%u packets=%u verts=%u dropped=%u "
                   "(meshes built=%u tris=%u refused=%u water regions=%d) pack: level=%d entries=%u instances=%u hit=%u "
                   "mask=%u plane=%u texelwater=%u eye=%ld,%ld,%ld", s_fxg_stat_frames, s_fxg_stat_draws,
                   s_fxg_stat_shells, s_fxg_stat_chunks, s_fxg_stat_packets, s_fxg_stat_verts, s_fxg_cand_drop,
                   s_fxg_built, s_fxg_tris, s_fxg_refused, s_fxg_nw, s_gm_level, (unsigned) s_gm_nent, s_gm_st_look,
                   s_gm_st_hit, s_gm_st_mask, s_gm_st_plane, s_gm_st_noplane,
                   (long) g_turok_fx.eye[0], (long) g_turok_fx.eye[1], (long) g_turok_fx.eye[2]);
#if defined(PLATFORM_3DS)
          { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
          fprintf(stderr, "%s\n", b);
#endif
          s_fxg_stat_frames = s_fxg_stat_draws = s_fxg_stat_shells = s_fxg_stat_chunks = s_fxg_cand_drop = 0;
          s_fxg_stat_packets = s_fxg_stat_verts = 0;
      } }
#endif
    {   /* one instance a frame: a mask unseen for FXG_MASK_IDLE frames is released (its entry remakes it at its next
         * sight), so the mask textures alive are those of the ground recently in view */
        static unsigned sweep;
        FxgInst *in = &s_fxg_inst[sweep++ & (FXG_INST_N - 1)];
        if (in->mask != TGFX_NULL && s_fxg_frame - in->seen > FXG_MASK_IDLE) slot_tex_drop(&in->mask);
    }
    g_turok_fx_grass_cur = NULL;
    s_fxg_ncand = 0;
    s_fxg_ndraw = 0;
    s_fxg_cursor = 0;
    s_fxg_nckpool = 0;
    s_fxg_frame++;
}
