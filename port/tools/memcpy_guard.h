/* memcpy_guard.h — the last block copy of a debug or asan build (see memcpy_guard.c). */
#ifndef MEMCPY_GUARD_H
#define MEMCPY_GUARD_H

#include <stddef.h>

typedef struct {
    const char *fn;
    const void *caller, *dst, *src;
    size_t      bytes;
} TurokLastCopy;

/* Weak: a normal build does not link memcpy_guard.c, and the address is then NULL. */
extern volatile TurokLastCopy turokLastCopy __attribute__((weak));

#endif
