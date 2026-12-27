/* === fx_heat.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_heat: hot air bends the picture. Its sources (torches, fires, lava, shots), the patches over them, and the draws:
 * each samples the frame's scene copy at its own place moved by two waves per vertex.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxHeatDraw *g_turok_fx_heat_cur;

/* ============================ the source table ============================
 * From the particle census of every warp and the cart's effect table (run-data/heat_torch_laser_2026-12-19/
 * census): the lava flames by their effect (flags + texture set, as first shipped); torches, fires and energy
 * shots by their particle TYPE (the game's PARTICLE_TYPE_*; the shot names are checked against
 * src/PR/tengine/parttype.h by tools/test_fx_heat.py; the torch and fire types are GENERICn slots). */
enum { FXH_PT_PLASMA1 = 5, FXH_PT_PLASMA2 = 6, FXH_PT_EYEFIRE = 20, FXH_PT_ENEMY_PLASMA1 = 27,
       FXH_PT_HULK_BLASTER = 43, FXH_PT_ENEMY_PLASMA2 = 81, FXH_PT_LHGUN_PULSE = 120 };
uint32_t turok_fx_heat_particle(uint32_t fl, int ts, int type, const float *vel)
{
    switch (type) {
    case FXH_PT_PLASMA1: case FXH_PT_PLASMA2: case FXH_PT_LHGUN_PULSE:        /* the player's energy weapons */
    case FXH_PT_ENEMY_PLASMA1: case FXH_PT_ENEMY_PLASMA2: case FXH_PT_HULK_BLASTER: case FXH_PT_EYEFIRE:
        if (fl & 1u) return 0;   /* PARTICLE_BEHAVIOR_FADEOUT: ENEMY_PLASMA1's 2-frame muzzle flash, not the bolt */
        if (vel) memcpy(s_fx_shot_vel, vel, sizeof s_fx_shot_vel);
        return TGFX_MF_HEATSRC | TGFX_MF_HEATSHOT;
    case 131: case 285: case 286:     /* torches (effect 0x408a on set 988): 285 wall/floor (size 82), 286 pillar (122) */
    case 181: case 182: case 190: case 191: case 193: case 297:   /* fire niches, braziers, burning shrines (set 919) */
        return TGFX_MF_HEATSRC;
    default:
        break;
    }
    if ((fl == 0x4000u || fl == 0x1004000u) && ts == 946) return TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA;   /* flame licks */
    if (fl == 0x5008u && ts == 947) return TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA;                         /* lava splats */
    /* NOT 0x400b on 913 (the first table's "torch flame"): DUSTCLOUD_FOOTFALL / BODYFALL (types 28, 29, 142), the
     * walkers' dust; NOT the title sequence's flames on set 919 (types 277, 291) */
    return 0;
}

/* ============================ the noise texture ============================
 * 64x64 tileable value noise (2 octaves, integer hash), white; alpha = the prototype's patchy-shimmer gate
 * clamp(2n - 0.5) baked in, so the combiner only multiplies it with the vertex alpha (one stage on the PICA). */
static TGfxTex s_fxh_noise;
static uint32_t fxh_hash(uint32_t x, uint32_t y) { uint32_t h = x * 374761393u + y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
TGfxTex turok_fx_heat_noise_tex(void)
{
    static uint8_t t[64 * 64 * 4];
    int x, y, o;
    if (s_fxh_noise != TGFX_NULL) return s_fxh_noise;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float acc = 0.0f, amp = 0.65f, g;
            int period = 8;
            uint8_t *p = &t[(y * 64 + x) * 4];
            for (o = 0; o < 2; o++, period *= 2, amp *= 0.55f) {
                const int cell = 64 / period, gx = x / cell, gy = y / cell;
                const float fx = (float) (x % cell) / (float) cell, fy = (float) (y % cell) / (float) cell;
                const float sx = fx * fx * (3.0f - 2.0f * fx), sy = fy * fy * (3.0f - 2.0f * fy);
                const uint32_t ox = 97u * (uint32_t) o;
                const float a = (float) (fxh_hash((uint32_t) (gx % period), (uint32_t) (gy % period) + ox) & 255u) * (1.0f / 255.0f);
                const float b = (float) (fxh_hash((uint32_t) ((gx + 1) % period), (uint32_t) (gy % period) + ox) & 255u) * (1.0f / 255.0f);
                const float c = (float) (fxh_hash((uint32_t) (gx % period), (uint32_t) ((gy + 1) % period) + ox) & 255u) * (1.0f / 255.0f);
                const float d = (float) (fxh_hash((uint32_t) ((gx + 1) % period), (uint32_t) ((gy + 1) % period) + ox) & 255u) * (1.0f / 255.0f);
                const float ab = a + (b - a) * sx, cd = c + (d - c) * sx;
                acc += amp * (ab + (cd - ab) * sy);
            }
            g = 2.0f * acc - 0.5f;
            if (g < 0.0f) g = 0.0f;
            if (g > 1.0f) g = 1.0f;
            p[0] = p[1] = p[2] = 255;
            p[3] = (uint8_t) (g * 255.0f + 0.5f);
        }
    s_fxh_noise = pinned_tex_create(64, 64, t, 0x66785f6e7a733031ULL);
    return s_fxh_noise;
}

/* ============================ the per-draw side table ============================ */
static TurokFxHeatDraw s_fxh_draw[TURFX_HEAT_MAX];
static uint32_t        s_fxh_draw_idx[TURFX_HEAT_MAX];
static int             s_fxh_draw_n, s_fxh_cursor;
static __attribute__((noinline)) void turok_fx_heat_replay(uint32_t idx1)
{
    while (s_fxh_cursor < s_fxh_draw_n && s_fxh_draw_idx[s_fxh_cursor] < idx1) s_fxh_cursor++;
    g_turok_fx_heat_cur = (s_fxh_cursor < s_fxh_draw_n && s_fxh_draw_idx[s_fxh_cursor] == idx1)
                          ? &s_fxh_draw[s_fxh_cursor] : NULL;
}

