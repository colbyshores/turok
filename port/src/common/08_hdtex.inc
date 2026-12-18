/* === 08_hdtex.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The HD texture pack: lookup by cart identity, a reader thread, GPU images at the next use.
 * Design and measurements: run-data/hd_textures_2026-12-18/finding.md. Pack format: tools/hd/build_hd_pack.py.
 *
 * Threads and ownership (CLAUDE.md 9c P4/P5):
 *  - main thread: lookup, queueing, GPU image creation (backends are single-owner), the per-frame pump;
 *  - reader thread: fseek + fread of one entry at a time into a malloc'd buffer, nothing else. No floats
 *    (R1 does not apply), no GPU calls, no engine state. Lower priority than the main thread on the 3DS, so
 *    it issues its reads while the main thread waits on the GPU/VBlank;
 *  - everything shared (queue, per-entry state, buffers) is under s_hd_lock; a READY buffer belongs to the
 *    main thread from the moment it takes it.
 * Bounds: at most HD_MAX_PENDING entries queued, being read or waiting (3DS: one entry is <= 87 KB at the
 * 256 tier, <= 342 KB at 512, so <= 0.7 / 2.7 MB of malloc; PC holds them decoded, <= 1.4 MB each); a buffer
 * nobody drew for HD_STALE_FRAMES is dropped;
 * at most HD_CREATES_PER_FRAME GPU images are made per frame (the rest wait a frame, drawing the N64 texture).
 * Failures are terminal per entry and fall back to the N64 texture for the rest of the run.
 */
#include "turok_hdtex.h"

#ifdef PLATFORM_3DS
#include <3ds.h>
#else
#include <pthread.h>
#include "tgfx_etc1.h"
#endif

extern int  g_cfg_hdtex, g_cfg_debug;
extern void CTextureLoader__InvalidateTextureCache(void);
extern void CTextureLoader__EvictDecoded(int (*pick)(const void *setId, int nBitmap, int nPalette));
extern int  turokFindDataFile(const char *name, char *out, size_t n);
extern void plat3dsBootLog(const char *msg);

#define HD_MAGIC              "TRKHDPK1"
#define HD_VERSION            1u
#define HD_HDR_BYTES          36u
#define HD_ENT_BYTES          28u
#define HD_MAX_PENDING        8
#define HD_STALE_FRAMES       300u
#define HD_CREATES_PER_FRAME  4
#define HD_SET_SLOTS          4096          /* power of two, > 2x the cart's 1033 sets */

/* Per-entry state. Plain defines, and a semaphore rather than a LightEvent below: an enum-typed argument
 * would add this TU to the 3DS link's enum-size warnings. */
#define HD_IDLE     0
#define HD_QUEUED   1
#define HD_LOADING  2
#define HD_READY    3
#define HD_FAILED   4

typedef struct {
    uint16_t set; uint8_t bmp, pal;
    uint16_t w, h; uint8_t alpha, levels;
    uint8_t  n64_wlog2, n64_hlog2;
    uint32_t off, size, crc, crc256;
} HdEnt;

int g_turok_hd_active;

static FILE     *s_hd_fp;
static uint32_t  s_hd_cart_crc;             /* the cart the pack's set numbers belong to */
static HdEnt    *s_hd_ent;
static int       s_hd_nent;
static uint8_t  *s_hd_state;
static uint8_t  *s_hd_fresh;                /* READY since the last frame pump */
static void    **s_hd_buf;
static uint32_t *s_hd_ready_at;
static int       s_hd_top_cap = 512;           /* largest level side a draw may use (Old 3DS: 256) */
static uint32_t  s_hd_frame;
static int       s_hd_ready_new, s_hd_pending, s_hd_creates;
static unsigned  s_hd_n_read, s_hd_n_fail, s_hd_n_made, s_hd_n_stale;
static uint32_t  s_hd_made_bytes;            /* GPU bytes of the images made (3DS: what they cost in the pool) */
/* ROM address of a texture set -> its index in the cart's texture-set list; and the set's pack entries. */
static uintptr_t s_hd_set_rp[HD_SET_SLOTS];
static int16_t   s_hd_set_ix[HD_SET_SLOTS];
static int16_t  *s_hd_set_first;               /* per cart set: first pack entry, -1 = none */
static uint8_t  *s_hd_set_count;
static int       s_hd_nsets_alloc;
static int       s_hd_queue[HD_MAX_PENDING];
static int       s_hd_qhead, s_hd_qn, s_hd_quit;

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
static int             s_hd_thread_ok;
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

