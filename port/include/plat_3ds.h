/* plat_3ds.h -- what port/src/sys_3ds.c and stderr_3ds.c offer the 3DS build, for files that cannot include
 * <3ds.h> as well. The boot log is in turok_dev.h. */
#ifndef PLAT_3DS_H
#define PLAT_3DS_H

#ifdef PLATFORM_3DS
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARM11_HZ 268111856ULL            /* libctru's SYSCLOCK_ARM11: what svcGetSystemTick counts, on both consoles */
unsigned long long svcGetSystemTick(void);
void *linearAlloc(size_t size);          /* libctru: memory the GPU and the DSP can read */
void  linearFree(void *p);

int   plat3dsIsNew(void);                /* 1 on a New 3DS, 0 on an Old one */
int   plat3dsWideSupported(void);        /* 1 when the top panel can drive the 800px mode: every model but the Old 2DS */
int   plat3dsSinglePanel(void);          /* 1 when bottom and top share one LCD panel/backlight: Old 2DS, or unknown model */
int   plat3dsIsOld2DS(void);             /* 1 when the model query named the Old 2DS (log wording only) */
void  plat3dsFloatMode(void);            /* flush-to-zero and default NaN: first in every thread that computes with floats */
void  plat3dsEnsureDataDir(void);
void *plat3dsRealStderr(void);
/* How the memory was split at boot (__system_allocateHeaps), for the [heap] line of the log. */
extern uint32_t g_heapAvail, g_heapUsable, g_heapLinWant, g_heapLin, g_heapLinTries;
extern uint32_t g_heapLinBase, g_heapMain, g_heapMainSize, g_heapAppBase;
void  turok3dsSetStderr(void *f);

#ifdef __cplusplus
}
#endif
#endif /* PLATFORM_3DS */

#endif /* PLAT_3DS_H */