/* ============================ per frame ============================ */
#ifndef FXH_A_MAX            /* (a fixture may set it) */
#if defined(PLATFORM_3DS)
#define FXH_A_MAX 8          /* heat-source patches: the Old 3DS budget (DESIGN 5.5) */
#else
#define FXH_A_MAX 16
#endif
#endif
#define FXH_A_NX  2          /* a patch is 2 x 3 cells: the taper needs one interior column and two rows */
#define FXH_A_NY  3
#define FXH_VIS_MAX 16       /* volume chunk draws per frame at most */
static TGfxVtxDyn s_fxh_av[FXH_A_MAX * FXH_A_NX * FXH_A_NY * 6];


/* -frac(speed * t), t = the heat clock (fields of 1/60 s + the render part): the integer fields go through a
 * Q16 fixed-point product (no float -> int, no floorf), the render part is under one period. speed_q16 is
 * speed / 60 * 65536, a compile-time integer. Result in (-1.1, 0]: the shader's triangle wave takes any phase. */
#define FXH_Q16(speed) ((uint32_t) ((speed) * (65536.0f / 60.0f) + 0.5f))
static float fxh_phase(uint32_t speed_q16, float speed)
{
    const TurokFxFrame *f = &g_turok_fx;
    const uint32_t q = (f->heat_fields * speed_q16) & 0xFFFFu;
    return -((float) q * (1.0f / 65536.0f) + f->heat_sub * (speed * (1.0f / 60.0f)));
}

/* The fog fade as a linear function of clip w: fade = clamp(w * a + b). The frame's fog factor along the
 * view axis, (cz/cw) * fmul + foff, is solved for 0 and 255; no fog = (0, 1). */
static __attribute__((noinline)) void fxh_fog_fade(float out[2])
{
    const TurokFxFrame *f = &g_turok_fx;
    const float *P = f->proj;
    const TGfxDrawState *fs = tgfx_drawstate_get_frame();
    float p0[3], p1[3], c0[4], c1[4], w[2];
    int k, i;
    out[0] = 0.0f; out[1] = 1.0f;
    if (!fs->gf || fs->fmul == 0) return;
    for (k = 0; k < 3; k++) { p0[k] = f->eye[k]; p1[k] = f->eye[k] + f->fwd[k]; }
    fxh_clip(P, p0, c0); fxh_clip(P, p1, c1);
    /* along the axis: cz = c0z + d*(c1z - c0z), cw likewise; solve (cz/cw)*fmul + foff = F */
    for (i = 0; i < 2; i++) {
        const float R = ((i ? 255.0f : 0.0f) - (float) fs->foff) / (float) fs->fmul;
        const float dz = c1[2] - c0[2], dw = c1[3] - c0[3], den = dz - dw * R;
        const float d = TURFX_LT(0.0f, fabsf(den)) ? (c0[3] * R - c0[2]) / den : 1.0e9f;
        w[i] = c0[3] + d * dw;
    }
    if (!TURFX_LT(w[0] + 1.0f, w[1])) return;
    out[0] = -1.0f / (w[1] - w[0]);
    out[1] = w[1] / (w[1] - w[0]);
}

static __attribute__((noinline)) void fxh_material(TGfxMaterial *m, TGfxDrawState *st)
{
    memset(m, 0, sizeof *m);
    m->key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
    m->key.render  = (uint16_t) TGFX_RM_FX_BLEND;            /* SRC_ALPHA / 1-SRC_ALPHA, dst alpha kept, depth test */
    m->key.flags   = TGFX_MF_HEAT;
    m->prim[0] = m->prim[1] = m->prim[2] = m->prim[3] = 255;
    if (g_cfg_fx_heat >= 3) { m->prim[1] = FXH_GRADE_G; m->prim[2] = FXH_GRADE_B; }   /* high: the volume's warm grade */
    m->env[0] = m->env[1] = m->env[2] = m->env[3] = 255;
    m->tex_scale_s = m->tex_scale_t = 1.0f;
    *st = *tgfx_drawstate_get_frame();
    st->gf = 0; st->df = 0; st->cy2 = 0;
    st->dt = 1; st->du = 0; st->dc = 1; st->dsp = 0;
    st->zm = (uint8_t) TGFX_ZMODE_INTER;                     /* NEARER_OR_EQUAL: a patch on its flame's plane */
}

static int fxh_push(const TurokFxHeatDraw *h, uint32_t idx1)
{
    if (!idx1 || s_fxh_draw_n >= TURFX_HEAT_MAX) return 0;
    s_fxh_draw[s_fxh_draw_n] = *h;
    s_fxh_draw_idx[s_fxh_draw_n++] = idx1;
    return 1;
}

/* A: one patch per heat source, nearest first. Returns the vertices written; grows the screen x extent.
 * Every patch is the same 3 x 4 lattice (2 x 3 cells): an affine grid base + gx * dX + gy * dY, and only its
 * 12 positions and one weight scale are computed per patch; the taper (0 on the border, so the warp meets the
 * untouched picture with no seam) and the noise position are tables built once. Three shapes:
 *   LAVA   the flame lick's own patch (unchanged since the first ship): the central 60 % of the cluster, from
 *          15 % up its quad to 35 % above it, damped while small;
 *   PLUME  a torch, brazier or fire niche: the flame AND the air above it, wider than the flame, so whatever
 *          is seen behind (the floor behind a low torch, the wall, the sky over a pillar) shimmers; strongest
 *          just over the flame, fading with height; its weight follows its size on screen (fading with
 *          distance) and its size on screen is clamped (no full-screen smear up close);
 *   TRAIL  an energy shot: from a little ahead of the bolt back along its flight as the eye sees it (0.06 s of
 *          flight, foreshortened), strongest just behind the bolt; at most FXH_SHOT_MAX a frame.
 * The batch draw carries the largest displacement (the plume's); lava keeps its own by its weight scale. */
