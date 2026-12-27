/* fx_util.h -- small helpers of the effects. */
#ifndef FX_UTIL_H
#define FX_UTIL_H
#include "turok_fx.h"
#include <math.h>
#include <string.h>

static inline float   fx_clamp01(float v) { return TURFX_LT(v, 0.0f) ? 0.0f : (TURFX_LT(1.0f, v) ? 1.0f : v); }
static inline int     fx_luminance(const uint8_t *rgb) { return (rgb[0] * 77 + rgb[1] * 150 + rgb[2] * 28) >> 8; }

/* ---- for tables and meshes made once (they convert with casts: not for per-frame code) ---- */
static inline int16_t fx_s16(float v) { return (int16_t) (v < -32767.0f ? -32767 : (v > 32767.0f ? 32767 : (int) (v < 0.0f ? v - 0.5f : v + 0.5f))); }
static inline uint8_t fx_u8(float v) { return (uint8_t) (v <= 0.0f ? 0 : (v >= 255.0f ? 255 : (int) (v + 0.5f))); }
static inline uint32_t fx_hash(uint32_t x, uint32_t y) { uint32_t h = x * 374761393u + y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
/* tileable value noise, `period` cells over 64 texels, 0..1 */
static inline float fx_noise(int x, int y, int period, uint32_t seed)
{
    const int cell = 64 / period, gx = x / cell, gy = y / cell;
    const float fx = (float) (x % cell) / (float) cell, fy = (float) (y % cell) / (float) cell;
    const float sx = fx * fx * (3.0f - 2.0f * fx), sy = fy * fy * (3.0f - 2.0f * fy);
    const float a = (float) (fx_hash((uint32_t) (gx % period), (uint32_t) (gy % period) + seed) & 255u) * (1.0f / 255.0f);
    const float b = (float) (fx_hash((uint32_t) ((gx + 1) % period), (uint32_t) (gy % period) + seed) & 255u) * (1.0f / 255.0f);
    const float c = (float) (fx_hash((uint32_t) (gx % period), (uint32_t) ((gy + 1) % period) + seed) & 255u) * (1.0f / 255.0f);
    const float d = (float) (fx_hash((uint32_t) ((gx + 1) % period), (uint32_t) ((gy + 1) % period) + seed) & 255u) * (1.0f / 255.0f);
    const float ab = a + (b - a) * sx, cd = c + (d - c) * sx;
    return ab + (cd - ab) * sy;
}
/* the packs' little-endian words */
static inline uint32_t fx_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static inline float    fx_rdf(const uint8_t *p) { union { uint32_t u; float f; } c; c.u = fx_rd32(p); return c.f; }

/* -frac(speed * t), t = the heat clock (60 Hz fields of game time and the render part of the step): the fields go through a Q16
 * product (no float -> int, no floorf), the render part is under one period. Result in (-1.1, 0]: a triangle wave takes any phase. */
#define FX_Q16(speed) ((uint32_t) ((speed) * (65536.0f / 60.0f) + 0.5f))
static inline float fx_phase(uint32_t speed_q16, float speed)
{
    const uint32_t q = (g_turok_fx.heat_fields * speed_q16) & 0xFFFFu;
    return -((float) q * (1.0f / 65536.0f) + g_turok_fx.heat_sub * (speed * (1.0f / 60.0f)));
}

/* A mesh's box in the world, as centre and half extents; mv: object -> world, the columns first. 0 = the mesh has none. */
static inline int fx_world_box(TGfxMesh m, const float *mv, float ctr[3], float ext[3])
{
    const float *mn, *mx;
    int i, k;
    if (tgfx_mesh_bounds(m, &mn, &mx) <= 0) return 0;
    for (i = 0; i < 3; i++) {
        ctr[i] = mv[12 + i]; ext[i] = 0.0f;
        for (k = 0; k < 3; k++) {
            ctr[i] += 0.5f * (mn[k] + mx[k]) * mv[4 * k + i];
            ext[i] += 0.5f * (mx[k] - mn[k]) * __builtin_fabsf(mv[4 * k + i]);
        }
    }
    return 1;
}
/* The squared distance of a point to such a box, 0 inside. */
static inline float fx_box_dist2(const float ctr[3], const float ext[3], const float p[3])
{
    float d2 = 0.0f;
    int i;
    for (i = 0; i < 3; i++) {
        const float o = __builtin_fabsf(p[i] - ctr[i]) - ext[i];
        if (TURFX_LT(0.0f, o)) d2 += o * o;
    }
    return d2;
}

/* What the overlay draws have in common: white constants, texcoords as they are, no fog, a depth test and no depth write. */
static inline void fx_overlay(TGfxMaterial *m, TGfxDrawState *st, int combine, int render, uint32_t flags, int zmode)
{
    memset(m, 0, sizeof *m);
    m->key.combine = (uint16_t) combine;
    m->key.render  = (uint16_t) render;
    m->key.flags   = flags;
    m->prim[0] = m->prim[1] = m->prim[2] = m->prim[3] = 255;
    m->env[0] = m->env[1] = m->env[2] = m->env[3] = 255;
    m->tex_scale_s = m->tex_scale_t = 1.0f;
    *st = *tgfx_drawstate_get_frame();
    st->gf = 0; st->df = 0; st->cy2 = 0;
    st->dt = 1; st->du = 0; st->dc = 1; st->dsp = 0;
    st->zm = (uint8_t) zmode;
}
#endif /* FX_UTIL_H */
