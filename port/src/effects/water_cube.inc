/* === water_cube.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_water 3: the water shows baked maps of its surroundings laid over the sky, one per grid cell of water. The mirrored ray runs to the
 * walls of a box fitted round the cell, and the map is looked up toward that point from where it was captured. The box has no lid: a ray
 * that climbs over its walls meets open air, and there the map gives way to the sky (the fade, turok_fx.h TurokFxWaterCube).
 * Not a header; the include order in the host file is load-bearing. */
#include "tgfx_etc1.h"      /* the pack's ETC1A4 faces */

/* ============================ the probes (the cube pack) ============================
 * water_cubes.pak, built by tools/make_water_pack.sh from the player's own ROM (never shipped, never committed). Little endian:
 *   header 32 B  char magic[8] "TRKWCP01"; u32 version 1; u32 nlevel; u32 index_off; u32 file_size; u32 top; u32 0
 *   index        nlevel x 16 B: i32 level; u32 region signature (turok_fx_game_water's); u32 nprobe; u32 probe_off
 *   probe        68 B: f32 elev; f32 cell[4] (the water it serves: x0 z0 x1 z1); f32 box[4] (the walls, fitted);
 *                f32 top; f32 cap[3]; u32 n (level 0's face size); u32 levels; u32 data_off; u32 face_bytes
 *   data         per probe, six faces (+X -X +Y -Y +Z -Z) of `face_bytes`: an ETC1A4 mip chain from n down to 8,
 *                PICA tiled, image row 0 = texture memory row 0 = the face's t = 1 row (tex3ds output)
 * A level whose signature differs (another ROM, another collision) loads no probe, and water no probe serves (no pack, a
 * small pool) has no overlay: it reflects the sky, as at fx_water 1. */
/* pool: -1 = serves none; asked: its map is made or on its way; in: how far it has come in over the sky */
typedef struct { float elev, cell[4], box[4], top, cap[3]; TGfxTex map; int pool, n; uint32_t off, fbytes, skip; float in; uint8_t asked; } FxwProbe;
typedef struct { uint16_t at[4]; uint8_t face, fx, fy; } FxwMapTexel;   /* the 2 x 2 texels in the face, 1/256 weights */
typedef struct { uint32_t off, fbytes, skip, gen; int n, probe; uint32_t *out; uint8_t ok; } FxwJob;   /* out: 2n x 2n RGBA8 */
static struct {
    FxwProbe     probe[WATER_PROBE_MAX];
    int          n;
    int          level; uint32_t sig;     /* the maps' names are made of these */
    uint32_t     gen;                     /* counts the probe lists: a map made for an older one is dropped */
    FxwMapTexel *texel;                   /* per texel of a map its place in the cube, for faces of texel_n */
    int          texel_n;
#if defined(PLATFORM_3DS)
    FxwJob         job;                   /* the main thread's while job_state is 0 or 2, the map thread's while it is 1 */
    int            job_state;             /* 0 idle, 1 asked, 2 made */
    FILE          *job_fp;                /* the map thread's */
    LightSemaphore job_wake;
#endif
} s_cube;
static void water_cube_release(void)
{
    int i;
    s_cube.gen++;
    for (i = 0; i < s_cube.n; i++) slot_tex_drop(&s_cube.probe[i].map);
    s_cube.n = 0;
}

/* The face size a backend wants: the 3DS 64; the PC by its render height (64 up to 600 lines, 128 up to 1000,
 * 256 above), capped by what the pack holds. */
static int fxw_face_want(void)
{
#if defined(PLATFORM_3DS)
    return 64;
#else
    int w = 0, h = 0;
    tgfx_target_size(&w, &h);
    return h <= 600 ? 64 : (h <= 1000 ? 128 : 256);
#endif
}
/* The probe's cube as one 2n x 2n texture (turok_fx.h, TurokFxWaterCube.map). The PICA samples a cube map many times slower than a
 * 2-D texture (a pool filling the screen: 58 against 20 ms of GPU a frame), and a reflected ray never points far under the horizon, so one
 * paraboloid map holds all of it. The table of source texels is made once a load. All of this up to fxw_bake runs on the 3DS's map thread. */
