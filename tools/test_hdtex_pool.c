/* test_hdtex_pool.c -- the texture packs' read buffers (port/src/common/08_hdtex.inc) allocate nothing per texture.
 *
 * Compiles the REAL reader / selection code (the .inc is #included below) twice by tools/test_hdtex_pool.sh:
 *   - PC mode: pthread reader, RGBA8 decode on the reader, top level 512;
 *   - fake-3DS mode (-DPLATFORM_3DS, the libctru calls below emulated with pthreads): chain as stored, top level 256
 *     (APT_CheckNew3DS answers Old 3DS), the pools from linearAlloc.
 * It writes two synthetic packs (hd_textures.pak: ETC1/ETC1A4 chains up to 512; n64_textures.pak: the five native
 * formats), opens them, registers a fake cart index, then, with a COUNTING ALLOCATOR interposed on the whole process
 * (malloc/calloc/realloc/free of every thread, libc's own included), drives N frames of draws that never keep an
 * image resident, so every draw re-reads its entry: reads, creates, the live option toggle and the stale drop.
 * Asserts: zero allocations and zero frees between open and shutdown, every read lands (no failure), every image
 * made carries the pack's bytes (3DS: the chain CRC; PC: the reference RGBA8 decode), and every slot is back in its
 * pool at the end. `wrongcart` as argv[2]: the cart-id guard refuses both packs (no read is ever queued).
 * Usage: test_hdtex_pool <dir> [wrongcart]. Prints PASS/FAIL lines; exit 1 on failure. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/stat.h>

/* ---- the counting allocator (interposes libc's for every caller in the process) ---------------------------- */
extern void *__libc_malloc(size_t);
extern void *__libc_calloc(size_t, size_t);
extern void *__libc_realloc(void *, size_t);
extern void  __libc_free(void *);
static atomic_int g_window, g_nmalloc, g_ncalloc, g_nrealloc, g_nfree, g_nlinalloc, g_nlinfree;
void *malloc(size_t n)            { if (atomic_load(&g_window)) atomic_fetch_add(&g_nmalloc, 1); return __libc_malloc(n); }
void *calloc(size_t a, size_t b)  { if (atomic_load(&g_window)) atomic_fetch_add(&g_ncalloc, 1); return __libc_calloc(a, b); }
void *realloc(void *p, size_t n)  { if (atomic_load(&g_window)) atomic_fetch_add(&g_nrealloc, 1); return __libc_realloc(p, n); }
void  free(void *p)               { if (p && atomic_load(&g_window)) atomic_fetch_add(&g_nfree, 1); __libc_free(p); }

/* ---- fake libctru (fake-3DS mode): what 08_hdtex.inc calls, on pthreads ------------------------------------ */
#ifdef PLATFORM_3DS
typedef int32_t s32;
typedef uint64_t u64;
typedef pthread_mutex_t LightLock;
typedef sem_t LightSemaphore;
typedef pthread_t *Thread;
#define CUR_THREAD_HANDLE 0
#define U64_MAX UINT64_MAX
static void LightLock_Init(LightLock *l) { pthread_mutex_init(l, NULL); }
static void LightLock_Lock(LightLock *l) { pthread_mutex_lock(l); }
static void LightLock_Unlock(LightLock *l) { pthread_mutex_unlock(l); }
static void LightSemaphore_Init(LightSemaphore *s, int16_t c, int16_t m) { (void) m; sem_init(s, 0, (unsigned) c); }
static void LightSemaphore_Acquire(LightSemaphore *s, int n) { while (n--) while (sem_wait(s) != 0) {} }
static void LightSemaphore_Release(LightSemaphore *s, int n) { while (n--) sem_post(s); }
static int  svcGetThreadPriority(s32 *p, int h) { (void) h; *p = 0x30; return 0; }
static int  APT_CheckNew3DS(bool *n3ds) { *n3ds = false; return 0; }
typedef struct { void (*fn)(void *); void *arg; } FakeEntry;
static pthread_t s_fake_thread; static FakeEntry s_fake_entry;
static void *fake_tramp(void *a) { FakeEntry *e = (FakeEntry *) a; e->fn(e->arg); return NULL; }
static Thread threadCreate(void (*fn)(void *), void *arg, size_t stack, int prio, int core, bool detached)
{
    (void) stack; (void) prio; (void) core; (void) detached;
    s_fake_entry.fn = fn; s_fake_entry.arg = arg;
    return pthread_create(&s_fake_thread, NULL, fake_tramp, &s_fake_entry) == 0 ? &s_fake_thread : NULL;
}
static void threadJoin(Thread t, u64 ns) { (void) ns; pthread_join(*t, NULL); }
static void threadFree(Thread t) { (void) t; }
static void *linearAlloc(size_t n) { atomic_fetch_add(&g_nlinalloc, 1); return __libc_malloc(n); }
static void  linearFree(void *p) { atomic_fetch_add(&g_nlinfree, 1); __libc_free(p); }
void turokLogf(const char *fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); fputc('\n', stderr); }
#else
void turokLogf(const char *fmt, ...) { (void) fmt; }
#endif

