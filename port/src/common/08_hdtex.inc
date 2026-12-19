/* === 08_hdtex.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The texture packs: lookup by cart identity, a reader thread, GPU images at the next use.
 * Two packs, one reader, one selection rule (an HD entry, else a baked entry, else the raw N64 decode):
 *  - PK_HD    hd_textures.pak  (tools/hd/build_hd_pack.py): third-party HD art, ETC1/ETC1A4; the player option
 *             (`hdtex 1`) layers it over everything else;
 *  - PK_BAKED n64_textures.pak (tools/hd/build_n64_pack.py): every cart texture pre-converted from the user's own
 *             ROM to the GPU's formats (ETC1/ETC1A4 where a perceptual gate passes, else lossless native) with a
 *             Gaussian mip chain; used whenever installed, in both option states (the "n64 textures" set).
 * The raw decode (textload.c) stays the never-blank fallback: a texture whose entry is not read yet, a texture
 * neither pack has, or no pack at all.
 * HD design and measurements: run-data/hd_textures_2026-12-18/finding.md. Baked pack: run-data/texture_prebake_2026-12-18.
 *
 * Threads and ownership (CLAUDE.md 9c P4/P5):
 *  - main thread: lookup, queueing, GPU image creation (backends are single-owner), the per-frame pump;
 *  - reader thread: fseek + fread of one entry at a time into a buffer of the pack's read pool (PC: and its
 *    decode to RGBA8), nothing else. No floats (R1 does not apply), no GPU calls, no engine state. Lower priority
 *    than the main thread on the 3DS, so it issues its reads while the main thread waits on the GPU/VBlank;
 *  - everything shared (queue, per-entry state, the pools' free masks) is under s_hd_lock; a READY buffer belongs
 *    to the main thread from the moment it takes it until it hands the buffer back after the image is made.
 * Bounds, per pack: at most `nslot` (<= `maxpend`) entries queued, being read or waiting (HD: 8, one entry <= 87 KB
 * at the 256 tier, <= 342 KB at 512; baked: 32, one entry <= 11 KB in today's pack); a buffer nobody drew for
 * HD_STALE_FRAMES is dropped; at most `maxmake` GPU images per frame (the rest wait a frame, drawing what they
 * drew before). Failures are terminal per entry: that texture keeps the next source down for the rest of the run.
 * Every request is eventually served (the pump owns the retries, not the caller): the engine keeps the image a
 * draw returned and asks again only when that image dies, so a request refused for lack of a read slot is kept
 * (`want_at`) and queued by the pump when a slot frees, and a finished read is handed back to its texture (its
 * current image evicted, so the next draw asks again) at most `maxmake` per pack per frame, the rest at later
 * frames. Without that, which textures ever got their pack image was decided by the reader's timing in the
 * first frames of a view (run-data/hdtex_wrong_image_2026-12-19).
 * Memory: the read buffers are one block per pack, sized from the pack index at open (the pack read buffers,
 * below); nothing is allocated or freed per texture on either thread.
 */
#include "turok_hdtex.h"

#ifdef PLATFORM_3DS
#include <3ds.h>
#else
#include <pthread.h>
#include "tgfx_etc1.h"
#include "tgfx_pica_tile.h"
#endif

extern int  g_cfg_hdtex, g_cfg_debug;
extern void CTextureLoader__InvalidateTextureCache(void);
extern void CTextureLoader__EvictDecoded(int (*pick)(const void *setId, int nBitmap, int nPalette));
extern int  turokFindDataFile(const char *name, char *out, size_t n);
extern void plat3dsBootLog(const char *msg);

#define HD_VERSION            1u
#define HD_HDR_BYTES          36u
#define HD_ENT_BYTES          28u
#define HD_QUEUE              40            /* >= the sum of the packs' maxpend */
#define HD_STALE_FRAMES       300u
#define HD_WANT_FRAMES        60u           /* a refused request older than this is handed back to its texture */
#define HD_SET_SLOTS          4096          /* power of two, > 2x the cart's 1033 sets */
#define PK_HD                 0
#define PK_BAKED              1
#define PK_N                  2
/* TUROK_N64PACK_SYNC=1 (a measurement arm, default 0): a baked entry nobody has read yet is read on the MAIN thread at
 * its first use, through its own FILE handle, so the first draw is the baked image instead of a runtime decode. It
 * trades the decode's CPU for a small blocking read (P5: an exception that needs a device measurement first:
 * run-data/texture_prebake_2026-12-18/DEVICE_PLAN.md). The HD pack is always read by the reader thread. */
#ifndef TUROK_N64PACK_SYNC
#define TUROK_N64PACK_SYNC 0
#endif

/* Per-entry state. Plain defines, and a semaphore rather than a LightEvent below: an enum-typed argument
 * would add this TU to the 3DS link's enum-size warnings. */
#define HD_IDLE     0
#define HD_QUEUED   1
#define HD_LOADING  2
#define HD_READY    3
#define HD_FAILED   4

typedef struct {
    uint16_t set; uint8_t bmp, pal;
    uint16_t w, h; uint8_t fmt, levels;      /* fmt: 0 ETC1, 1 ETC1A4, 2 RGBA5551, 3 LA8, 4 LA4, 5 L8, 6 RGBA8 */
    uint8_t  n64_wlog2, n64_hlog2;
    uint32_t off, size, crc, crc256;
} HdEnt;