#define FXH_A_NL ((FXH_A_NX + 1) * (FXH_A_NY + 1))
#define FXH_A_NV (FXH_A_NX * FXH_A_NY * 6)
#define FXH_A_DISP_R    0.024f        /* the batch's sideways displacement (wave 0), screen widths */
#define FXH_A_DISP_U    0.022f        /* the batch's lift (wave 1), screen heights */
#define FXH_LAVA_Q      128           /* lava's weight scale (/256): its own 0.012 / 0.011 of the first ship */
#define FXH_LAVA_HFULL  0.06f         /* a lava patch moves fully from 6 % of the screen height up */
#define FXH_PLUME_W     0.9f          /* plume half width, cluster radii */
#define FXH_PLUME_B     0.8f          /* plume bottom below the flame centre */
#define FXH_PLUME_T     2.8f          /* plume top above it */
#define FXH_PLUME_HMAX  0.8f          /* the plume's screen height at most (NDC: 0.8 = 40 % of the screen) */
#define FXH_PLUME_HFULL 0.40f         /* full weight from 20 % of the screen height up */
#define FXH_PLUME_PX0   4.8f          /* a plume under 4.8 target pixels tall moves nothing (the first ship's
                                       * 0.04 NDC at 240 lines), the start of its weight ramp */
#define FXH_SHOT_MAX    4             /* shot trails per frame at most (they share the patch cap) */
#define FXH_SHOT_HW     10.0f         /* trail half width at least (world units) */
#define FXH_SHOT_T      0.06f         /* trail length = 0.06 s of flight ... */
#define FXH_SHOT_LMAX   240.0f        /* ... at most 240 units */
#define FXH_SHOT_NEAR   120.0f        /* a trail's weight is 0 at this distance (its first frame out of the muzzle)
                                       * and full from twice it */
#define FXH_SHOT_WFULL  0.03f         /* full weight from ~4 px half width at 400 wide (NDC 0.03) */
#define FXH_SHOT_PX0    1.2f          /* a trail under 1.2 target pixels half width moves nothing */
/* THE CULL RANGE. A plume or trail is built only while its peak displacement, at the render target's own pixel
 * size, is at least FXH_CULL_PX pixels: under half a pixel nothing visibly moves. The size ramps are anchored at
 * the cull (weight 0 exactly there, so nothing pops); the fog cut is where even full weight moves half a pixel (a
 * step under FXH_CULL_PX). The range follows the target: at 1280x1024 a plume is kept ~3.6x as far as at 400x240,
 * at 3840x2160 ~8x (fxh_cull_ranges, once per resolution change). Lava patches follow the same rule on their own
 * ramp (full from 6 % of the screen height; their displacement is half the batch's). */
#define FXH_CULL_PX     0.5f
#define FXH_SHOT_WMAX   0.06f         /* trail half width on screen at most (~12 px at 400 wide) */
enum { FXH_SH_LAVA = 0, FXH_SH_RISE = 1 };
static uint8_t  s_fxh_tap[2][FXH_A_NL];         /* the displacement taper per shape and lattice point, 0..255 */
static uint8_t  s_fxh_tapa[2][FXH_A_NL];        /* the alpha per shape and lattice point (lava: the taper; rise:
                                                 * opaque, the noise gate alone: where the displacement has
                                                 * tapered to 0 the copy IS the picture, so there is no seam) */
static uint8_t  s_fxh_tri_l[FXH_A_NV];          /* lattice point of each emitted vertex */
static float    s_fxh_tri_uv[FXH_A_NV][2];      /* its noise position */
static int      s_fxh_tab_ok;
static __attribute__((noinline)) void fxh_patch_table(void)
{
    static const int qx[6] = { 0, 1, 1, 0, 1, 0 }, qy[6] = { 0, 0, 1, 0, 1, 1 };
    static const float rise[FXH_A_NY + 1] = { 0.0f, 1.0f, 0.6f, 0.0f };   /* rows up the plume / back the trail */
    int gx, gy, j, n = 0;
    for (gx = 0; gx <= FXH_A_NX; gx++)
        for (gy = 0; gy <= FXH_A_NY; gy++) {
            const float u = (float) gx / (float) FXH_A_NX, v = (float) gy / (float) FXH_A_NY;
            const float tx = 1.0f - fabsf(2.0f * u - 1.0f), ty = 1.0f - fabsf(2.0f * v - 1.0f);
            const float a = (2.0f * tx < 1.0f ? 2.0f * tx : 1.0f) * (2.0f * ty < 1.0f ? 2.0f * ty : 1.0f) * (1.15f - 0.5f * v);
            s_fxh_tap[FXH_SH_LAVA][gx * (FXH_A_NY + 1) + gy] = fxh_u8(a);
            s_fxh_tap[FXH_SH_RISE][gx * (FXH_A_NY + 1) + gy] = fxh_u8(tx * rise[gy]);
            s_fxh_tapa[FXH_SH_LAVA][gx * (FXH_A_NY + 1) + gy] = fxh_u8(a);
            s_fxh_tapa[FXH_SH_RISE][gx * (FXH_A_NY + 1) + gy] = 255;   /* the displacement tapers: no seam */
        }
    for (gx = 0; gx < FXH_A_NX; gx++)
        for (gy = 0; gy < FXH_A_NY; gy++)
            for (j = 0; j < 6; j++, n++) {
                const int ax = gx + qx[j], ay = gy + qy[j];
                s_fxh_tri_l[n] = (uint8_t) (ax * (FXH_A_NY + 1) + ay);
                s_fxh_tri_uv[n][0] = (float) ax * (1.0f / (float) FXH_A_NX);
                s_fxh_tri_uv[n][1] = (float) ay * (2.0f / (float) FXH_A_NY);
            }
    s_fxh_tab_ok = 1;
}

/* Grow the copy's x extent by the clip-space point c (w > 1 assumed by the caller). */
static void fxh_grow_x(const float c[4], float xr[2])
{
    const float x = c[0] / c[3];
    if (TURFX_LT(x, xr[0])) xr[0] = x;
    if (TURFX_LT(xr[1], x)) xr[1] = x;
}

static unsigned s_fxh_plumes, s_fxh_trails;   /* patches of each kind (read by the tests) */


