/* plat_3ds.h -- what port/src/sys_3ds.c and stderr_3ds.c offer the 3DS build, for files that cannot include
 * <3ds.h> as well. The boot log is in turok_dev.h. */
#ifndef PLAT_3DS_H
#define PLAT_3DS_H

#ifdef PLATFORM_3DS
#ifdef __cplusplus
extern "C" {
#endif

#define ARM11_HZ 268111856ULL            /* libctru's SYSCLOCK_ARM11: what svcGetSystemTick counts, on both consoles */
unsigned long long svcGetSystemTick(void);

int   plat3dsIsNew(void);                /* 1 on a New 3DS, 0 on an Old one */
void  plat3dsFloatMode(void);            /* flush-to-zero and default NaN: first in every thread that computes with floats */
void  plat3dsEnsureDataDir(void);
void *plat3dsRealStderr(void);
void  turok3dsSetStderr(void *f);

#ifdef __cplusplus
}
#endif
#endif /* PLATFORM_3DS */

#endif /* PLAT_3DS_H */
