/*
 * tgfx_pica_tile.h — the PICA200 TILE LAYOUT of textures and render targets, in one place.
 *
 * Kept as a standalone header (plain C99, compilable off-device). The retired Phase 5b offline
 * bake once shared it with a Python writer; the texture upload (port/src/tgfx_c3d.c) and the sun
 * probe's read-back (port/fast3d/gfx_citro3d.cpp) use it now, and tools/test_sun_probe.py compiles it.
 *
 * The properties below were each measured elsewhere in this project before being written here:
 *
 *  ★ PICA stores textures TILED: 8x8 texel tiles walked row-major over (pw/8, ph/8), and inside a
 *    tile the 64 texels sit in MORTON order (the 16 4x4 sub-blocks in a 2x2 arrangement, each 2x2
 *    within). The sampler does not rearrange; the uploader must. The order is identical for every
 *    format, which is what makes the 16-bit tier a pure per-texel repack with no re-swizzle
 *    (CLAUDE.md §"CIA MEMORY MODE").
 *  ★ A GPU_RGBA8 texel is ABGR IN MEMORY, not RGBA. The source contract (textload.c) is R,G,B,A,
 *    so every texel is reordered on the way in.
 *  ★ C3D_TexInit needs POWER-OF-TWO dimensions, not merely multiples of 8 (PICA's size register is
 *    log2). Turok's world textures are POT; the HUD/2D set is not, so a size rounds UP with the
 *    edge row/column REPLICATED, not zero-filled, so a bilinear tap that reaches a pad texel filters
 *    the edge instead of bleeding to black. The excess is absorbed by a uv scale, never by
 *    resampling.
 */
#ifndef TGFX_PICA_TILE_H
#define TGFX_PICA_TILE_H

#include <stdint.h>

/* PICA's texture size register is log2, so powers of two only; floor of 8 (the smallest tile). */
static inline uint32_t c3d_next_pot(uint32_t v)
{
    if (v < 8) return 8;
    if (!(v & (v - 1))) return v;
    return 1u << (32 - __builtin_clz(v - 1));
}

/* The 4x4 sub-block permutation inside an 8x8 Morton tile. */
static const int c3d_tile_order[16] = { 0,1,4,5, 2,3,6,7, 8,9,12,13, 10,11,14,15 };

/* RGBA (R low byte) -> ABGR (A low byte), the byte order a GPU_RGBA8 texel has in memory.
 * Its own inverse, which is why the texel probe can use it to read back. */
static inline uint32_t c3d_rgba_to_abgr(uint32_t c) {
    return ((c & 0xFFu) << 24) | (((c >> 8) & 0xFFu) << 16) |
           (((c >> 16) & 0xFFu) << 8) | (c >> 24);
}

/* Linear RGBA8 (one u32 per texel, R in the low byte) -> PICA-tiled ABGR8 of size pw x ph.
 * Source reads are CLAMPED to [0,w) x [0,h), which IS the padding: the pad band repeats the last
 * real row/column, and no scratch buffer is needed (the destination is the GPU allocation itself). */
static inline void c3d_tile_rgba8(const uint32_t *src, uint32_t *dst,
                                  uint32_t w, uint32_t h, uint32_t pw, uint32_t ph)
{
    uint32_t offs = 0, x, y;
    for (y = 0; y < ph; y += 8)
        for (x = 0; x < pw; x += 8) {
            int i;
            for (i = 0; i < 64; i++) {
                int x2 = i & 7, y2 = i >> 3;
                uint32_t sx = x + (uint32_t) x2, sy = y + (uint32_t) y2;
                int pos = c3d_tile_order[(x2 & 3) + ((y2 & 3) << 2)]
                        + ((x2 >> 2) << 4) + ((y2 >> 2) << 5);
                if (sx >= w) sx = w - 1;
                if (sy >= h) sy = h - 1;
                dst[offs + pos] = c3d_rgba_to_abgr(src[sy * w + sx]);
            }
            offs += 64;
        }
}

/* The inverse, used by the backend's self-tests and the texel probe. A tile order
 * that cannot be undone is unverifiable, and a permutation that is not a bijection silently
 * drops/repeats texels (a checkerboard tint that reads as "the art is wrong", days later). */
static inline void c3d_untile_rgba8(const uint32_t *src, uint32_t *dst,
                                    uint32_t pw, uint32_t ph)
{
    uint32_t offs = 0, x, y;
    for (y = 0; y < ph; y += 8)
        for (x = 0; x < pw; x += 8) {
            int i;
            for (i = 0; i < 64; i++) {
                int x2 = i & 7, y2 = i >> 3;
                int pos = c3d_tile_order[(x2 & 3) + ((y2 & 3) << 2)]
                        + ((x2 >> 2) << 4) + ((y2 >> 2) << 5);
                dst[(y + (uint32_t) y2) * pw + x + (uint32_t) x2] = src[offs + pos];
            }
            offs += 64;
        }
}

/* The word index of top-screen pixel (sx, sy) -- (0,0) = top-left of the 400x240 panel as the player
 * sees it -- inside a top render target, colour or depth alike (32 bits per pixel). The target is
 * 240x400 because the panel is rotated: screen x walks memory rows, screen y walks memory columns from
 * the far end, and the rows are tiled 8x8 in the same Morton order as a texture. Used to read the sun
 * probe's stencil marks; tools/test_sun_probe.py checks it against an independent model of the layout. */
static inline uint32_t c3d_top_fb_word(uint32_t sx, uint32_t sy)
{
    uint32_t x = 239u - sy, y = sx;
    return (y & ~7u) * 240u + (x & ~7u) * 8u
         + (uint32_t) c3d_tile_order[(x & 3u) + ((y & 3u) << 2)] + (((x >> 2) & 1u) << 4) + (((y >> 2) & 1u) << 5);
}

/* The top-screen pixel holding device-NDC point (nx, ny) (x right, y up, the space 2-D quads are drawn
 * in), clamped onto the 400x240 panel. */
static inline void c3d_top_ndc_pixel(float nx, float ny, uint32_t *sx, uint32_t *sy)
{
    const float fx = (nx + 1.0f) * 200.0f, fy = (1.0f - ny) * 120.0f;
    *sx = (fx > 0.0f) ? ((fx < 399.0f) ? (uint32_t) fx : 399u) : 0u;
    *sy = (fy > 0.0f) ? ((fy < 239.0f) ? (uint32_t) fy : 239u) : 0u;
}

#endif /* TGFX_PICA_TILE_H */
