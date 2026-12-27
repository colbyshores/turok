/* turok_log.c -- the PC side of turokLog (turok_log.h). */
#include "turok_log.h"

#ifndef PLATFORM_3DS
#include <stdarg.h>
#include <stdio.h>

void turokLog(const char *fmt, ...)
{
	va_list	ap;

	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
#endif