/* ---- the engine and backend seams the .inc calls ----------------------------------------------------------- */
#include "turok_hdtex.h"
int g_cfg_hdtex = 1, g_cfg_debug = 0, g_tgfx_tex_evictable;
static char s_dir[256];
void CTextureLoader__InvalidateTextureCache(void) {}
void CTextureLoader__EvictDecoded(int (*pick)(const void *, int, int)) { (void) pick; }
int turokFindDataFile(const char *name, char *out, size_t n)
{
    struct stat st;
    snprintf(out, n, "%s/%s", s_dir, name);
    return stat(out, &st) == 0;
}
static int s_made, s_bad_bytes, s_bad_shape;
static const TGfxHdImage *s_last_im;
TGfxTex tgfx_tex_lookup(uint64_t h) { (void) h; return TGFX_NULL; }   /* nothing stays resident: every draw re-reads */
int     tgfx_tex_alive(TGfxTex t) { (void) t; return 0; }
void    tgfx_tex_evict(TGfxTex t) { (void) t; }
static int check_image(const TGfxHdImage *im);
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t hash)
{
    (void) hash;
    if (!im) return TGFX_NULL;
    s_last_im = im;
    if (!check_image(im)) s_bad_bytes++;
    s_made++;
    return (TGfxTex) 1;
}

#include "../port/src/crc32.c"
#include "../port/src/common/08_hdtex.inc"

