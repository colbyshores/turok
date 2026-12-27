/* system.c -- the PC's fatal exit (system.h). */
#if !defined(PLATFORM_3DS)
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "system.h"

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
