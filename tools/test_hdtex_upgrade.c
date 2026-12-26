/* test_hdtex_upgrade.c -- every texture in view reaches its pack image, whatever the reader's timing
 * (port/src/common/08_hdtex.inc; run-data/hdtex_wrong_image_2026-12-19).
 *
 * The engine keeps the image a draw returned (its texture latch and the static/still/section replay caches) and asks
 * turokHdTexture again only when that image dies. So an answer of TGFX_NULL ("draw the N64 decode") is final for that
 * texture until something evicts its decode. Before this test's fix, two such answers were never followed up: a
 * request refused because every read slot was out (more textures in view than the pack's pending cap), and a finished
 * read asked for in a frame whose `maxmake` allowance was spent. Which textures ever got their pack image was then
 * decided by the reader's timing in the first frames of a view: the HD option showed a different mix of HD and N64
 * textures from run to run at the same pose.
 *
 * Compiles the REAL .inc (like tools/test_hdtex_pool.c) twice, PC and fake-3DS, with a caller that behaves like the
 * engine: per texture identity it keeps the handle it was given, asks again only when that handle is dead, and draws
 * the N64 decode (a "raw" image that stays alive until CTextureLoader__EvictDecoded picks it) after a TGFX_NULL.
 * The view holds more HD identities than the HD pack has read slots, and more baked identities than the baked pack
 * has, so both refusals happen. Run at two frame paces (reads landing within a frame, and many frames per read).
 * A third run changes the view while every read slot is held by textures that left it (their reads land unasked and
 * age out only after HD_STALE_FRAMES), so the requests of the textures in view wait past HD_WANT_FRAMES.
 * Asserts, per run: within the frame budget every identity draws the pack image the selection rule says (HD where the
 * HD pack has it, else baked), at most `maxmake` images are made per pack per frame, no read fails, and nothing stays
 * pending at the end. Usage: test_hdtex_upgrade <dir>. Prints PASS/FAIL lines; exit 1 on failure. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/stat.h>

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
static void *linearAlloc(size_t n) { return malloc(n); }
static void  linearFree(void *p) { free(p); }
#endif
void plat3dsBootLog(const char *msg) { (void) msg; }

#include "turok_hdtex.h"
int g_cfg_hdtex = 1, g_cfg_debug = 0, g_tgfx_tex_evictable;
static char s_dir[256];
int turokFindDataFile(const char *name, char *out, size_t n)
{
    struct stat st;
    snprintf(out, n, "%s/%s", s_dir, name);
    return stat(out, &st) == 0;
}

/* ---- the backend's texture registry (GL semantics: evict keeps slot and hash, alive turns false) ------------ */
#define MAXTEX 256
static struct { uint64_t hash; int used, alive; } s_tex[MAXTEX];
static int s_ntex, s_made_frame[2], s_made_peak[2], s_made_total;
TGfxTex tgfx_tex_lookup(uint64_t h)
{
    int i;
    for (i = 0; i < s_ntex; i++) if (s_tex[i].used && s_tex[i].hash == h) return (TGfxTex) (i + 1);
    return TGFX_NULL;
}
int  tgfx_tex_alive(TGfxTex t) { return t >= 1 && (int) t <= s_ntex && s_tex[t - 1].used && s_tex[t - 1].alive; }
void tgfx_tex_evict(TGfxTex t) { if (t >= 1 && (int) t <= s_ntex) s_tex[t - 1].alive = 0; }
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t hash)
{
    TGfxTex t = tgfx_tex_lookup(hash);
    if (!im) return t;                            /* adopt an existing image */
    if (t == TGFX_NULL) {
        if (s_ntex >= MAXTEX) return TGFX_NULL;
        t = (TGfxTex) (++s_ntex);
        s_tex[t - 1].hash = hash; s_tex[t - 1].used = 1;
    }
    s_tex[t - 1].alive = 1;
    s_made_total++;
    return t;
}

/* ---- the engine's side: identities, their cached handles and the raw decode ---------------------------------- */
#define NSETS   48
#define NHD     20                                /* > the HD pack's 8 read slots */
#define NBAKED  48                                /* > the baked pack's 32 read slots */
uint8_t g_test_rom[NSETS * 64];
typedef struct { int set, bmp, pal; } Id;
static Id s_id[NBAKED];                           /* baked identities: set i, bmp 0; the first NHD also have HD */
enum { K_NONE, K_RAW, K_PACK };
static int s_kind[NBAKED], s_raw_alive[NBAKED];
static TGfxTex s_handle[NBAKED];
void CTextureLoader__InvalidateTextureCache(void) {}
void CTextureLoader__EvictDecoded(int (*pick)(const void *, int, int))
{
    int i;
    for (i = 0; i < NBAKED; i++)
        if (s_kind[i] == K_RAW && s_raw_alive[i] && pick(g_test_rom + 64 * s_id[i].set, s_id[i].bmp, s_id[i].pal))
            s_raw_alive[i] = 0;
}