/* The cull, in the patch's own screen units, for the current render target: the plume height (NDC) and the trail
 * half width (NDC) at which the weight ramp starts. With px_full the batch's largest displacement in target pixels
 * (sideways over the width or lift over the height) and c = FXH_CULL_PX / px_full the weight that moves half a
 * pixel, the ramp from its pixel floor x0 (FXH_PLUME_PX0 / FXH_SHOT_PX0 over half the target) to full at X1 is cut
 * where it reaches c: x_cull = x0 + (X1 - x0) c, and the ramp then runs from x_cull. Recomputed only when the
 * target size changes (an integer compare); per patch the test stays one integer-key compare. */
static float s_fxh_hcull = 1.0f, s_fxh_wcull = 1.0f, s_fxh_fcull = 1.0f, s_fxh_lcull = 1.0f, s_fxh_lfcull = 1.0f;
static int   s_fxh_res_w, s_fxh_res_h;
static __attribute__((noinline)) void fxh_cull_ranges(void)
{
    int w = 0, h = 0;
    float fw, fh, px, c, h0, w0;
    tgfx_target_size(&w, &h);
    if (w == s_fxh_res_w && h == s_fxh_res_h) return;
    s_fxh_res_w = w; s_fxh_res_h = h;
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    fw = (float) w; fh = (float) h;
    px = FXH_A_DISP_R * fw;
    if (TURFX_LT(px, FXH_A_DISP_U * fh)) px = FXH_A_DISP_U * fh;
    c = FXH_CULL_PX / px;
    h0 = FXH_PLUME_PX0 * 2.0f / fh;
    w0 = FXH_SHOT_PX0 * 2.0f / fw;
    s_fxh_hcull = h0 + (FXH_PLUME_HFULL - h0) * c;
    s_fxh_wcull = w0 + (FXH_SHOT_WFULL - w0) * c;
    s_fxh_fcull = c;          /* the fog fade under which even a full-weight patch moves under half a pixel */
    /* lava: its own full displacement (the batch's x FXH_LAVA_Q) and its own ramp through 0, so the cull is
     * where that ramp reaches half a pixel */
    c = FXH_CULL_PX * 256.0f / ((float) FXH_LAVA_Q * px);
    s_fxh_lcull = FXH_LAVA_HFULL * c;
    s_fxh_lfcull = c;
    /* the volume: FXH_AMP screen heights up, 0.21 of it sideways */
    px = FXH_AMP * fh;
    if (TURFX_LT(px, 0.21f * FXH_AMP * fw)) px = 0.21f * FXH_AMP * fw;
    s_fxh_vfcull = FXH_CULL_PX / px;
}
/* One patch candidate: its geometry (an affine lattice base + gx dX + gy dY), weight and tracking key. */
#define FXH_CAND_MAX TURFX_SRC_MAX
typedef struct {
    float   c[3], ax[3], ay[3], hw, y0, y1;  /* centre, the lattice axes, half width, the rows' span */
    float   pos[3], rad, spd;                /* the source: tracking key (position, radius, a shot's speed) */
    int     amp8;                            /* weight at full strength */
    uint8_t sh, corners, kind, ok;           /* taper table; trail extent; 0 lava 1 plume 2 trail; inside the caps */
} FxhCand;

/* Write one patch (36 vertices) and grow the copy's x extent. Returns the vertex count. */
static __attribute__((noinline)) int fxh_emit_patch(const FxhCand *g, int amp8, int np, int nv, float xr[2])
{
    const float *P = g_turok_fx.proj;
    const uint8_t *tap = s_fxh_tap[g->sh], *tapa = s_fxh_tapa[g->sh];
    const int rnd = g->sh == FXH_SH_RISE ? 255 : 0;   /* plumes, trails round up; lava as first shipped (its close range) */
    float b[3], dx[3], dy[3], lat[FXH_A_NL][3], uoff;
    uint8_t w8[FXH_A_NL];
    int gx, gy, j, k;
    for (k = 0; k < 3; k++) {
        b[k] = g->c[k] - g->ax[k] * g->hw + g->ay[k] * g->y0;
        dx[k] = g->ax[k] * (2.0f * g->hw / (float) FXH_A_NX);
        dy[k] = g->ay[k] * ((g->y1 - g->y0) / (float) FXH_A_NY);
    }
    for (gx = 0, j = 0; gx <= FXH_A_NX; gx++)
        for (gy = 0; gy <= FXH_A_NY; gy++, j++) {
            for (k = 0; k < 3; k++) lat[j][k] = b[k] + dx[k] * (float) gx + dy[k] * (float) gy;
            { const int wq = ((int) tap[j] * amp8 + rnd) >> 8;
              w8[j] = (uint8_t) (wq ? wq : (tap[j] != 0));   /* a kept patch moves: weight >= 1 inside */ }
        }
    uoff = 0.37f * (float) np;                                      /* each patch its own noise */
    for (j = 0; j < FXH_A_NV; j++) {
        const int l = s_fxh_tri_l[j];
        TGfxVtxDyn *o = &s_fxh_av[nv++];
        o->x = lat[l][0]; o->y = lat[l][1]; o->z = lat[l][2];
        o->u = s_fxh_tri_uv[j][0] + uoff; o->v = s_fxh_tri_uv[j][1];
        o->rgba[0] = w8[l]; o->rgba[1] = o->rgba[2] = 255; o->rgba[3] = tapa[l];
    }
    if (g->corners) {
        /* the trail's four corners (lattice points 0, NY, last column's 0 and NY) */
        static const uint8_t cl[4] = { 0, FXH_A_NY, FXH_A_NX * (FXH_A_NY + 1), FXH_A_NL - 1 };
        int q;
        for (q = 0; q < 4; q++) {
            float cq[4];
            fxh_clip(P, lat[cl[q]], cq);
            if (TURFX_LE(cq[3], 1.0f)) { xr[0] = -1.0f; xr[1] = 1.0f; break; }
            fxh_grow_x(cq, xr);
        }
    } else {
        /* the patch's screen x extent: its centre column +- its half width */
        const float sxs = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
        float cc[4], iw, x, r;
        fxh_clip(P, g->c, cc);
        iw = 1.0f / cc[3]; x = cc[0] * iw; r = g->hw * sxs * iw;
        if (TURFX_LT(x - r, xr[0])) xr[0] = x - r;
        if (TURFX_LT(xr[1], x + r)) xr[1] = x + r;
    }
    return nv;
}