/* ---- synthetic packs ---------------------------------------------------------------------------------------- */
typedef struct { int set, bmp, pal, w, h, fmt, levels; } Spec;
/* HD: ETC1 (0) / ETC1A4 (1) chains; the 512 ones are skipped to 256 on the Old 3DS tier (crc256). */
static const Spec k_hd[] = {
    { 0, 0, 0, 512, 512, 0, 7 }, { 0, 1, 0, 256, 256, 1, 6 }, { 1, 0, 0, 512, 256, 1, 6 }, { 1, 0, 1, 64, 32, 0, 3 },
    { 2, 0, 0, 512, 512, 1, 7 }, { 3, 2, 0, 128, 128, 0, 5 }, { 4, 0, 0, 256, 512, 0, 6 }, { 5, 0, 0, 32, 32, 1, 3 },
    { 6, 0, 0, 512, 512, 0, 7 }, { 7, 1, 1, 256, 128, 1, 5 }, { 8, 0, 0, 16, 16, 0, 2 }, { 9, 0, 0, 512, 128, 0, 5 },
};
#define NHD ((int) (sizeof k_hd / sizeof k_hd[0]))
#define NBAKED 40
#ifdef PLATFORM_3DS
#define FRAME_US 300
#else
#define FRAME_US 2000                           /* the PC reader decodes 512 chains to RGBA8 (~ms each) */
#endif
#define NSETS 24
static Spec s_baked[NBAKED];
static uint8_t *s_hd_bytes, *s_baked_bytes;
uint8_t g_test_rom[NSETS * 64];                 /* the fake cart's texture sets live at g_test_rom + 64 * set */
#define rom g_test_rom     /* the files as written (data checks) */
static uint32_t lcg(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v & 0xFFFF); wr16(p + 2, v >> 16); }
static uint8_t *write_pack(const char *name, const char *magic, const Spec *sp, int n, uint32_t cart, uint32_t seed)
{
    uint32_t data_off = HD_HDR_BYTES + (uint32_t) n * HD_ENT_BYTES, off = data_off, total, i;
    uint8_t *f;
    char path[600];
    FILE *fp;
    for (i = 0, total = data_off; i < (uint32_t) n; i++) {
        uint32_t w = (uint32_t) sp[i].w, h = (uint32_t) sp[i].h; int k;
        for (k = 0; k < sp[i].levels; k++, w >>= 1, h >>= 1) total += hd_level_bytes(w, h, sp[i].fmt);
    }
    f = (uint8_t *) calloc(1, total);
    memcpy(f, magic, 8); wr32(f + 8, HD_VERSION); wr32(f + 12, (uint32_t) n); wr32(f + 16, HD_HDR_BYTES);
    wr32(f + 20, data_off); wr32(f + 24, total); wr32(f + 32, cart);
    for (i = 0; i < (uint32_t) n; i++) {
        uint8_t *e = f + HD_HDR_BYTES + i * HD_ENT_BYTES;
        uint32_t w = (uint32_t) sp[i].w, h = (uint32_t) sp[i].h, size = 0, tail = 0, j, wl = 0, hl = 0;
        int k;
        for (k = 0; k < sp[i].levels; k++, w >>= 1, h >>= 1) {
            if (!tail && w <= 256 && h <= 256) tail = size + 1;   /* first level <= 256: where crc256 starts */
            size += hd_level_bytes(w, h, sp[i].fmt);
        }
        for (j = 0; j < size; j++) f[off + j] = (uint8_t) lcg(&seed);
        while ((8u << wl) < (uint32_t) sp[i].w / 8u && wl < 3) wl++;
        while ((8u << hl) < (uint32_t) sp[i].h / 8u && hl < 3) hl++;
        wr16(e, (uint32_t) sp[i].set); e[2] = (uint8_t) sp[i].bmp; e[3] = (uint8_t) sp[i].pal;
        wr16(e + 4, (uint32_t) sp[i].w); wr16(e + 6, (uint32_t) sp[i].h); e[8] = (uint8_t) sp[i].fmt;
        e[9] = (uint8_t) sp[i].levels; e[10] = (uint8_t) (3 + wl); e[11] = (uint8_t) (3 + hl);
        wr32(e + 12, off); wr32(e + 16, size); wr32(e + 20, turokCrc32(f + off, size));
        wr32(e + 24, tail ? turokCrc32(f + off + tail - 1, size - (tail - 1)) : 0u);
        off += size;
    }
    wr32(f + 28, turokCrc32(f + HD_HDR_BYTES, (uint32_t) n * HD_ENT_BYTES));
    snprintf(path, sizeof path, "%s/%s", s_dir, name);
    fp = fopen(path, "wb");
    if (!fp || fwrite(f, 1, total, fp) != total) { perror(path); exit(2); }
    fclose(fp);
    return f;
}

/* The image handed to the backend is the pack's bytes for the entry being made (identified by its chain shape). */
static const HdPack *s_cur_pk;
static int s_cur_i;
#ifndef PLATFORM_3DS
static uint32_t s_ref[(512 * 512 * 4) / 3 + 4096];
#endif
static int check_image(const TGfxHdImage *im)
{
    const HdPack *pk = s_cur_pk;
    const HdEnt *e = &pk->ent[s_cur_i];
    const uint8_t *file = pk == &s_pk[PK_HD] ? s_hd_bytes : s_baked_bytes;
    uint32_t skip;
    const int top = hd_skip(e, &skip);
    if (im->w != (e->w >> top) || im->h != (e->h >> top) || im->levels != e->levels - top || im->bytes != e->size - skip) {
        s_bad_shape++;
        return 0;
    }
#ifdef PLATFORM_3DS
    return memcmp(im->data, file + e->off + skip, im->bytes) == 0;
#else
    {
        const uint32_t lw = (uint32_t) e->w >> top, lh = (uint32_t) e->h >> top;
        uint32_t off = 0, px = 0;
        int k;
        for (k = 0; k < e->levels - top; k++) {
            if (e->fmt <= 1) tgfx_etc1_decode(file + e->off + skip + off, s_ref + px, lw >> k, lh >> k, e->fmt);
            else c3d_decode_native(e->fmt, file + e->off + skip + off, s_ref + px, lw >> k, lh >> k);
            off += hd_level_bytes(lw >> k, lh >> k, e->fmt);
            px += (lw >> k) * (lh >> k);
        }
        return im->rgba == 1 && memcmp(im->data, s_ref, (size_t) px * 4) == 0;
    }
#endif
}

/* One draw of entry i: the selection seam with a wrong cart (it must refuse), else that pack's image directly (the
 * HD one only while the option is on), so every image made is known to belong to (pk, i). */