#include "../port/src/crc32.c"
#include "../port/src/common/08_hdtex.inc"

/* One draw, the engine's way: keep a live image, else ask the selection seam, else decode the N64 texture. */
static void draw(int i)
{
    TGfxTex t;
    if (s_kind[i] == K_RAW && s_raw_alive[i]) return;
    if (s_kind[i] == K_PACK && tgfx_tex_alive(s_handle[i])) return;
    t = turokHdTexture(g_test_rom + 64 * s_id[i].set, s_id[i].bmp, s_id[i].pal);
    if (t != TGFX_NULL) { s_kind[i] = K_PACK; s_handle[i] = t; }
    else { s_kind[i] = K_RAW; s_raw_alive[i] = 1; }
}
/* The image identity i should end on: its HD entry (option on), else its baked entry. */
static int want_pack(int i) { return (g_turok_hd_active && i < NHD) ? PK_HD : PK_BAKED; }
static int draws_wanted(int i)
{
    const HdPack *pk = &s_pk[want_pack(i)];
    const int e = hd_find_set(pk, s_id[i].set, s_id[i].bmp, s_id[i].pal);
    return s_kind[i] == K_PACK && tgfx_tex_alive(s_handle[i]) && e >= 0 && s_handle[i] == tgfx_tex_lookup(hd_hash(pk, e));
}

/* ---- synthetic packs (small chains: the reader is quick, so many reads land in the same frame) ---------------- */
static uint32_t lcg(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v & 0xFFFF); wr16(p + 2, v >> 16); }
static void write_pack(const char *name, const char *magic, int n, int fmt, uint32_t cart, uint32_t seed)
{
    const uint32_t w = 32, h = 32, levels = 3, data_off = HD_HDR_BYTES + (uint32_t) n * HD_ENT_BYTES;
    uint32_t size = 0, lw = w, lh = h, off = data_off, total, i, j, k;
    uint8_t *f;
    char path[600];
    FILE *fp;
    for (k = 0; k < levels; k++, lw >>= 1, lh >>= 1) size += hd_level_bytes(lw, lh, fmt);
    total = data_off + (uint32_t) n * size;
    f = (uint8_t *) calloc(1, total);
    memcpy(f, magic, 8); wr32(f + 8, HD_VERSION); wr32(f + 12, (uint32_t) n); wr32(f + 16, HD_HDR_BYTES);
    wr32(f + 20, data_off); wr32(f + 24, total); wr32(f + 32, cart);
    for (i = 0; i < (uint32_t) n; i++, off += size) {
        uint8_t *e = f + HD_HDR_BYTES + i * HD_ENT_BYTES;
        for (j = 0; j < size; j++) f[off + j] = (uint8_t) lcg(&seed);
        wr16(e, (uint32_t) s_id[i].set); e[2] = (uint8_t) s_id[i].bmp; e[3] = (uint8_t) s_id[i].pal;
        wr16(e + 4, w); wr16(e + 6, h); e[8] = (uint8_t) fmt; e[9] = (uint8_t) levels; e[10] = 5; e[11] = 5;
        wr32(e + 12, off); wr32(e + 16, size); wr32(e + 20, turokCrc32(f + off, size)); wr32(e + 24, turokCrc32(f + off, size));
    }
    wr32(f + 28, turokCrc32(f + HD_HDR_BYTES, (uint32_t) n * HD_ENT_BYTES));
    snprintf(path, sizeof path, "%s/%s", s_dir, name);
    fp = fopen(path, "wb");
    if (!fp || fwrite(f, 1, total, fp) != total) { perror(path); exit(2); }
    fclose(fp);
    free(f);
}

