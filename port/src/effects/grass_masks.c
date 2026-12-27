/* grass_masks.c -- The baked masks of the ground detail (grass_masks.pak): where no blade stands. */
#include "grass.h"
#include "turok_crc32.h"
#include "turok_hdtex.h"

/* ============================ the pack ============================
 * One entry per grass instance whose mask is not all grass, and per instance with water in sight, keyed by the cart level and the
 * corner of the instance's world box. Built from the player's own ROM by tools/ground/make_ground_pack.sh (a tour of every level
 * with the host build, port/host/grass_bake.c); never committed.
 *   - a 64 x 64 or 128 x 128 density mask over its world xz square: 0 where something solid or other ground lies on the grass,
 *     feathered toward ground that is not grass, else 255;
 *   - the height of the water surface that is drawn over it (not the collision's region value).
 * Format, little endian:
 *   header (32)  "TUROKGM2", u32 version (2), u32 cart id (turokHdCartId), u32 levels, u32 largest level blob, u32 CRC-32 of the
 *                level table, u32 file size
 *   table        levels x { u32 level, offset, size, entries, CRC-32 of the blob }, ascending level
 *   level blob   entries x { f32 min x, y, z, water y, x0, z0, size; u32 flags (1 water y valid, 2 mask, 4 no water plane: the
 *                water is in the mask texel by texel, 8 the mask is 128 x 128), u32 mask offset in the blob }, then the masks:
 *                (W / 8)^2 2-bit tile codes (tiles of 8 x 8 texels, row-major, low bits first: 0 all 255, 1 all 0, 2 stored),
 *                then 64 bytes per stored tile in code order
 * At run time the level table and one read buffer (the largest blob) are one allocation. A level's blob is read when the level
 * loads and checked by its CRC; a bad read means no masks in that level. A mask becomes a texture at its instance's first sight and
 * goes when the instance has not been drawn for FXG_MASK_IDLE frames. A pack built from another cart is refused. */
#define FXG_MASK_W     64
#define FXG_MASK_MAX   128
#define FXG_GM_HDR     32u
#define FXG_GM_LEV     20u
#define FXG_GM_ENT     36u
#define FXG_GM_KEY_EPS 0.25f              /* the key's tolerance: the PC bake (x87) and the 3DS (VFP) round differently */
static struct {
    int      state;                /* -1 not opened yet, 0 off, 1 open */
    FILE    *fp;
    uint8_t *block;                /* the level table, then the read buffer `blob` */
    uint8_t *blob;
    uint32_t nlevel, maxblob;
    int      level, want;          /* the level whose blob is in the buffer; the level loaded */
    uint32_t nentry;               /* its entries */
} s_masks = { .state = -1, .level = -1, .want = -1 };
static void fxg_gm_open(void)
{
    char path[512];
    uint8_t h[FXG_GM_HDR];
    const uint32_t cart = turokHdCartId();
    long end;
    uint32_t n, maxblob;
    if (s_masks.state >= 0 || !cart) return;            /* opened, refused, or the cart's id is not known yet */
    s_masks.state = 0;
    if (!turokFindDataFile("grass_masks.pak", path, sizeof path)) return;
    s_masks.fp = fopen(path, "rb");
    if (!s_masks.fp) return;
    if (fread(h, 1, sizeof h, s_masks.fp) != sizeof h || memcmp(h, "TUROKGM2", 8) != 0
        || fx_rd32(h + 8) != 2u) goto bad;
    if (fx_rd32(h + 12) != cart) { turokLog("[ground] grass_masks.pak was baked from another cart - masks off"); goto off; }
    n = fx_rd32(h + 16); maxblob = fx_rd32(h + 20);
    if (n == 0 || n > 256 || maxblob == 0 || maxblob > (4u << 20)) goto bad;
    if (fseek(s_masks.fp, 0, SEEK_END) != 0 || (end = ftell(s_masks.fp)) < 0 || (uint32_t) end != fx_rd32(h + 28)) goto bad;
    s_masks.block = (uint8_t *) malloc(n * FXG_GM_LEV + maxblob);
    if (!s_masks.block || fseek(s_masks.fp, (long) FXG_GM_HDR, SEEK_SET) != 0
        || fread(s_masks.block, 1, n * FXG_GM_LEV, s_masks.fp) != n * FXG_GM_LEV
        || turokCrc32(s_masks.block, n * FXG_GM_LEV) != fx_rd32(h + 24)) goto bad;
    s_masks.nlevel = n; s_masks.maxblob = maxblob;
    s_masks.blob = s_masks.block + n * FXG_GM_LEV;
    s_masks.state = 1;
    turokLog("[ground] grass_masks.pak: %u levels, read buffer %u KB (once)", (unsigned) n,
             (unsigned) ((n * FXG_GM_LEV + maxblob + 1023u) >> 10));
    return;
bad:
    turokLog("[ground] grass_masks.pak is not a valid pack - masks off");
off:
    if (s_masks.fp) fclose(s_masks.fp);
    s_masks.fp = NULL;
    free(s_masks.block);
    s_masks.block = NULL;
}
/* The level's blob into the read buffer (a level load: cold). No blob for the level, or a bad read = no entries. */
static void fxg_gm_load(int level)
{
    uint32_t i;
    s_masks.level = level; s_masks.nentry = 0;
    fxg_gm_open();
    if (s_masks.state != 1) { if (s_masks.state < 0) s_masks.level = -1; return; }   /* the cart id comes later: retry then */
    for (i = 0; i < s_masks.nlevel; i++) {
        const uint8_t *t = s_masks.block + i * FXG_GM_LEV;
        const uint32_t off = fx_rd32(t + 4), size = fx_rd32(t + 8), cnt = fx_rd32(t + 12);
        if ((int) fx_rd32(t) != level) continue;
        if (size > s_masks.maxblob || cnt * FXG_GM_ENT > size || fseek(s_masks.fp, (long) off, SEEK_SET) != 0
            || fread(s_masks.blob, 1, size, s_masks.fp) != size || turokCrc32(s_masks.blob, size) != fx_rd32(t + 16)) {
            turokLog("[ground] grass_masks.pak: a short or corrupt read - no masks in this level");
            return;
        }
        s_masks.nentry = cnt;
        return;
    }
}
/* The entry of the instance whose shell mesh's world box starts at wmn, NULL without. */
static const uint8_t *fxg_gm_find(const float wmn[3])
{
    uint32_t i;
    for (i = 0; i < s_masks.nentry; i++) {
        const uint8_t *e = s_masks.blob + i * FXG_GM_ENT;
        if (fabsf(fx_rdf(e) - wmn[0]) <= FXG_GM_KEY_EPS && fabsf(fx_rdf(e + 4) - wmn[1]) <= FXG_GM_KEY_EPS
            && fabsf(fx_rdf(e + 8) - wmn[2]) <= FXG_GM_KEY_EPS) return e;
    }
    return NULL;
}
/* An entry's mask, decoded into a static buffer and made into the instance's texture (its first sight, or its first
 * sight after an idle release: cold). */
