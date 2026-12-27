/* === grass_mesh.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The ground detail's floor meshes: which texture sets are grass, a copy of the floor of every section that uses one, made
 * when the cart unpacks it, and the noise and ramp textures the copies are drawn with.
 * Not a header; the include order in the host file is load-bearing. */

#include "turok_fx.h"
#include "turok_crc32.h"
#if defined(PLATFORM_3DS)
#include "tgfx_pica_tile.h"
#endif

#if TUROK_DEV && !defined(PLATFORM_3DS)
#include "turok_grassbake.h"   /* the mask bake (host developer builds): port/host/grass_bake.c */
#endif
#include "grass.h"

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
        s_fxg_noise = pinned_tex_create_hd(&im, 0x66785f6772617333ULL);
    }
    free(blk);
    return s_fxg_noise;
}
TGfxTex turok_fx_grass_ramp_tex(void)
{
    static uint8_t t[64 * 64 * 4];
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
    s_fxg_ramp = pinned_tex_create(64, 64, t, 0x66785f6772617332ULL);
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