/* THE PATCH CAP without a pop. At most FXH_A_MAX patches (8 on the 3DS) and FXH_SHOT_MAX trails are drawn, nearest
 * first; a source pushed past the cap by a nearer one used to lose its patch at full strength in one frame (7634:
 * 58 % of frames over 8 on the 3DS). Now every candidate carries a strength s_fxh_tlev (0..1) kept from frame to
 * frame by matching it to last frame's candidate of the same kind near the same place: inside the caps it rises,
 * past them it falls, over FXH_FADE_CAP fields of game time; a fading patch keeps its slot until it reaches 0, and
 * a source waiting inside the caps takes a slot only when one is free, so at most FXH_A_MAX are ever drawn (the cap
 * and the one draw unchanged). A source that appears with a slot free starts at full strength and one that
 * disappears (the particle is gone) goes at once, as before: those follow the particle, not the cap. While nothing
 * is over the cap and nothing is mid-fade the strengths are all 1 and no matching is done (the first ship's path). */
#define FXH_FADE_CAP 12.0f                    /* fields (0.2 s) */
static FxhCand s_fxh_tk[FXH_CAND_MAX];        /* last frame's candidates (the matching keys) */
static float   s_fxh_tklev[FXH_CAND_MAX];
static int     s_fxh_ntk, s_fxh_tk_soft;      /* soft: some strength is between 0 and 1, or a source is waiting */
static float   s_fxh_tlev[FXH_CAND_MAX];      /* this frame's strength per candidate */
static unsigned s_fxh_capfades;               /* candidates fading because of the caps (read by the tests) */
static __attribute__((noinline)) void fxh_track(const FxhCand *cand, int nc, float dt)
{
    const float fd = dt * (1.0f / FXH_FADE_CAP);
    int i, j, used = 0, soft = 0, over = 0;
    for (i = 0; i < nc; i++) over += !cand[i].ok;
    if (!over && !s_fxh_tk_soft) {                                    /* the first ship's path */
        for (i = 0; i < nc; i++) s_fxh_tlev[i] = 1.0f;
    } else {
        uint8_t taken[FXH_CAND_MAX];
        memset(taken, 0, sizeof taken);
        for (i = 0; i < nc; i++) s_fxh_tlev[i] = -1.0f;              /* -1: new this frame */
        for (j = 0; j < s_fxh_ntk; j++) {                             /* last frame's -> this frame's, nearest match */
            const FxhCand *e = &s_fxh_tk[j];
            float best = 0.0f; int bi = -1;
            for (i = 0; i < nc; i++) {
                const FxhCand *g = &cand[i];
                float tol, dd, dx0, dx1, dx2;
                if (taken[i] || g->kind != e->kind) continue;
                tol = 0.75f * (TURFX_LT(e->rad, g->rad) ? g->rad : e->rad) + 1.5f * g->spd * dt * (1.0f / 60.0f) + 1.0f;
                dx0 = g->pos[0] - e->pos[0]; dx1 = g->pos[1] - e->pos[1]; dx2 = g->pos[2] - e->pos[2];
                dd = dx0 * dx0 + dx1 * dx1 + dx2 * dx2;
                if (!TURFX_LT(dd, tol * tol)) continue;
                if (bi < 0 || TURFX_LT(dd, best)) { best = dd; bi = i; }
            }
            if (bi >= 0) { taken[bi] = 1; s_fxh_tlev[bi] = s_fxh_tklev[j]; }
        }
        for (i = 0; i < nc; i++) {                                    /* past the caps: fade out, keeping the slot */
            float l = s_fxh_tlev[i];
            if (cand[i].ok) continue;
            if (TURFX_LT(l, 0.0f)) { s_fxh_tlev[i] = 0.0f; continue; }   /* new past the caps: no slot */
            l -= fd;
            if (TURFX_LT(l, 0.0f)) l = 0.0f;
            s_fxh_tlev[i] = l;
            if (TURFX_LT(0.0f, l)) { used++; s_fxh_capfades++; }
        }
        for (i = 0; i < nc; i++) {                                    /* inside, holding a slot: rise */
            float l = s_fxh_tlev[i];
            if (!cand[i].ok || !TURFX_LT(0.0f, l)) continue;
            l += fd;
            if (TURFX_LT(1.0f, l)) l = 1.0f;
            s_fxh_tlev[i] = l;
            used++;
        }
        for (i = 0; i < nc; i++) {                                    /* inside, without a slot: take a free one */
            const float l = s_fxh_tlev[i];
            if (!cand[i].ok || TURFX_LT(0.0f, l)) continue;
            if (used < FXH_A_MAX) {
                s_fxh_tlev[i] = TURFX_LT(l, 0.0f) ? 1.0f : (TURFX_LT(1.0f, fd) ? 1.0f : fd);   /* new: full; waiting: fade in */
                used++;
            } else {
                s_fxh_tlev[i] = 0.0f;                                 /* waits for a slot */
            }
        }
        for (i = 0; i < nc; i++) {
            const float l = s_fxh_tlev[i];
            if (TURFX_LT(l, 1.0f) && (cand[i].ok || TURFX_LT(0.0f, l))) soft = 1;
        }
    }
    memcpy(s_fxh_tk, cand, sizeof(FxhCand) * (size_t) nc);
    memcpy(s_fxh_tklev, s_fxh_tlev, sizeof(float) * (size_t) nc);
    s_fxh_ntk = nc;
    s_fxh_tk_soft = soft;
}