static int fails;
static void check(int cond, const char *what)
{
    printf("%s  %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) fails++;
}

/* Which identities a frame draws: all, except in the view-change run (frame 0 all, then only the HD identities the
 * first frame could not queue, then all again from frame `back`). */
static int s_vc_back;
static int in_view(int f, int i)
{
    if (!s_vc_back || f == 0 || f >= s_vc_back) return 1;
    return i >= s_pk[PK_HD].nslot && i < NHD;
}
/* One run of the view: `frames` frames at `pace_us` per frame. Returns the frame every identity was right, or -1. */
static int run_view(int frames, int pace_us, const char *label)
{
    char line[256];
    int f, i, settled = -1, over = 0, p;
    memset(s_kind, 0, sizeof s_kind); memset(s_raw_alive, 0, sizeof s_raw_alive); memset(s_handle, 0, sizeof s_handle);
    s_made_peak[0] = s_made_peak[1] = 0;
    for (f = 0; f < frames; f++) {
        int right = 0;
        const unsigned made0[2] = { s_pk[0].n_made, s_pk[1].n_made };   /* images made this frame, per pack */
        for (i = 0; i < NBAKED; i++) if (in_view(f, i)) draw(i);
        for (p = 0; p < PK_N; p++) {
            s_made_frame[p] = (int) (s_pk[p].n_made - made0[p]);
            if (s_made_frame[p] > s_made_peak[p]) s_made_peak[p] = s_made_frame[p];
            if (s_made_frame[p] > s_pk[p].maxmake) over = 1;
        }
        for (i = 0; i < NBAKED; i++) right += draws_wanted(i);
        if (right == NBAKED && settled < 0 && (!s_vc_back || f >= s_vc_back)) settled = f;
        turokHdFrame();
        if (pace_us) usleep((useconds_t) pace_us);
    }
    {
        int hd_right = 0, baked_right = 0, raw = 0;
        for (i = 0; i < NBAKED; i++) {
            if (s_kind[i] == K_RAW) raw++;
            else if (draws_wanted(i)) { if (want_pack(i) == PK_HD) hd_right++; else baked_right++; }
        }
        snprintf(line, sizeof line, "%s: every identity draws its pack image (HD %d/%d, baked %d/%d, N64 decode %d; "
                 "settled at frame %d of %d)", label, hd_right, g_turok_hd_active ? NHD : 0, baked_right,
                 NBAKED - (g_turok_hd_active ? NHD : 0), raw, settled, frames);
        check(settled >= 0, line);
    }
    snprintf(line, sizeof line, "%s: images made per frame within maxmake (peak HD %d <= %d, baked %d <= %d)", label,
             s_made_peak[PK_HD], s_pk[PK_HD].maxmake, s_made_peak[PK_BAKED], s_pk[PK_BAKED].maxmake);
    check(!over, line);
    return settled;
}

int main(int argc, char **argv)
{
    static uint8_t index[4 + 4 * (NSETS + 1)];
    uint32_t cart, s;
    int i, f;
    char line[256];
    if (argc < 2) { fprintf(stderr, "usage: %s <dir>\n", argv[0]); return 2; }
    snprintf(s_dir, sizeof s_dir, "%s", argv[1]);
    index[3] = NSETS;
    for (s = 0; s <= NSETS; s++) { index[4 + 4 * s + 2] = (uint8_t) ((s * 64) >> 8); index[4 + 4 * s + 3] = (uint8_t) (s * 64); }
    cart = turokCrc32(index, sizeof index);
    for (i = 0; i < NBAKED; i++) { s_id[i].set = i; s_id[i].bmp = 0; s_id[i].pal = 0; }
    write_pack("hd_textures.pak", "TRKHDPK1", NHD, 0, cart, 777u);
    write_pack("n64_textures.pak", "TRKN64PK", NBAKED, 2, cart, 999u);

    turokHdInit();
    turokHdRegisterTextureSets(index, g_test_rom);
    check(s_pk[PK_HD].fp && s_pk[PK_BAKED].fp && s_pk[PK_HD].nslot < NHD && s_pk[PK_BAKED].nslot < NBAKED,
          "both packs open; the view holds more identities than each pack has read slots");

    /* HD on: reads land within a frame (the first frames' requests all finish together), then many frames per read. */
    run_view(200, 3000, "HD on, slow frames");
    for (i = 0; i < s_ntex; i++) s_tex[i].alive = 0;     /* a new view: nothing resident */
    run_view(1500, 200, "HD on, fast frames");
    for (i = 0; i < s_ntex; i++) s_tex[i].alive = 0;
    s_vc_back = HD_STALE_FRAMES + 2 * HD_WANT_FRAMES;
    run_view(s_vc_back + 400, 200, "HD on, view change with every read slot held");
    s_vc_back = 0;
    /* HD off: the baked pack alone serves every identity (the HD ones included). */
    turokHdSetEnabled(0);
    for (i = 0; i < s_ntex; i++) s_tex[i].alive = 0;
    run_view(200, 3000, "HD off, slow frames");

    for (f = 0; f < 4000 && (s_pk[PK_HD].pending || s_pk[PK_BAKED].pending); f++) { turokHdFrame(); usleep(200); }
    snprintf(line, sizeof line, "no read failed (%u + %u), nothing pending after the drain",
             s_pk[PK_HD].n_fail, s_pk[PK_BAKED].n_fail);
    check(!s_pk[PK_HD].n_fail && !s_pk[PK_BAKED].n_fail && !s_pk[PK_HD].pending && !s_pk[PK_BAKED].pending, line);
    turokHdShutdown();
    printf("test_hdtex_upgrade (%s): %s\n",
#ifdef PLATFORM_3DS
           "fake-3DS",
#else
           "PC",
#endif
           fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