static int fxw_map_table(int n)
{
    static const float ax[6][9] = {   /* per face, the direction's rows: s, t (GL's, -1..1), the major axis */
        { 0, 0, -1, 0, -1, 0, 1, 0, 0 }, { 0, 0, 1, 0, -1, 0, -1, 0, 0 }, { 1, 0, 0, 0, 0, 1, 0, 1, 0 },
        { 1, 0, 0, 0, 0, -1, 0, -1, 0 }, { 1, 0, 0, 0, -1, 0, 0, 0, 1 }, { -1, 0, 0, 0, -1, 0, 0, 0, -1 } };
    const int m = 2 * n;
    int x, y;
    if (s_cube.texel && s_cube.texel_n == n) return 1;
    free(s_cube.texel);
    s_cube.texel = (FxwMapTexel *) malloc((size_t) m * m * sizeof *s_cube.texel);
    if (!s_cube.texel) return 0;
    s_cube.texel_n = n;
    for (y = 0; y < m; y++)
        for (x = 0; x < m; x++) {
            FxwMapTexel *t = &s_cube.texel[y * m + x];
            const float a = (((float) x + 0.5f) / (float) n - 1.0f) * TURFX_WMAP_R, b = (((float) y + 0.5f) / (float) n - 1.0f) * TURFX_WMAP_R;
            const float d[3] = { 2.0f * a, 1.0f - a * a - b * b, 2.0f * b };
            const float mx = fabsf(d[0]), my = fabsf(d[1]), mz = fabsf(d[2]);
            const int f = (mx >= my && mx >= mz) ? (d[0] < 0.0f) : (my >= mz) ? 2 + (d[1] < 0.0f) : 4 + (d[2] < 0.0f);
            const float *r = ax[f], q = 1.0f / (d[0] * r[6] + d[1] * r[7] + d[2] * r[8]);
            const float s = ((d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) * q + 1.0f) * 0.5f * (float) n - 0.5f;
            const float v = ((d[0] * r[3] + d[1] * r[4] + d[2] * r[5]) * q + 1.0f) * 0.5f * (float) n - 0.5f;
            const int is = (int) (s + 1.0f) - 1, iv = (int) (v + 1.0f) - 1;   /* floor: s, v >= -0.5 */
            const int s0 = is < 0 ? 0 : is, s1 = is + 1 > n - 1 ? n - 1 : is + 1, v0 = iv < 0 ? 0 : iv, v1 = iv + 1 > n - 1 ? n - 1 : iv + 1;
            t->face = (uint8_t) f;
            t->fx = (uint8_t) ((s - (float) is) * 255.0f); t->fy = (uint8_t) ((v - (float) iv) * 255.0f);
            t->at[0] = (uint16_t) ((n - 1 - v0) * n + s0); t->at[1] = (uint16_t) ((n - 1 - v0) * n + s1);   /* the pack stores t = 1 first */
            t->at[2] = (uint16_t) ((n - 1 - v1) * n + s0); t->at[3] = (uint16_t) ((n - 1 - v1) * n + s1);
        }
    return 1;
}
static uint32_t fxw_mix(uint32_t a, uint32_t b, uint32_t f)   /* RGBA8 a + (b - a) * f / 256 */
{
    const uint32_t lo = 0x00FF00FFu;
    return ((((a & lo) * (256u - f) + (b & lo) * f) >> 8) & lo) | ((((a >> 8) & lo) * (256u - f) + ((b >> 8) & lo) * f) & ~lo);
}
static __attribute__((noinline)) void fxw_bake(FILE *fp, FxwJob *j)
{
    const int n = j->n, m = 2 * n;
    uint8_t *raw = (uint8_t *) malloc(6u * j->fbytes);
    uint32_t *face = (uint32_t *) malloc((size_t) n * n * 6 * 4);
    int i;
    j->ok = raw && face && j->out && fxw_map_table(n) && fseek(fp, (long) j->off, SEEK_SET) == 0
            && fread(raw, 1, 6u * j->fbytes, fp) == 6u * j->fbytes;
    if (j->ok) {
        for (i = 0; i < 6; i++) tgfx_etc1_decode(raw + (uint32_t) i * j->fbytes + j->skip, face + (size_t) i * n * n, (uint32_t) n, (uint32_t) n, 1);
        for (i = 0; i < m * m; i++) {
            const FxwMapTexel *e = &s_cube.texel[i];
            const uint32_t *p = face + (size_t) e->face * n * n;
            j->out[i] = fxw_mix(fxw_mix(p[e->at[0]], p[e->at[1]], e->fx), fxw_mix(p[e->at[2]], p[e->at[3]], e->fx), e->fy);
        }
    }
    free(raw); free(face);
}
static void fxw_job_of(FxwJob *j, int k)
{
    const FxwProbe *p = &s_cube.probe[k];
    j->off = p->off; j->fbytes = p->fbytes; j->skip = p->skip; j->n = p->n; j->probe = k; j->gen = s_cube.gen;
}
static void fxw_job_take(const FxwJob *j)
{
    FxwProbe *p = &s_cube.probe[j->probe];
    const int m = 2 * j->n;
    if (j->gen != s_cube.gen || !j->ok) return;       /* no map: the probe still serves its cell, the sky alone shows there */
    slot_tex_create(&p->map, m, m, j->out, 0x66787762616b6500ULL ^ ((uint64_t) (uint32_t) (s_cube.level * 64 + j->probe) << 40)
                                            ^ s_cube.sig ^ ((uint64_t) (uint32_t) j->n << 24));
}

