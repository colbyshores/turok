#ifndef GFX_3DS_H
#define GFX_3DS_H

#include "gfx_window_manager_api.h"

#ifdef __cplusplus
extern "C" {
#endif

// NOTE: this header is included by video.c (libultra type world) as well as the
// renderer/window-manager (libctru type world). To avoid the libultra-vs-libctru
// `u32` typedef clash it must NOT pull in <3ds.h>/<citro3d.h>. The render-target
// accessors therefore return `void*` (really C3D_RenderTarget*); the Citro3D
// renderer casts them. See CLAUDE.md.

extern struct GfxWindowManagerAPI gfx_3ds;

// Render targets created by the window manager (gfx_3ds.c) at init and consumed
// by the renderer's per-eye replay. eye 0 = top-left, 1 = top-right (stereo).
void *gfx3dsTopTarget(int eye);     // C3D_RenderTarget*
void *gfx3dsBottomTarget(void);     // C3D_RenderTarget*
// The top targets' width over the panel's 240 lines: 2 with 2x antialiasing (turok.cfg `antialias`), else 1.
int gfx3dsTopScale(void);

// 3D-slider amount, clamped to [0,1] (Mandarine returns garbage so clamp).
float gfx3dsStereoLevel(void);
// True when stereo should be rendered this frame.
int gfx3dsStereoActive(void);

// 800px wide mode (issue #8): true while the top screen runs wide — one 240x800 portrait target, no right
// eye, no parallax barrier. Selected by the 3D slider when the option is on; see gfx_3ds.c.
int gfx3dsWideActive(void);
// The top targets' LOGICAL LANDSCAPE WIDTH — which is their portrait target HEIGHT: 400, or 800 in wide
// mode (never 240: that is the landscape height / portrait width). Viewport and scissor rects are stored
// in this logical landscape space; the renderer maps them into the portrait target with it.
int gfx3dsTopHeight(void);

#ifdef __cplusplus
}
#endif

#endif
