/* system.h -- the PC window and OpenGL files' log line and fatal exit (system.c). */
#ifndef TUROK_SYSTEM_H
#define TUROK_SYSTEM_H

#ifdef __cplusplus
extern "C" {
#endif

void sysLog(const char *fmt, ...);          /* one line to stderr */
void sysFatalError(const char *fmt, ...) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif

#endif
