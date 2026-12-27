/* === grass_masks.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The baked masks of the ground detail (grass_masks.pak): where no blade stands.
 * Not a header; the include order in the host file is load-bearing. */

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
 *   header (32)  "TUROKGM2", u32 version (2), u32 cart id (CRC-32 of the cart's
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
static uint32_t fxg_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static float fxg_rdf(const uint8_t *p) { const uint32_t u = fxg_rd32(p); float f; memcpy(&f, &u, 4); return f; }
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
        || fxg_rd32(h + 8) != 2u) goto bad;
    if (fxg_rd32(h + 12) != cart) { turokLog("[ground] grass_masks.pak was baked from another cart - masks off"); goto off; }
    n = fxg_rd32(h + 16); maxblob = fxg_rd32(h + 20);
    if (n == 0 || n > 256 || maxblob == 0 || maxblob > (4u << 20)) goto bad;
    if (fseek(s_gm_fp, 0, SEEK_END) != 0 || (end = ftell(s_gm_fp)) < 0 || (uint32_t) end != fxg_rd32(h + 28)) goto bad;
    s_gm_block = (uint8_t *) malloc(n * FXG_GM_LEV + maxblob);
    if (!s_gm_block || fseek(s_gm_fp, (long) FXG_GM_HDR, SEEK_SET) != 0
        || fread(s_gm_block, 1, n * FXG_GM_LEV, s_gm_fp) != n * FXG_GM_LEV
        || turokCrc32(s_gm_block, n * FXG_GM_LEV) != fxg_rd32(h + 24)) goto bad;
    s_gm_nlev = n; s_gm_maxblob = maxblob;
    s_gm_blob = s_gm_block + n * FXG_GM_LEV;
    s_gm_state = 1;
    turokLog("[ground] grass_masks.pak: %u levels, read buffer %u KB (once)", (unsigned) n,
             (unsigned) ((n * FXG_GM_LEV + maxblob + 1023u) >> 10));
    return;
bad:
    turokLog("[ground] grass_masks.pak is not a valid pack - masks off");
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
            || fread(s_gm_blob, 1, size, s_gm_fp) != size || turokCrc32(s_gm_blob, size) != fxg_rd32(t + 16)) {
            turokLog("[ground] grass_masks.pak: a short or corrupt read - no masks in this level");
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