#if defined(PLATFORM_3DS)
/* The maps come in while the level runs: a level holds up to 34, and making them all takes a second and more. One job at a time on
 * a thread below the main one, the nearest water first; the main thread makes the texture, one a frame, and the water reflects the
 * sky until its map fades in. */
static void fxw_worker(void *arg)
{
    (void) arg;
    plat3dsFloatMode();                          /* R1: the texel table is float arithmetic */
    for (;;) {
        LightSemaphore_Acquire(&s_cube.job_wake, 1);
        fxw_bake(s_cube.job_fp, &s_cube.job);
        __atomic_store_n(&s_cube.job_state, 2, __ATOMIC_RELEASE);
    }
}
static int fxw_worker_start(const char *path)
{
    static int s_state;                          /* 0 not tried, 1 runs, -1 cannot */
    s32 prio = 0x30;
    if (s_state) return s_state > 0;
    s_state = -1;
    if (!(s_cube.job_fp = fopen(path, "rb"))) return 0;
    LightSemaphore_Init(&s_cube.job_wake, 0, 1);
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (threadCreate(fxw_worker, NULL, 16 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, true)) s_state = 1;
    else { fclose(s_cube.job_fp); s_cube.job_fp = NULL; }
    return s_state > 0;
}
#endif

static __attribute__((noinline)) void fxw_probes_load(int level, uint32_t sig, int npool)
{
    char path[512];
    FILE *fp = NULL;
    uint8_t hd[32], ix[16], *tab = NULL;
    uint32_t nlev, k, nprobe = 0, poff = 0;
    int found = 0;
    if (turokFindDataFile("water_cubes.pak", path, sizeof path)) fp = fopen(path, "rb");
    if (!fp) return;
    if (fread(hd, 1, 32, fp) != 32 || memcmp(hd, "TRKWCP01", 8) != 0 || fx_rd32(hd + 8) != 1) { fclose(fp); return; }
    nlev = fx_rd32(hd + 12);
    if (fseek(fp, (long) fx_rd32(hd + 16), SEEK_SET) != 0) { fclose(fp); return; }
    for (k = 0; k < nlev && !found; k++) {
        if (fread(ix, 1, 16, fp) != 16) break;
        if ((int) fx_rd32(ix) != level) continue;
        found = 1;
        if (fx_rd32(ix + 4) != sig) {   /* the pack was baked from other collision data */
            fclose(fp);
            return;
        }
        nprobe = fx_rd32(ix + 8); poff = fx_rd32(ix + 12);
    }
    if (nprobe > WATER_PROBE_MAX) nprobe = WATER_PROBE_MAX;
    tab = nprobe ? (uint8_t *) malloc(nprobe * 68u) : NULL;
    if (!tab || fseek(fp, (long) poff, SEEK_SET) != 0 || fread(tab, 68, nprobe, fp) != nprobe) nprobe = 0;
    for (k = 0; k < nprobe; k++) {
        const uint8_t *pr = tab + k * 68u;
        FxwProbe *p = &s_cube.probe[s_cube.n];
        uint32_t f, lv = 0, skip = 0;
        const uint32_t n = fx_rd32(pr + 52), levels = fx_rd32(pr + 56), want = (uint32_t) fxw_face_want();
        if (n < 8 || n > 1024 || (n & (n - 1)) || levels < 1) break;
        memset(p, 0, sizeof *p);
        p->elev = fx_rdf(pr);
        for (f = 0; f < 4; f++) { p->cell[f] = fx_rdf(pr + 4 + 4 * f); p->box[f] = fx_rdf(pr + 20 + 4 * f); }
        p->top = fx_rdf(pr + 36);
        p->cap[0] = fx_rdf(pr + 40); p->cap[1] = fx_rdf(pr + 44); p->cap[2] = fx_rdf(pr + 48);
        p->off = fx_rd32(pr + 60); p->fbytes = fx_rd32(pr + 64);
        while ((n >> lv) > want && lv + 1 < levels) { skip += (n >> lv) * (n >> lv); lv++; }   /* ETC1A4: 1 byte a texel */
        p->n = (int) (n >> lv); p->skip = skip;
        if (p->fbytes > (2u << 20) || p->skip + (uint32_t) p->n * (uint32_t) p->n > p->fbytes) break;
        s_cube.n++;
    }
    free(tab);
#if defined(PLATFORM_3DS)
    if (!fxw_worker_start(path))
#endif
    for (k = 0; k < (uint32_t) s_cube.n; k++) {  /* the PC: at once, a capture is of the finished level */
        FxwJob j;
        fxw_job_of(&j, (int) k);
        j.out = (uint32_t *) malloc((size_t) j.n * j.n * 16);
        fxw_bake(fp, &j);
        fxw_job_take(&j);
        free(j.out);
        s_cube.probe[k].asked = 1; s_cube.probe[k].in = 1.0f;
    }
    fclose(fp);
#if defined(PLATFORM_3DS)
    if (!s_cube.job_fp)
#endif
    { free(s_cube.texel); s_cube.texel = NULL; }
#if TUROK_DEV
    if (g_cfg_debug) turokLog("[fxw] level %d: %d pools, %d probes from %s", level, npool, s_cube.n, path);
#endif
}