typedef struct {
    const char *file, *magic, *name;
    int         maxfmt, maxpend, maxmake;
    uint8_t     tag[4];                      /* registry-key tag: the two packs never share a GPU image */
    FILE       *fp;
    FILE       *fp_sync;                     /* TUROK_N64PACK_SYNC: the main thread's own handle (never the reader's) */
    uint32_t    cart_crc;                    /* the cart the pack's set numbers belong to */
    int         cart_ok;                     /* turokHdRegisterTextureSets matched it to the running cart */
    HdEnt      *ent;
    int         nent;
    uint8_t    *state, *fresh;               /* fresh: READY since the last frame pump */
    int8_t     *slotix;                      /* LOADING/READY: the pool slot holding the entry's bytes, else -1 */
    uint32_t   *ready_at;
    uint32_t   *want_at;                     /* IDLE entry refused a read slot: frame + 1 of the request, else 0
                                              * (the second half of the ready_at block: no allocation of its own) */
    int         nwant;                       /* entries with want_at set */
    /* the pack read buffers (hd_pool_open): one block, allocated once */
    uint8_t    *pool;                        /* nslot reader slots, then the synchronous slot and the raw scratch */
    uint32_t    pool_bytes, slot, rawmax;    /* slot: the largest read at the active tier (PC: its RGBA8 decode) */
    int         nslot;                       /* reader slots = the pending cap actually used (<= maxpend) */
    uint32_t    slotfree;                    /* bit k set: reader slot k is free */
    uint8_t    *sync_buf;                    /* TUROK_N64PACK_SYNC: the main thread's own slot */
    uint8_t    *scratch, *scratch_sync;      /* PC: the raw chain before its decode (reader's, main thread's) */
    int16_t    *set_first;                   /* per cart set: first pack entry, -1 = none */
    uint8_t    *set_count;
    int         nsets_alloc;
    int         pending, creates;
    unsigned    n_read, n_fail, n_made, n_stale;
    uint32_t    made_bytes;                  /* GPU bytes of the images made (3DS: what they cost in the pool) */
} HdPack;

int g_turok_hd_active;                       /* the HD option is on and the HD pack is usable */
int g_turok_pack_active;                     /* any pack can answer: the one test textload.c makes */

/* HD maxmake 2: a made HD image costs ~1 ms (256 tier) on the Old 3DS main thread; at 4 a frame reached 6-10 ms of them
 * (run-data/hd_textures_device_2026-12-18). Baked images are 2-11 KB copies. */
static HdPack s_pk[PK_N] = {
    { "hd_textures.pak",  "TRKHDPK1", "hd",    1, 8,  2,  { 'H', 'D', 'T', 'X' } },
    { "n64_textures.pak", "TRKN64PK", "baked", 6, 32, 16, { 'N', '6', '4', 'B' } },
};
static int       s_hd_top_cap = 512;           /* largest level side a draw may use (Old 3DS: 256) */
static uint32_t  s_hd_frame;
static int       s_hd_ready_new;
/* ROM address of a texture set -> its index in the cart's texture-set list (one cart, both packs). */
static uintptr_t s_hd_set_rp[HD_SET_SLOTS];
static int16_t   s_hd_set_ix[HD_SET_SLOTS];
static int       s_hd_nsets;
static int       s_hd_queue[HD_QUEUE];        /* pack << 16 | entry */
static int       s_hd_qhead, s_hd_qn, s_hd_quit, s_hd_thread_on;

#ifdef PLATFORM_3DS
static LightLock      s_hd_lock;
static LightSemaphore s_hd_wake;            /* one token per queued read, and one for the quit request */
static Thread         s_hd_thread;
#define HD_LOCK()    LightLock_Lock(&s_hd_lock)
#define HD_UNLOCK()  LightLock_Unlock(&s_hd_lock)
#else
static pthread_mutex_t s_hd_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  s_hd_wake = PTHREAD_COND_INITIALIZER;
static pthread_t       s_hd_thread;
#define HD_LOCK()    pthread_mutex_lock(&s_hd_lock)
#define HD_UNLOCK()  pthread_mutex_unlock(&s_hd_lock)
#endif

static void hd_log(const char *s)
{
#ifdef PLATFORM_3DS
    plat3dsBootLog(s);
#else
    fprintf(stderr, "%s\n", s);
#endif
}

static int hd_any_open(void) { return s_pk[PK_HD].fp || s_pk[PK_BAKED].fp; }
static void hd_update_active(void)
{
    g_turok_hd_active = (g_cfg_hdtex && s_pk[PK_HD].fp) ? 1 : 0;
    g_turok_pack_active = g_turok_hd_active || s_pk[PK_BAKED].fp;
}

static uint32_t rd16(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | (rd16(p + 2) << 16); }

/* CRC-32 (zlib's), table-driven: the reader checks every entry it loads (P5: a short or corrupt read
 * must not become a texture). */