static __attribute__((noinline)) int fxh_build_patches(float xr[2], float fog[2], float dt)
{
    FxhCand cand[FXH_CAND_MAX];
    int nc = 0;
    const TurokFxFrame *f = &g_turok_fx;
    const float *P = f->proj;
    const TurokFxSource *src;
    const int n = turok_fx_sources(&src);
    const float sy = sqrtf(P[1] * P[1] + P[5] * P[5] + P[9] * P[9]);
    const float sxs = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
    int i, nv = 0, np = 0, nshot = 0;
    (void) sxs;
    if (!s_fxh_tab_ok) fxh_patch_table();
    fxh_cull_ranges();
    for (i = 0; i < n && nc < FXH_CAND_MAX; i++) {
        const TurokFxSource *s = &src[i];
        float c[3], cc[4], hw, y0, y1, hh_ndc, ax[3], ay[3], spd = 0.0f;
        int k, amp8, sh, corners = 0, ok = 1;
        if (s->kinds & TURFX_SRC_LAVA) {
            /* LAVA. The billboard quads are 3-5x larger than their flame: the patch is the central 60 % of the
             * cluster, from 15 % up its quad to 35 % above it, pulled one radius toward the eye (the flames
             * write no depth, the floor under them does). */
            for (k = 0; k < 3; k++) c[k] = s->pos[k] - f->fwd[k] * s->radius;
            fxh_clip(P, c, cc);
            if (TURFX_LE(cc[3], 1.0f)) continue;
            if (TURFX_LT(cc[3] * fog[0] + fog[1], s_fxh_lfcull)) continue;  /* fogged under half a pixel */
            hw = 0.6f * s->radius;                                          /* the patch is 2.4 r tall, 1.2 r wide */
            y0 = -0.7f * s->radius; y1 = 1.7f * s->radius;
            hh_ndc = (y1 - y0) * sy / cc[3];
            /* a small (far) patch moves less: full displacement from 6 % of the screen height up (unchanged since
             * the first ship); the ramp runs from the half-pixel cull (it was a fixed 1 % cut, a 0.8 px step at
             * 400x240 and 2.6 px at 1280x1024) */
            if (TURFX_LT(hh_ndc, s_fxh_lcull)) continue;
            amp8 = turok_fx_f2i((hh_ndc - s_fxh_lcull) * ((float) FXH_LAVA_Q / (FXH_LAVA_HFULL - s_fxh_lcull)));
            if (amp8 > FXH_LAVA_Q) amp8 = FXH_LAVA_Q;                       /* the scale folded in: 0..128 */
            if (amp8 < 1) continue;
            sh = FXH_SH_LAVA;
            for (k = 0; k < 3; k++) { ax[k] = f->right[k]; ay[k] = f->up[k]; }
        } else if (s->kinds & TURFX_SRC_HEAT) {
            /* PLUME: screen-parallel at the flame's depth less one radius (like the lava patch), rising in
             * screen-up from under the flame's centre to FXH_PLUME_T radii above it. */
            float k_s = 1.0f;
            for (k = 0; k < 3; k++) c[k] = s->pos[k] - f->fwd[k] * s->radius;
            fxh_clip(P, c, cc);
            if (TURFX_LE(cc[3], 1.0f)) continue;
            if (TURFX_LT(cc[3] * fog[0] + fog[1], s_fxh_fcull)) continue;   /* fogged under half a pixel */
            hh_ndc = (FXH_PLUME_B + FXH_PLUME_T) * s->radius * sy / cc[3];
            if (TURFX_LT(hh_ndc, s_fxh_hcull)) continue; /* under half a pixel of warp */
            if (TURFX_LT(FXH_PLUME_HMAX, hh_ndc)) { k_s = FXH_PLUME_HMAX / hh_ndc; hh_ndc = FXH_PLUME_HMAX; }
            hw = FXH_PLUME_W * s->radius * k_s;
            y0 = -FXH_PLUME_B * s->radius * k_s; y1 = FXH_PLUME_T * s->radius * k_s;
            amp8 = turok_fx_f2i((hh_ndc - s_fxh_hcull) * (256.0f / (FXH_PLUME_HFULL - s_fxh_hcull)));
            if (amp8 > 256) amp8 = 256;
            if (amp8 < 1) continue;
            sh = FXH_SH_RISE;
            for (k = 0; k < 3; k++) { ax[k] = f->right[k]; ay[k] = f->up[k]; }
            s_fxh_plumes++;
        } else if (s->kinds & TURFX_SRC_SHOT) {
            /* TRAIL: screen-parallel at the bolt (like the plume), along = back along the flight as the eye
             * sees it (the velocity projected onto the screen plane, foreshortened), across = perpendicular to
             * that on the screen. A shot flying straight at or away from the eye is a round warp around it. */
            float sp2, isp, L, dp, ls, wn;
            sp2 = s->vel[0] * s->vel[0] + s->vel[1] * s->vel[1] + s->vel[2] * s->vel[2];
            if (!TURFX_LT(1.0f, sp2)) continue;                             /* not moving: not a shot in flight */
            isp = 1.0f / sqrtf(sp2);
            dp = -(s->vel[0] * f->fwd[0] + s->vel[1] * f->fwd[1] + s->vel[2] * f->fwd[2]) * isp;
            for (k = 0; k < 3; k++) ay[k] = -s->vel[k] * isp - f->fwd[k] * dp;
            ls = ay[0] * ay[0] + ay[1] * ay[1] + ay[2] * ay[2];             /* sin^2 of the flight's angle to the view */
            if (TURFX_LT(ls, 0.01f)) { for (k = 0; k < 3; k++) ay[k] = f->up[k]; ls = 0.1f; }
            else { const float il = 1.0f / sqrtf(ls); for (k = 0; k < 3; k++) ay[k] *= il; ls *= il; }
            ax[0] = ay[1] * f->fwd[2] - ay[2] * f->fwd[1];
            ax[1] = ay[2] * f->fwd[0] - ay[0] * f->fwd[2];
            ax[2] = ay[0] * f->fwd[1] - ay[1] * f->fwd[0];
            for (k = 0; k < 3; k++) c[k] = s->pos[k];
            fxh_clip(P, c, cc);
            if (TURFX_LE(cc[3], FXH_SHOT_NEAR)) continue;                   /* at the muzzle, or behind the eye */
            if (TURFX_LT(cc[3] * fog[0] + fog[1], s_fxh_fcull)) continue;   /* fogged under half a pixel */
            hw = 1.2f * s->radius;
            if (TURFX_LT(hw, FXH_SHOT_HW)) hw = FXH_SHOT_HW;
            wn = hw * sxs / cc[3];
            if (TURFX_LT(wn, s_fxh_wcull)) continue;  /* under half a pixel of warp */
            if (TURFX_LT(FXH_SHOT_WMAX, wn)) { hw *= FXH_SHOT_WMAX / wn; wn = FXH_SHOT_WMAX; }
            L = sp2 * isp * FXH_SHOT_T;                                     /* speed x the trail's time ... */
            if (TURFX_LT(FXH_SHOT_LMAX, L)) L = FXH_SHOT_LMAX;
            L *= ls;                                                        /* ... as the eye sees it */
            if (TURFX_LT(L, 2.0f * hw)) L = 2.0f * hw;
            y0 = -0.25f * L; y1 = L;
            {   /* the width ramp, times the near ramp: 0 at FXH_SHOT_NEAR (the bolt's first frame out of the
                 * muzzle), full from twice that, so the trail grows in instead of appearing at strength */
                float a = (wn - s_fxh_wcull) * (256.0f / (FXH_SHOT_WFULL - s_fxh_wcull));
                float nr = (cc[3] - FXH_SHOT_NEAR) * (1.0f / FXH_SHOT_NEAR);
                if (TURFX_LT(256.0f, a)) a = 256.0f;
                if (TURFX_LT(1.0f, nr)) nr = 1.0f;
                amp8 = turok_fx_f2i(a * nr);
            }
            if (amp8 < 1) continue;
            sh = FXH_SH_RISE;
            corners = 1;                                                    /* off-centre about c: its corners give the extent */
            spd = sp2 * isp;
            ok = nshot < FXH_SHOT_MAX;                                      /* the shot cap: past it the trail fades out */
            nshot++;
            s_fxh_trails++;
        } else {
            continue;
        }
        {   FxhCand *g = &cand[nc++];
            for (k = 0; k < 3; k++) { g->c[k] = c[k]; g->ax[k] = ax[k]; g->ay[k] = ay[k]; g->pos[k] = s->pos[k]; }
            g->hw = hw; g->y0 = y0; g->y1 = y1; g->rad = s->radius; g->spd = spd;
            g->amp8 = amp8; g->sh = (uint8_t) sh; g->corners = (uint8_t) corners;
            g->kind = (uint8_t) (corners ? 2 : sh);                     /* 0 lava, 1 plume, 2 trail */
            g->ok = (uint8_t) (ok && nc <= FXH_A_MAX);                  /* inside the patch cap (nearest first) */
        }
    }
    fxh_track(cand, nc, dt);
    for (i = 0; i < nc; i++) {
        int amp;
        if (!TURFX_LT(0.0f, s_fxh_tlev[i])) continue;
        amp = turok_fx_f2i((float) cand[i].amp8 * s_fxh_tlev[i]);       /* exact at strength 1 */
        if (amp < 1) continue;
        nv = fxh_emit_patch(&cand[i], amp, np, nv, xr);
        np++;
    }
    return nv;
}

