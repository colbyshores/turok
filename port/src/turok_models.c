/* turok_models.c -- the pack of new models: index, worker thread, resident looks (port/include/turok_models.h). */
#include "turok_models.h"
#include "turok_dev.h"         /* the boot log, compiled out of a release */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(PLATFORM_3DS)
#include <3ds.h>
#define MODEL_ALLOC(n) linearAlloc(n)           /* the main heap has under 4 MB to spare, the linear heap over 20 */
#define MODEL_FREE(p)  linearFree(p)
#define MODEL_BUDGET   (3u << 20)
#else
#include <pthread.h>
#define MODEL_ALLOC(n) malloc(n)
#define MODEL_FREE(p)  free(p)
#define MODEL_BUDGET   (256u << 20)
#endif

extern int g_cfg_new_models;                    /* config.c: 0 original, 1 new */
extern int turokFindDataFile(const char *name, char *path, size_t n);
extern uint32_t turokHdCartId(void);
extern uint32_t tgfx_native_frame_no(void);

#define MODEL_MAGIC   "TRKMDLP1"
#define MODEL_VERSION 4u
#define MODEL_LOOKS   128
#define MODEL_KEEP    900                       /* frames a look stays resident unused, while there is room */

typedef struct { char magic[8]; uint32_t version, cart, nlooks, file_size, index_crc, pad; } ModelHdr;
typedef struct { uint16_t object, pad; uint32_t off, size, crc; uint8_t part[TMODEL_NODES]; } ModelEnt;
_Static_assert(sizeof(ModelHdr) == 32 && sizeof(ModelEnt) == 80, "the pack's layout");

enum { M_IDLE, M_WANTED, M_READ, M_READY, M_BAD };
static ModelHdr         s_hdr;
static ModelEnt        *s_ent;
static FILE            *s_fp;                   /* the worker's once it runs */
static volatile int     s_state[MODEL_LOOKS];   /* WANTED and later IDLE are the main thread's to set, READ and BAD the worker's */
static uint8_t         *s_blob[MODEL_LOOKS];    /* allocated and freed by the main thread */
static uint32_t         s_used[MODEL_LOOKS], s_resident;
static int              s_queue[MODEL_LOOKS], s_qhead, s_qn;
#if defined(PLATFORM_3DS)
static LightLock        s_lock;
static LightSemaphore   s_wake;
#define LOCK()   LightLock_Lock(&s_lock)
#define UNLOCK() LightLock_Unlock(&s_lock)
#define WAKE()   LightSemaphore_Release(&s_wake, 1)
#else
static pthread_mutex_t  s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t   s_wake = PTHREAD_COND_INITIALIZER;
#define LOCK()   pthread_mutex_lock(&s_lock)
#define UNLOCK() pthread_mutex_unlock(&s_lock)
#define WAKE()   pthread_cond_signal(&s_wake)
#endif

static void model_log(const char *s)
{
#if defined(PLATFORM_3DS)
    plat3dsBootLog(s);
#else
    fprintf(stderr, "%s\n", s);
#endif
}

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    static uint32_t t[256];
    size_t i;
    if (!t[1]) {
        uint32_t k, b, v;
        for (k = 0; k < 256; k++) { for (v = k, b = 0; b < 8; b++) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1u))); t[k] = v; }
    }
    for (i = 0; i < n; i++) c = (c >> 8) ^ t[(c ^ p[i]) & 0xFF];
    return ~c;
}

