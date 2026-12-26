/* system.c -- the PC's log line (turok_dev.h) and fatal exit (system.h). */
#if !defined(PLATFORM_3DS)
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "system.h"
#include "turok_dev.h"

void turokLogf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void sysFatalError(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "[turok] FATAL: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    abort();
}
#endif
