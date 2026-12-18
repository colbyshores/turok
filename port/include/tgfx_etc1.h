/*
 * tgfx_etc1.h — decode one PICA200 ETC1 / ETC1A4 mip level to linear RGBA8 (R in the low byte).
 *
 * Plain C99, no platform dependency: the GL backend uses it to upload the HD pack (hd_textures.pak,
 * tools/hd/build_hd_pack.py) from the same bytes the 3DS hands the GPU, and tools/hd/test_hd_pack.py
 * compiles it against tex3ds's own preview decode. Layout (same as tools/hd/pica_etc1.py):
 *  - 8x8 tiles in raster order, each tile 2x2 4x4-blocks in raster order;
 *  - ETC1A4: per block 8 alpha bytes (4 bits per texel, column-major, low nibble first), then the block;
 *  - a block is the Khronos ETC1 block stored as a little-endian u64.
 * Output row 0 is memory row 0, the texture's t=0 edge (the N64 image's top row in this port).
 */
#ifndef TGFX_ETC1_H
#define TGFX_ETC1_H
#include <stdint.h>

static inline uint8_t tgfx_etc1_clamp(int v) { return (uint8_t) (v < 0 ? 0 : v > 255 ? 255 : v); }

/* One block (8 stored bytes) into the 4x4 RGB of `dst` (stride in texels); alpha is written by the caller. */
static inline void tgfx_etc1_block(const uint8_t *s, uint32_t *dst, uint32_t stride, const uint8_t *alpha)
{
    static const int mod[8][2] = { {2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183} };
    uint8_t b[8];
    int c0[3], c1[3], i, x, y, flip, t0, t1;
    unsigned msb, lsb;
    for (i = 0; i < 8; i++) b[i] = s[7 - i];
    flip = b[3] & 1;
    t0 = (b[3] >> 5) & 7;
    t1 = (b[3] >> 2) & 7;
    for (i = 0; i < 3; i++) {
        if (b[3] & 2) {                                  /* differential mode */
            int base = b[i] >> 3, d = b[i] & 7;
            int sec = base + (d > 3 ? d - 8 : d);
            if (sec < 0) sec = 0; else if (sec > 31) sec = 31;
            c0[i] = (base << 3) | (base >> 2);
            c1[i] = (sec << 3) | (sec >> 2);
        } else {                                         /* individual mode */
            c0[i] = ((b[i] >> 4) & 15) * 17;
            c1[i] = (b[i] & 15) * 17;
        }
    }
    msb = ((unsigned) b[4] << 8) | b[5];
    lsb = ((unsigned) b[6] << 8) | b[7];
    for (x = 0; x < 4; x++)
        for (y = 0; y < 4; y++) {
            int n = x * 4 + y;                            /* index bits and alpha are column-major */
            int idx = (int) ((((msb >> n) & 1) << 1) | ((lsb >> n) & 1));
            int second = flip ? (y >= 2) : (x >= 2);
            const int *m = mod[second ? t1 : t0];
            int mv = (idx == 0) ? m[0] : (idx == 1) ? m[1] : (idx == 2) ? -m[0] : -m[1];
            const int *c = second ? c1 : c0;
            uint32_t a = 255;
            if (alpha) {
                uint8_t ab = alpha[n >> 1];
                a = (uint32_t) ((n & 1) ? (ab >> 4) : (ab & 15)) * 17u;
            }
            dst[(uint32_t) y * stride + (uint32_t) x] = (uint32_t) tgfx_etc1_clamp(c[0] + mv)
                | ((uint32_t) tgfx_etc1_clamp(c[1] + mv) << 8)
                | ((uint32_t) tgfx_etc1_clamp(c[2] + mv) << 16) | (a << 24);
        }
}

/* Bytes of one level: ETC1 4 bpp, ETC1A4 8 bpp. */
static inline uint32_t tgfx_etc1_level_bytes(uint32_t w, uint32_t h, int has_alpha)
{
    return has_alpha ? w * h : w * h / 2;
}

/* w, h: powers of two >= 8. dst: w*h texels. */
static inline void tgfx_etc1_decode(const uint8_t *src, uint32_t *dst, uint32_t w, uint32_t h, int has_alpha)
{
    const uint32_t unit = has_alpha ? 16u : 8u;
    uint32_t bx, by;
    for (by = 0; by < h / 4; by++)
        for (bx = 0; bx < w / 4; bx++) {
            uint32_t tile = (by / 2) * (w / 8) + bx / 2;
            const uint8_t *blk = src + (tile * 4u + (by & 1u) * 2u + (bx & 1u)) * unit;
            tgfx_etc1_block(has_alpha ? blk + 8 : blk, dst + by * 4u * w + bx * 4u, w, has_alpha ? blk : 0);
        }
}
#endif
