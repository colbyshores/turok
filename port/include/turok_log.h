/* turok_log.h -- turokLog: one line of printf text, no newline needed.
 * On the 3DS it goes to boot.log (developer builds, `debug 1`; compiled out of a release), on the PC to stderr. */
#ifndef TUROK_LOG_H
#define TUROK_LOG_H

#ifdef PLATFORM_3DS
#include "turok_dev.h"
#define turokLog plat3dsLogv
#else
#ifdef __cplusplus
extern "C" {
#endif
void turokLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#ifdef __cplusplus
}
#endif
#endif

/* What the main thread is doing, for the report of a freeze. */
#ifdef __cplusplus
extern "C"
#else
extern
#endif
volatile const char *g_turok_phase;

#endif /* TUROK_LOG_H */
