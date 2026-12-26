/* turok_host.h -- what the host's own files offer each other: the main loop (turok_main.c), the libultra shim
 * (os_shim.c), the cart image (romdata.c), the frame (turok_gfx.c), and what they ask of the game. */
#ifndef TUROK_HOST_H
#define TUROK_HOST_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* turok_main.c */
void turokVideoSwap(void);                       /* once per presented frame: the count, the end of a bounded run */

/* os_shim.c */
extern volatile const char *g_turok_phase;       /* where the frame is, for the watchdog and the crash report */
extern volatile unsigned    g_turok_hb;          /* frames presented, for the watchdog */
extern int g_turok_cap_on_refresh;               /* the window's own swap holds the 30 fps cap */
int  turok_framecap30(void);                     /* 1 while the player's 30 fps cap is in force */

/* romdata.c */
int  romdataInit(void);
void romPiRead(void *dst, unsigned long devAddr, unsigned long nbytes);
const char *turokRomPath(void);                  /* mounts the RomFS on first use */
int  turokFindDataFile(const char *name, char *out, size_t n);   /* an asset pack beside the program: 1 = found */

/* turok_gfx.c */
void turokGfxInit(int w, int h);
void turokGfxStartFrame(void);
void turokGfxRun(void);                          /* replay the frame's staged draws */
void turokGfxEndFrame(void);                     /* finish and present */
int  turokGfxRenderFrame(void);                  /* the frames presented so far */

/* tgfx_frame.c */
extern int g_turok_proj_is_2d;                   /* the projection just fed is a 2-D one */

/* the game (src/PR/tengine) */
void boot(void);
void mainproc(void *arg);
extern float refresh_rate;
extern unsigned long n_fields, n_l_fields, n_ll_fields, n_lll_fields;
int  turokTakesAim(void);
int  turokMapBelowUp(void);
int  turokMenuActive(void);
int  turok_qa_main_mode(int *pModeFrames, int *pAttract);
void turok_statehash_emit(unsigned present);

#ifdef __cplusplus
}
#endif

#endif /* TUROK_HOST_H */