/* Cold (level load, after the pools and the probes): the pool every probe serves, the smallest one at its elevation
 * whose box holds the capture point (the bake puts it on the pool's own water; the grid cell's centre may lie off a
 * small pool). */
static __attribute__((noinline)) void fxw_probe_pools(const WaterPool *pool, int npool)
{
    int i, k;
    for (k = 0; k < s_cube.n; k++) {
        FxwProbe *p = &s_cube.probe[k];
        float best = 0.0f;
        p->pool = -1;
        for (i = 0; i < npool; i++) {
            const WaterPool *pl = &pool[i];
            const float area = (pl->box[2] - pl->box[0]) * (pl->box[3] - pl->box[1]);
            if (TURFX_LT(16.0f, fabsf(p->elev - pl->elev))) continue;
            if (TURFX_LT(p->cap[0], pl->box[0] - 1.0f) || TURFX_LT(pl->box[2] + 1.0f, p->cap[0])) continue;
            if (TURFX_LT(p->cap[2], pl->box[1] - 1.0f) || TURFX_LT(pl->box[3] + 1.0f, p->cap[2])) continue;
            if (p->pool < 0 || TURFX_LT(area, best)) { p->pool = i; best = area; }
        }
    }
}

/* The larger of the two axis distances from the box b (x0 z0 x1 z1) to the rectangle c, 0 when they touch. */
static float fxw_rect_dist(const float c[4], const float b[4])
{
    float dx = TURFX_LT(b[2], c[0]) ? c[0] - b[2] : (TURFX_LT(c[2], b[0]) ? b[0] - c[2] : 0.0f);
    const float dz = TURFX_LT(b[3], c[1]) ? c[1] - b[3] : (TURFX_LT(c[3], b[1]) ? b[1] - c[3] : 0.0f);
    return TURFX_LT(dx, dz) ? dz : dx;
}