/* Everything a draw will follow is inside the blob: checked once, here. */
static int look_ok(const uint8_t *b, uint32_t size)
{
    const TModel *m = (const TModel *) b;
    int l, g, k;
    uint32_t i;
    if (size < sizeof *m || !m->nbones || m->nbones > TMODEL_NODES || m->nnodes > TMODEL_NODES || m->nlods != TMODEL_LODS
        || !m->nslots || m->nslots > TMODEL_SLOTS || !(m->unit > 0.0f) || (m->skins & 3)
        || m->skins > size || (size - m->skins) / sizeof(TModelSkin) < m->nskins
        || (m->alts & 3) || m->alts > size || (size - m->alts) / sizeof(TModelAlt) < m->nalts) return 0;
    for (k = 0; k < m->nbones; k++) if (m->bone[k] >= m->nnodes) return 0;
    for (l = 0; l < m->nlods; l++) {
        if (!m->ngroups[l] || m->ngroups[l] > TMODEL_GROUPS) return 0;
        for (g = 0; g < m->ngroups[l]; g++) {
            const TModelMesh *e = &m->mesh[l][g];
            const int np = m->npal[l][g];
            if (m->slot[l][g] >= m->nslots || !np || np > TMODEL_PALETTE) return 0;
            for (k = 0; k < np; k++) if (m->pal[l][g][k] >= m->nbones) return 0;
            if (!e->nv || e->nv > 0xFFFF || !e->ni || (e->vtx & 3) || (e->idx & 1) || e->vtx > size || e->idx > size
                || (size - e->vtx) / sizeof(TGfxVtxN64) < e->nv || (size - e->idx) / 2 < e->ni) return 0;
            for (i = 0; i < e->ni; i++) if (((const uint16_t *) (b + e->idx))[i] >= e->nv) return 0;
            for (i = 0; i < e->nv; i++) {
                const uint16_t c = ((const TGfxVtxN64 *) (b + e->vtx))[i].flag;
                if ((c & 31) >= np || ((c >> 5) & 31) >= np) return 0;
            }
        }
    }
    if (m->blocks) {
        const TModelSkin *s = (const TModelSkin *) (b + m->skins);
        if (m->nskins < 2 || s[0].bytes != s[1].bytes || m->blocks > size || size - m->blocks < s[0].bytes / 8) return 0;
    }
    for (k = 0; k < m->nskins; k++) {
        const TModelSkin *s = (const TModelSkin *) (b + m->skins) + k;
        if (s->slot >= m->nslots || s->tex > size || size - s->tex < s->bytes || !s->levels) return 0;
    }
    return 1;
}

static void read_look(int i)
{
    const ModelEnt *e = &s_ent[i];
    int ok = fseek(s_fp, (long) e->off, SEEK_SET) == 0 && fread(s_blob[i], 1, e->size, s_fp) == e->size
             && crc32_of(s_blob[i], e->size) == e->crc && look_ok(s_blob[i], e->size);
    LOCK();
    s_state[i] = ok ? M_READ : M_BAD;
    UNLOCK();
}

/* No float arithmetic runs here (one compare of a stored constant in look_ok), so its FPSCR mode does not matter; anything added
 * that computes with floats must set FZ and DN first (CLAUDE.md 9c R1). */
#if defined(PLATFORM_3DS)
static void worker(void *arg)
#else
static void *worker(void *arg)
#endif
{
    (void) arg;
    for (;;) {
        int i = -1;
#if defined(PLATFORM_3DS)
        LightSemaphore_Acquire(&s_wake, 1);
        LOCK();
#else
        LOCK();
        while (!s_qn) pthread_cond_wait(&s_wake, &s_lock);
#endif
        if (s_qn) { i = s_queue[s_qhead]; s_qhead = (s_qhead + 1) % MODEL_LOOKS; s_qn--; }
        UNLOCK();
        if (i >= 0) read_look(i);
    }
}

void turokModelsInit(void)
{
    char path[512], line[160];
    size_t n;
    if (!turokFindDataFile("new_models.pak", path, sizeof path) || !(s_fp = fopen(path, "rb"))) return;
    if (fread(&s_hdr, 1, sizeof s_hdr, s_fp) != sizeof s_hdr || memcmp(s_hdr.magic, MODEL_MAGIC, 8) || s_hdr.version != MODEL_VERSION
        || !s_hdr.nlooks || s_hdr.nlooks > MODEL_LOOKS) goto bad;
    n = s_hdr.nlooks * sizeof *s_ent;
    s_ent = (ModelEnt *) malloc(n);
    if (!s_ent || fread(s_ent, 1, n, s_fp) != n || crc32_of((const uint8_t *) s_ent, n) != s_hdr.index_crc) goto bad;
    if (fseek(s_fp, 0, SEEK_END) || (uint32_t) ftell(s_fp) != s_hdr.file_size) goto bad;
    for (n = 0; n < s_hdr.nlooks; n++)
        if (s_ent[n].off > s_hdr.file_size || s_ent[n].size > s_hdr.file_size - s_ent[n].off) goto bad;
#if defined(PLATFORM_3DS)
    {   /* below the main thread, as the texture reader is: a read only ever uses time nobody else wants */
        s32 prio = 0x30;
        LightLock_Init(&s_lock);
        LightSemaphore_Init(&s_wake, 0, 0x7FFF);
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        if (!threadCreate(worker, NULL, 16 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, true)) goto bad;
    }
#else
    {   pthread_t t; if (pthread_create(&t, NULL, worker, NULL)) goto bad; pthread_detach(t); }
#endif
    snprintf(line, sizeof line, "[models] %s: %u looks, %u KB", path, (unsigned) s_hdr.nlooks, (unsigned) (s_hdr.file_size >> 10));
    model_log(line);
    return;
bad:
    snprintf(line, sizeof line, "[models] %s is not usable - original models", path);
    model_log(line);
    fclose(s_fp);
    s_fp = NULL;
    free(s_ent);
    s_ent = NULL;
}

