/* turok_port.h -- what every file of the original engine gets from the port. Both build scripts put it in front of
 * src/PR/tengine/ with `-include`; port/ files include what they need themselves. */
#ifndef _TUROK_PORT_H
#define _TUROK_PORT_H

#include "turok_align.h"	/* turok_rd_*: reads from a byte buffer that may be unaligned (ARM11) */
#include "turok_cvt.h"		/* TUROK_F2S16: float to 16 bits, wrapping as on the N64 */
#include "turok_gfx.h"		/* the renderer */

/* One line to boot.log (developer builds, `debug 1`). */
#ifdef PLATFORM_3DS
#include "turok_dev.h"
#define TUROK_TRACE(s) plat3dsBootLog(s)
#else
#define TUROK_TRACE(s) ((void)0)
#endif

/* The game's own qsort has five arguments and would take the place of the C library's for every library linked in. */
#define qsort turok_qsort

/* The engine's math header declares only the double functions; an undeclared fmodf would return int. */
extern float fmodf(float, float);

/* 1 on a frame that advances the game, 0 on one that only draws (more presents than logic ticks). Everything that
 * changes game state asks it: input, AI, animation, events, particles, random numbers. One value for the whole
 * frame (os_shim.c), so the game plays the same at any frame rate. */
extern int g_turok_logic_tick;

/* An angle in [-PI, PI) in one step: a loop would run for ever on the garbage angle of an unspawned object. */
static __inline__ float turok_wrap_pi(float a) {
    a = fmodf(a, 6.28318531f);
    if (a >  3.14159265f) a -= 6.28318531f;
    else if (a < -3.14159265f) a += 6.28318531f;
    if (a != a) a = 0.0f;
    return a;
}

/* The camera's N64 viewport and scissor as the renderer's rectangle (x, y, width, height). */
extern void turok_gfx_viewport_rect(const short vscale[4], const short vtrans[4], int out[4]);
extern void turok_gfx_scissor_rect(int ulx, int uly, int lrx, int lry, int out[4]);

/* config.c */
int   turok_far_split(void);			/* 1 = the draw distance slider moves only what is drawn, not what is awake */
int   turok_map_bottom(void);			/* 1 = the automap is drawn on the second screen */
float turok_gameplay_drawdist(void);

#ifdef PLATFORM_3DS
/* The zoom of a warp, applied in clip space (gfx_citro3d.cpp): the N64's oversized viewport cannot be set there. */
extern float g_turok_warp_zoom;
/* The frame's projection for the 3D of the 3DS: near and far plane, x scale, and whether this is the title or a
 * cinematic. */
void turokStereoView(float n, float f, float sx, int cinema);
#else
static inline void turokStereoView(float n, float f, float sx, int cinema) { (void) n; (void) f; (void) sx; (void) cinema; }
#endif

#endif /* _TUROK_PORT_H */