static uint32_t hd_level_bytes(uint32_t w, uint32_t h, int alpha) { return alpha ? w * h : w * h / 2; }

/* Levels a draw skips so the largest side is <= s_hd_top_cap, and the bytes they take. */
static int hd_skip(const HdEnt *e, uint32_t *skip_bytes)
{
    uint32_t w = e->w, h = e->h, b = 0;
    int k = 0;
    while ((int) (w > h ? w : h) > s_hd_top_cap && k < e->levels - 1) {
        b += hd_level_bytes(w, h, e->alpha);
        w >>= 1; h >>= 1; k++;
    }
    *skip_bytes = b;
    return k;
}

/* ------------------------------------------------------------------ reader thread */
static void hd_read_one(int i)
{
    const HdEnt *e = &s_hd_ent[i];
    uint32_t skip, n;
    uint8_t *buf;
    int ok = 0;
    hd_skip(e, &skip);
    n = e->size - skip;
    buf = (uint8_t *) malloc(n);
    /* crc covers the whole chain, crc256 the tail from the first level <= 256 (the only skip there is). */
    if (buf && fseek(s_hd_fp, (long) (e->off + skip), SEEK_SET) == 0 && fread(buf, 1, n, s_hd_fp) == n)
        ok = hd_crc32(buf, n) == (skip ? e->crc256 : e->crc);
#ifndef PLATFORM_3DS
    if (ok) {   /* the GL backend uploads RGBA8: decode the levels here, off the main thread (~4 ms per 512 chain) */
        const int top = hd_skip(e, &skip), nlev = e->levels - top;
        const uint32_t lw = (uint32_t) e->w >> top, lh = (uint32_t) e->h >> top;
        uint32_t off = 0, px = 0, *rgba;
        int k;
        for (k = 0; k < nlev; k++) px += (lw >> k) * (lh >> k);
        rgba = (uint32_t *) malloc((size_t) px * 4);
        ok = rgba != NULL;
        for (k = 0, px = 0; ok && k < nlev; k++) {
            tgfx_etc1_decode(buf + off, rgba + px, lw >> k, lh >> k, e->alpha);
            off += hd_level_bytes(lw >> k, lh >> k, e->alpha);
            px += (lw >> k) * (lh >> k);
        }
        free(buf);
        buf = (uint8_t *) rgba;
    }
#endif
    HD_LOCK();
    if (ok && s_hd_state[i] == HD_LOADING) {
        s_hd_buf[i] = buf; buf = NULL;
        s_hd_state[i] = HD_READY;
        s_hd_fresh[i] = 1;
        s_hd_ready_new = 1;
        s_hd_n_read++;
    } else if (!ok) {
        s_hd_state[i] = HD_FAILED;
        s_hd_pending--;
        s_hd_n_fail++;
    } else {
        s_hd_pending--;                            /* cancelled while reading (option turned off) */
    }
    HD_UNLOCK();
    if (!ok && s_hd_n_fail == 1) {
        char line[128];
        snprintf(line, sizeof line, "[hdtex] read failed: set %u bmp %u pal %u (%u bytes) - N64 texture stays",
                 (unsigned) e->set, (unsigned) e->bmp, (unsigned) e->pal, (unsigned) n);
        hd_log(line);
    }
    free(buf);
}

#ifdef PLATFORM_3DS
static void hd_worker(void *arg)
#else
static void *hd_worker(void *arg)
#endif
{
    (void) arg;
    for (;;) {
        int i;
#ifdef PLATFORM_3DS
        LightSemaphore_Acquire(&s_hd_wake, 1);
        HD_LOCK();
#else
        HD_LOCK();
        while (!s_hd_quit && s_hd_qn == 0) pthread_cond_wait(&s_hd_wake, &s_hd_lock);
#endif
        if (s_hd_quit) { HD_UNLOCK(); break; }
        if (s_hd_qn == 0) { HD_UNLOCK(); continue; }   /* the token of a read the option switch cancelled */
        i = s_hd_queue[s_hd_qhead];
        s_hd_qhead = (s_hd_qhead + 1) % HD_MAX_PENDING;
        s_hd_qn--;
        if (s_hd_state[i] == HD_QUEUED) s_hd_state[i] = HD_LOADING; else i = -1;
        HD_UNLOCK();
        if (i >= 0) hd_read_one(i);
    }
#ifndef PLATFORM_3DS
    return NULL;
#endif
}