static void draw(int p, int i, int wrongcart)
{
    const Spec *sp = p == PK_HD ? &k_hd[i] : &s_baked[i];
    s_cur_pk = &s_pk[p]; s_cur_i = i;
    if (wrongcart) { if (turokHdTexture(rom + 64 * sp->set, sp->bmp, sp->pal) != TGFX_NULL) s_bad_shape++; return; }
    if (p == PK_HD && !g_turok_hd_active) return;
    hd_image(&s_pk[p], i);
}

static int fails;
static void check(int cond, const char *what)
{
    printf("%s  %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) fails++;
}

int main(int argc, char **argv)
{
    static uint8_t index[4 + 4 * (NSETS + 1)];
    const int wrongcart = argc > 2 && strcmp(argv[2], "wrongcart") == 0;
    uint32_t cart, seed = 12345u, s;
    int i, f, p, reads_before, frames = 0;
    char line[256];
    if (argc < 2) { fprintf(stderr, "usage: %s <dir> [wrongcart]\n", argv[0]); return 2; }
    snprintf(s_dir, sizeof s_dir, "%s", argv[1]);
    /* the fake cart's texture-set index: NSETS sets, 64 bytes apart (big-endian offsets, as the cart stores them) */
    index[0] = 0; index[1] = 0; index[2] = 0; index[3] = NSETS;
    for (s = 0; s <= NSETS; s++) { index[4 + 4 * s + 2] = (uint8_t) ((s * 64) >> 8); index[4 + 4 * s + 3] = (uint8_t) (s * 64); }
    cart = turokCrc32(index, sizeof index);
    for (i = 0; i < NBAKED; i++) {
        static const int dims[4][2] = { { 8, 8 }, { 16, 16 }, { 32, 32 }, { 64, 32 } };
        const int d = (int) (lcg(&seed) % 4u);
        s_baked[i].set = i / 2; s_baked[i].bmp = i % 2; s_baked[i].pal = 0;
        s_baked[i].w = dims[d][0]; s_baked[i].h = dims[d][1];
        s_baked[i].fmt = 2 + i % 5; s_baked[i].levels = d == 3 ? 3 : d + 1;
    }
    s_hd_bytes = write_pack("hd_textures.pak", "TRKHDPK1", k_hd, NHD, cart, 777u);
    s_baked_bytes = write_pack("n64_textures.pak", "TRKN64PK", s_baked, NBAKED, cart, 999u);
    if (wrongcart) index[7] ^= 1;                      /* another cart: its index CRC differs */

    turokHdInit();
    turokHdRegisterTextureSets(index, rom);
    check(s_pk[PK_HD].fp && s_pk[PK_BAKED].fp, "both packs open");
#ifdef HD_POOL_ALIGN
    for (p = 0; p < PK_N; p++) {
        const HdPack *pk = &s_pk[p];
        uint32_t want = 0;
        for (i = 0; i < pk->nent; i++) {
            uint32_t skip, px = 0; int k; const int top = hd_skip(&pk->ent[i], &skip);
            for (k = 0; k < pk->ent[i].levels - top; k++) px += ((uint32_t) (pk->ent[i].w >> top) >> k) * ((uint32_t) (pk->ent[i].h >> top) >> k);
#ifdef PLATFORM_3DS
            px = (pk->ent[i].size - skip + 3u) / 4u;
#endif
            if (px * 4u > want) want = px * 4u;
        }
        want = (want + 127u) & ~127u;
        snprintf(line, sizeof line, "%s pool: %d slots x %u bytes (want %d x %u, top %d), %u KB, all free",
                 pk->name, pk->nslot, (unsigned) pk->slot, pk->maxpend, (unsigned) want, s_hd_top_cap, (unsigned) (pk->pool_bytes >> 10));
        check(pk->nslot == pk->maxpend && pk->slot >= want && pk->slot < want + 128u
              && pk->slotfree == (pk->nslot >= 32 ? 0xFFFFFFFFu : (1u << pk->nslot) - 1u), line);
    }
#endif

    /* ---- the counted window: open is done; from here on nothing may allocate ---- */
    atomic_store(&g_nmalloc, 0); atomic_store(&g_ncalloc, 0); atomic_store(&g_nrealloc, 0); atomic_store(&g_nfree, 0);
    atomic_store(&g_nlinalloc, 0); atomic_store(&g_nlinfree, 0);
    atomic_store(&g_window, 1);
    {   /* the counter itself works (called through volatile pointers: the compiler may not elide the pair) */
        void *(*volatile m)(size_t) = malloc;
        void (*volatile fr)(void *) = free;
        fr(m(16));
    }
    check(atomic_load(&g_nmalloc) == 1 && atomic_load(&g_nfree) == 1, "counting allocator sees a malloc/free in the window");
    atomic_store(&g_nmalloc, 0); atomic_store(&g_nfree, 0);

    for (f = 0; f < 900; f++, frames++) {
        const int quiet = f >= 400 && f < 720;          /* no draws: READY buffers age out (HD_STALE_FRAMES) */
        if (f == 150 || f == 260) turokHdSetEnabled(0);   /* the live option toggle drops the HD pack's reads */
        if (f == 160 || f == 270) turokHdSetEnabled(1);
        if (!quiet) {
            for (i = 0; i < NHD; i++) draw(PK_HD, i, wrongcart);
            if (f != 399)                                   /* f 399: HD reads queued, then left to land unused */
                for (i = 0; i < NBAKED; i++) draw(PK_BAKED, i, wrongcart);
        }
        turokHdFrame();
        usleep(FRAME_US);
    }
    reads_before = (int) (s_pk[PK_HD].n_read + s_pk[PK_BAKED].n_read);
    /* drain: draw until nothing is pending */
    for (f = 0; f < 4000 && (s_pk[PK_HD].pending || s_pk[PK_BAKED].pending); f++, frames++) {
        for (p = 0; p < PK_N; p++) {
            HdPack *pk = &s_pk[p];
            for (i = 0; i < pk->nent; i++)
                if (pk->state[i] == HD_READY) { s_cur_pk = pk; s_cur_i = i; hd_image(pk, i); }
        }
        turokHdFrame();
        usleep(300);
    }
    atomic_store(&g_window, 0);

    snprintf(line, sizeof line, "%d frames: %u + %u reads, %d images made, %u + %u stale, %u + %u failed",
             frames, s_pk[PK_HD].n_read, s_pk[PK_BAKED].n_read, s_made, s_pk[PK_HD].n_stale, s_pk[PK_BAKED].n_stale,
             s_pk[PK_HD].n_fail, s_pk[PK_BAKED].n_fail);
    if (wrongcart) {
        check(reads_before == 0 && s_made == 0 && !turokN64PackInstalled(), "wrong cart: no read queued, no image made, baked pack not installed");
    } else {
        check(reads_before > 300 && s_made > 300 && s_pk[PK_HD].n_stale > 0, line);
        check(s_pk[PK_HD].n_fail == 0 && s_pk[PK_BAKED].n_fail == 0, "no read failed (short read / CRC)");
        check(s_bad_bytes == 0 && s_bad_shape == 0, "every image made carries the pack's bytes for its entry");
    }
    snprintf(line, sizeof line, "allocations in the window: malloc %d calloc %d realloc %d free %d linearAlloc %d linearFree %d (want all 0)",
             atomic_load(&g_nmalloc), atomic_load(&g_ncalloc), atomic_load(&g_nrealloc), atomic_load(&g_nfree),
             atomic_load(&g_nlinalloc), atomic_load(&g_nlinfree));
    check(!atomic_load(&g_nmalloc) && !atomic_load(&g_ncalloc) && !atomic_load(&g_nrealloc) && !atomic_load(&g_nfree)
          && !atomic_load(&g_nlinalloc) && !atomic_load(&g_nlinfree), line);
    check(s_pk[PK_HD].pending == 0 && s_pk[PK_BAKED].pending == 0, "nothing pending after the drain");
#ifdef HD_POOL_ALIGN
    for (p = 0; p < PK_N; p++) {
        const HdPack *pk = &s_pk[p];
        int held = 0;
        for (i = 0; i < pk->nent; i++) held += pk->slotix[i] >= 0;
        snprintf(line, sizeof line, "%s: every slot back in the pool (mask %08x, entries holding one %d)", pk->name,
                 (unsigned) pk->slotfree, held);
        check(held == 0 && pk->slotfree == (pk->nslot >= 32 ? 0xFFFFFFFFu : (1u << pk->nslot) - 1u), line);
    }
#endif
    turokHdShutdown();
#ifdef PLATFORM_3DS
    check(atomic_load(&g_nlinfree) == 2, "shutdown gives both pools back to the linear heap");
#endif
    printf("test_hdtex_pool (%s%s): %s\n",
#ifdef PLATFORM_3DS
           "fake-3DS",
#else
           "PC",
#endif
           wrongcart ? ", wrong cart" : "", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
