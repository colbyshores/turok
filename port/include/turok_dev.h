/* turok_dev.h -- the developer-build switch and the 3DS diagnostic log.
 *
 * TUROK_DEV is 1 in a developer build (`make -f Makefile.3ds`, tools/build_port.sh) and 0 in a shipped
 * one (`make -f Makefile.3ds release`). A developer build reads turok.dev.cfg and the DEV keys of the
 * config table, and carries the diagnostics: the boot.log channel, the frame capture, the boot
 * self-tests, the present-interval, memory and residency reports and the network log. A shipped build
 * compiles all of them out; the player's own files (controller-pak save, quicksave, settings) are the
 * only files it writes.
 *
 * TUROK_DEVLOG is 1 where the boot.log channel and the frame capture exist: in a developer build, and
 * in any hardware-harness build, whose runner reads boot.log as the proof that a run happened. Where it
 * is 0 the log entry points below are empty inline functions, so a call site costs nothing.
 */
#ifndef TUROK_DEV_H
#define TUROK_DEV_H

#include "turok_hwinstr.h"

#ifndef TUROK_DEV
#define TUROK_DEV 1
#endif

#if TUROK_DEV || TUROK_HW_INSTRUMENTED
#define TUROK_DEVLOG 1
#else
#define TUROK_DEVLOG 0
#endif

#ifdef PLATFORM_3DS
#ifdef __cplusplus
extern "C" {
#endif

#if TUROK_DEVLOG
void plat3dsBootLog(const char *msg);           /* one line to boot.log (`debug 1`) */
void plat3dsLogv(const char *fmt, ...);         /* printf form; a line is cut at 159 characters */
void plat3dsBootLogFrame(void);                 /* frame boundary (osViSwapBuffer) */
void plat3dsBootLogCommit(void);                /* close the handle: every line so far is on the card */
int  plat3dsCaptureTopFB(const char *path);     /* top-screen PPM of the frame just presented */
#else
static inline void plat3dsBootLog(const char *msg) { (void) msg; }
static inline void plat3dsLogv(const char *fmt, ...) { (void) fmt; }
static inline void plat3dsBootLogFrame(void) { }
static inline void plat3dsBootLogCommit(void) { }
#endif

#if TUROK_DEV
void plat3dsNetLogInit(void);                   /* arm the UDP log sink (net3ds_log.c) */
void plat3dsHeapProbe(const char *tag);         /* main- and linear-heap line (`debug 1` or `memlog 1`) */
unsigned int plat3dsHeapLargestFree(void);      /* largest main-heap block, 4 KiB resolution */
#else
static inline void plat3dsNetLogInit(void) { }
static inline void plat3dsHeapProbe(const char *tag) { (void) tag; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* PLATFORM_3DS */

#endif /* TUROK_DEV_H */