static uint32_t s_hd_crc_tab[256];
static void hd_crc_init(void)
{
    uint32_t i, c;
    int k;
    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        s_hd_crc_tab[i] = c;
    }
}
static uint32_t hd_crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu, i;
    for (i = 0; i < n; i++) c = s_hd_crc_tab[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

/* Bits per texel of an entry format (ETC1 4, ETC1A4 8, RGBA5551/LA8 16, LA4/L8 8, RGBA8 32). */
static uint32_t hd_fmt_bits(int fmt)
{
    static const uint8_t bits[7] = { 4, 8, 16, 16, 8, 8, 32 };
    return (fmt >= 0 && fmt < 7) ? bits[fmt] : 0u;
}
static uint32_t hd_level_bytes(uint32_t w, uint32_t h, int fmt) { return w * h * hd_fmt_bits(fmt) / 8u; }

/* Levels a draw skips so the largest side is <= s_hd_top_cap, and the bytes they take. */
static int hd_skip(const HdEnt *e, uint32_t *skip_bytes)
{
    uint32_t w = e->w, h = e->h, b = 0;
    int k = 0;
    while ((int) (w > h ? w : h) > s_hd_top_cap && k < e->levels - 1) {
        b += hd_level_bytes(w, h, e->fmt);
        w >>= 1; h >>= 1; k++;
    }
    *skip_bytes = b;
    return k;
}

/* ------------------------------------------------------------------ pack read buffers
 * One seam for both packs: every entry read lands in a slot of its pack's pool, allocated ONCE when the pack opens
 * (hd_pool_open) and freed at shutdown. Nothing is allocated or freed per texture on the reader or the main thread.
 * Class: per-use allocation on a fixed-size heap. The old reader malloc'd each entry (up to 87 KB at the 256 tier,
 * 342 KB at 512) and the main thread freed it after the upload; on the Old 3DS, whose malloc heap is a fixed 10 MiB
 * that must still hold the updater's contiguous 4 MiB at the title screen, that churn cut the largest free block
 * from 4.0 MB to 1.9 MB (256) and 0.17 MB (512) (run-data/hd_textures_device_2026-12-18, run-data/hdtex_read_pool_2026-12-18).
 *  - slot: the pack's largest read at the active tier (PC: the RGBA8 decode of it), rounded up to 128 bytes;
 *  - nslot: the pack's maxpend, fewer if that passes HD_POOL_BUDGET (at least 1). It IS the pending cap, so a read
 *    taken off the queue always finds a free slot;
 *  - the TUROK_N64PACK_SYNC arm's main-thread read has one slot of its own; the PC's raw reads one scratch each;
 *  - 3DS: from the linear heap, not the malloc heap. The malloc heap is the scarce one (Old 3DS: 10 MiB, ~2.9 MB used,
 *    largest free 4.0 MB with the updater needing 4 MiB of it); the linear heap has >= 20 MB free at the 256 tier and
 *    the texture pool peaks at 4.9 MB of its 16.2 MB budget (9.7 MB at 512). Taken before the first frame, the pools
 *    lower that budget by their size (Old 3DS, today's packs: HD 8 x 87424 + baked 32 x 10880 = 1023 KB).
 * Budget per pack: 1 MiB at the 256 tier, 3 MiB at 512 (New 3DS: HD 8 x 349568 = 2.7 MB); PC 16 MiB (RGBA8). */
#ifdef PLATFORM_3DS
#define HD_POOL_BUDGET(cap)   ((cap) <= 256 ? (1u << 20) : (3u << 20))
#define HD_POOL_ALLOC(n)      linearAlloc(n)
#define HD_POOL_FREE(p)       linearFree(p)
#else
#define HD_POOL_BUDGET(cap)   (16u << 20)
#define HD_POOL_ALLOC(n)      malloc(n)
#define HD_POOL_FREE(p)       free(p)
#endif
#define HD_POOL_ALIGN         128u
#define HD_POOL_MAXSLOT       32                 /* the free mask's width */

static uint8_t *hd_slot_ptr(const HdPack *pk, int k) { return pk->pool + (uint32_t) k * pk->slot; }
/* Under s_hd_lock. -1 when every slot is out (cannot happen while pending <= nslot; handled anyway). */
static int hd_slot_take(HdPack *pk)
{
    int k;
    for (k = 0; k < pk->nslot; k++)
        if (pk->slotfree & (1u << k)) { pk->slotfree &= ~(1u << k); return k; }
    return -1;
}
static void hd_slot_put(HdPack *pk, int k) { if (k >= 0) pk->slotfree |= 1u << k; }

/* ------------------------------------------------------------------ reader thread */
/* Read and check one entry through `fp` (the reader's handle, or the synchronous one) into `dst`: the chain as
 * stored (3DS) or, read into `scratch`, decoded to RGBA8 (PC). 0 on a short read or a CRC mismatch. Touches no
 * shared state. */
static int hd_load(const HdPack *pk, int i, FILE *fp, uint8_t *dst, uint8_t *scratch, uint32_t *nbytes)
{
    const HdEnt *e = &pk->ent[i];
    uint32_t skip, n;
    uint8_t *raw;
    int ok = 0;
    hd_skip(e, &skip);
    n = e->size - skip;
    *nbytes = n;
#ifdef PLATFORM_3DS
    raw = dst;
    (void) scratch;
#else
    raw = scratch;
#endif
    /* crc covers the whole chain, crc256 the tail from the first level <= 256 (the only skip there is). */
    if (n <= pk->rawmax && fseek(fp, (long) (e->off + skip), SEEK_SET) == 0 && fread(raw, 1, n, fp) == n)
        ok = hd_crc32(raw, n) == (skip ? e->crc256 : e->crc);
#ifndef PLATFORM_3DS
    if (ok) {   /* the GL backend uploads RGBA8: decode the levels here, off the main thread (~4 ms per 512 chain) */
        const int top = hd_skip(e, &skip), nlev = e->levels - top;
        const uint32_t lw = (uint32_t) e->w >> top, lh = (uint32_t) e->h >> top;
        uint32_t off = 0, px = 0, *rgba = (uint32_t *) dst;   /* a slot holds the largest decode (hd_pool_open) */
        int k;
        for (k = 0, px = 0; ok && k < nlev; k++) {
            if (e->fmt <= 1)
                tgfx_etc1_decode(raw + off, rgba + px, lw >> k, lh >> k, e->fmt);
            else
                ok = c3d_decode_native(e->fmt, raw + off, rgba + px, lw >> k, lh >> k);
            off += hd_level_bytes(lw >> k, lh >> k, e->fmt);
            px += (lw >> k) * (lh >> k);
        }
    }
#endif
    return ok;
}

static void hd_read_one(HdPack *pk, int i, int k)
{
    const HdEnt *e = &pk->ent[i];
    uint32_t n;
    const int ok = hd_load(pk, i, pk->fp, hd_slot_ptr(pk, k), pk->scratch, &n);
    HD_LOCK();
    if (ok && pk->state[i] == HD_LOADING) {
        pk->slotix[i] = (int8_t) k; k = -1;
        pk->state[i] = HD_READY;
        pk->fresh[i] = 1;
        s_hd_ready_new = 1;
        pk->n_read++;
    } else if (!ok) {
        pk->state[i] = HD_FAILED;
        pk->pending--;
        pk->n_fail++;
    } else {
        pk->pending--;                             /* cancelled while reading (option turned off) */
    }
    hd_slot_put(pk, k);                            /* a failed or cancelled read gives its slot back */
    HD_UNLOCK();
    if (!ok && pk->n_fail == 1) {
        char line[128];
        snprintf(line, sizeof line, "[hdtex] %s read failed: set %u bmp %u pal %u (%u bytes) - next source stays",
                 pk->name, (unsigned) e->set, (unsigned) e->bmp, (unsigned) e->pal, (unsigned) n);
        hd_log(line);
    }
}

#ifdef PLATFORM_3DS
static void hd_worker(void *arg)
#else
static void *hd_worker(void *arg)
#endif
{
    (void) arg;
    for (;;) {
        int q, i, k = -1;
        HdPack *pk;
#ifdef PLATFORM_3DS
        LightSemaphore_Acquire(&s_hd_wake, 1);
        HD_LOCK();
#else
        HD_LOCK();
        while (!s_hd_quit && s_hd_qn == 0) pthread_cond_wait(&s_hd_wake, &s_hd_lock);
#endif
        if (s_hd_quit) { HD_UNLOCK(); break; }
        if (s_hd_qn == 0) { HD_UNLOCK(); continue; }   /* the token of a read the option switch cancelled */
        q = s_hd_queue[s_hd_qhead];
        s_hd_qhead = (s_hd_qhead + 1) % HD_QUEUE;
        s_hd_qn--;
        pk = &s_pk[q >> 16];
        i = q & 0xFFFF;
        if (pk->state[i] == HD_QUEUED && (k = hd_slot_take(pk)) >= 0) {
            pk->state[i] = HD_LOADING;
        } else {
            if (pk->state[i] == HD_QUEUED) {         /* no slot (cannot happen while pending <= nslot): the pump re-queues it */
                pk->state[i] = HD_IDLE; pk->pending--;
                if (!pk->want_at[i]) { pk->want_at[i] = s_hd_frame + 1u; pk->nwant++; }
            }
            i = -1;
        }
        HD_UNLOCK();
        if (i >= 0) hd_read_one(pk, i, k);
    }
#ifndef PLATFORM_3DS
    return NULL;
#endif
}

/* ------------------------------------------------------------------ open / close */
static void hd_free_index(HdPack *pk)
{
    free(pk->ent); free(pk->state); free(pk->fresh); free(pk->slotix); free(pk->ready_at);
    pk->ent = NULL; pk->state = NULL; pk->fresh = NULL; pk->slotix = NULL; pk->ready_at = NULL; pk->want_at = NULL;
    pk->nent = 0; pk->nwant = 0;
}

static void hd_pool_close(HdPack *pk)
{
    if (pk->pool) HD_POOL_FREE(pk->pool);
    pk->pool = pk->sync_buf = pk->scratch = pk->scratch_sync = NULL;
    pk->pool_bytes = pk->slot = pk->rawmax = 0;
    pk->nslot = 0;
    pk->slotfree = 0;
}

/* The pack read buffers, sized from the index at the active tier (s_hd_top_cap is final). 0 = no memory. */
static int hd_pool_open(HdPack *pk)
{
    char line[192];
    uint32_t rawmax = 0, outmax = 0, slot, budget = HD_POOL_BUDGET(s_hd_top_cap), bytes, scratch = 0;
    int i, nslot, sync = pk->fp_sync != NULL;
    uint8_t *p;
    for (i = 0; i < pk->nent; i++) {
        const HdEnt *e = &pk->ent[i];
        uint32_t skip, n, px = 0, lw, lh;
        const int top = hd_skip(e, &skip);
        int k;
        n = e->size - skip;
        if (n > rawmax) rawmax = n;
        lw = (uint32_t) e->w >> top; lh = (uint32_t) e->h >> top;
        for (k = 0; k < e->levels - top; k++) px += (lw >> k) * (lh >> k);
        if (px * 4u > outmax) outmax = px * 4u;
    }
#ifdef PLATFORM_3DS
    outmax = rawmax;                               /* the chain is uploaded as stored */
#else
    scratch = (rawmax + HD_POOL_ALIGN - 1u) & ~(HD_POOL_ALIGN - 1u);
#endif
    slot = (outmax + HD_POOL_ALIGN - 1u) & ~(HD_POOL_ALIGN - 1u);
    nslot = pk->maxpend < HD_POOL_MAXSLOT ? pk->maxpend : HD_POOL_MAXSLOT;
    if (slot && (uint32_t) nslot * slot > budget) nslot = (int) (budget / slot);
    if (nslot < 1) nslot = 1;
    bytes = ((uint32_t) nslot + (uint32_t) sync) * slot + scratch * (1u + (uint32_t) sync);
    p = (uint8_t *) HD_POOL_ALLOC(bytes);
    if (!p) {
        snprintf(line, sizeof line, "[hdtex] %s: no memory for the read buffers (%u KB) - %s textures off",
                 pk->file, (unsigned) (bytes >> 10), pk->name);
        hd_log(line);
        return 0;
    }
    pk->pool = p; pk->pool_bytes = bytes; pk->slot = slot; pk->rawmax = rawmax; pk->nslot = nslot;
    pk->slotfree = nslot >= 32 ? 0xFFFFFFFFu : (1u << nslot) - 1u;
    p += (uint32_t) nslot * slot;
    if (sync) { pk->sync_buf = p; p += slot; }
    if (scratch) {
        pk->scratch = p; p += scratch;
        if (sync) pk->scratch_sync = p;
    }
    snprintf(line, sizeof line, "[hdtex] %s read buffers: %d x %u bytes%s = %u KB (%s), largest read %u bytes",
             pk->name, nslot, (unsigned) slot, sync ? " + sync" : "", (unsigned) (bytes >> 10),
#ifdef PLATFORM_3DS
             "linear heap",
#else
             "malloc, once",
#endif
             (unsigned) rawmax);
    hd_log(line);
    return 1;
}

static int hd_open(HdPack *pk)
{
    char path[512], line[160];
    uint8_t hdr[HD_HDR_BYTES], *idx = NULL;
    uint32_t count, index_off, data_off, file_size, index_crc;
    long end;
    int i;

    if (!turokFindDataFile(pk->file, path, sizeof path)) return 0;
    pk->fp = fopen(path, "rb");
    if (!pk->fp) return 0;
    if (fread(hdr, 1, sizeof hdr, pk->fp) != sizeof hdr || memcmp(hdr, pk->magic, 8) != 0 || rd32(hdr + 8) != HD_VERSION)
        goto bad;
    count = rd32(hdr + 12); index_off = rd32(hdr + 16); data_off = rd32(hdr + 20);
    file_size = rd32(hdr + 24); index_crc = rd32(hdr + 28); pk->cart_crc = rd32(hdr + 32);
    if (count == 0 || count > 32767 || index_off != HD_HDR_BYTES || data_off != index_off + count * HD_ENT_BYTES)
        goto bad;
    if (fseek(pk->fp, 0, SEEK_END) != 0 || (end = ftell(pk->fp)) < 0 || (uint32_t) end != file_size) goto bad;
    idx = (uint8_t *) malloc(count * HD_ENT_BYTES);
    pk->ent = (HdEnt *) calloc(count, sizeof *pk->ent);
    pk->state = (uint8_t *) calloc(count, 1);
    pk->fresh = (uint8_t *) calloc(count, 1);
    pk->slotix = (int8_t *) malloc(count);
    pk->ready_at = (uint32_t *) calloc(2u * count, sizeof *pk->ready_at);
    pk->want_at = pk->ready_at ? pk->ready_at + count : NULL;
    if (!idx || !pk->ent || !pk->state || !pk->fresh || !pk->slotix || !pk->ready_at) goto bad;
    memset(pk->slotix, 0xFF, count);
    if (fseek(pk->fp, (long) index_off, SEEK_SET) != 0 || fread(idx, 1, count * HD_ENT_BYTES, pk->fp) != count * HD_ENT_BYTES
        || hd_crc32(idx, count * HD_ENT_BYTES) != index_crc)
        goto bad;
    for (i = 0; i < (int) count; i++) {
        const uint8_t *p = idx + i * HD_ENT_BYTES;
        HdEnt *e = &pk->ent[i];
        uint32_t w, h, need = 0;
        int k;
        e->set = (uint16_t) rd16(p); e->bmp = p[2]; e->pal = p[3];
        e->w = (uint16_t) rd16(p + 4); e->h = (uint16_t) rd16(p + 6);
        e->fmt = p[8]; e->levels = p[9]; e->n64_wlog2 = p[10]; e->n64_hlog2 = p[11];
        e->off = rd32(p + 12); e->size = rd32(p + 16); e->crc = rd32(p + 20); e->crc256 = rd32(p + 24);
        if (e->levels == 0 || e->w < 8 || e->h < 8 || e->w > 1024 || e->h > 1024 || (e->w & (e->w - 1))
            || (e->h & (e->h - 1)) || e->fmt > pk->maxfmt || e->off < data_off || e->size > file_size - e->off
            || (i > 0 && ((uint32_t) e[-1].set << 16 | e[-1].bmp << 8 | e[-1].pal) >= ((uint32_t) e->set << 16 | e->bmp << 8 | e->pal)))
            goto bad;
        for (k = 0, w = e->w, h = e->h; k < e->levels; k++, w >>= 1, h >>= 1) {
            if (w < 8 || h < 8) goto bad;           /* PICA's smallest level is 8 texels on a side */
            need += hd_level_bytes(w, h, e->fmt);
        }
        if (need != e->size) goto bad;              /* the chain the index promises is the chain stored */
    }
    free(idx);
    pk->nent = (int) count;
    if (TUROK_N64PACK_SYNC && pk == &s_pk[PK_BAKED]) pk->fp_sync = fopen(path, "rb");   /* NULL: the reader serves it */
    return 1;
bad:
    free(idx);
    hd_free_index(pk);
    fclose(pk->fp); pk->fp = NULL;
    snprintf(line, sizeof line, "[hdtex] %s is not a valid pack - %s textures off", pk->file, pk->name);
    hd_log(line);
    return 0;
}

void turokHdInit(void)
{
    char line[160];
    int p;
    if (hd_any_open()) return;
    hd_crc_init();
    for (p = 0; p < PK_N; p++) hd_open(&s_pk[p]);
    if (!hd_any_open()) {
        hd_update_active();
        return;
    }
#ifdef PLATFORM_3DS
    {   /* Old 3DS: 256 tier (the 512 level is skipped without being read); New 3DS: the whole chain. */
        bool n3ds = false;
        APT_CheckNew3DS(&n3ds);
        s_hd_top_cap = n3ds ? 512 : 256;
    }
#endif
#if defined(TUROK_HD_TOP) && (TUROK_HD_TOP == 256 || TUROK_HD_TOP == 512)
    s_hd_top_cap = TUROK_HD_TOP;                    /* measurement builds only: the other tier (DEVICE_PLAN.md) */
#endif
    for (p = 0; p < PK_N; p++)                      /* the tier is final: size each pack's read buffers */
        if (s_pk[p].fp && !hd_pool_open(&s_pk[p])) {
            fclose(s_pk[p].fp); s_pk[p].fp = NULL; hd_free_index(&s_pk[p]);
            if (s_pk[p].fp_sync) { fclose(s_pk[p].fp_sync); s_pk[p].fp_sync = NULL; }
        }
    if (!hd_any_open()) {
        hd_update_active();
        return;
    }
#ifdef PLATFORM_3DS
    {
        s32 prio = 0x30;
        LightLock_Init(&s_hd_lock);
        LightSemaphore_Init(&s_hd_wake, 0, 0x7FFF);
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        s_hd_thread = threadCreate(hd_worker, NULL, 32 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
        if (!s_hd_thread) goto nothread;
    }
#else
    if (pthread_create(&s_hd_thread, NULL, hd_worker, NULL) != 0) goto nothread;
    atexit(turokHdShutdown);
#endif
    s_hd_thread_on = 1;
    hd_update_active();
    snprintf(line, sizeof line, "[hdtex] hd pack: %d textures, top level %d, option %s; baked n64 pack: %d textures",
             s_pk[PK_HD].nent, s_hd_top_cap, g_turok_hd_active ? "on" : "off", s_pk[PK_BAKED].nent);
    hd_log(line);
    return;
nothread:
    hd_log("[hdtex] reader thread not started - texture packs off");
    for (p = 0; p < PK_N; p++)
        if (s_pk[p].fp) {
            fclose(s_pk[p].fp); s_pk[p].fp = NULL; hd_free_index(&s_pk[p]); hd_pool_close(&s_pk[p]);
            if (s_pk[p].fp_sync) { fclose(s_pk[p].fp_sync); s_pk[p].fp_sync = NULL; }
        }
    hd_update_active();
}

void turokHdShutdown(void)
{
    int i, p;
    if (!hd_any_open()) return;
    if (s_hd_thread_on) {
        HD_LOCK();
        s_hd_quit = 1;
        HD_UNLOCK();
#ifdef PLATFORM_3DS
        LightSemaphore_Release(&s_hd_wake, 1);
        threadJoin(s_hd_thread, U64_MAX);
        threadFree(s_hd_thread);
#else
        pthread_cond_signal(&s_hd_wake);
        pthread_join(s_hd_thread, NULL);
#endif
        s_hd_thread_on = 0;
    }
    for (p = 0; p < PK_N; p++) {
        HdPack *pk = &s_pk[p];
        if (!pk->fp) continue;
        for (i = 0; i < pk->nent; i++) pk->slotix[i] = -1;
        hd_pool_close(pk);                         /* the reader has joined: no slot is in use */
        fclose(pk->fp); pk->fp = NULL;
        if (pk->fp_sync) { fclose(pk->fp_sync); pk->fp_sync = NULL; }
    }
    hd_update_active();
}

int turokHdInstalled(void)      { return s_pk[PK_HD].fp != NULL; }
int turokHdEnabled(void)        { return g_turok_hd_active; }
int turokN64PackInstalled(void) { return s_pk[PK_BAKED].fp != NULL && s_pk[PK_BAKED].cart_ok; }

/* Drop every buffer and queued read of one pack (the HD option off). */
static void hd_drop_all(HdPack *pk)
{
    int i, q, n;
    HD_LOCK();
    for (i = 0; i < pk->nent; i++) {
        pk->fresh[i] = 0;
        if (pk->state[i] == HD_READY) { hd_slot_put(pk, pk->slotix[i]); pk->slotix[i] = -1; pk->pending--; }
        if (pk->state[i] == HD_READY || pk->state[i] == HD_QUEUED) pk->state[i] = HD_IDLE;
        if (pk->state[i] == HD_LOADING) pk->state[i] = HD_IDLE;   /* the reader discards it on return */
        pk->want_at[i] = 0;
    }
    pk->nwant = 0;
    /* the pack's queued reads leave the queue; the other pack's stay in order */
    for (q = 0, n = 0; q < s_hd_qn; q++) {
        const int v = s_hd_queue[(s_hd_qhead + q) % HD_QUEUE];
        if (&s_pk[v >> 16] == pk) { pk->pending--; continue; }
        s_hd_queue[(s_hd_qhead + n) % HD_QUEUE] = v;
        n++;
    }
    s_hd_qn = n;                                  /* the semaphore's surplus tokens find an empty queue and loop */
    HD_UNLOCK();
}

static int hd_find(const HdPack *pk, const void *rp, int bmp, int pal);
static int hd_find_set(const HdPack *pk, int set, int bmp, int pal);
static uint64_t hd_hash(const HdPack *pk, int i);
/* The baked image of an HD entry's identity, if it has one: dropped when the HD image takes over. */
static void hd_evict_baked_of(int hd_i)
{
    const HdEnt *e = &s_pk[PK_HD].ent[hd_i];
    const int j = hd_find_set(&s_pk[PK_BAKED], e->set, e->bmp, e->pal);
    if (j >= 0) tgfx_tex_evict(tgfx_tex_lookup(hd_hash(&s_pk[PK_BAKED], j)));
}
/* CTextureLoader__EvictDecoded pickers: identities with an HD entry; identities whose read the pump just released
 * or whose refused request it handed back (s_hd_pick). */
static int hd_pick_any(const void *rp, int bmp, int pal) { return hd_find(&s_pk[PK_HD], rp, bmp, pal) >= 0; }
static int s_hd_pick[HD_QUEUE], s_hd_npick;   /* the reads the frame pump just collected (pack << 16 | entry) */
static int hd_pick_fresh(const void *rp, int bmp, int pal)
{
    int k;
    for (k = 0; k < s_hd_npick; k++) {
        const HdPack *pk = &s_pk[s_hd_pick[k] >> 16];
        if (pk == &s_pk[PK_HD] && !g_turok_hd_active) continue;
        if (hd_find(pk, rp, bmp, pal) == (s_hd_pick[k] & 0xFFFF)) return 1;
    }
    return 0;
}

void turokHdSetEnabled(int on)
{
    HdPack *hd = &s_pk[PK_HD];
    int i;
    g_cfg_hdtex = on ? 1 : 0;
    if (!hd->fp) { hd_update_active(); return; }
    if (g_turok_hd_active == g_cfg_hdtex) return;
    hd_update_active();
    /* Replace, never add: drop the images of the source being left. Every cache that kept one of their handles
     * (the engine's current-texture latch, the static/still/section replay caches) sees it dead at its next
     * use and takes its slow path, which asks textload.c, which picks the new source. Renderer state only. */
    if (g_turok_hd_active) {
        CTextureLoader__EvictDecoded(hd_pick_any);        /* raw images of HD identities */
        for (i = 0; i < hd->nent; i++) hd_evict_baked_of(i);
    } else {
        hd_drop_all(hd);
        for (i = 0; i < hd->nent; i++) tgfx_tex_evict(tgfx_tex_lookup(hd_hash(hd, i)));
        CTextureLoader__InvalidateTextureCache();
    }
}

/* ------------------------------------------------------------------ identity */
static uint32_t hd_slot(uintptr_t rp) { return (uint32_t) ((rp >> 2) * 2654435761u) & (HD_SET_SLOTS - 1); }

/* One pack's per-set lists, when its cart id matches the running cart's texture-set index. */
static void hd_register_pack(HdPack *pk, uint32_t n, uint32_t cart)
{
    char line[160];
    uint32_t s;
    int i;
    pk->cart_ok = 0;
    if (!pk->fp) return;
    /* The keys are set numbers of the cart the pack was built from (the retail v1.2 ROM). Another cart (the dev
     * cartdata.dat fallback, another revision) numbers its sets differently: refuse rather than mis-texture. */
    if (cart != pk->cart_crc) {
        snprintf(line, sizeof line, "[hdtex] %s was built for another cart - %s textures off", pk->file, pk->name);
        hd_log(line);
        return;
    }
    if ((int) n > pk->nsets_alloc) {
        int16_t *f = (int16_t *) realloc(pk->set_first, n * sizeof *f);
        uint8_t *c;
        if (!f) return;
        pk->set_first = f;
        c = (uint8_t *) realloc(pk->set_count, n);
        if (!c) return;
        pk->set_count = c;
        pk->nsets_alloc = (int) n;
    }
    for (s = 0; s < n; s++) { pk->set_first[s] = -1; pk->set_count[s] = 0; }
    for (i = 0; i < pk->nent; i++) {
        s = pk->ent[i].set;
        if (s >= n) continue;
        if (pk->set_first[s] < 0) pk->set_first[s] = (int16_t) i;
        if (pk->set_count[s] < 255) pk->set_count[s]++;
    }
    pk->cart_ok = 1;
}

static uint32_t s_hd_cart_id;
uint32_t turokHdCartId(void) { return s_hd_cart_id; }

void turokHdRegisterTextureSets(const void *pIndexData, const void *rpTextureSets)
{
    const uint8_t *p = (const uint8_t *) pIndexData;
    uint32_t n, s, cart;
    int k;
    if (!p) return;
    n = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
    if (n == 0 || n > 32767) return;
    if (!s_hd_crc_tab[1]) hd_crc_init();       /* the id is wanted with no texture pack too (grass_masks.pak) */
    cart = hd_crc32(p, 4 + 4 * (n + 1));
    s_hd_cart_id = cart;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    turok_grassbake_texsets(p, rpTextureSets);  /* the mask bake names textures by set (port/host/grass_bake.c) */
#endif
    if (!hd_any_open()) return;
    memset(s_hd_set_rp, 0, sizeof s_hd_set_rp);
    s_hd_nsets = (int) n;
    for (s = 0; s < n; s++) {
        /* The same address the engine computes (CIndexedSet__GetROMAddressAndSize): base + big-endian offset. */
        const uint8_t *o = p + 4 + 4 * s;
        uintptr_t rp = (uintptr_t) rpTextureSets
                     + (((uint32_t) o[0] << 24) | ((uint32_t) o[1] << 16) | ((uint32_t) o[2] << 8) | o[3]);
        uint32_t slot = hd_slot(rp);
        while (s_hd_set_rp[slot]) slot = (slot + 1) & (HD_SET_SLOTS - 1);
        s_hd_set_rp[slot] = rp;
        s_hd_set_ix[slot] = (int16_t) s;
    }
    for (k = 0; k < PK_N; k++) hd_register_pack(&s_pk[k], n, cart);
}

static int hd_find_set(const HdPack *pk, int set, int bmp, int pal)
{
    int i, end;
    if (!pk->cart_ok || set < 0 || set >= s_hd_nsets || pk->set_first[set] < 0) return -1;
    for (i = pk->set_first[set], end = i + pk->set_count[set]; i < end; i++)
        if (pk->ent[i].bmp == bmp && pk->ent[i].pal == pal) return i;
    return -1;
}

static int hd_find(const HdPack *pk, const void *rp, int bmp, int pal)
{
    uint32_t k = hd_slot((uintptr_t) rp);
    if (!pk->cart_ok) return -1;
    while (s_hd_set_rp[k]) {
        if (s_hd_set_rp[k] == (uintptr_t) rp) return hd_find_set(pk, s_hd_set_ix[k], bmp, pal);
        k = (k + 1) & (HD_SET_SLOTS - 1);
    }
    return -1;                                    /* a set outside the global list (the sky) */
}

/* Registry key of an entry's GPU image. Distinct from the N64 content hashes and from the other pack's keys
 * (FNV-1a over a tagged key). */
static uint64_t hd_hash(const HdPack *pk, int i)
{
    const HdEnt *e = &pk->ent[i];
    uint8_t k[10] = { pk->tag[0], pk->tag[1], pk->tag[2], pk->tag[3], (uint8_t) e->set, (uint8_t) (e->set >> 8),
                      e->bmp, e->pal, (uint8_t) s_hd_top_cap, (uint8_t) (s_hd_top_cap >> 8) };
    uint64_t h = 1469598103934665603ULL;
    int j;
    for (j = 0; j < 10; j++) { h ^= k[j]; h *= 1099511628211ULL; }
    return h;
}

/* Under s_hd_lock: queue a read of IDLE entry i (the caller checked pending < nslot and the queue's room). */
static void hd_queue_locked(HdPack *pk, int i)
{
    s_hd_queue[(s_hd_qhead + s_hd_qn) % HD_QUEUE] = (int) ((pk - s_pk) << 16) | i;
    s_hd_qn++;
    pk->pending++;
    pk->state[i] = HD_QUEUED;
#ifdef PLATFORM_3DS
    LightSemaphore_Release(&s_hd_wake, 1);
#else
    pthread_cond_signal(&s_hd_wake);
#endif
}

/* One pack's image for entry i: the resident one, else a finished read made into one (within this frame's
 * allowance), else TGFX_NULL with a read queued or, with no read slot free, the request kept for the pump.
 * A TGFX_NULL answer is final for the caller until its image dies, so every refusal here leaves the entry
 * where the pump will serve it: READY over the allowance goes back to `fresh` (released again next frame). */
static TGfxTex hd_image(HdPack *pk, int i)
{
    uint64_t hash = hd_hash(pk, i);
    TGfxTex t = tgfx_tex_lookup(hash);
    uint8_t *buf = NULL;
    int sk = -1;                                  /* the reader slot being consumed (returned after the create) */
    if (t != TGFX_NULL && tgfx_tex_alive(t)) {
        g_tgfx_tex_evictable = 1;                 /* re-created from the pack after an eviction */
        return tgfx_tex_create_hd(NULL, hash);    /* adopt under the caller's owner */
    }
    HD_LOCK();
    if (pk->state[i] == HD_READY && pk->creates < pk->maxmake) {
        sk = pk->slotix[i]; pk->slotix[i] = -1;
        buf = hd_slot_ptr(pk, sk);
        pk->state[i] = HD_IDLE;                   /* still pending (its slot is out) until hd_slot_put below */
        pk->creates++;
    } else if (pk->state[i] == HD_IDLE && pk->fp_sync && pk->creates < pk->maxmake) {
        uint32_t n;
        int ok;
        pk->creates++;
        HD_UNLOCK();
        /* the main thread's handle and slot: the reader never touches either */
        ok = hd_load(pk, i, pk->fp_sync, pk->sync_buf, pk->scratch_sync, &n);
        HD_LOCK();
        if (ok) { buf = pk->sync_buf; pk->n_read++; }
        else if (pk->state[i] == HD_IDLE) { pk->state[i] = HD_FAILED; pk->n_fail++; }
    } else if (pk->state[i] == HD_READY) {
        /* over this frame's allowance: released to its texture again at a later pump */
        if (!pk->fresh[i]) { pk->fresh[i] = 1; s_hd_ready_new = 1; }
    } else if (pk->state[i] == HD_IDLE && pk->pending < pk->nslot && s_hd_qn < HD_QUEUE) {
        hd_queue_locked(pk, i);
    } else if (pk->state[i] == HD_IDLE && !pk->want_at[i]) {
        pk->want_at[i] = s_hd_frame + 1u;         /* every read slot is out: the pump queues it when one frees */
        pk->nwant++;
    }
    HD_UNLOCK();
    if (!buf) return TGFX_NULL;
    {
        const HdEnt *e = &pk->ent[i];
        TGfxHdImage im;
        uint32_t skip;
        int k = hd_skip(e, &skip);
        im.w = e->w >> k; im.h = e->h >> k;
        im.fmt = e->fmt;
        im.alpha = e->fmt != 0 && e->fmt != 5;    /* the formats that carry alpha */
        im.levels = e->levels - k;
        im.data = buf;
        im.bytes = e->size - skip;
#ifdef PLATFORM_3DS
        im.rgba = 0;
#else
        im.rgba = 1;                              /* the reader decoded it (hd_read_one) */
#endif
        im.bias_w = 1 << e->n64_wlog2; im.bias_h = 1 << e->n64_hlog2;
        g_tgfx_tex_evictable = 1;
        t = tgfx_tex_create_hd(&im, hash);        /* copies the chain: the slot is free again after it */
        if (sk >= 0) {
            HD_LOCK();
            hd_slot_put(pk, sk);
            pk->pending--;
            HD_UNLOCK();
        }
        if (t != TGFX_NULL) { pk->n_made++; pk->made_bytes += im.bytes; }
        return t;
    }
}

/* The selection: an HD entry (option on), else a baked entry, else TGFX_NULL = the raw decode. While an HD read
 * is in flight the baked image stands in; while a baked read is in flight the raw decode does. */
TGfxTex turokHdTexture(const void *rpTextureSet, int nBitmap, int nPalette)
{
    TGfxTex t;
    int i;
    if (g_turok_hd_active && (i = hd_find(&s_pk[PK_HD], rpTextureSet, nBitmap, nPalette)) >= 0) {
        t = hd_image(&s_pk[PK_HD], i);
        if (t != TGFX_NULL) return t;
    }
    if ((i = hd_find(&s_pk[PK_BAKED], rpTextureSet, nBitmap, nPalette)) >= 0)
        return hd_image(&s_pk[PK_BAKED], i);
    return TGFX_NULL;
}

void turokHdFrame(void)
{
    int i, p, k, hd_fresh = 0;
    s_hd_frame++;
    for (p = 0; p < PK_N; p++) s_pk[p].creates = 0;
    if (g_cfg_debug && hd_any_open() && s_hd_frame % 600 == 0) {   /* the device plan's pack counters (debug 1) */
        for (p = 0; p < PK_N; p++) {
            char line[176];
            const HdPack *pk = &s_pk[p];
            if (!pk->fp) continue;
            snprintf(line, sizeof line, "[hdtex] %s f=%u made=%u madeKB=%u read=%u fail=%u stale=%u pending=%d top=%d on=%d",
                     pk->name, (unsigned) s_hd_frame, pk->n_made, (unsigned) (pk->made_bytes >> 10), pk->n_read, pk->n_fail,
                     pk->n_stale, pk->pending, s_hd_top_cap, p == PK_HD ? g_turok_hd_active : pk->cart_ok);
            hd_log(line);
        }
    }
    if (!hd_any_open() || (!s_pk[PK_HD].pending && !s_pk[PK_BAKED].pending && !s_hd_ready_new
                           && !s_pk[PK_HD].nwant && !s_pk[PK_BAKED].nwant)) return;   /* unlocked peek */
    HD_LOCK();
    s_hd_npick = 0;
    if (s_hd_ready_new) {
        /* Hand finished reads back to their textures, at most `maxmake` per pack per frame: each one released here
         * is asked for at its next draw and made then (hd_image's allowance); the rest stay fresh for later frames. */
        s_hd_ready_new = 0;
        for (p = 0; p < PK_N; p++) {
            int budget = s_pk[p].maxmake;
            for (i = 0; i < s_pk[p].nent; i++)
                if (s_pk[p].fresh[i]) {
                    if (budget <= 0 || s_hd_npick >= HD_QUEUE) { s_hd_ready_new = 1; continue; }
                    budget--;
                    s_pk[p].fresh[i] = 0;
                    s_pk[p].ready_at[i] = s_hd_frame;     /* the stale clock is the main thread's */
                    s_hd_pick[s_hd_npick++] = (p << 16) | i;
                    if (p == PK_HD) hd_fresh = 1;
                }
        }
    }
    /* A read whose texture was not drawn again (left the view, level changed) gives its memory back. */
    for (p = 0; p < PK_N; p++)
        for (i = 0; i < s_pk[p].nent; i++)
            if (s_pk[p].state[i] == HD_READY && !s_pk[p].fresh[i] && s_hd_frame - s_pk[p].ready_at[i] > HD_STALE_FRAMES) {
                hd_slot_put(&s_pk[p], s_pk[p].slotix[i]); s_pk[p].slotix[i] = -1;
                s_pk[p].state[i] = HD_IDLE;
                s_pk[p].pending--;
                s_pk[p].n_stale++;
            }
    /* Requests refused for lack of a read slot, queued as slots free (entry order). One already served another way
     * (queued, failed) or of a source switched off is dropped. One still waiting after HD_WANT_FRAMES is handed back
     * to its texture instead (the image it draws evicted with the released reads below): drawn again, it asks again and
     * waits anew; left the view, it costs nothing more. A request is never dropped while its texture holds a live
     * image that would keep it from asking. */
    for (p = 0; p < PK_N; p++) {
        HdPack *pk = &s_pk[p];
        for (i = 0; pk->nwant && i < pk->nent; i++) {
            if (!pk->want_at[i]) continue;
            if (pk->state[i] != HD_IDLE || (p == PK_HD && !g_turok_hd_active)) {
                pk->want_at[i] = 0; pk->nwant--;
            } else if (pk->pending < pk->nslot && s_hd_qn < HD_QUEUE) {
                pk->want_at[i] = 0; pk->nwant--;
                hd_queue_locked(pk, i);
            } else if (s_hd_frame - (pk->want_at[i] - 1u) > HD_WANT_FRAMES && s_hd_npick < HD_QUEUE) {
                pk->want_at[i] = 0; pk->nwant--;
                s_hd_pick[s_hd_npick++] = (p << 16) | i;
                if (p == PK_HD) hd_fresh = 1;     /* an HD request's texture may be drawing its baked image */
            }
        }
    }
    HD_UNLOCK();
    /* A finished read reaches the screen at the texture's next draw: drop the image it replaces (the raw decode;
     * for an HD read also the baked image), so every cache holding that handle re-resolves and the old image's
     * memory goes back to the pool. */
    if (s_hd_npick) CTextureLoader__EvictDecoded(hd_pick_fresh);
    if (hd_fresh && g_turok_hd_active)
        for (k = 0; k < s_hd_npick; k++)
            if ((s_hd_pick[k] >> 16) == PK_HD) hd_evict_baked_of(s_hd_pick[k] & 0xFFFF);
}
