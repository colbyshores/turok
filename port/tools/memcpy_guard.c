/* Debug and asan builds only (tools/build_port.sh links it with --wrap): remembers the last memcpy,
 * memmove or bcopy, because a backtrace cannot unwind out of the C library's assembly copies.
 * The crash report in port/src/turok_main.c prints it. */
#include <stddef.h>

#include "memcpy_guard.h"

volatile TurokLastCopy turokLastCopy;

void *__real_memcpy(void *, const void *, size_t);
void *__real_memmove(void *, const void *, size_t);
void  __real_bcopy(const void *, void *, size_t);

#define REMEMBER(f, d, s, n) \
    (turokLastCopy.fn = (f), turokLastCopy.caller = __builtin_return_address(0), \
     turokLastCopy.dst = (d), turokLastCopy.src = (s), turokLastCopy.bytes = (n))

void *__wrap_memcpy(void *d, const void *s, size_t n)  { REMEMBER("memcpy", d, s, n);  return __real_memcpy(d, s, n); }
void *__wrap_memmove(void *d, const void *s, size_t n) { REMEMBER("memmove", d, s, n); return __real_memmove(d, s, n); }
void  __wrap_bcopy(const void *s, void *d, size_t n)   { REMEMBER("bcopy", d, s, n);   __real_bcopy(s, d, n); }