/* The weight of the pool's probe `self` at the water point (x, z), and the sum of those of the probes after it (drawn
 * later, over it): 1 - (d - dmin) / FXW_BLEND over the distance d to each probe's cell, normalised to sum 1. Continuous,
 * 1 inside a cell away from its neighbours, and never empty: water no cell covers goes to the nearest. Cold. */
#define FXW_BLEND 32.0f
static void water_cube_weights(int pool, int self, float x, float z, float *w, float *later)
{
    const float pt[4] = { x, z, x, z };
    float dmin = 1.0e9f, sum = 0.0f, own = 0.0f, after = 0.0f;
    int k;
    *w = 1.0f; *later = 0.0f;
    if (self < 0) return;
    for (k = 0; k < s_cube.n; k++)
        if (s_cube.probe[k].pool == pool) { const float d = fxw_rect_dist(s_cube.probe[k].cell, pt); if (TURFX_LT(d, dmin)) dmin = d; }
    for (k = 0; k < s_cube.n; k++) {
        float v;
        if (s_cube.probe[k].pool != pool) continue;
        v = 1.0f - (fxw_rect_dist(s_cube.probe[k].cell, pt) - dmin) * (1.0f / FXW_BLEND);
        if (!TURFX_LT(0.0f, v)) continue;
        sum += v;
        if (k == self) own = v;
        else if (k > self) after += v;
    }
    *w = own / sum; *later = after / sum;             /* sum >= 1: the nearest probe's own */
}

#if defined(PLATFORM_3DS)
/* Once a frame: the map that is ready becomes a texture, the nearest probe without one is asked for, and the new ones come in. */
#define FXW_IN (1.0f / 12.0f)
static __attribute__((noinline)) void fxw_maps_pump(void)
{
    const float eye[4] = { g_turok_fx.eye[0], g_turok_fx.eye[2], g_turok_fx.eye[0], g_turok_fx.eye[2] };
    const int state = __atomic_load_n(&s_cube.job_state, __ATOMIC_ACQUIRE);
    float best = 0.0f;
    int k, next = -1;
    for (k = 0; k < s_cube.n; k++) {
        FxwProbe *p = &s_cube.probe[k];
        if (p->map != TGFX_NULL && TURFX_LT(p->in, 1.0f)) p->in = TURFX_LT(p->in + FXW_IN, 1.0f) ? p->in + FXW_IN : 1.0f;
        if (!p->asked) { const float d = fxw_rect_dist(p->cell, eye); if (next < 0 || TURFX_LT(d, best)) { next = k; best = d; } }
    }
    if (state == 1) return;
    if (state == 2) { fxw_job_take(&s_cube.job); s_cube.job_state = 0; }
    if (next < 0) {                              /* all there: the buffers go */
        if (s_cube.job.out) { free(s_cube.job.out); s_cube.job.out = NULL; free(s_cube.texel); s_cube.texel = NULL; }
        return;
    }
    if (s_cube.job.out && s_cube.job.n != s_cube.probe[next].n) { free(s_cube.job.out); s_cube.job.out = NULL; }
    fxw_job_of(&s_cube.job, next);
    if (!s_cube.job.out && !(s_cube.job.out = (uint32_t *) malloc((size_t) s_cube.job.n * s_cube.job.n * 16))) return;
    s_cube.probe[next].asked = 1;
    __atomic_store_n(&s_cube.job_state, 1, __ATOMIC_RELEASE);
    LightSemaphore_Release(&s_cube.job_wake, 1);
}
#endif