int turokModelsInstalled(void)
{   /* the looks name this cart's objects: another cart keeps its own models */
    return s_fp != NULL && s_ent != NULL && (turokHdCartId() == 0 || turokHdCartId() == s_hdr.cart);
}
int  turokModelsEnabled(void) { return g_cfg_new_models && turokModelsInstalled(); }
void turokModelsSetEnabled(int on) { g_cfg_new_models = on ? 1 : 0; }

int turokModelNames(int object)
{
    int i;
    for (i = 0; i < (int) s_hdr.nlooks && s_ent[i].object != object; i++) ;
    return i < (int) s_hdr.nlooks;
}

int turokModelFind(int object, const uint8_t *part, int nnodes)
{
    int i, n;
    for (i = 0; i < (int) s_hdr.nlooks; i++) {
        const ModelEnt *e = &s_ent[i];
        if (e->object != object) continue;
        for (n = 0; n < nnodes && (e->part[n] == 0xFF || e->part[n] == part[n]); n++) ;
        if (n == nnodes) return i;
    }
    return -1;
}

unsigned turokModelBody(const TModel *m, int node, int part)
{
    const TModelAlt *a = (const TModelAlt *) ((const uint8_t *) m + m->alts);
    uint32_t k;
    for (k = 0; k < m->nalts; k++)
        if (a[k].node == node && a[k].part == part) return a[k].body;
    return m->body[node];
}

const TModel *turokModelGet(int i)
{
    const uint32_t now = tgfx_native_frame_no();
    int st, k;
    LOCK();
    st = s_state[i];
    UNLOCK();
    s_used[i] = now;
    if (st == M_READ) { s_state[i] = st = M_READY; s_resident += s_ent[i].size; }
    if (st == M_READY) return (const TModel *) s_blob[i];
    if (st != M_IDLE) return NULL;
    /* make room: looks not drawn for a while go first; one in use never does */
    for (k = 0; k < (int) s_hdr.nlooks && s_resident + s_ent[i].size > MODEL_BUDGET; k++)
        if (s_state[k] == M_READY && now - s_used[k] > MODEL_KEEP) {
            MODEL_FREE(s_blob[k]);
            s_blob[k] = NULL;
            s_resident -= s_ent[k].size;
            s_state[k] = M_IDLE;
        }
    if (s_resident + s_ent[i].size > MODEL_BUDGET || !(s_blob[i] = (uint8_t *) MODEL_ALLOC(s_ent[i].size))) return NULL;
    LOCK();
    s_state[i] = M_WANTED;
    s_queue[(s_qhead + s_qn++) % MODEL_LOOKS] = i;
    WAKE();
    UNLOCK();
    return NULL;
}

static TGfxTex skin_image(int look, const TModelSkin *s, const void *data, uint64_t id)
{
    TGfxHdImage im;
    memset(&im, 0, sizeof im);
    im.w = s->w; im.h = s->h; im.levels = s->levels;
    im.data = data;
    im.bytes = s->bytes;
    im.bias_w = s->w; im.bias_h = s->h;
    return tgfx_tex_create_hd(&im, 0x54524B4D444C0000ull ^ ((uint64_t) s_ent[look].crc << 16) ^ id);
}

TGfxTex turokModelTexture(int look, int skin)
{
    const TModel *m = (const TModel *) s_blob[look];
    const TModelSkin *s = (const TModelSkin *) (s_blob[look] + m->skins) + skin;
    return skin_image(look, s, s_blob[look] + s->tex, (uint64_t) skin);
}

/* Cold: once per combination a fight reaches. An ETC1 block is 8 bytes that depend on nothing else, so whole blocks are taken. */
TGfxTex turokModelDamaged(int look, unsigned regions)
{
    const uint8_t *b = s_blob[look];
    const TModel *m = (const TModel *) b;
    const TModelSkin *s = (const TModelSkin *) (b + m->skins);
    uint8_t *mix;
    TGfxTex t;
    uint32_t i;
    if (!regions) return turokModelTexture(look, 0);
    if (!(mix = (uint8_t *) MODEL_ALLOC(s->bytes))) return TGFX_NULL;
    for (i = 0; i < s->bytes / 8; i++)
        memcpy(mix + i * 8, b + s[(regions >> (b[m->blocks + i] & 31)) & 1].tex + i * 8, 8);
    t = skin_image(look, s, mix, 0x8000u | regions);
    MODEL_FREE(mix);
    return t;
}
