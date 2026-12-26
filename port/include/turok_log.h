/* turok_log.h -- turokLog: one line of printf text, no newline needed.
 * On the 3DS it goes to boot.log (developer builds, `debug 1`; compiled out of a release), on the PC to stderr. */
#ifndef TUROK_LOG_H
#define TUROK_LOG_H

#include "turok_dev.h"

#ifdef __cplusplus
extern "C" {
#endif
#if defined(PLATFORM_3DS) && !TUROK_DEVLOG
static inline void turokLog(const char *fmt, ...) { (void) fmt; }
#else
void turokLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#endif
#ifdef __cplusplus
}
#endif

#endif /* TUROK_LOG_H */
