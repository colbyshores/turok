/* turok_port.h -- what every file of the original engine gets from the port. Both build scripts put it in front of
 * src/PR/tengine/ with `-include`; port/ files include what they need themselves. */
#ifndef _TUROK_PORT_H
#define _TUROK_PORT_H

#include "turok_align.h"	/* turok_rd_*: reads from a byte buffer that may be unaligned (ARM11) */
#include "turok_cvt.h"		/* TUROK_F2S16: float to 16 bits, wrapping as on the N64 */
#include "turok_gfx.h"		/* the renderer */
#include "turok_config.h"	/* the settings */
#include "turok_frame.h"		/* the logic tick, the frame clock, the watchdog label */
#include "input.h"			/* the input levels */
#include "turok_log.h"		/* turokLog */

/* The game's own qsort has five arguments and would take the place of the C library's for every library
 * linked in. */
#define qsort turok_qsort

/* The engine's math header declares only the double functions; an undeclared fmodf would return int. */
extern float fmodf(float, float);

/* An angle in [-PI, PI) in one step: a loop would run for ever on the garbage angle of an unspawned object.
 */
static __inline__ float turok_wrap_pi(float a) {
    a = fmodf(a, 6.28318531f);
    if (a >  3.14159265f) a -= 6.28318531f;
    else if (a < -3.14159265f) a += 6.28318531f;
    if (a != a) a = 0.0f;
    return a;
}

#ifdef PLATFORM_3DS
/* The frame's projection for the 3D of the 3DS: near and far plane, x scale, and whether this is the title or
 * a cinematic. */
void turokStereoView(float n, float f, float sx, int cinema);
#else
static inline void turokStereoView(float n, float f, float sx, int cinema) { (void) n; (void) f; (void) sx; (void) cinema; }
#endif

#endif /* _TUROK_PORT_H */
