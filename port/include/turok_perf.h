/* turok_perf.h -- the frame readout's hooks (OPTIONS > DISPLAY "frame stats", turok.cfg perf_readout),
 * implemented in turok_gfx.c; the statistics are turok_perfstats.h. Includes nothing of the system, so the game tree can take it. */
#ifndef TUROK_PERF_H
#define TUROK_PERF_H

#include "turok_config.h"

/* The readout's hooks (turok_gfx.c). g_cfg_perf_readout is the player's setting: 0 off, 1 the overlay, 2 the
 * overlay and perf.log. g_turok_perf_on follows it at the next frame start; while it is 0 every hook below is
 * one load and a branch. */
#ifdef __cplusplus
extern "C" {
#endif
extern int g_turok_perf_on;
void turok_perf_wait_begin(void);        /* the main thread is about to block (VBlank, GPU, pacing sleep) */
void turok_perf_wait_end(void);          /* ... and is running again */
const char *turok_perf_line(int i);      /* readout line 0..2, or NULL while the readout is off */
int turok_perf_serial(void);             /* changes whenever the lines change (twice a second) */
void turok_perf_self(int end);           /* brackets the readout's own text update (0 start, 1 end), for perf.log */
/* The game's state for perf.log, once per drawn frame: where the player stands and how he looks (radians). */
void turok_perf_game(int warp_id, int paused, float x, float y, float z, float yaw, float pitch);
#ifdef __cplusplus
}
#endif
#define TUROK_PERF_WAIT_BEGIN() do { if (g_turok_perf_on) turok_perf_wait_begin(); } while (0)
#define TUROK_PERF_WAIT_END()   do { if (g_turok_perf_on) turok_perf_wait_end(); } while (0)

#endif /* TUROK_PERF_H */
