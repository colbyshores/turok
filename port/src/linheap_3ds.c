/*
 * linheap_3ds.c — the ONE lock for the 3DS linear (GPU/FCRAM) heap (GBI-free 3DS-5b).
 *
 * WHY THIS FILE EXISTS
 * --------------------
 * libctru's linear allocator — `linearAlloc` / `linearMemAlign` / `linearFree`, and everything built
 * on them (`C3D_TexInit` / `C3D_TexInitMipmap` / `C3D_TexDelete`, `C3D_BufNew`, ndsp wave buffers you
 * allocate yourself) — keeps its free list in a red-black tree and takes NO lock of any kind. Two
 * threads that allocate at the same time corrupt that tree, and the failure surfaces LATER and
 * SOMEWHERE ELSE: a NULL-child data abort inside `rbtree_rotate` under `linearFree`, or a silent
 * infinite walk = a hang with no crash dump. Vault pattern:
 *   30-architecture/patterns/3ds-linearalloc-has-no-lock-every-caller-must-take-the-same-one.md
 *
 * This port has two threads that reach the heap, not one (a third, the facade-bake worker vendored from
 * Perfect Dark's backend, has since been deleted; its inherited race was PD's §44.88 crash — `dfsr=5
 * far=0x4`, PC in `rbtree_rotate <- rbtree_remove <- linearFree`):
 *   1. the MAIN thread — every mesh build/free in `port/src/tgfx_c3d.c`, every native texture decode
 *      (`c3d_tex_upload` -> `C3D_TexInit`), plus the Fast3D arm's own texture uploads in
 *      `port/fast3d/gfx_citro3d.cpp` (`C3D_TexInit`/`C3D_TexInitMipmap`/`C3D_TexDelete`);
 *   2. the AUDIO thread's init/teardown path (`port/src/audio_3ds.c` `linearAlloc` of the ndsp wave
 *      ring at `audioInit`, `linearFree` at `audioClose`). Both currently run on the main thread, which
 *      is why the race has not been observed there yet, but it is the same allocator.
 *
 * A lock added at the one call site you happen to know about does not protect the next one, so this
 * file takes the STRONG FORM the pattern recommends for new ports: the allocator itself is wrapped at
 * LINK time (`-Wl,--wrap=linearAlloc,--wrap=linearMemAlign,--wrap=linearFree`, see Makefile.3ds), which
 * redirects references from EVERY input object including `libcitro3d.a` — so `C3D_TexInit`'s internal
 * `linearAlloc` is covered without a single call-site edit, and a caller written next year cannot
 * bypass it by forgetting `tgfx_linheap_lock()`.
 *
 * WHY NO INIT CALL. `_LOCK_RECURSIVE_T`'s initializer is all-zero (`sys/lock.h`:
 * `#define __LOCK_INITIALIZER_RECURSIVE ((_LOCK_RECURSIVE_T){0,0,0})`), so this file's static lock is
 * live the moment the image is loaded — including for any allocation that happens before `main` or
 * before a constructor runs. That is deliberate: Perfect Dark's second instance of this bug was an
 * init that ran too late (`gfx_citro3d_lin_lock` was only initialised inside renderer init, so
 * everything allocating before it used an uninitialised lock). There is no init step here that can be
 * ordered wrong.
 *
 * Tested with two threads churning the heap at once: clean with the lock, a corrupt free list within a
 * second without it (vault: turok/findings/3ds5b-linear-heap-lock-belongs-to-the-allocator).
 *
 * ★ WHAT THIS FILE DOES NOT COVER (seen and measured, deliberately out of scope):
 *   - `vramAlloc`/`vramFree` (libctru's VRAM heap, used by `C3D_TexInitVRAM` for render targets). It is
 *     the same kind of unlocked allocator, but every current caller is the main thread at init, so
 *     there is no concurrent caller to protect yet; wrap it the same way the day one appears.
 *   - LIFETIME discipline (the `tgfx_c3d.c` mesh table is allocated at record time with no consumer
 *     yet). Locking says nothing about how much is held; the linear rule for that is 3DS-5's budget
 *     note measured by the `[tgfx3ds] seam live: … linear=…KB total=…KB` instrument.
 */
#if defined(PLATFORM_3DS)

#include <3ds.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "turok_dev.h"

/* -------------------------------------------------------------------------------------------- */
/* the lock                                                                                      */
/* -------------------------------------------------------------------------------------------- */

/* Static, BSS-zero => already in the `__LOCK_INITIALIZER_RECURSIVE` state (see the header comment).
 * Recursive because libctro3d nests: `C3D_TexInitMipmap` allocates several times per call, and
 * `linearAlloc` itself reaches `linearMemAlign` inside the library. */
static RecursiveLock s_linLock;

void tgfx_linheap_lock(void)
{
    RecursiveLock_Lock(&s_linLock);
}

void tgfx_linheap_unlock(void)
{
    RecursiveLock_Unlock(&s_linLock);
}

/* -------------------------------------------------------------------------------------------- */
/* the link-time wrappers (strong form — covers every caller, incl. libcitro3d.a internals)       */
/* -------------------------------------------------------------------------------------------- */

extern void *__real_linearAlloc(size_t size);
extern void *__real_linearMemAlign(size_t size, size_t alignment);
extern void  __real_linearFree(void *p);

extern u32 __ctru_linear_heap, __ctru_linear_heap_size;

/* ★ TRIPWIRE. libctru's linear pool covers EXACTLY [__ctru_linear_heap, +__ctru_linear_heap_size),
 * so a pointer outside that range is not a small allocation — it is a heap that does not exist.
 * This port shipped exactly that bug: the boot split skipped svcControlMemory, __ctru_linear_heap
 * was 0, and the first texture landed on the program's own .text (0x00100000). Catch it here, at
 * the source, instead of three instructions later as a hang with no dump. */
static void linheap_tripwire(void *p)
{
    if (!p) return;
    /* size 0 means the split has not run yet (crt0 / libc-init callers). There is no declared extent
     * to be inside then and nothing can be broken by it, so there is nothing to catch. */
    if (__ctru_linear_heap_size == 0u) return;
    /* ★ A zero BASE with a non-zero size is the exact shape of the boot bug this guard exists for
     * (lin was never mapped -> pool at VA 0 -> the first texture landed on .text at 0x00100000).
     * Range membership alone CANNOT catch that: 0x100000 is genuinely inside [0, 0x292000). The base
     * has to be rejected on its own, or the guard misses the one bug it was written for. */
    if (__ctru_linear_heap == 0u ||
        (uintptr_t)p < (uintptr_t)__ctru_linear_heap ||
        (uintptr_t)p >= (uintptr_t)__ctru_linear_heap + __ctru_linear_heap_size)
        svcBreak(USERBREAK_PANIC);
}

void *__wrap_linearAlloc(size_t size)
{
    void *p;
    tgfx_linheap_lock();
    p = __real_linearAlloc(size);
    tgfx_linheap_unlock();
    linheap_tripwire(p);
    return p;
}

void *__wrap_linearMemAlign(size_t size, size_t alignment)
{
    void *p;
    tgfx_linheap_lock();
    p = __real_linearMemAlign(size, alignment);
    tgfx_linheap_unlock();
    linheap_tripwire(p);
    return p;
}

void __wrap_linearFree(void *p)
{
    tgfx_linheap_lock();
    __real_linearFree(p);
    tgfx_linheap_unlock();
}

#endif /* PLATFORM_3DS */
