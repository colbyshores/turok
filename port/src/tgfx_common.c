/*
 * tgfx_common.c -- the platform-agnostic half of the native draw HAL (port/include/turok_gfx.h): the
 * code both backends (tgfx_gl.c, tgfx_c3d.c) share.
 *
 * The engine stages its draws here during the build phase (the native modelview stack, the light set
 * and the per-draw state are captured at stage time); the backend replays the staged list at the end
 * of the frame. The section frustum cull, the culled-section exit and the resource-ownership ledger
 * live here so the two backends cannot disagree about them, and so does the HD texture pack's selection
 * (which image a texture identity draws with), which each backend realizes through tgfx_tex_create_hd.
 *
 * One translation unit assembled from common/NN_*.inc slices; the include order is load-bearing.
 */
#include "turok_bannerdump.h"
#include "turok_gfx.h"
#include "turok_skin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "turok_hwinstr.h"
#include "plat_3ds.h"
#include "turok_dev.h"
#include "turok_log.h"
#include "turok_config.h"
#include "turok_host.h"
#include "turok_env.h"
#if TUROK_DEV && !defined(PLATFORM_3DS)
#include "turok_grassbake.h"   /* the ground-detail mask bake's tour and hooks (port/host/grass_bake.c) */
#endif
#include "tgfx_resid.h"
#if defined(PLATFORM_3DS)
#include "gfx_3ds.h"
#include "gfx_citro3d.h"
#include "tgfx_c3d.h"
#endif

#include "common/01_nearclip.inc"       /* near clip */
#include "common/02_ownership.inc"      /* resource ownership ledger */
#include "common/03_matrix_light.inc"   /* modelview stack, light set, per-draw state feeds */
#include "common/04_transport.inc"      /* the staged draw record and its storage */
#include "common/05_frame.inc"          /* frame clear, stage hash, end of frame */
#include "common/06_cull.inc"           /* section frustum cull, stage-time stereo cull */
#include "common/07_stage_replay.inc"   /* hoisted cull, stage, replay */
#include "common/08_hdtex.inc"          /* HD texture pack: lookup, reader thread, GPU images */
#include "common/08_fx.inc"            /* graphics effects: toggles, FX inputs, water, sources, overlays */
#include "common/09_sunlight.inc"       /* sun lighting strength: the per-level render-side re-bake */
#include "common/09_fxheat.inc"        /* the heat warp: sources, lava volume, the scene copy and its draws */
#include "common/09_fxgrass.inc"       /* shell grass: the grass meshes, the shells, the water and distance ramp */
#include "common/09_fxwater.inc"       /* the water's scene reflection (fx_water 2): overlay draws, bodies, the mirror image */
#include "common/09_fxrays.inc"        /* the sun's light shafts: strength, the staged mask and overlay */
#include "common/09_fxlight.inc"       /* flames light the world: the lights, the lit pieces */
#include "common/09_fxshadow.inc"      /* shadows in the shape of the enemy: outlines, darkened pieces */
#include "common/10_crosshair.inc"     /* the crosshair: a mark on the view's axis (onscrn.c decides when) */
#include "common/10_mapview.inc"       /* the bottom-screen map's view and touch controls (map.c drives it) */
#include "common/11_selftest.inc"       /* the self-tests tools/check.sh runs */