/* ============================ what the water asks ============================ */
static void water_cube_load(int level, uint32_t sig, const WaterPool *pool, int npool)
{
    s_cube.level = level; s_cube.sig = sig;
    fxw_probes_load(level, sig, npool);
    fxw_probe_pools(pool, npool);
}
static void water_cube_frame(void)
{
#if defined(PLATFORM_3DS)
    if (s_cube.n || s_cube.job_state) { turok_fx_view_now(); fxw_maps_pump(); }
#endif
}
static int water_cube_probes(void) { return s_cube.n; }
static const float *water_cube_cell(int probe) { return s_cube.probe[probe].cell; }
static int water_cube_ready(int probe) { return s_cube.probe[probe].map != TGFX_NULL; }

static int water_cube_serving(int pool, const float b[4], uint8_t probe[WATER_PROBE_MAX])
{
    float reach = 1.0e9f;
    int k, n = 0;
    /* no point of the section is farther than `reach` from its nearest probe: the farthest point's distance (the footprint grown by
     * the cell) to the probe that is nearest by that measure */
    for (k = 0; k < s_cube.n; k++) {
        const float *c = s_cube.probe[k].cell;
        float far_ = 0.0f;
        if (s_cube.probe[k].pool != pool) continue;
        if (TURFX_LT(far_, c[0] - b[0])) far_ = c[0] - b[0];
        if (TURFX_LT(far_, b[2] - c[2])) far_ = b[2] - c[2];
        if (TURFX_LT(far_, c[1] - b[1])) far_ = c[1] - b[1];
        if (TURFX_LT(far_, b[3] - c[3])) far_ = b[3] - c[3];
        if (TURFX_LT(far_, reach)) reach = far_;
    }
    for (k = 0; k < s_cube.n; k++)
        if (s_cube.probe[k].pool == pool && TURFX_LT(fxw_rect_dist(s_cube.probe[k].cell, b), reach + FXW_BLEND)) probe[n++] = (uint8_t) k;
    return n;
}

#define FXW_LID_FADE 0.30f    /* the picture fades out over this last part of the walls' height */
static void water_cube_params(int probe, float h, const TGfxNativeDraw *water, const float proj[16], TurokFxWaterCube *c)
{
    const FxwProbe *p = &s_cube.probe[probe];
    c->map = p->map;
    memcpy(c->box, p->box, sizeof c->box);
    memcpy(c->cap, p->cap, sizeof c->cap);
    c->lid[1] = 1.0f / (FXW_LID_FADE * (TURFX_LT(h + 1.0f, p->top) ? p->top - h : 1.0f));
    c->lid[0] = p->top * c->lid[1];
    c->clear[0] = 1.0f; c->clear[1] = 0.0f;
    if (water->st_gf) {
        float A, B;
        water_depth_line(proj, g_turok_fx.eye, &A, &B);
        c->clear[0] = 1.0f - (A * (float) water->st_fmul + (float) water->st_foff) * (1.0f / 255.0f);
        c->clear[1] = -B * (float) water->st_fmul * (1.0f / 255.0f);
    }
    if (TURFX_LT(p->in, 1.0f)) { c->clear[0] *= p->in; c->clear[1] *= p->in; }   /* just made: it comes in over the sky */
}