/* The game time since the last staged frame, in fields (the heat clock's integer fields + its render part), >= 0
 * and at most half a second; 0 when the frame before was idle. Once per staged frame. */
static uint32_t s_fxh_clk_f, s_fxh_clk_frame;
static float    s_fxh_clk_s;
static int      s_fxh_clk_ok;
static __attribute__((noinline)) float fxh_clock_step(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    float dt = 0.0f;
    /* only across consecutive staged frames: time spent idle (nothing hot, nothing fading) moves nothing */
    if (s_fxh_clk_ok && s_fxh_frame == s_fxh_clk_frame + 1u)
        dt = (float) (int32_t) (f->heat_fields - s_fxh_clk_f) + (f->heat_sub - s_fxh_clk_s);
    s_fxh_clk_f = f->heat_fields; s_fxh_clk_s = f->heat_sub; s_fxh_clk_ok = 1; s_fxh_clk_frame = s_fxh_frame;
    if (TURFX_LT(dt, 0.0f)) dt = 0.0f;
    if (TURFX_LT(30.0f, dt)) dt = 30.0f;
    return dt;
}

static __attribute__((noinline)) void turok_fx_heat_stage(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    TGfxMaterial m;
    TGfxDrawState st;
    TurokFxHeatDraw h;
    float xr[2] = { 2.0f, -2.0f }, fog[2], mp[16], ph_b0 = 0.0f, ph_b1 = 0.0f, ph_bn = 0.0f;
    int vis[FXH_VIS_MAX], nvis = 0, nav = 0, i, j, hot = 0;
    float vfade[FXH_VIS_MAX], vlev[FXH_VIS_MAX], dt;
    const int want = g_cfg_fx_heat >= 3 ? FXH_ALL : FXH_CURT;
    /* Idle: no heat source staged this frame and no lava pool seen lately. One scan of the source list; the
     * collision signature is polled every 32nd frame so a level change still releases the old volume. */
    for (i = 0; i < s_fx_src_n && !hot; i++) hot = (s_fx_src[i].kinds & (TURFX_SRC_HEAT | TURFX_SRC_SHOT)) != 0;
    if (g_cfg_fx_heat >= 2 && (s_fxh_kind != want || !(s_fxh_frame & 31u))) {
        if (s_fxh_state && s_fxh_kind != want) fxh_release_all();   /* the tier changed: the other mesh set */
        fxh_level_update();
        s_fxh_kind = want;
    }
    if (!hot && !(g_cfg_fx_heat >= 2 && s_fxh_vol_live)) return;
    turok_fx_view_now();
    dt = fxh_clock_step();
    turok_fx_sources_finish();
    fxh_fog_fade(fog);
    if (g_cfg_fx_heat >= 1) nav = fxh_build_patches(xr, fog, dt);
    if (g_cfg_fx_heat >= 2) {
        if (s_fxh_state) {
            fxh_confirm_pools();
            fxh_pool_levels(dt);
            fxh_frustum();
            /* A pool is built the first time it is seen (lava emitters over it), one pool per frame: the cold
             * build is spread over frames instead of stalling one, and a pool never seen costs no memory. */
            for (i = 0; i < s_fxh_npool; i++) {
                if (!s_fxh_molten[i] || (s_fxh_built[i] & (1u << want))) continue;
                if (!FXH_HELD(i)) continue;
                fxh_build_pool(i, want);
                break;
            }
            for (i = 0; i < s_fxh_nck && nvis < FXH_VIS_MAX; i++) {
                const FxhChunk *c = &s_fxh_ck[i];
                if (!s_fxh_molten[c->pool]) continue;
                if (!TURFX_LT(0.0f, s_fxh_plev[c->pool])) continue;      /* faded out */
                if (c->kind != want) continue;
                if (fxh_chunk_visible(c, fog, xr, &vfade[nvis])) { vlev[nvis] = s_fxh_plev[c->pool]; vis[nvis++] = i; }
            }
        }
    }
    if (!nav && !nvis) return;    /* no heat on screen: no copy, no draw */
    /* the copy: the sampled columns plus the displacement and the stereo shift */
    xr[0] -= 0.08f; xr[1] += 0.08f;
    if (TURFX_LT(1.5f, xr[1] - xr[0])) { xr[0] = -1.0f; xr[1] = 1.0f; }
    if (!tgfx_native_stage_scene_copy(xr[0], xr[1])) return;
    if (turok_fx_heat_noise_tex() == TGFX_NULL) return;
    fxh_material(&m, &st);
    /* B: the volume chunks (the time's phases once per frame, the origin's per chunk) */
    if (nvis) { ph_b0 = fxh_phase(FXH_Q16(1.17f), 1.17f); ph_b1 = fxh_phase(FXH_Q16(0.9f), 0.9f); ph_bn = fxh_phase(FXH_Q16(0.2f), 0.2f); }
    for (j = 0; j < nvis; j++) {
        const FxhChunk *c = &s_fxh_ck[vis[j]];
        const float *P = f->proj;
        uint32_t idx;
        int k;
        memcpy(mp, P, sizeof mp);
        for (k = 0; k < 4; k++) mp[12 + k] = c->org[0] * P[k] + c->org[1] * P[4 + k] + c->org[2] * P[8 + k] + P[12 + k];
        memset(&h, 0, sizeof h);
        /* wave 0 drives screen-up, wave 1 screen-right (x/y = 0.21: the shimmer is mostly vertical) */
        for (k = 0; k < 3; k++) { h.wave[0][k] = s_fxh_bwave[0][k]; h.wave[1][k] = s_fxh_bwave[1][k]; }
        h.wave[0][3] = ph_b0 + c->ph[0];                                 /* the time's phase + the origin's */
        h.wave[1][3] = ph_b1 + c->ph[1];
        h.disp[0] = FXH_AMP * vlev[j]; h.disp[1] = 0.0f; h.disp[2] = 0.0f; h.disp[3] = 0.21f * FXH_AMP * vlev[j];
        /* high: the warm grade fades out with the fog toward the cut (full from FXH_GRADE_FOG above it), so a
         * fogged chunk leaving at the cut takes no visible grade with it */
        if (g_cfg_fx_heat >= 3) {
            float g = (vfade[j] - s_fxh_vfcull) * (1.0f / FXH_GRADE_FOG);
            int g8;
            if (TURFX_LT(1.0f, g)) g = 1.0f;
            g *= vlev[j];                                                /* and with the pool's fade */
            g8 = turok_fx_f2i(g * 256.0f);
            if (g8 < 0) g8 = 0;
            m.prim[1] = (uint8_t) (255 - (((255 - FXH_GRADE_G) * g8) >> 8));
            m.prim[2] = (uint8_t) (255 - (((255 - FXH_GRADE_B) * g8) >> 8));
        }
        h.ramp[0] = 1.0f / 260.0f; h.ramp[1] = -40.0f / 260.0f;          /* small near the eye, full past 300 */
        h.ramp[2] = fog[0]; h.ramp[3] = fog[1];
        h.noise[0] = h.noise[1] = 1.0f / 256.0f;
        h.noise[2] = 0.0f;
        h.noise[3] = ph_bn;                                             /* the shimmer patches drift up */
        idx = turok_fx_stage_mesh_mp(c->mesh, &m, &st, mp);
        fxh_push(&h, idx);
    }
    /* A: every patch in one dynamic draw, on top of the volume. Untinted: a graded patch would show its box. */
    if (nav) {
        uint32_t idx;
        m.prim[1] = m.prim[2] = 255;
        memset(&h, 0, sizeof h);
        h.wave[0][0] = 0.011f; h.wave[0][1] = 0.031f; h.wave[0][2] = 0.007f; h.wave[0][3] = fxh_phase(FXH_Q16(1.7f), 1.7f);
        h.wave[1][0] = 0.007f; h.wave[1][1] = 0.024f; h.wave[1][2] = -0.013f; h.wave[1][3] = fxh_phase(FXH_Q16(1.3f), 1.3f);
        h.disp[0] = 0.0f; h.disp[1] = FXH_A_DISP_R;            /* wave 0: sideways, varying with height */
        h.disp[2] = FXH_A_DISP_U; h.disp[3] = 0.0f;            /* wave 1: the lift */
        h.ramp[0] = 0.0f; h.ramp[1] = 1.0f; h.ramp[2] = fog[0]; h.ramp[3] = fog[1];
        h.noise[0] = h.noise[1] = 1.0f; h.noise[2] = 0.0f; h.noise[3] = fxh_phase(FXH_Q16(0.9f), 0.9f);
        idx = turok_fx_stage_dyn_mp(s_fxh_av, nav, &m, TGFX_PRIM_TRIS, &st, f->proj);
        fxh_push(&h, idx);
    }
}

/* ============================ the frame boundary ============================ */
static __attribute__((noinline)) void turok_fx_heat_end_frame(void)
{
    g_turok_fx_heat_cur = NULL;
    s_fxh_frame++;
    s_fxh_draw_n = 0;
    s_fxh_cursor = 0;
    /* the toggle went to 0 (or 1): the volume is not wanted any more */
    if (g_cfg_fx_heat < 2 && s_fxh_state) fxh_release_all();
}