/* ------------------------------------------------------------------ open / close */
static int hd_open(void)
{
    char path[512];
    uint8_t hdr[HD_HDR_BYTES], *idx = NULL;
    uint32_t count, index_off, data_off, file_size, index_crc;
    long end;
    int i;

    hd_crc_init();
    if (!turokFindDataFile("hd_textures.pak", path, sizeof path)) return 0;
    s_hd_fp = fopen(path, "rb");
    if (!s_hd_fp) return 0;
    if (fread(hdr, 1, sizeof hdr, s_hd_fp) != sizeof hdr || memcmp(hdr, HD_MAGIC, 8) != 0 || rd32(hdr + 8) != HD_VERSION)
        goto bad;
    count = rd32(hdr + 12); index_off = rd32(hdr + 16); data_off = rd32(hdr + 20);
    file_size = rd32(hdr + 24); index_crc = rd32(hdr + 28); s_hd_cart_crc = rd32(hdr + 32);
    if (count == 0 || count > 32767 || index_off != HD_HDR_BYTES || data_off != index_off + count * HD_ENT_BYTES)
        goto bad;
    if (fseek(s_hd_fp, 0, SEEK_END) != 0 || (end = ftell(s_hd_fp)) < 0 || (uint32_t) end != file_size) goto bad;
    idx = (uint8_t *) malloc(count * HD_ENT_BYTES);
    s_hd_ent = (HdEnt *) calloc(count, sizeof *s_hd_ent);
    s_hd_state = (uint8_t *) calloc(count, 1);
    s_hd_fresh = (uint8_t *) calloc(count, 1);
    s_hd_buf = (void **) calloc(count, sizeof *s_hd_buf);
    s_hd_ready_at = (uint32_t *) calloc(count, sizeof *s_hd_ready_at);
    if (!idx || !s_hd_ent || !s_hd_state || !s_hd_fresh || !s_hd_buf || !s_hd_ready_at) goto bad;
    if (fseek(s_hd_fp, (long) index_off, SEEK_SET) != 0 || fread(idx, 1, count * HD_ENT_BYTES, s_hd_fp) != count * HD_ENT_BYTES
        || hd_crc32(idx, count * HD_ENT_BYTES) != index_crc)
        goto bad;
    for (i = 0; i < (int) count; i++) {
        const uint8_t *p = idx + i * HD_ENT_BYTES;
        HdEnt *e = &s_hd_ent[i];
        e->set = (uint16_t) rd16(p); e->bmp = p[2]; e->pal = p[3];
        e->w = (uint16_t) rd16(p + 4); e->h = (uint16_t) rd16(p + 6);
        e->alpha = p[8]; e->levels = p[9]; e->n64_wlog2 = p[10]; e->n64_hlog2 = p[11];
        e->off = rd32(p + 12); e->size = rd32(p + 16); e->crc = rd32(p + 20); e->crc256 = rd32(p + 24);
        if (e->levels == 0 || e->w < 8 || e->h < 8 || e->w > 1024 || e->h > 1024 || (e->w & (e->w - 1))
            || (e->h & (e->h - 1)) || e->alpha > 1 || e->off < data_off || e->size > file_size - e->off
            || (i > 0 && ((uint32_t) e[-1].set << 16 | e[-1].bmp << 8 | e[-1].pal) >= ((uint32_t) e->set << 16 | e->bmp << 8 | e->pal)))
            goto bad;
    }
    free(idx);
    s_hd_nent = (int) count;
    return 1;
bad:
    free(idx);
    free(s_hd_ent); free(s_hd_state); free(s_hd_fresh); free(s_hd_buf); free(s_hd_ready_at);
    s_hd_ent = NULL; s_hd_state = NULL; s_hd_fresh = NULL; s_hd_buf = NULL; s_hd_ready_at = NULL;
    fclose(s_hd_fp); s_hd_fp = NULL;
    hd_log("[hdtex] hd_textures.pak is not a valid pack - HD textures off");
    return 0;
}