static void fxg_mask_attach(FxgInst *in, const uint8_t *e)
{
    static uint8_t rgba[FXG_MASK_MAX * FXG_MASK_MAX * 4];
    const uint32_t off = fx_rd32(e + 32);
    const float x0 = fx_rdf(e + 16), z0 = fx_rdf(e + 20), size = fx_rdf(e + 24), k = FXG_NOISE_TILE / size;
    const uint32_t w = (fx_rd32(e + 28) & 8u) ? FXG_MASK_MAX : FXG_MASK_W, tw = w / 8u, ncode = tw * tw / 4u;
    const uint8_t *codes, *raw;
    uint32_t tile, used = 0;
    if (off + ncode > s_masks.maxblob || !(size > 1.0f)) return;
    codes = s_masks.blob + off;
    raw = codes + ncode;
    for (tile = 0; tile < tw * tw; tile++) {
        const uint32_t c = (codes[tile >> 2] >> ((tile & 3u) * 2u)) & 3u;
        const uint32_t tx = (tile % tw) * 8u, tz = (tile / tw) * 8u;
        uint32_t y, x;
        if (c == 2u && off + ncode + (used + 1u) * 64u > s_masks.maxblob) return;
        for (y = 0; y < 8u; y++) {
            uint8_t *row = &rgba[((tz + y) * w + tx) * 4u];
            for (x = 0; x < 8u; x++) {
                const uint8_t v = c == 2u ? raw[used * 64u + y * 8u + x] : (c == 1u ? 0 : 255);
                row[x * 4u] = row[x * 4u + 1] = row[x * 4u + 2] = row[x * 4u + 3] = v;
            }
        }
        used += c == 2u;
    }
    slot_tex_create(&in->mask, (int) w, (int) w, rgba, 0x67726d3200000000ULL ^ ((uint64_t) (uint32_t) s_masks.level << 24) ^ (uint64_t) off);
    in->gm_ent = (uint32_t) (e - s_masks.blob) + 1u;
    /* mask u = (world x - x0) / size = s * k + ((world x - x0 - s * TILE) / size), the integer tile the noise row
     * dropped put back: world x = (s + n) * TILE with n = the instance's ntile */
    in->mrow[0] = k;
    in->mrow[1] = (in->ntile[0] * FXG_NOISE_TILE - x0) / size;
    in->mrow[2] = (in->ntile[1] * FXG_NOISE_TILE - z0) / size;
    in->mrow[3] = 0.0f;
}

/* ============================ what the draws ask (grass.h) ============================ */
void fxg_masks_level(int level)
{
    s_masks.want = level;
    if (g_cfg_fx_grass) fxg_gm_load(level);
}
void fxg_masks_late(void) { if (s_masks.want != s_masks.level && s_masks.want >= 0) fxg_gm_load(s_masks.want); }
void fxg_masks_attach(FxgInst *in, const float wmn[3], float *water_y)
{
    const uint8_t *e = fxg_gm_find(wmn);
    if (!e) return;
    if (fx_rd32(e + 28) & 1u) *water_y = fx_rdf(e + 12);     /* the visible water instead of the collision's */
    if (fx_rd32(e + 28) & 4u) *water_y = -1.0e6f;            /* no plane: the mask carries the water texel by texel */
    if (fx_rd32(e + 28) & 2u) fxg_mask_attach(in, e);
}
void fxg_masks_again(FxgInst *in)
{
    if (in->mask == TGFX_NULL && in->gm_ent && in->gm_ent - 1u + FXG_GM_ENT <= s_masks.nentry * FXG_GM_ENT)
        fxg_mask_attach(in, s_masks.blob + in->gm_ent - 1u);
}
