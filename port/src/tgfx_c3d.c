/*
 * tgfx_c3d.c -- Citro3D (PICA200) backend of the native draw HAL (port/include/turok_gfx.h), 3DS only.
 *
 * Native draws composite into the C3D frame gfx_3ds.c owns (C3D_FrameBegin/End, the render targets).
 * Meshes and textures live in the linear heap under the residency ledger (tgfx_resid.c); a material
 * key is planned into TEV stages, blend, alpha and depth state once per distinct key and applied with
 * write-frequency dedup; the native PICA vertex shader does the transform, lighting, reflect-map axes
 * and fog factor. The stereo right eye resubmits the left eye's command list (gfx_citro3d.cpp).
 *
 * Material-key coverage: this backend consumes FOG, LIGHTING, TEXGEN, CLAMP_S/T, MIRROR_S/T, ALPHA_MASK
 * and TEX_POINT. CULL_BACK is decided on the CPU (the GPU is told NONE, see c3d_plan_build) and NO_MIP
 * needs nothing (every texture has one level). DEPTH_TEST/DEPTH_WRITE have no setter in the engine:
 * depth arrives through tgfx_set_depth_state() (see turok_gfx.h).
 *
 * One translation unit assembled from c3d/NN_*.inc slices; the include order is load-bearing.
 */
#if defined(PLATFORM_3DS)

#include "turok_gfx.h"
#include "turok_skin.h"
#include "tgfx_hashidx.h"   /* TEXLOOKUP-O1: O(1) content-hash -> slot for tgfx_tex_lookup */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include <limits.h>
#include <malloc.h>   /* mallinfo: the [memw] malloc-heap columns */

#include <3ds.h>
#include <citro3d.h>

/* ★ NOT included: port/fast3d/gfx_cc.h. Its ColourCombinerKey uses a C++20 `operator<=>` with no
 * `#ifdef __cplusplus` guard, so it is not includable from C. Nothing below needs it either: the
 * native planner classifies the game's RAW G_CCMUX_/G_ACMUX_ selectors straight into PICA sources
 * (C3D_S_* below), where the Fast3D route goes selector -> SHADER_* -> TEV. Same inputs, one fewer
 * mapping, and the S1/S2 measurements (not the enum values) are what keep the two arms aligned. */

/* The game's own G_CCMUX_[x] / G_ACMUX_[x] ids (the raw contents of g_turok_cc_selectors' rows). */
#include "PR/gbi.h"

/* The boot.log trace channel (developer builds, `debug 1`) and the TUROK_DEV switch. */
#include "turok_dev.h"
#include "turok_log.h"
#include "plat_3ds.h"
#include "turok_config.h"
#include "turok_host.h"
#include "gfx_citro3d.h"    /* the queue its draws go into */
#include "tgfx_c3d.h"
#include "effects/fx_draw.h"  /* the effects' draw parameters */

/* The native (retained-mesh) PICA vertex shader, embedded by picasso+bin2s from
 * port/fast3d/shaders/tgfx_native.v.pica (Makefile.3ds). GENERATED — do not edit. */
#include "tgfx_native_shbin.h"
#include "turok_hwinstr.h"
#include "c3d_ctx.h"        /* citro3d's context as the native encoder sees it (plan item 37) */
#include "tgfx_resid.h"
#include "tgfx_depth3ds.h"   /* the depth convention: map, compares, clears, bands */

#include "c3d/01_pool.inc"              /* handle tables, retained spans, texture residency */
#include "c3d/02_shader_init.inc"       /* native vertex shader, init, transforms, fog and depth state */
#include "tgfx_pica_tile.h"             /* the PICA tile layout, used from here on */
#include "c3d/03_textures.inc"          /* texture upload, create, lookup */
#include "c3d/04_meshes.inc"            /* mesh create, lookup, update, bounds */
#include "c3d/05_combiner_plan.inc"     /* material key -> TEV / blend / depth plan */
#include "c3d/06_material_apply.inc"    /* plan apply with write-frequency dedup */
#include "c3d/08_draw.inc"              /* per-eye MVP, uniform and state emit, native draw arrays */
#include "tgfx_matreg.h"                /* the plan-pool key hash, used from here on */
#include "c3d/09_retained_material.inc" /* plan pool, retained materials, apply, mesh draw */
#include "c3d/12_fx.inc"                /* what the effects' draws leave behind: units, stencil */
#include "effects/c3d/water_c3d.inc"    /* water: the sky in it, the overlays */
#include "effects/c3d/heat_c3d.inc"     /* the heat warp */
#include "effects/c3d/ground_c3d.inc"   /* ground detail: shells and chunk runs */
#include "effects/c3d/worldpiece_c3d.inc"   /* a world piece under a light or a shadow */
#include "c3d/10_lights_hud.inc"        /* lights, lookat, aspect, the HUD's mapping */
#include "c3d/11_dynamic_2d.inc"        /* dynamic geometry, 2-D quads, render targets */

#endif /* PLATFORM_3DS */
