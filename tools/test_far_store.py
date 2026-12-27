#!/usr/bin/env python3
"""The far store's memory (src/PR/tengine/cart.c): the REAL CCartCache__FarStoreBlock and what it calls, compiled on the host with
a stubbed cache. A block built while peeking lives in the heap, whichever cache entry its decompress callback allocates
through (CScene__DecompressGridSection names the collision's): one from the cache's pool ends in free() on the console.
Exit 0 and "test_far_store: PASS" when clean."""
import subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/cart.c").read_text(encoding="latin-1")
def cut(a, b):
    i = src.index(a); return src[i:src.index(b, i) + len(b)]
parts = [cut("void*	CCacheEntry__DoAllocDataForReplacement(", "\n}\n"), cut("void CCacheEntry__DeallocAndReplaceData(", "\n}\n"),
         cut("static struct\n{\n	CCacheEntry		ce;", "s_farStoreDecodeFrame = (DWORD) -1;\n"),
         cut("static void CCartCache__FarStoreFree(", "\n}\n"), cut("static __attribute__((noinline)) CCacheEntry *CCartCache__FarStoreBlock(", "\n}\n")]
prog = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int DWORD; typedef int BOOL; typedef unsigned char ROMAddress;
#define TRUE 1
#define FALSE 0
typedef struct CCacheEntry_t { void *m_pData; DWORD m_DataLength; ROMAddress *m_rpAddress; DWORD m_rLength; void *m_pOwner; } CCacheEntry;
typedef void (*pfnCACHENOTIFY)(void *, CCacheEntry **);
#define FARVIS_STORE_SLOTS 3
#define FARVIS_STORE_BYTES 4096
#define CACHE_BLOCK_VERSION_MASK 0
#define CART_ROM_BYTES(a) rom
static unsigned char rom[4096], pool[65536]; static int pool_at, bad, heap_n; static void *heap[64];
static BOOL g_cartPeekOnly; static DWORD frame_number;
#define CART_PEEKING() (g_cartPeekOnly)
#define CCacheEntry__ResetAge(e) ((void) 0)
static void *CCartCache__Alloc(void *o, DWORD n, BOOL t) { (void) o; (void) t; pool_at += 512; return pool + pool_at - 512; }
#define DEALLOC(p) ((void) 0)
static void tgfx_owner_release(void *e) { (void) e; }
static void *h_malloc(size_t n) { void *p = malloc(n); heap[heap_n++] = p; return p; }
static void h_free(void *p) { int i; if (!p) return; for (i = 0; i < heap_n; i++) if (heap[i] == p) { heap[i] = heap[--heap_n]; free(p); return; } bad++; }
#define malloc h_malloc
#define free h_free
%s
static CCacheEntry collision = { 0, 0, 0, 0, &collision };       /* a block of the cache */
static void through_other(void *n, CCacheEntry **t) { void *p = CCacheEntry__DoAllocDataForReplacement(&collision, 600, FALSE); (void) n; CCacheEntry__DeallocAndReplaceData(*t, p, 600); }
static void through_own(void *n, CCacheEntry **t) { void *p = CCacheEntry__DoAllocDataForReplacement(*t, 600, FALSE); (void) n; CCacheEntry__DeallocAndReplaceData(*t, p, 600); }
int main(void) { int i, k;
  g_cartPeekOnly = TRUE;
  for (k = 0; k < 2; k++) for (i = 0; i < 12; i++) { CCacheEntry *t = NULL; frame_number++;
    t = CCartCache__FarStoreBlock(NULL, k ? through_other : through_own, &t, rom + 16 * i, 100);
    if (!t || !t->m_pData || t->m_DataLength != 600) { printf("no block\n"); return 1; } }
  printf("freed outside the heap: %%d, taken from the cache's pool: %%d\n", bad, pool_at);
  if (bad || pool_at || heap_n != FARVIS_STORE_SLOTS) return 1;
  g_cartPeekOnly = FALSE;
  if (CCacheEntry__DoAllocDataForReplacement(&collision, 600, FALSE) != pool) { printf("a cache block does not come from the pool\n"); return 1; }
  return 0; }
""" % "\n".join(parts)
with tempfile.TemporaryDirectory(prefix="farstore.") as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["gcc", "-std=gnu11", "-w", "-fno-builtin", "-m32", d + "/t.c", "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode == 0:
        r = subprocess.run([d + "/t"], capture_output=True, text=True)
print(r.stdout + r.stderr[-2000:], end="")
print("test_far_store: %s" % ("PASS" if r.returncode == 0 else "FAIL"))
sys.exit(1 if r.returncode else 0)
