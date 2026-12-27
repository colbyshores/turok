/* === 12_fx.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * What the effects' draws leave behind them: which effect texture sits on units 1 and 2, the stencil test, and the resets at
 * the start of a frame and of a list. The draws themselves: effects/c3d/.
 * Not a header; the include order in the host file is load-bearing. */

#include "turok_fx.h"

static int        s_fx_wd_n;     /* the water draws of the frame (effects/c3d/water_c3d.inc) */
static const void *s_fx_u1;      /* what this file last bound to unit 1 (NULL = unknown / not ours) */
static int        s_fx_u1_sky;   /* unit 1 holds the sky: put the small white texture back after the run */

static int        s_fx_hd_n;     /* the heat draws of the frame (below) */
static int        s_fx_u2;       /* unit 2 holds a grass mask (ground detail): unbound by the
                                  * next ordinary draw */
static int        s_fx_rd_n;     /* the water reflection overlays of the frame (below) */
static int        s_fx_ld_n;     /* the flames' lit pieces of the frame (below) */
static void c3d_fx_grass_reset(void);
static void c3d_fx_frame_reset(void) { s_fx_wd_n = 0; s_fx_hd_n = 0; s_fx_rd_n = 0; s_fx_ld_n = 0; s_fx_u1 = NULL; s_bind1_tex = NULL; c3d_fx_grass_reset(); }
static void c3d_fx_u1_foreign(void) { s_fx_u1 = NULL; s_fx_u1_sky = 0; }   /* the material's second texture took unit 1 */
static int  c3d_fx_u1_taken(void) { return s_fx_u1 != NULL; }
/* Drop the shadow of the stencil state: something else wrote it, or a draw needs it re-sent. */
#define C3D_FX_STEN_UNKNOWN 0x100
void tgfx_mat_invalidate_stencil(void) { s_fx_sten = C3D_FX_STEN_UNKNOWN; }
/* A quad drawn outside the native apply (depth clear, light shafts) must not meet a flame's or a shadow's test. */
void tgfx_c3d_stencil_off(void) { if (s_fx_sten) c3d_fx_stencil_off(); }

/* The left eye's list must not depend on state set before it (tgfx_c3d_native_list_begin). */
static void c3d_fx_list_begin(void)
{
    s_upl_fx_valid = 0;
    c3d_bool_put(s_nat_u.water_en, 0);
    c3d_bool_put(s_nat_u.heat_en, 0);
    c3d_bool_put(s_nat_u.grass_en, 0);
    c3d_bool_put(s_nat_u.wrefl_en, 0);
    c3d_bool_put(s_nat_u.wbaked_en, 0);
    c3d_bool_put(s_nat_u.wcopy_en, 0);
    s_upl_fx_wrefl = 0;
    s_fx_sten = C3D_FX_STEN_UNKNOWN;   /* likewise the stencil test */
    s_upl_fx_on = 0;
    s_upl_fx_heat = 0;
    s_upl_fx_grass = 0;
    s_fx_u1 = NULL; s_bind1_tex = NULL;
    s_fx_u2 = 1;          /* unknown before the list: the first other draw unbinds unit 2 */
}

static void c3d_fx_stencil_off(void)
{
    C3D_StencilTest(false, GPU_ALWAYS, 0, 0xFF, 0);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_KEEP);
    s_fx_sten = 0;
}
/* The grass marks its pixels (bit TURFX_GRASS_BIT); a light or a shadow takes each pixel once by its own bit, `over`: of those
 * the grass marked. Once per run of draws, not per draw: every stencil call makes citro3d re-send its whole effect block (alpha
 * test, blend, depth), and an unchanged one re-sent per draw is what turns transparent texels opaque on the console
 * (06_material_apply.inc). */
static void c3d_fx_stencil_on(int bit, int over)
{
    const int want = bit | (over << 8);
    if (s_fx_sten == want) return;
    if (over) C3D_StencilTest(true, GPU_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit, bit);
    else C3D_StencilTest(true, bit == TURFX_GRASS_BIT ? GPU_ALWAYS : GPU_NOTEQUAL, bit, bit, bit);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, over ? GPU_STENCIL_INVERT : GPU_STENCIL_REPLACE);
    s_fx_sten = want;
}