void turokHdInit(void)
{
    char line[160];
    if (s_hd_fp || !hd_open()) {
        g_turok_hd_active = 0;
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
    s_hd_thread_ok = 1;
    atexit(turokHdShutdown);
#endif
    g_turok_hd_active = g_cfg_hdtex ? 1 : 0;
    snprintf(line, sizeof line, "[hdtex] pack: %d textures, top level %d, option %s", s_hd_nent, s_hd_top_cap,
             g_turok_hd_active ? "on" : "off");
    hd_log(line);
    return;
nothread:
    hd_log("[hdtex] reader thread not started - HD textures off");
    fclose(s_hd_fp); s_hd_fp = NULL;
    s_hd_nent = 0;
    g_turok_hd_active = 0;
}

void turokHdShutdown(void)
{
    int i;
    if (!s_hd_fp) return;
    HD_LOCK();
    s_hd_quit = 1;
    HD_UNLOCK();
#ifdef PLATFORM_3DS
    LightSemaphore_Release(&s_hd_wake, 1);
    threadJoin(s_hd_thread, U64_MAX);
    threadFree(s_hd_thread);
#else
    pthread_cond_signal(&s_hd_wake);
    if (s_hd_thread_ok) pthread_join(s_hd_thread, NULL);
    s_hd_thread_ok = 0;
#endif
    for (i = 0; i < s_hd_nent; i++) { free(s_hd_buf[i]); s_hd_buf[i] = NULL; }
    fclose(s_hd_fp); s_hd_fp = NULL;
    g_turok_hd_active = 0;
}

int turokHdInstalled(void) { return s_hd_fp != NULL; }
int turokHdEnabled(void)   { return g_turok_hd_active; }

/* Drop every buffer and queued read (option off). */
static void hd_drop_all(void)
{
    int i;
    HD_LOCK();
    for (i = 0; i < s_hd_nent; i++) {
        s_hd_fresh[i] = 0;
        if (s_hd_state[i] == HD_READY) { free(s_hd_buf[i]); s_hd_buf[i] = NULL; s_hd_pending--; }
        if (s_hd_state[i] == HD_READY || s_hd_state[i] == HD_QUEUED) s_hd_state[i] = HD_IDLE;
        if (s_hd_state[i] == HD_LOADING) s_hd_state[i] = HD_IDLE;   /* the reader discards it on return */
    }
    s_hd_pending -= s_hd_qn;
    s_hd_qn = 0;
    HD_UNLOCK();
}

static int hd_find(const void *rp, int bmp, int pal);
static uint64_t hd_hash(int i);
/* CTextureLoader__EvictDecoded pickers: identities with an HD entry; identities whose HD read just landed. */
static int hd_pick_any(const void *rp, int bmp, int pal) { return hd_find(rp, bmp, pal) >= 0; }
static int s_hd_pick[HD_MAX_PENDING], s_hd_npick;   /* the reads the frame pump just collected */
static int hd_pick_fresh(const void *rp, int bmp, int pal)
{
    int i = hd_find(rp, bmp, pal), k;
    for (k = 0; i >= 0 && k < s_hd_npick; k++)
        if (s_hd_pick[k] == i) return 1;
    return 0;
}

void turokHdSetEnabled(int on)
{
    int i;
    g_cfg_hdtex = on ? 1 : 0;
    if (!s_hd_fp) { g_turok_hd_active = 0; return; }
    if (g_turok_hd_active == g_cfg_hdtex) return;
    g_turok_hd_active = g_cfg_hdtex;
    /* Replace, never add: drop the images of the source being left. Every cache that kept one of their handles
     * (the engine's current-texture latch, the static/still/section replay caches) sees it dead at its next
     * use and takes its slow path, which asks textload.c, which picks the new source. Renderer state only. */
    if (g_turok_hd_active) {
        CTextureLoader__EvictDecoded(hd_pick_any);
    } else {
        hd_drop_all();
        for (i = 0; i < s_hd_nent; i++) tgfx_tex_evict(tgfx_tex_lookup(hd_hash(i)));
        CTextureLoader__InvalidateTextureCache();
    }
}

/* ------------------------------------------------------------------ identity */
static uint32_t hd_slot(uintptr_t rp) { return (uint32_t) ((rp >> 2) * 2654435761u) & (HD_SET_SLOTS - 1); }

void turokHdRegisterTextureSets(const void *pIndexData, const void *rpTextureSets)
{
    const uint8_t *p = (const uint8_t *) pIndexData;
    uint32_t n, s;
    int i;
    if (!s_hd_fp || !p) return;
    n = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
    if (n == 0 || n > 32767) return;
    /* The keys are set numbers of the cart the pack was built from (the retail v1.2 ROM). Another cart (the dev
     * cartdata.dat fallback, another revision) numbers its sets differently: refuse rather than mis-texture. */
    if (hd_crc32(p, 4 + 4 * (n + 1)) != s_hd_cart_crc) {
        static int s_said;
        if (!s_said++) hd_log("[hdtex] the pack was built for another cart - HD textures off");
        return;
    }
    if ((int) n > s_hd_nsets_alloc) {
        int16_t *f = (int16_t *) realloc(s_hd_set_first, n * sizeof *f);
        uint8_t *c;
        if (!f) return;
        s_hd_set_first = f;
        c = (uint8_t *) realloc(s_hd_set_count, n);
        if (!c) return;
        s_hd_set_count = c;
        s_hd_nsets_alloc = (int) n;
    }
    memset(s_hd_set_rp, 0, sizeof s_hd_set_rp);
    for (s = 0; s < n; s++) {
        /* The same address the engine computes (CIndexedSet__GetROMAddressAndSize): base + big-endian offset. */
        const uint8_t *o = p + 4 + 4 * s;
        uintptr_t rp = (uintptr_t) rpTextureSets
                     + (((uint32_t) o[0] << 24) | ((uint32_t) o[1] << 16) | ((uint32_t) o[2] << 8) | o[3]);
        uint32_t k = hd_slot(rp);
        while (s_hd_set_rp[k]) k = (k + 1) & (HD_SET_SLOTS - 1);
        s_hd_set_rp[k] = rp;
        s_hd_set_ix[k] = (int16_t) s;
        s_hd_set_first[s] = -1;
        s_hd_set_count[s] = 0;
    }
    for (i = 0; i < s_hd_nent; i++) {
        s = s_hd_ent[i].set;
        if (s >= n) continue;
        if (s_hd_set_first[s] < 0) s_hd_set_first[s] = (int16_t) i;
        if (s_hd_set_count[s] < 255) s_hd_set_count[s]++;
    }
}

static int hd_find(const void *rp, int bmp, int pal)
{
    uint32_t k = hd_slot((uintptr_t) rp);
    int set = -1, i, end;
    if (!s_hd_set_first) return -1;
    while (s_hd_set_rp[k]) {
        if (s_hd_set_rp[k] == (uintptr_t) rp) { set = s_hd_set_ix[k]; break; }
        k = (k + 1) & (HD_SET_SLOTS - 1);
    }
    if (set < 0 || s_hd_set_first[set] < 0) return -1;     /* a set outside the global list (the sky) or no entry */
    for (i = s_hd_set_first[set], end = i + s_hd_set_count[set]; i < end; i++)
        if (s_hd_ent[i].bmp == bmp && s_hd_ent[i].pal == pal) return i;
    return -1;
}

/* Registry key of an entry's GPU image. Distinct from the N64 content hashes (FNV-1a over a tagged key). */
static uint64_t hd_hash(int i)
{
    const HdEnt *e = &s_hd_ent[i];
    uint8_t k[10] = { 'H', 'D', 'T', 'X', (uint8_t) e->set, (uint8_t) (e->set >> 8), e->bmp, e->pal,
                      (uint8_t) s_hd_top_cap, (uint8_t) (s_hd_top_cap >> 8) };
    uint64_t h = 1469598103934665603ULL;
    int j;
    for (j = 0; j < 10; j++) { h ^= k[j]; h *= 1099511628211ULL; }
    return h;
}

TGfxTex turokHdTexture(const void *rpTextureSet, int nBitmap, int nPalette)
{
    int i = hd_find(rpTextureSet, nBitmap, nPalette);
    uint64_t hash;
    TGfxTex t;
    void *buf = NULL;
    if (i < 0) return TGFX_NULL;
    hash = hd_hash(i);
    t = tgfx_tex_lookup(hash);
    if (t != TGFX_NULL && tgfx_tex_alive(t)) {
        g_tgfx_tex_evictable = 1;                 /* re-created from the pack after an eviction */
        return tgfx_tex_create_hd(NULL, hash);    /* adopt under the caller's owner */
    }
    HD_LOCK();
    if (s_hd_state[i] == HD_READY && s_hd_creates < HD_CREATES_PER_FRAME) {
        buf = s_hd_buf[i]; s_hd_buf[i] = NULL;
        s_hd_state[i] = HD_IDLE;
        s_hd_pending--;
        s_hd_creates++;
    } else if (s_hd_state[i] == HD_IDLE && s_hd_pending < HD_MAX_PENDING) {
        s_hd_queue[(s_hd_qhead + s_hd_qn) % HD_MAX_PENDING] = i;
        s_hd_qn++;
        s_hd_pending++;
        s_hd_state[i] = HD_QUEUED;
#ifdef PLATFORM_3DS
        LightSemaphore_Release(&s_hd_wake, 1);
#else
        pthread_cond_signal(&s_hd_wake);
#endif
    }
    HD_UNLOCK();
    if (!buf) return TGFX_NULL;
    {
        const HdEnt *e = &s_hd_ent[i];
        TGfxHdImage im;
        uint32_t skip;
        int k = hd_skip(e, &skip);
        im.w = e->w >> k; im.h = e->h >> k;
        im.alpha = e->alpha;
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
        t = tgfx_tex_create_hd(&im, hash);
        free(buf);
        if (t != TGFX_NULL) { s_hd_n_made++; s_hd_made_bytes += im.bytes; }
        return t;
    }
}

void turokHdFrame(void)
{
    int i;
    s_hd_frame++;
    s_hd_creates = 0;
    if (g_cfg_debug && s_hd_fp && s_hd_frame % 600 == 0) {   /* the device plan's HD counters (debug 1) */
        char line[160];
        snprintf(line, sizeof line, "[hdtex] f=%u made=%u madeKB=%u read=%u fail=%u stale=%u pending=%d top=%d on=%d",
                 (unsigned) s_hd_frame, s_hd_n_made, (unsigned) (s_hd_made_bytes >> 10), s_hd_n_read, s_hd_n_fail, s_hd_n_stale,
                 s_hd_pending, s_hd_top_cap, g_turok_hd_active);
        hd_log(line);
    }
    if (!s_hd_fp || (!s_hd_pending && !s_hd_ready_new)) return;   /* unlocked peek: a stale read only delays a frame */
    HD_LOCK();
    s_hd_npick = 0;
    if (s_hd_ready_new) {
        s_hd_ready_new = 0;
        for (i = 0; i < s_hd_nent; i++)
            if (s_hd_fresh[i]) {
                s_hd_fresh[i] = 0;
                s_hd_ready_at[i] = s_hd_frame;     /* the stale clock is the main thread's */
                if (s_hd_npick < HD_MAX_PENDING) s_hd_pick[s_hd_npick++] = i;
            }
    }
    /* A read whose texture was not drawn again (left the view, level changed) gives its memory back. */
    for (i = 0; i < s_hd_nent; i++)
        if (s_hd_state[i] == HD_READY && s_hd_frame - s_hd_ready_at[i] > HD_STALE_FRAMES) {
            free(s_hd_buf[i]); s_hd_buf[i] = NULL;
            s_hd_state[i] = HD_IDLE;
            s_hd_pending--;
            s_hd_n_stale++;
        }
    HD_UNLOCK();
    /* A finished read reaches the screen at the texture's next draw: drop the N64 image it replaces, so every
     * cache holding that handle re-resolves (and the N64 image's memory goes back to the pool). */
    if (s_hd_npick && g_turok_hd_active) CTextureLoader__EvictDecoded(hd_pick_fresh);
}
