/* === fx_water.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The water: which translucent sections are water, the pools and groups they belong to, the groups' meshes, the wobble of
 * the surface (fx_water_warp) and what the surface reflects (fx_water): the sky, the baked surroundings or a mirror image.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxWaterDraw *g_turok_fx_water_cur;

/* The sky texcoord of a world point on the top sky layer, as CScene__DrawSky builds it:
 *   raw = (p.xz - 0.5 * eye.xz + scroll) * sky_k,   uv = raw * sky_ts (the material's scale)
 * so uv = p.xz * a + b. The integer part of the eye's own uv is removed from b: the texture repeats, and
 * it keeps the numbers a vertex shader handles small (f24 on the PICA). */
void turok_fx_sky_affine(float pad_s, float pad_t, int flip_v, float out[4])
{
    const TurokFxFrame *f = &g_turok_fx;
    /* A black sky (an indoor level's) is one point of the texture: far water turns the sky plane's uv by whole repeats from
     * pixel to pixel, and on the PICA such a lookup costs several times the rest of the pixel. */
    const float k = TURFX_LT(0.0f, f->sky_tint[0] + f->sky_tint[1] + f->sky_tint[2]) ? f->sky_k : 0.0f;
    float as = k * f->sky_ts * pad_s, at = k * f->sky_tt * pad_t;
    float bs = (f->sky_scroll[0] - 0.5f * f->eye[0]) * as;
    float bt = (f->sky_scroll[1] - 0.5f * f->eye[2]) * at;
    float es = f->eye[0] * as + bs, et = f->eye[2] * at + bt;   /* the eye's own uv */
    bs -= (float) turok_fx_f2i(es);   /* whole repeats removed (nearest, not floor: the texture repeats, and */
    bt -= (float) turok_fx_f2i(et);   /* the eye's own uv lands in [-0.5, 0.5]); no floorf, no vcvt (9c R2/R6) */
    if (flip_v) { at = -at; bt = 1.0f - bt; }
    out[0] = as; out[1] = at; out[2] = bs; out[3] = bt;
}

#include "tgfx_etc1.h"      /* the pack's ETC1A4 faces */

const TurokFxWreflDraw *g_turok_fx_wrefl_cur;

static int      s_fxw_level = -1;
static uint32_t s_fxw_frame;
static void turok_fx_water_level(int level) { s_fxw_level = level; }

/* ============================ seam 2: the water surface ============================
 * A water surface is a translucent world section that is flat in world space. The classification runs
 * where the draw is staged (the one place both backends' draws pass through), only while fx_water is on,
 * and marks the record's material with TGFX_MF_WATER. The section's object->world rows and the world
 * projection go to a small per-frame side table, read back in stream order at replay. */
static TurokFxWaterDraw s_fx_water[TURFX_WATER_MAX];
static uint32_t         s_fx_water_idx[TURFX_WATER_MAX];   /* the record index each entry belongs to */
static float            s_fx_water_box[TURFX_WATER_MAX][5]; /* world x0, z0, x1, z1 and the water height (seam 2b) */
static int              s_fx_water_n, s_fx_water_cursor;
static unsigned         s_fx_water_refused;

_Static_assert(TGFX_RM_COUNT <= 32, "the render-mode masks are one word");
static int turok_fx_wrefl_assign(int entry, TGfxMesh m, const float b[5], const float *mv);
static int turok_fx_is_xlu_world(unsigned rm) { return rm < 32u && ((TURFX_XLU_WORLD_MASK >> rm) & 1u); }

/* Called for a staged (not culled) mesh draw while fx_water is on. `mv` is the draw's modelview (object ->
 * world: the projection carries the camera) in the interpreter's row-vector layout, M[i][j] = mv[i*4+j]. */
static __attribute__((noinline)) void turok_fx_water_stage(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv)
{
    const float *mn, *mx;
    float ex, ey, ez, wx, wy, wz, big;
    int i;
    if (!turok_fx_is_xlu_world(mat->key.render)) return;
    if (!tgfx_mesh_bounds(m, &mn, &mx)) return;
    ex = mx[0] - mn[0]; ey = mx[1] - mn[1]; ez = mx[2] - mn[2];
    /* the world-space extents of the object box (absolute row sums) */
    wx = fabsf(mv[0]) * ex + fabsf(mv[4]) * ey + fabsf(mv[8]) * ez;
    wy = fabsf(mv[1]) * ex + fabsf(mv[5]) * ey + fabsf(mv[9]) * ez;
    wz = fabsf(mv[2]) * ex + fabsf(mv[6]) * ey + fabsf(mv[10]) * ez;
    big = TURFX_LT(wz, wx) ? wx : wz;
    if (TURFX_LT(big, 64.0f) || TURFX_LT(0.05f * big + 2.0f, wy)) return;   /* small, or not flat: not water */
    if (s_fx_water_n >= TURFX_WATER_MAX) { s_fx_water_refused++; return; }
    for (i = 0; i < 3; i++) {
        s_fx_water[s_fx_water_n].model[i][0] = mv[0 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][1] = mv[1 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][2] = mv[2 * 4 + i];
        s_fx_water[s_fx_water_n].model[i][3] = mv[3 * 4 + i];
    }
    memcpy(s_fx_water[s_fx_water_n].proj, s_nmtx_proj, sizeof s_nmtx_proj);
    s_fx_water_idx[s_fx_water_n] = idx1;
    if (g_cfg_fx_water >= TURFX_WATER_MIRROR || g_cfg_fx_water_warp) {
        /* the scene reflection / the surface warp (seam 2b): the box and height of the surface; its group's reflection is
         * one draw staged at the overlay point (fx_water.inc) */
        const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
        const float px = cx * mv[0] + cy * mv[4] + cz * mv[8] + mv[12];
        const float py = cx * mv[1] + cy * mv[5] + cz * mv[9] + mv[13];
        const float pz = cx * mv[2] + cy * mv[6] + cz * mv[10] + mv[14];
        float *b = s_fx_water_box[s_fx_water_n];
        b[0] = px - 0.5f * wx; b[1] = pz - 0.5f * wz; b[2] = px + 0.5f * wx; b[3] = pz + 0.5f * wz; b[4] = py;
        if (!turok_fx_wrefl_assign(s_fx_water_n, m, b, mv)) return;   /* no water pool under it: not water */
    }
    s_fx_water_n++;
    if (g_cfg_fx_water == TURFX_WATER_SKY || g_cfg_fx_water == TURFX_WATER_BAKED) mat->key.flags |= TGFX_MF_WATER;
}

/* Replay side: the side-table entry of water record `idx1`. Records replay in index order and entries
 * were appended in index order, so a cursor finds it; a record with no entry gets NULL. */
static __attribute__((noinline)) void turok_fx_water_replay(uint32_t idx1)
{
    while (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] < idx1) s_fx_water_cursor++;
    if (s_fx_water_cursor < s_fx_water_n && s_fx_water_idx[s_fx_water_cursor] == idx1) {
        g_turok_fx_water_cur = &s_fx_water[s_fx_water_cursor];
    } else {
        g_turok_fx_water_cur = NULL;
    }
}

/* ============================ the pools (the level's water regions) ============================ */
#define FXW_POOL_MAX 32
#define FXW_REG_MAX  4096
typedef struct { float elev, box[4]; } FxwPool;
static FxwPool  s_fxw_pool[FXW_POOL_MAX];
static int      s_fxw_npool, s_fxw_pool_level = -2;
static uint32_t s_fxw_pool_sig;

/* Cold: the level's water regions -> pools (elevation and xz box). Read once per level, through GetDataPtr (no
 * cart-cache age, no LRU move), and again when the collision's signature changes (polled every 64th frame). */
static __attribute__((noinline)) void fxw_pools_read(void)
{
    float *tri = (float *) malloc(FXW_REG_MAX * 9 * sizeof(float));
    float *elev = (float *) malloc(FXW_REG_MAX * sizeof(float));
    uint16_t *pool = (uint16_t *) malloc(FXW_REG_MAX * sizeof(uint16_t));
    int n = -1, i, c;
    uint32_t sig = 0;
    s_fxw_npool = 0;
    if (tri && elev && pool) n = turok_fx_game_water(tri, elev, pool, FXW_REG_MAX, &sig);
    for (i = 0; i < n; i++) {
        FxwPool *p;
        if (pool[i] >= FXW_POOL_MAX) continue;
        p = &s_fxw_pool[pool[i]];
        if (pool[i] >= s_fxw_npool) {
            for (c = s_fxw_npool; c <= pool[i]; c++) {
                s_fxw_pool[c].elev = elev[i];
                s_fxw_pool[c].box[0] = s_fxw_pool[c].box[1] = 1.0e9f;
                s_fxw_pool[c].box[2] = s_fxw_pool[c].box[3] = -1.0e9f;
            }
            s_fxw_npool = pool[i] + 1;
        }
        for (c = 0; c < 3; c++) {
            const float x = tri[i * 9 + c * 3], z = tri[i * 9 + c * 3 + 2];
            if (x < p->box[0]) p->box[0] = x;
            if (z < p->box[1]) p->box[1] = z;
            if (x > p->box[2]) p->box[2] = x;
            if (z > p->box[3]) p->box[3] = z;
        }
    }
    s_fxw_pool_sig = sig;
    s_fxw_pool_level = n < 0 ? -2 : s_fxw_level;   /* not loaded yet: read again next time */
    free(tri); free(elev); free(pool);
}

/* The pool a water section at height h with xz box bx lies in, -1 when none (not water). Per water candidate per
 * frame: integer-keyed compares only (9c R3). */
static __attribute__((noinline)) int fxw_pool_of(float h, const float bx[4])
{
    const float cx = 0.5f * (bx[0] + bx[2]), cz = 0.5f * (bx[1] + bx[3]);
    int i;
    for (i = 0; i < s_fxw_npool; i++) {
        const FxwPool *p = &s_fxw_pool[i];
        if (TURFX_LT(16.0f, fabsf(p->elev - h))) continue;
        if (TURFX_LT(cx, p->box[0] - 48.0f) || TURFX_LT(p->box[2] + 48.0f, cx)) continue;
        if (TURFX_LT(cz, p->box[1] - 48.0f) || TURFX_LT(p->box[3] + 48.0f, cz)) continue;
        return i;
    }
    return -1;
}

/* ============================ the probes (the cube pack) ============================
 * water_cubes.pak, built by tools/make_water_pack.sh from the player's own ROM (never shipped, never committed).
 * Little endian:
 *   header 32 B  char magic[8] "TRKWCP01"; u32 version 1; u32 nlevel; u32 index_off; u32 file_size; u32 top; u32 0
 *   index        nlevel x 16 B: i32 level; u32 region signature (turok_fx_game_water's); u32 nprobe; u32 probe_off
 *   probe        68 B: f32 elev; f32 cell[4] (the water it serves: x0 z0 x1 z1); f32 box[4] (the proxy, fitted);
 *                f32 top; f32 cap[3]; u32 n (level 0's face size); u32 levels; u32 data_off; u32 face_bytes
 *   data         per probe, six faces (+X -X +Y -Y +Z -Z) of `face_bytes`: an ETC1A4 mip chain from n down to 8,
 *                PICA tiled, image row 0 = texture memory row 0 = the face's t = 1 row (tex3ds output)
 * A level whose signature differs (another ROM, another collision) loads no probe, and water no probe serves (no pack, a
 * small pool) has no overlay: it reflects the sky, as at fx_water 1. */
#define FXW_PROBE_MAX 48
/* pool: -1 = serves none; asked: its map is made or on its way; in: how far it has come in over the sky */
typedef struct { float elev, cell[4], box[4], top, cap[3]; TGfxTex map; int pool, n; uint32_t off, fbytes, skip; float in; uint8_t asked; } FxwProbe;
static FxwProbe s_fxw_probe[FXW_PROBE_MAX];
static int      s_fxw_nprobe;
static int      s_fxw_probe_level = -2;   /* the level the probes were read for; -1 = none wanted (fx_water is not the cubes) */
static uint32_t s_fxw_gen;                /* counts the probe lists: a map made for an older one is dropped */
static void fxw_probes_release(void)
{
    int i;
    s_fxw_gen++;
    for (i = 0; i < s_fxw_nprobe; i++) slot_tex_drop(&s_fxw_probe[i].map);
    s_fxw_nprobe = 0;
}
static int fxw_probe_want(void) { return g_cfg_fx_water == TURFX_WATER_BAKED ? s_fxw_level : -1; }

static uint32_t fxw_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static float fxw_rdf(const uint8_t *p) { union { uint32_t u; float f; } c; c.u = fxw_rd32(p); return c.f; }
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
/* The probe's cube as one 2n x 2n texture (turok_fx.h, TurokFxWreflDraw.map). The PICA samples a cube map many times
 * slower than a 2-D texture (measured: a pool filling the screen 20 -> 58 ms of GPU a frame), and a reflected ray never
 * points far under the horizon, so one paraboloid map holds all of it. The table of source texels is made once a load.
 * All of this up to fxw_bake runs on the 3DS's map thread. */
typedef struct { uint16_t at[4]; uint8_t face, fx, fy; } FxwMapTexel;   /* the 2 x 2 texels in the face, 1/256 weights */
static FxwMapTexel *s_fxw_map_tab;
static int          s_fxw_map_n;
static int fxw_map_table(int n)
{
    static const float ax[6][9] = {   /* per face, the direction's rows: s, t (GL's, -1..1), the major axis */
        { 0, 0, -1, 0, -1, 0, 1, 0, 0 }, { 0, 0, 1, 0, -1, 0, -1, 0, 0 }, { 1, 0, 0, 0, 0, 1, 0, 1, 0 },
        { 1, 0, 0, 0, 0, -1, 0, -1, 0 }, { 1, 0, 0, 0, -1, 0, 0, 0, 1 }, { -1, 0, 0, 0, -1, 0, 0, 0, -1 } };
    const int m = 2 * n;
    int x, y;
    if (s_fxw_map_tab && s_fxw_map_n == n) return 1;
    free(s_fxw_map_tab);
    s_fxw_map_tab = (FxwMapTexel *) malloc((size_t) m * m * sizeof *s_fxw_map_tab);
    if (!s_fxw_map_tab) return 0;
    s_fxw_map_n = n;
    for (y = 0; y < m; y++)
        for (x = 0; x < m; x++) {
            FxwMapTexel *t = &s_fxw_map_tab[y * m + x];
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
typedef struct { uint32_t off, fbytes, skip, gen; int n, probe; uint32_t *out; uint8_t ok; } FxwJob;   /* out: 2n x 2n RGBA8 */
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
            const FxwMapTexel *e = &s_fxw_map_tab[i];
            const uint32_t *p = face + (size_t) e->face * n * n;
            j->out[i] = fxw_mix(fxw_mix(p[e->at[0]], p[e->at[1]], e->fx), fxw_mix(p[e->at[2]], p[e->at[3]], e->fx), e->fy);
        }
    }
    free(raw); free(face);
}
static void fxw_job_of(FxwJob *j, int k)
{
    const FxwProbe *p = &s_fxw_probe[k];
    j->off = p->off; j->fbytes = p->fbytes; j->skip = p->skip; j->n = p->n; j->probe = k; j->gen = s_fxw_gen;
}
static void fxw_job_take(const FxwJob *j)
{
    FxwProbe *p = &s_fxw_probe[j->probe];
    const int m = 2 * j->n;
    if (j->gen != s_fxw_gen || !j->ok) return;       /* no map: the probe still serves its cell, the sky alone shows there */
    slot_tex_create(&p->map, m, m, j->out, 0x66787762616b6500ULL ^ ((uint64_t) (uint32_t) (s_fxw_level * 64 + j->probe) << 40)
                                            ^ s_fxw_pool_sig ^ ((uint64_t) (uint32_t) j->n << 24));
}

#if defined(PLATFORM_3DS)
/* The maps come in while the level runs: a level holds up to 34, and reading, decoding and resampling them stood in its first
 * frame (a second and more). One job at a time on a thread below the main one, the nearest water first; the main thread
 * makes the texture, one a frame, and the water reflects the sky until its map fades in. The job is the main thread's
 * while s_fxw_job_state is 0 or 2, the map thread's while it is 1. */
static FxwJob         s_fxw_job;
static int            s_fxw_job_state;           /* 0 idle, 1 asked, 2 made */
static FILE          *s_fxw_job_fp;              /* the map thread's */
static LightSemaphore s_fxw_job_wake;
static void fxw_worker(void *arg)
{
    (void) arg;
    plat3dsFloatMode();                          /* R1: the texel table is float arithmetic */
    for (;;) {
        LightSemaphore_Acquire(&s_fxw_job_wake, 1);
        fxw_bake(s_fxw_job_fp, &s_fxw_job);
        __atomic_store_n(&s_fxw_job_state, 2, __ATOMIC_RELEASE);
    }
}
static int fxw_worker_start(const char *path)
{
    static int s_state;                          /* 0 not tried, 1 runs, -1 cannot */
    s32 prio = 0x30;
    if (s_state) return s_state > 0;
    s_state = -1;
    if (!(s_fxw_job_fp = fopen(path, "rb"))) return 0;
    LightSemaphore_Init(&s_fxw_job_wake, 0, 1);
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (threadCreate(fxw_worker, NULL, 16 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, true)) s_state = 1;
    else { fclose(s_fxw_job_fp); s_fxw_job_fp = NULL; }
    return s_state > 0;
}
#endif

static __attribute__((noinline)) void fxw_probes_load(int level)
{
    char path[512];
    FILE *fp = NULL;
    uint8_t hd[32], ix[16], *tab = NULL;
    uint32_t nlev, k, nprobe = 0, poff = 0;
    int found = 0;
    if (turokFindDataFile("water_cubes.pak", path, sizeof path)) fp = fopen(path, "rb");
    if (!fp) return;
    if (fread(hd, 1, 32, fp) != 32 || memcmp(hd, "TRKWCP01", 8) != 0 || fxw_rd32(hd + 8) != 1) { fclose(fp); return; }
    nlev = fxw_rd32(hd + 12);
    if (fseek(fp, (long) fxw_rd32(hd + 16), SEEK_SET) != 0) { fclose(fp); return; }
    for (k = 0; k < nlev && !found; k++) {
        if (fread(ix, 1, 16, fp) != 16) break;
        if ((int) fxw_rd32(ix) != level) continue;
        found = 1;
        if (fxw_rd32(ix + 4) != s_fxw_pool_sig) {   /* the pack was baked from other collision data */
            fclose(fp);
            return;
        }
        nprobe = fxw_rd32(ix + 8); poff = fxw_rd32(ix + 12);
    }
    if (nprobe > FXW_PROBE_MAX) nprobe = FXW_PROBE_MAX;
    tab = nprobe ? (uint8_t *) malloc(nprobe * 68u) : NULL;
    if (!tab || fseek(fp, (long) poff, SEEK_SET) != 0 || fread(tab, 68, nprobe, fp) != nprobe) nprobe = 0;
    for (k = 0; k < nprobe; k++) {
        const uint8_t *pr = tab + k * 68u;
        FxwProbe *p = &s_fxw_probe[s_fxw_nprobe];
        uint32_t f, lv = 0, skip = 0;
        const uint32_t n = fxw_rd32(pr + 52), levels = fxw_rd32(pr + 56), want = (uint32_t) fxw_face_want();
        if (n < 8 || n > 1024 || (n & (n - 1)) || levels < 1) break;
        memset(p, 0, sizeof *p);
        p->elev = fxw_rdf(pr);
        for (f = 0; f < 4; f++) { p->cell[f] = fxw_rdf(pr + 4 + 4 * f); p->box[f] = fxw_rdf(pr + 20 + 4 * f); }
        p->top = fxw_rdf(pr + 36);
        p->cap[0] = fxw_rdf(pr + 40); p->cap[1] = fxw_rdf(pr + 44); p->cap[2] = fxw_rdf(pr + 48);
        p->off = fxw_rd32(pr + 60); p->fbytes = fxw_rd32(pr + 64);
        while ((n >> lv) > want && lv + 1 < levels) { skip += (n >> lv) * (n >> lv); lv++; }   /* ETC1A4: 1 byte a texel */
        p->n = (int) (n >> lv); p->skip = skip;
        if (p->fbytes > (2u << 20) || p->skip + (uint32_t) p->n * (uint32_t) p->n > p->fbytes) break;
        s_fxw_nprobe++;
    }
    free(tab);
#if defined(PLATFORM_3DS)
    if (!fxw_worker_start(path))
#endif
    for (k = 0; k < (uint32_t) s_fxw_nprobe; k++) {  /* the PC: at once, a capture is of the finished level */
        FxwJob j;
        fxw_job_of(&j, (int) k);
        j.out = (uint32_t *) malloc((size_t) j.n * j.n * 16);
        fxw_bake(fp, &j);
        fxw_job_take(&j);
        free(j.out);
        s_fxw_probe[k].asked = 1; s_fxw_probe[k].in = 1.0f;
    }
    fclose(fp);
#if defined(PLATFORM_3DS)
    if (!s_fxw_job_fp)
#endif
    { free(s_fxw_map_tab); s_fxw_map_tab = NULL; }
#if TUROK_DEV
    if (g_cfg_debug) turokLog("[fxw] level %d: %d pools, %d probes from %s", level, s_fxw_npool, s_fxw_nprobe, path);
#endif
}

/* Cold (level load, after the pools and the probes): the pool every probe serves, the smallest one at its elevation
 * whose box holds the capture point (the bake puts it on the pool's own water; the grid cell's centre may lie off a
 * small pool). */
static __attribute__((noinline)) void fxw_probe_pools(void)
{
    int i, k;
    for (k = 0; k < s_fxw_nprobe; k++) {
        FxwProbe *p = &s_fxw_probe[k];
        float best = 0.0f;
        p->pool = -1;
        for (i = 0; i < s_fxw_npool; i++) {
            const FxwPool *pl = &s_fxw_pool[i];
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

#if defined(PLATFORM_3DS)
/* Once a frame: the map that is ready becomes a texture, the nearest probe without one is asked for, and the new ones come in. */
#define FXW_IN (1.0f / 12.0f)
static __attribute__((noinline)) void fxw_maps_pump(void)
{
    const float eye[4] = { g_turok_fx.eye[0], g_turok_fx.eye[2], g_turok_fx.eye[0], g_turok_fx.eye[2] };
    const int state = __atomic_load_n(&s_fxw_job_state, __ATOMIC_ACQUIRE);
    float best = 0.0f;
    int k, next = -1;
    for (k = 0; k < s_fxw_nprobe; k++) {
        FxwProbe *p = &s_fxw_probe[k];
        if (p->map != TGFX_NULL && TURFX_LT(p->in, 1.0f)) p->in = TURFX_LT(p->in + FXW_IN, 1.0f) ? p->in + FXW_IN : 1.0f;
        if (!p->asked) { const float d = fxw_rect_dist(p->cell, eye); if (next < 0 || TURFX_LT(d, best)) { next = k; best = d; } }
    }
    if (state == 1) return;
    if (state == 2) { fxw_job_take(&s_fxw_job); s_fxw_job_state = 0; }
    if (next < 0) {                              /* all there: the buffers go */
        if (s_fxw_job.out) { free(s_fxw_job.out); s_fxw_job.out = NULL; free(s_fxw_map_tab); s_fxw_map_tab = NULL; }
        return;
    }
    if (s_fxw_job.out && s_fxw_job.n != s_fxw_probe[next].n) { free(s_fxw_job.out); s_fxw_job.out = NULL; }
    fxw_job_of(&s_fxw_job, next);
    if (!s_fxw_job.out && !(s_fxw_job.out = (uint32_t *) malloc((size_t) s_fxw_job.n * s_fxw_job.n * 16))) return;
    s_fxw_probe[next].asked = 1;
    __atomic_store_n(&s_fxw_job_state, 1, __ATOMIC_RELEASE);
    LightSemaphore_Release(&s_fxw_job_wake, 1);
}
#endif

/* The weight of the pool's probe `self` at the water point (x, z), and the sum of those of the probes after it (drawn
 * later, over it): 1 - (d - dmin) / FXW_BLEND over the distance d to each probe's cell, normalised to sum 1. Continuous,
 * 1 inside a cell away from its neighbours, and never empty: water no cell covers goes to the nearest. Cold. */
#define FXW_BLEND 32.0f
static void fxw_weights(int pool, int self, float x, float z, float *w, float *later)
{
    const float pt[4] = { x, z, x, z };
    float dmin = 1.0e9f, sum = 0.0f, own = 0.0f, after = 0.0f;
    int k;
    *w = 1.0f; *later = 0.0f;
    if (self < 0) return;
    for (k = 0; k < s_fxw_nprobe; k++)
        if (s_fxw_probe[k].pool == pool) { const float d = fxw_rect_dist(s_fxw_probe[k].cell, pt); if (TURFX_LT(d, dmin)) dmin = d; }
    for (k = 0; k < s_fxw_nprobe; k++) {
        float v;
        if (s_fxw_probe[k].pool != pool) continue;
        v = 1.0f - (fxw_rect_dist(s_fxw_probe[k].cell, pt) - dmin) * (1.0f / FXW_BLEND);
        if (!TURFX_LT(0.0f, v)) continue;
        sum += v;
        if (k == self) own = v;
        else if (k > self) after += v;
    }
    *w = own / sum; *later = after / sum;             /* sum >= 1: the nearest probe's own */
}

/* ============================ the groups and their merged mesh ============================ */
#define FXW_SEC_MAX   48             /* sections per group */
#define FXW_CELL      1024.0f        /* the group / probe grid (world units, aligned to 0) */
#define FXW_TESS_LEN       160.0f    /* the Fresnel weight and the ripple's ~600-unit waves */
#define FXW_TESS_LEN_BAKED  120.0f    /* the cube's lookup is not linear across a triangle; against a 40-unit grid at most 0.3 % of a view's pixels are off by over 4 */
#define FXW_TESS_LEN_WARP   48.0f    /* the surface warp: a quarter of its ~120-unit waves, so a vertex grid carries them */
#define FXW_TESS_NMAX        8
typedef struct {
    TGfxMesh mesh;                   /* the source section */
    uint64_t hash;
    float    model[3][4];            /* object -> world rows */
    int32_t  foot[4];                /* its world xz box, whole units: two layers on one footprint are one surface */
} FxwSec;
typedef struct {
    int      pool, probe, cx, cz;    /* the key: the pool and its probe, or (probe -1, no cubes) the grid cell */
    float    org[3];                 /* the merged mesh's origin (world): the cell's centre at the water */
    float    box[4];                 /* the group's water (x0 z0 x1 z1), for the near test */
    TGfxMesh mesh[2];                /* 0 the coarse grid, 1 the warp's fine grid */
    int      dirty[2], none[2];      /* none: built, and none of its water carries weight (nothing to draw) */
    int      near_;                  /* within the warp's radius (hysteresis) */
    int      nsec;
    FxwSec   sec[FXW_SEC_MAX];
    uint32_t seen;                   /* s_fxw_frame + 1 of the last frame a section was staged */
    int      first_entry;            /* this frame's first water record of the group: its 08_fx.inc side-table entry */
} FxwGroup;
static FxwGroup s_fxw_group[TURFX_WREFL_MAX];
static int      s_fxw_ngroup;
static uint8_t  s_fxw_order[TURFX_WREFL_MAX];   /* the groups by probe: the draw order the weights are built for */

static void fxw_groups_release(void)
{
    int i;
    for (i = 0; i < s_fxw_ngroup; i++) { slot_mesh_drop(&s_fxw_group[i].mesh[0]); slot_mesh_drop(&s_fxw_group[i].mesh[1]); }
    s_fxw_ngroup = 0;
}
/* floor(v / FXW_CELL) without vcvt or floorf (9c R2/R6): nearest of v/CELL - 0.5 (|v| < 2^22 * CELL) */
static int fxw_cell(float v) { return turok_fx_f2i(v * (1.0f / FXW_CELL) - 0.5f); }
static int16_t fxw_s16(float f)
{
    const int32_t i = turok_fx_f2i(f);
    return (int16_t) (i < -32768 ? -32768 : (i > 32767 ? 32767 : i));
}

/* Cold, on a new level or when the baked maps are switched on or off: the old pools, probes and groups go. */
static __attribute__((noinline)) void fxw_level_update(void)
{
    fxw_groups_release();
    fxw_probes_release();
    fxw_pools_read();
    s_fxw_probe_level = fxw_probe_want();
    if (s_fxw_pool_level == s_fxw_level && s_fxw_probe_level >= 0) { fxw_probes_load(s_fxw_level); fxw_probe_pools(); }
}

/* The group of a pool's probe (or, without probes, of a grid cell), made on first sight; -1 = no room. */
static int fxw_group_of(int pool, int probe, int cx, int cz)
{
    FxwGroup *G;
    int g, i;
    for (g = 0; g < s_fxw_ngroup; g++) {
        G = &s_fxw_group[g];
        if (G->pool == pool && G->probe == probe && G->cx == cx && G->cz == cz) return g;
    }
    if (s_fxw_ngroup >= TURFX_WREFL_MAX) return -1;
    g = s_fxw_ngroup++;
    G = &s_fxw_group[g];
    memset(G, 0, sizeof *G);
    G->pool = pool; G->probe = probe; G->cx = cx; G->cz = cz;
    G->org[0] = ((float) cx + 0.5f) * FXW_CELL; G->org[1] = (float) turok_fx_f2i(s_fxw_pool[pool].elev); G->org[2] = ((float) cz + 0.5f) * FXW_CELL;
    G->box[0] = G->box[1] = 1.0e9f; G->box[2] = G->box[3] = -1.0e9f;
    G->first_entry = -1;
    for (i = g; i > 0 && s_fxw_group[s_fxw_order[i - 1]].probe > probe; i--) s_fxw_order[i] = s_fxw_order[i - 1];
    s_fxw_order[i] = (uint8_t) g;
    return g;
}

/* The section joins the group: the group draws this frame, and a section new to it dirties its mesh (cold). The water
 * at 1105 is two translucent layers on one footprint (two meshes): one reflection per footprint, or the blend would
 * lay it on twice. */
static void fxw_join(int g, int entry, TGfxMesh m, const float b[5], const int32_t ft[4], const float *mv)
{
    FxwGroup *G;
    FxwSec *S;
    int i, k;
    if (g < 0) return;
    G = &s_fxw_group[g];
    if (G->seen != s_fxw_frame + 1) { G->seen = s_fxw_frame + 1; G->first_entry = entry; }
    for (k = 0; k < G->nsec; k++) {
        FxwSec *old = &G->sec[k];
        const int32_t *o = old->foot;
        if (o[0] - ft[0] < 3 && ft[0] - o[0] < 3 && o[1] - ft[1] < 3 && ft[1] - o[1] < 3
            && o[2] - ft[2] < 3 && ft[2] - o[2] < 3 && o[3] - ft[3] < 3 && ft[3] - o[3] < 3) {
            if (tgfx_mesh_hash(old->mesh) != old->hash) {   /* its mesh died with a level reset: this is the reloaded one */
                old->mesh = m; old->hash = tgfx_mesh_hash(m);
                G->dirty[0] = G->dirty[1] = 1;
            }
            return;
        }
    }
    if (G->nsec >= FXW_SEC_MAX) return;
    S = &G->sec[G->nsec++];
    memcpy(S->foot, ft, sizeof S->foot);
    S->mesh = m; S->hash = tgfx_mesh_hash(m);
    for (i = 0; i < 3; i++) { S->model[i][0] = mv[i]; S->model[i][1] = mv[4 + i]; S->model[i][2] = mv[8 + i]; S->model[i][3] = mv[12 + i]; }
    G->dirty[0] = G->dirty[1] = 1;
    if (TURFX_LT(b[0], G->box[0])) G->box[0] = b[0];
    if (TURFX_LT(b[1], G->box[1])) G->box[1] = b[1];
    if (TURFX_LT(G->box[2], b[2])) G->box[2] = b[2];
    if (TURFX_LT(G->box[3], b[3])) G->box[3] = b[3];
}

/* Stage time, from 08_fx.inc's classifier for a water candidate (the cubes, the mirror or the warp): 0 = not water (no
 * pool under it); else the section joins its grid cell's group, or that of every probe that can carry weight on it. */
static __attribute__((noinline)) int turok_fx_wrefl_assign(int entry, TGfxMesh m, const float b[5], const float *mv)
{
    float reach = 1.0e9f;
    int32_t ft[4];
    int pool, i, k, any = 0;
    if (s_fxw_pool_level != s_fxw_level || s_fxw_probe_level != fxw_probe_want()) fxw_level_update();
    pool = fxw_pool_of(b[4], b);
    if (pool < 0) return 0;
    for (i = 0; i < 4; i++) ft[i] = turok_fx_f2i(b[i]);
    /* no point of the section is farther than `reach` from its nearest probe: the farthest point's distance (the
     * footprint grown by the cell) to the probe that is nearest by that measure */
    for (k = 0; k < s_fxw_nprobe; k++) {
        const float *c = s_fxw_probe[k].cell;
        float far_ = 0.0f;
        if (s_fxw_probe[k].pool != pool) continue;
        any = 1;
        if (TURFX_LT(far_, c[0] - b[0])) far_ = c[0] - b[0];
        if (TURFX_LT(far_, b[2] - c[2])) far_ = b[2] - c[2];
        if (TURFX_LT(far_, c[1] - b[1])) far_ = c[1] - b[1];
        if (TURFX_LT(far_, b[3] - c[3])) far_ = b[3] - c[3];
        if (TURFX_LT(far_, reach)) reach = far_;
    }
    if (!any) fxw_join(fxw_group_of(pool, -1, fxw_cell(0.5f * (b[0] + b[2])), fxw_cell(0.5f * (b[1] + b[3]))), entry, m, b, ft, mv);
    else for (k = 0; k < s_fxw_nprobe; k++) {
        const float *c = s_fxw_probe[k].cell;
        if (s_fxw_probe[k].pool == pool && TURFX_LT(fxw_rect_dist(c, b), reach + FXW_BLEND))
            fxw_join(fxw_group_of(pool, k, fxw_cell(0.5f * (c[0] + c[2])), fxw_cell(0.5f * (c[1] + c[3]))), entry, m, b, ft, mv);
    }
    return 1;
}

/* Cold: the group's merged mesh, its sections in world space around the origin, each triangle cut into an n x n
 * grid (n per section, from its longest edge in world units: two triangles of one section share their cut points).
 * Vertex colour r, g = the probe's weight there and the sum of the weights drawn over it (fxw_weights). A triangle the
 * probe has no weight on is left out, and one in the band is cut finer first, the same way in both neighbours: near the
 * eye a band triangle fills the screen, once per probe. G->none = the group has no triangle. */
#define FXW_BAND_CUTS 1              /* a band triangle is cut this often, into four each time */
typedef struct { const FxwGroup *G; TGfxVtxN64 *v; uint16_t *ix; int nv, ni, spare; } FxwBuild;   /* spare: room for more corners */
static int fxw_vtx(FxwBuild *B, int16_t x, int16_t y, int16_t z)
{
    TGfxVtxN64 *o = &B->v[B->nv];
    float w, later;
    memset(o, 0, sizeof *o);
    o->x = x; o->y = y; o->z = z;
    o->flag = 1;
    fxw_weights(B->G->pool, B->G->probe, (float) x + B->G->org[0], (float) z + B->G->org[2], &w, &later);
    o->cn.rgba[0] = (uint8_t) turok_fx_f2i(255.0f * w);
    o->cn.rgba[1] = (uint8_t) turok_fx_f2i(255.0f * later);
    o->cn.rgba[2] = o->cn.rgba[3] = 255;
    return B->nv++;
}
static int fxw_mid(FxwBuild *B, int a, int b)
{
    const TGfxVtxN64 p = B->v[a], q = B->v[b];
    return fxw_vtx(B, (int16_t) ((p.x + q.x) >> 1), (int16_t) ((p.y + q.y) >> 1), (int16_t) ((p.z + q.z) >> 1));
}
static void fxw_tri(FxwBuild *B, int a, int b, int c, int cuts)
{
    const int wa = B->v[a].cn.rgba[0], wb = B->v[b].cn.rgba[0], wc = B->v[c].cn.rgba[0];
    if (!(wa | wb | wc)) return;
    if (cuts && (wa & wb & wc) != 255 && B->spare >= 3) {   /* 3 corners and 3 triangles more */
        const int ab = fxw_mid(B, a, b), bc = fxw_mid(B, b, c), ca = fxw_mid(B, c, a);
        B->spare -= 3;
        fxw_tri(B, a, ab, ca, cuts - 1); fxw_tri(B, ab, b, bc, cuts - 1);
        fxw_tri(B, ca, bc, c, cuts - 1); fxw_tri(B, ab, bc, ca, cuts - 1);
        return;
    }
    B->ix[B->ni++] = (uint16_t) a; B->ix[B->ni++] = (uint16_t) b; B->ix[B->ni++] = (uint16_t) c;
}
static __attribute__((noinline)) int fxw_group_build(FxwGroup *G, int fine)
{
    const float len = fine ? FXW_TESS_LEN_WARP : (G->probe >= 0 ? FXW_TESS_LEN_BAKED : FXW_TESS_LEN);
    const int cuts = G->probe >= 0 ? FXW_BAND_CUTS : 0;
    int s, total_v = 0, total_i = 0;
    int nsec_n[FXW_SEC_MAX];
    FxwBuild B = { G, NULL, NULL, 0, 0, 0 };
    uint64_t hh = 0x6678777400000000ULL ^ (uint64_t) (uint32_t) (G->cx * 7919 + G->cz * 131 + G->pool + G->probe * 65537) ^ ((uint64_t) fine << 40);
    /* pass 1: the grid size per section and the totals */
    for (s = 0; s < G->nsec; s++) {
        const FxwSec *S = &G->sec[s];
        const TGfxVtxN64 *v; const uint16_t *ix; int nv, ni, t, j, n;
        float lmax = 0.0f;
        nsec_n[s] = 0;
        if (tgfx_mesh_hash(S->mesh) != S->hash || !tgfx_mesh_geometry(S->mesh, &v, &nv, &ix, &ni)) continue;
        for (t = 0; t + 2 < ni; t += 3)
            for (j = 0; j < 3; j++) {
                const TGfxVtxN64 *a = &v[ix[t + j]], *c = &v[ix[t + (j + 1) % 3]];
                float d[3], l2 = 0.0f; int r;
                for (r = 0; r < 3; r++)
                    d[r] = S->model[r][0] * (float) (a->x - c->x) + S->model[r][1] * (float) (a->y - c->y) + S->model[r][2] * (float) (a->z - c->z);
                l2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
                if (l2 > lmax) lmax = l2;
            }
        n = turok_fx_f2i(sqrtf(lmax) / len + 0.4999f);   /* ceil, solved (9c T1/T2) */
        if (n < 1) n = 1;
        if (n > FXW_TESS_NMAX) n = FXW_TESS_NMAX;
        if (total_v + (ni / 3) * ((n + 1) * (n + 2) / 2) > 65535) continue;
        nsec_n[s] = n;
        total_v += (ni / 3) * ((n + 1) * (n + 2) / 2);
        total_i += (ni / 3) * n * n * 3;
        hh = hh * 1099511628211ULL ^ S->hash ^ (uint64_t) n;
    }
    G->none[fine] = 0;
    if (!total_v) return 0;
    if (cuts) B.spare = total_v + 1024 < 65535 - total_v ? total_v + 1024 : 65535 - total_v;
    B.v = (TGfxVtxN64 *) malloc((size_t) (total_v + B.spare) * sizeof *B.v);
    B.ix = (uint16_t *) malloc((size_t) (total_i + 3 * B.spare) * sizeof *B.ix);
    if (!B.v || !B.ix) { free(B.v); free(B.ix); return 0; }
    for (s = 0; s < G->nsec; s++) {
        const FxwSec *S = &G->sec[s];
        const TGfxVtxN64 *v; const uint16_t *ix; int nv, ni, t, i, j, r;
        const int n = nsec_n[s];
        const float inv = n ? 1.0f / (float) n : 0.0f;
        if (!n || !tgfx_mesh_geometry(S->mesh, &v, &nv, &ix, &ni)) continue;
        for (t = 0; t + 2 < ni; t += 3) {
            float p[3][3];
            const int base = B.nv;
            for (j = 0; j < 3; j++) {
                const TGfxVtxN64 *q = &v[ix[t + j]];
                for (r = 0; r < 3; r++)
                    p[j][r] = S->model[r][0] * (float) q->x + S->model[r][1] * (float) q->y + S->model[r][2] * (float) q->z
                              + S->model[r][3] - G->org[r];
            }
            /* lattice (i, j), i + j <= n: P = p0 + (p1 - p0) * i/n + (p2 - p0) * j/n */
            for (i = 0; i <= n; i++)
                for (j = 0; j <= n - i; j++) {
                    const float a = (float) i * inv, bb = (float) j * inv;
                    fxw_vtx(&B, fxw_s16(p[0][0] + (p[1][0] - p[0][0]) * a + (p[2][0] - p[0][0]) * bb),
                            fxw_s16(p[0][1] + (p[1][1] - p[0][1]) * a + (p[2][1] - p[0][1]) * bb),
                            fxw_s16(p[0][2] + (p[1][2] - p[0][2]) * a + (p[2][2] - p[0][2]) * bb));
                }
            /* row i of the lattice starts at base + sum_{r<i} (n + 1 - r) */
            for (i = 0; i < n; i++) {
                const int r0 = base + i * (n + 1) - (i * (i - 1)) / 2;
                const int r1 = r0 + (n + 1 - i);
                for (j = 0; j < n - i; j++) {
                    fxw_tri(&B, r0 + j, r1 + j, r0 + j + 1, cuts);
                    if (j + 1 < n - i) fxw_tri(&B, r0 + j + 1, r1 + j, r1 + j + 1, cuts);
                }
            }
        }
    }
    G->none[fine] = !B.ni;
    if (B.ni) slot_mesh_create(&G->mesh[fine], B.v, B.nv, B.ix, B.ni, hh);
    else slot_mesh_drop(&G->mesh[fine]);
#if !defined(PLATFORM_3DS)
    if (turokEnv(TENV_FXW_CENSUS))
        fprintf(stderr, "[fxw-group] pool %d cell %d,%d probe %d: %d sections -> %d tris, %d verts (%s grid)\n",
                G->pool, G->cx, G->cz, G->probe, G->nsec, B.ni / 3, B.nv, fine ? "warp" : "reflection");
#endif
    free(B.v); free(B.ix);
    return B.ni == 0 || G->mesh[fine] != TGFX_NULL;
}

/* ============================ the mirror ============================
 * The water shows the scenery through a camera mirrored at its surface: the game walks the static scenery once more
 * (scene.c CScene__DrawMirrored) under the mirrored projection, clipped at the water, into a small image that the
 * overlay samples at the vertex's own screen point.
 *
 * THE MIRRORED PLANE is a height, not a pool: one sheet of water can be several pools of the game's, side by side and a few
 * units apart in height (level 6: 67 and 72). All water in view shows the one image; water off the plane sees the scenery
 * displaced by twice the difference, which beats any other picture of it. No reflection ever changes at once: when other
 * water is clearly nearer, the reflections fade out, the plane moves, and they fade back in; and each fades with the eye's
 * height over it, so an eye that bobs at the surface meets none. */
#define FXW_PLANE_TOL  16.0f        /* water this close in height counts as the plane's own */
#define FXW_PLANE_KEEP 96.0f        /* other water has to be this much nearer to take the mirror over */
#define FXW_PLANE_FADE (1.0f / 12.0f)   /* per field: out and in again in 0.4 s */
#define FXW_EYE_FADE   12.0f        /* the eye's height over the water at which its reflection is whole */
static int   s_fxw_plane_set;       /* 0 = none yet: the first one is taken at once */
static float s_fxw_plane_h;         /* the mirrored plane */
static float s_fxw_plane_k = 1.0f;  /* the share of the reflections that shows: under 1 while the plane changes */
static int   s_fxw_shown;           /* reflections drawn in the last frame */
static uint32_t s_fxw_plane_clk; static float s_fxw_plane_clks;
static int fxw_same_plane(float a, float b) { return !TURFX_LT(FXW_PLANE_TOL, fabsf(a - b)); }
#define FXW_MIRROR_SINK 8.0f        /* the mirrored scenery is cut this far under the water: a ripple at the shore finds the bank, not a gap */
static int   s_fxw_mirror_on;       /* this frame has a mirror image (of s_fxw_plane_h) */
static float s_fxw_mirror_save[16];
/* z = A * w + B of every clip position this projection makes: the matrix's columns 2 and 3 are parallel but for the eye. */
static void fxw_depth_line(const float m[16], const float eye[3], float *A, float *B)
{
    const float ww = 1.0f / (m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
    *A = (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) * ww;
    *B = eye[0] * m[2] + eye[1] * m[6] + eye[2] * m[10] + m[14];
}
/* The water plane y >= h - sink in the mirrored camera's clip space, straight from the camera. A clip position's x, y and w
 * are the eye-relative point along the camera's three axes (the matrix columns, orthogonal), so the point's height is a
 * weighted sum of them; the constant term rides on z = A w + B. (An inverse of the matrix costs accuracy in single floats.) */
static void turok_fx_mirror_plane(const float m[16], const float eye[3], float h, float out[4])
{
    static const int col[3] = { 0, 1, 3 };
    float A, B, k;
    int i;
    fxw_depth_line(m, eye, &A, &B);
    k = (h + FXW_MIRROR_SINK - eye[1]) / B;
    for (i = 0; i < 3; i++) {
        const int c = col[i];
        out[c] = -m[4 + c] / (m[c] * m[c] + m[4 + c] * m[4 + c] + m[8 + c] * m[8 + c]);
    }
    out[2] = k;
    out[3] -= k * A;
}
/* The part of the screen the drawn water can cover (x0, y0, x1, y1), a little wide: the scenery outside it cannot
 * show in the water, so the game's walk skips it. In units of the game's view corners, +-1 = the corner `ur` (up right, a
 * world point), which lies outside the screen. 0 = no part. */
#define FXW_RECT_PAD 0.03f          /* the ripple's shift */
static int turok_fx_mirror_rect(const float m[16], const float ur[3], float r[4])
{
    const float uw = ur[0] * m[3] + ur[1] * m[7] + ur[2] * m[11] + m[15];
    int g, i, k;
    r[0] = r[1] = 1.0f; r[2] = r[3] = -1.0f;
    for (g = 0; g < s_fxw_ngroup; g++) {
        const FxwGroup *G = &s_fxw_group[g];
        float v[4][3];                                      /* clip x, y, w of the cell's corners, in ring order */
        if (G->seen != s_fxw_frame + 1) continue;
        for (i = 0; i < 4; i++) {
            const float x = G->box[(i == 1 || i == 2) ? 2 : 0], z = G->box[i >= 2 ? 3 : 1];
            for (k = 0; k < 3; k++) { const int c = k == 2 ? 3 : k; v[i][k] = x * m[c] + G->org[1] * m[4 + c] + z * m[8 + c] + m[12 + c]; }
        }
        for (i = 0; i < 4; i++) {                           /* its outline cut at w = 1 */
            const float *a = v[i], *b = v[(i + 1) & 3];
            const int in = !TURFX_LT(a[2], 1.0f), cross = in != !TURFX_LT(b[2], 1.0f);
            const float t = cross ? (1.0f - a[2]) / (b[2] - a[2]) : 0.0f, iw = in ? 1.0f / a[2] : 1.0f;
            for (k = 0; k < 2; k++) {
                if (in) { const float p = a[k] * iw; if (TURFX_LT(p, r[k])) r[k] = p; if (TURFX_LT(r[2 + k], p)) r[2 + k] = p; }
                if (cross) { const float p = a[k] + t * (b[k] - a[k]); if (TURFX_LT(p, r[k])) r[k] = p; if (TURFX_LT(r[2 + k], p)) r[2 + k] = p; }
            }
        }
    }
    for (k = 0; k < 2; k++) {
        const float c = uw / (ur[0] * m[k] + ur[1] * m[4 + k] + ur[2] * m[8 + k] + m[12 + k]);
        r[k] *= c; r[2 + k] *= c;
        r[k] = TURFX_LT(-1.0f, r[k] - FXW_RECT_PAD) ? r[k] - FXW_RECT_PAD : -1.0f;
        r[2 + k] = TURFX_LT(r[2 + k] + FXW_RECT_PAD, 1.0f) ? r[2 + k] + FXW_RECT_PAD : 1.0f;
    }
    return TURFX_LT(r[0], r[2]) && TURFX_LT(r[1], r[3]);
}
/* The share of its reflection that water at height h shows (fx_water 2). */
static float fxw_plane_share(float h)
{
    float k = (g_turok_fx.eye[1] - h - 1.0f) * (1.0f / FXW_EYE_FADE);
    k = TURFX_LT(k, 0.0f) ? 0.0f : (TURFX_LT(1.0f, k) ? 1.0f : k);
    return k * s_fxw_plane_k;
}
/* Once a frame, when the frame's water is known: which plane is mirrored. 1 = some of its water is in view, under the eye. */
static int fxw_plane_pick(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    float dcur = 0.0f, dnew = 0.0f, hnew = 0.0f, dt;
    int g, cur = 0, other = 0, under;
    dt = (float) (int32_t) (f->heat_fields - s_fxw_plane_clk) + (f->heat_sub - s_fxw_plane_clks);
    s_fxw_plane_clk = f->heat_fields; s_fxw_plane_clks = f->heat_sub;
    dt = TURFX_LT(dt, 0.0f) ? 0.0f : (TURFX_LT(4.0f, dt) ? 4.0f : dt);
    for (g = 0; g < s_fxw_ngroup; g++) {
        const FxwGroup *G = &s_fxw_group[g];
        float dx, dz, d2;
        if (G->seen != s_fxw_frame + 1) continue;
        dx = TURFX_LT(f->eye[0], G->box[0]) ? G->box[0] - f->eye[0] : (TURFX_LT(G->box[2], f->eye[0]) ? f->eye[0] - G->box[2] : 0.0f);
        dz = TURFX_LT(f->eye[2], G->box[1]) ? G->box[1] - f->eye[2] : (TURFX_LT(G->box[3], f->eye[2]) ? f->eye[2] - G->box[3] : 0.0f);
        d2 = dx * dx + dz * dz;
        if (s_fxw_plane_set && fxw_same_plane(G->org[1], s_fxw_plane_h)) {
            if (!cur || TURFX_LT(d2, dcur)) dcur = d2;
            cur = 1;
        } else if (TURFX_LT(G->org[1] + 1.0f, f->eye[1]) && (!other || TURFX_LT(d2, dnew))) {
            dnew = d2; hnew = G->org[1]; other = 1;
        }
    }
    if (!s_fxw_plane_set || (other && !cur && !s_fxw_shown)) {   /* nothing on the screen that could be seen to change */
        if (!other) return cur && TURFX_LT(s_fxw_plane_h + 1.0f, f->eye[1]);
        s_fxw_plane_set = 1; s_fxw_plane_h = hnew; s_fxw_plane_k = 1.0f;
        return 1;
    }
    under = !TURFX_LT(s_fxw_plane_h + 1.0f, f->eye[1]);
    if (other && (!cur || under || TURFX_LT(__builtin_sqrtf(dnew) + FXW_PLANE_KEEP, __builtin_sqrtf(dcur)))) {
        s_fxw_plane_k -= dt * FXW_PLANE_FADE;
        if (!TURFX_LT(0.0f, s_fxw_plane_k)) {
            s_fxw_plane_k = 0.0f; s_fxw_plane_h = hnew;
            return 1;
        }
    } else {
        s_fxw_plane_k += dt * FXW_PLANE_FADE;
        if (TURFX_LT(1.0f, s_fxw_plane_k)) s_fxw_plane_k = 1.0f;
    }
    return !under;
}
int turok_fx_mirror_begin(const float ur[3], float *h, float rect[4])
{
    const TurokFxFrame *f = &g_turok_fx;
    int i;
    s_fxw_mirror_on = 0;
    if (g_cfg_fx_water != TURFX_WATER_MIRROR || !tgfx_mirror_available()) { s_fxw_plane_set = 0; return 0; }
    turok_fx_view_now();
    if (!fxw_plane_pick()) return 0;
    *h = s_fxw_plane_h;
    if (!turok_fx_mirror_rect(s_nmtx_proj, ur, rect)) return 0;
    s_fxw_mirror_on = 1;
    for (i = 0; i < 3; i++) { const uint8_t c = tgfx_drawstate_get_frame()->fog[i]; s_fx_mirror_fog[i] = (uint8_t) ((c & 0xF8) | (c >> 5)); }   /* RGB5551, as the frame's clear */
    memcpy(s_fxw_mirror_save, s_nmtx_proj, sizeof s_nmtx_proj);
    turok_fx_mirror_plane(s_nmtx_proj, f->eye, *h, s_fx_mirror_clip);
    /* y' = 2h - y before the projection (row vectors): row 1 negated, row 3 + 2h * row 1 */
    for (i = 0; i < 4; i++) { s_nmtx_proj[12 + i] += 2.0f * *h * s_nmtx_proj[4 + i]; s_nmtx_proj[4 + i] = -s_nmtx_proj[4 + i]; }
    s_nat_mp_valid = 0;
    s_fx_mirror_stage = 1;
    turok_native_stage_op(TGFX_STAGE_MIRROR_ON);
    return 1;
}
void turok_fx_mirror_end(void)
{
    turok_native_stage_op(TGFX_STAGE_MIRROR_OFF);
    s_fx_mirror_stage = 0;
    memcpy(s_nmtx_proj, s_fxw_mirror_save, sizeof s_nmtx_proj);
    s_nat_mp_valid = 0;
}

/* ============================ the overlay draws ============================
 * The overlay lies this far over the water. The decal depth bias is a constant in stored depth, which on the 3DS is 30
 * units at 300 and hundreds at 1000: the reflection showed through the banks. */
#define FXW_LIFT 1.0f
static TurokFxWreflDraw s_fxw_draw[TURFX_WREFL_MAX];
static TurokFxWaterDraw s_fxw_wd[TURFX_WREFL_MAX];   /* the group's object -> world rows (a translation) and projection */
static uint32_t         s_fxw_draw_idx[TURFX_WREFL_MAX];
static int              s_fxw_draw_n, s_fxw_cursor;
#define FXW_LID_FADE     0.30f    /* a cube's picture fades out over this last part of the walls' height (turok_fx.h seam 2b) */
#define FXW_RIPPLE_TILT  0.035f   /* the cube reflection's ripple: the normal's tilt (radians, about) */
#define FXW_RIPPLE_AMP   1.5f     /* the mirror's: a shift of AMP * (render width) / w pixels, as the wobble's */
#define FXW_WARP_AMP     0.6f     /* the refraction wobble, A: a shift of A * (render width) / w pixels (world-scale): 400 px, 30 units away: 8 px */
#define FXW_WARP_LOW     24.0f    /* an eye lower over the water than this has a smaller shift: at most 16 pixels, what the PICA's scene copy
                                   * holds past the picture's edge (gfx_citro3d.cpp COPY_EDGE) */
#define FXW_WARP_FADE    0.4f     /* the amplitude fades to zero over the last 40 % of the radius */
#define FXW_GLINT_GAIN   3.0f

/* The warp's radius: where its shift A * W / w falls under half a pixel (W the render width: the 3DS panel's 400),
 * w >= 2 * A * W; |eye - W| >= w, so the fade on the eye distance is conservative. */
static float fxw_warp_radius(void)
{
    int w = 400, h = 240;
#if !defined(PLATFORM_3DS)
    tgfx_target_size(&w, &h);
#endif
    (void) h;
    return 2.0f * FXW_WARP_AMP * (float) w;
}

static __attribute__((noinline)) void turok_fx_wrefl_stage(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const int warp = g_cfg_fx_water_warp != 0;
    const float R = fxw_warp_radius();   /* the near radius: the warp's and the fine grid's reach */
    float phase;
    uint32_t pool_warp = 0;              /* bit = the pool has a cube's cell in the warp's reach (FXW_POOL_MAX 32) */
    int g, o, pass, copy = 0, built = 0;
#if defined(PLATFORM_3DS)
    if (s_fxw_nprobe || s_fxw_job_state) { turok_fx_view_now(); fxw_maps_pump(); }
#endif
    if (!s_fx_water_n) return;
    turok_fx_view_now();
    {   const uint32_t q = (f->heat_fields * 1311u) & 0xFFFFu;   /* ~1.2 periods per second, Q16 (no float->int) */
        phase = (float) q * (1.0f / 65536.0f) + f->heat_sub * (1311.0f / 65536.0f); }
    /* which groups draw, the near field (hysteresis: in under R + 128, out over R + 384, horizontal distance to the
     * group's water: an eye distance over R puts every vertex out of the warp's reach), and the copy */
    for (g = 0; g < s_fxw_ngroup; g++) {
        FxwGroup *G = &s_fxw_group[g];
        if (G->seen != s_fxw_frame + 1) continue;
        {   const float dx = TURFX_LT(f->eye[0], G->box[0]) ? G->box[0] - f->eye[0] : (TURFX_LT(G->box[2], f->eye[0]) ? f->eye[0] - G->box[2] : 0.0f);
            const float dz = TURFX_LT(f->eye[2], G->box[1]) ? G->box[1] - f->eye[2] : (TURFX_LT(G->box[3], f->eye[2]) ? f->eye[2] - G->box[3] : 0.0f);
            const float d2 = dx * dx + dz * dz, rin = R + 128.0f, rout = R + 384.0f;
            if (TURFX_LT(d2, rin * rin)) G->near_ = 1;
            else if (TURFX_LT(rout * rout, d2)) G->near_ = 0;
        }
        if (warp && G->near_) {
            copy = 1;
            /* without a draw of its own the warp makes a group replace the water's pixel, where the others blend over it:
             * groups that share a band must do the same, so with cubes a pool warps as one (zero amplitude past the radius) */
            if (!TURFX_WARP_PASS && G->probe >= 0) pool_warp |= 1u << G->pool;
        }
    }
    if (copy) tgfx_native_stage_scene_copy(-1.0f, 1.0f);   /* the wobble samples it, over the whole width */
    /* pass 0: the near cells' wobble (TURFX_WARP_PASS); pass 1: the reflections, over all of it */
    for (pass = TURFX_WARP_PASS ? 0 : 1; pass < 2; pass++) for (o = 0; o < s_fxw_ngroup && s_fxw_draw_n < TURFX_WREFL_MAX; o++) {
        FxwGroup *G = &s_fxw_group[s_fxw_order[o]];
        const FxwProbe *pb = pass && G->probe >= 0 && s_fxw_probe[G->probe].map != TGFX_NULL ? &s_fxw_probe[G->probe] : NULL;
        const int wob = warp && pass == !TURFX_WARP_PASS;   /* this pass draws the wobble */
        const int fine = G->near_ && (wob || g_cfg_fx_water == TURFX_WATER_MIRROR);   /* a cube's picture has faded out where the coarse grid would bend it */
        TurokFxWreflDraw *e;
        TurokFxWaterDraw *w;
        TGfxNativeDraw *rd;
        TGfxMaterial m;
        TGfxDrawState st;
        float mp[16], h, fog, wv, share;
        uint32_t idx;
        int i, k, nf, warps;
        if (G->seen != s_fxw_frame + 1 || (!pass && !(warp && G->near_))) continue;
        if (g_cfg_fx_water != TURFX_WATER_MIRROR && !pb && !(wob && fine)) continue;   /* the water draw's own sky is all there is */
        if ((G->dirty[fine] || (G->mesh[fine] == TGFX_NULL && !G->none[fine])) && !built) {   /* one build a frame (cold) */
            if (fxw_group_build(G, fine)) { built = 1; G->dirty[fine] = 0; }   /* else its sections are not there yet: the next frame asks again */
        }
        nf = fine && G->mesh[1] != TGFX_NULL;           /* the fine grid not built yet: coarse, no warp, this frame */
        if (G->mesh[nf] == TGFX_NULL) continue;
        if (!pass && !nf) continue;
        warps = wob && (nf || (G->probe >= 0 && ((pool_warp >> G->pool) & 1u)));
        if (g_cfg_fx_water != TURFX_WATER_MIRROR && !pb && !warps) continue;
        if (G->first_entry < 0 || G->first_entry >= s_fx_water_n) continue;
        {   const uint32_t ri = s_fx_water_idx[G->first_entry];
            if (!ri || ri > s_native_count) continue;
            rd = &s_native_draws[ri - 1]; }
        h = G->org[1];
        e = &s_fxw_draw[s_fxw_draw_n];
        w = &s_fxw_wd[s_fxw_draw_n];
        /* the group's rows: a pure translation by its origin; the projection its first water record was staged with */
        memset(w->model, 0, sizeof w->model);
        for (i = 0; i < 3; i++) { w->model[i][i] = 1.0f; w->model[i][3] = G->org[i]; }
        memcpy(w->proj, s_fx_water[G->first_entry].proj, sizeof w->proj);
        /* mp = T(origin) * proj (row vectors): the projection with its translation row moved by the origin */
        memcpy(mp, w->proj, sizeof mp);
        for (k = 0; k < 4; k++) mp[12 + k] += G->org[0] * w->proj[k] + (G->org[1] + FXW_LIFT) * w->proj[4 + k] + G->org[2] * w->proj[8 + k];
        memset(e, 0, sizeof *e);
        e->w = w;
        e->mirror = pass && s_fxw_mirror_on;
        share = g_cfg_fx_water == TURFX_WATER_MIRROR ? fxw_plane_share(h) : 1.0f;
        if (s_fxw_plane_set && !e->mirror) share = 0.0f;   /* no image this frame: not the sky instead */
        e->plane[0] = h;
        e->plane[1] = pb ? FXW_RIPPLE_TILT : FXW_RIPPLE_AMP;
        e->plane[2] = phase;
        if (pb) {
            e->map = pb->map;
            memcpy(e->box, pb->box, sizeof e->box);
            memcpy(e->cap, pb->cap, sizeof e->cap);
            e->lid[1] = 1.0f / (FXW_LID_FADE * (TURFX_LT(h + 1.0f, pb->top) ? pb->top - h : 1.0f));
            e->lid[0] = pb->top * e->lid[1];
            e->clear[0] = 1.0f;
            if (rd->st_gf) {
                float A, B;
                fxw_depth_line(w->proj, f->eye, &A, &B);
                e->clear[0] = 1.0f - (A * (float) rd->st_fmul + (float) rd->st_foff) * (1.0f / 255.0f);
                e->clear[1] = -B * (float) rd->st_fmul * (1.0f / 255.0f);
            }
            if (TURFX_LT(pb->in, 1.0f)) { e->clear[0] *= pb->in; e->clear[1] *= pb->in; }   /* just made: it comes in over the sky */
        }
        /* the surface (fx_water_warp, near cells only): the wobble, the reflection kind under it, glints */
        {   const float kf = 1.0f / (FXW_WARP_FADE * (TURFX_LT(1.0f, R) ? R : 1.0f));
            const float up = fabsf(f->eye[1] - h - FXW_LIFT) * (1.0f / FXW_WARP_LOW);
            e->warp[0] = warps ? FXW_WARP_AMP : 0.0f;
            if (TURFX_WARP_PASS && TURFX_LT(up, 1.0f)) e->warp[0] *= up;
            e->wfade[0] = R * kf; e->wfade[1] = kf; e->wfade[2] = R; e->wfade[3] = 0.0f; }
        e->warp[1] = g_cfg_fx_water == TURFX_WATER_MIRROR ? 1.0f : 0.0f;
#if defined(PLATFORM_3DS)
        e->warp[2] = 0.0f;                         /* no glint path on the PICA */
#else
        e->warp[2] = (g_cfg_fx_water_warp >= 2 && nf) ? FXW_GLINT_GAIN : 0.0f;
#endif
        e->warp[3] = phase;
        e->sun[0] = f->sun_dir[0]; e->sun[1] = f->sun_dir[1]; e->sun[2] = f->sun_dir[2];
        e->sun[3] = TURFX_LT(0.05f, f->sun_dir[1]) ? 1.0f : 0.0f;
        memset(&m, 0, sizeof m);
        m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
        m.key.render  = (uint16_t) TGFX_RM_FX_BLEND;   /* the reflection over the water, the framebuffer alpha kept */
        m.key.flags   = TGFX_MF_WREFL;
        if (e->mirror) m.key.flags |= TGFX_MF_WR_MIRROR;
        if (pb) m.key.flags |= TGFX_MF_WR_BAKED;
        if (warps) m.key.flags |= TGFX_MF_WR_WARP;
        m.tex = pass && f->sky_valid ? f->sky_tex : TGFX_NULL;
        /* the PICA plan's constant: the sky tint, and the strength faded by the fog at the group's centre (the GL
         * program fogs per vertex; the PICA's fog factor rides the alpha lane, so one fade per group) */
        {   float c[3];
            c[0] = G->org[0]; c[1] = h; c[2] = G->org[2];
            fog = rd->st_gf ? turok_fx_fog_at(c, &wv) : 0.0f;
            for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * f->sky_tint[k]);   /* tint <= 1 */
            m.prim[3] = (uint8_t) turok_fx_f2i(TURFX_WATER_STRENGTH * share * (1.0f - fog) * ((pb || g_cfg_fx_water == TURFX_WATER_MIRROR) ? 255.0f : 0.0f));
            e->strength = (float) m.prim[3] * (1.0f / 255.0f); }
        m.env[0] = m.env[1] = m.env[2] = m.env[3] = 255;
        m.tex_scale_s = m.tex_scale_t = 1.0f;
        st = *tgfx_drawstate_get_frame();
        memcpy(st.fog, rd->st_fog, sizeof st.fog);     /* the water's own fog */
        st.fmul = rd->st_fmul; st.foff = rd->st_foff;
        st.gf = rd->st_gf; st.df = rd->st_df; st.cy2 = 0;
        st.dt = 1; st.du = 0; st.dc = 1; st.dsp = 0;
        st.zm = (uint8_t) TGFX_ZMODE_OPA;               /* no decal pull: FXW_LIFT puts it over the water */
        st.ao = rd->st_ao; st.asc = rd->st_asc; st.arat = rd->st_arat; st.afb = rd->st_afb;
        idx = turok_fx_stage_mesh_mp(G->mesh[nf], &m, &st, mp);
        if (!idx) continue;
        s_fxw_draw_idx[s_fxw_draw_n++] = idx;
    }
}

/* Replay: the side-table entry of overlay record idx1 (records and entries are both in stream order). */
static __attribute__((noinline)) void turok_fx_wrefl_replay(uint32_t idx1)
{
    while (s_fxw_cursor < s_fxw_draw_n && s_fxw_draw_idx[s_fxw_cursor] < idx1) s_fxw_cursor++;
    g_turok_fx_wrefl_cur = (s_fxw_cursor < s_fxw_draw_n && s_fxw_draw_idx[s_fxw_cursor] == idx1) ? &s_fxw_draw[s_fxw_cursor] : NULL;
}

#if !defined(PLATFORM_3DS)
/* ============================ the cube bake (PC, build time) ============================
 * tools/make_water_pack.sh runs the PC renderer: TUROK_FXW_REGIONS=<path> writes the level's water regions (one line
 * per triangle: pool, elevation, three corners) and the region signature, the census the bake places its probes
 * with; TUROK_FXW_BAKE=<path> TUROK_FXW_BAKE_FRAME=<n> dumps, at render frame n at the overlay point (the world, sky
 * and particles drawn; no weapon, no HUD), the picture, its depth and the world projection; the tool places the
 * camera with TUROK_FARVIS_PATH, takes one capture per view and resamples them into the cube faces.
 * Host only: nothing of it exists in a 3DS build. */
void tgfx_fx_bake_dump(const char *path, const float proj[16], const float eye[4]);   /* gl/09_fx.inc */
static const char *s_fxw_bake_path;
static int s_fxw_bake_frame = -2, s_fxw_regions_done;
static void turok_fx_wbake_stage(void)
{
    if (s_fxw_bake_frame == -2) {
        const char *f = turokEnv(TENV_FXW_BAKE_FRAME);
        s_fxw_bake_path = turokEnv(TENV_FXW_BAKE);
        s_fxw_bake_frame = (s_fxw_bake_path && f) ? atoi(f) : -1;
    }
    if (!s_fxw_regions_done && turokEnv(TENV_FXW_REGIONS) && turokGfxRenderFrame() >= 30) {
        const char *path = turokEnv(TENV_FXW_REGIONS);
        float *tri = (float *) malloc(FXW_REG_MAX * 9 * sizeof(float)), *elev = (float *) malloc(FXW_REG_MAX * sizeof(float));
        uint16_t *pool = (uint16_t *) malloc(FXW_REG_MAX * sizeof(uint16_t));
        uint32_t sig = 0;
        const int n = (tri && elev && pool) ? turok_fx_game_water(tri, elev, pool, FXW_REG_MAX, &sig) : -1;
        FILE *fp = n >= 0 ? fopen(path, "w") : NULL;
        if (fp) {
            int i;
            fprintf(fp, "level %d sig %u n %d\n", s_fxw_level, sig, n);
            for (i = 0; i < n; i++)
                fprintf(fp, "%u %.3f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f\n", (unsigned) pool[i], elev[i],
                        tri[i * 9], tri[i * 9 + 1], tri[i * 9 + 2], tri[i * 9 + 3], tri[i * 9 + 4], tri[i * 9 + 5],
                        tri[i * 9 + 6], tri[i * 9 + 7], tri[i * 9 + 8]);
            fclose(fp);
            s_fxw_regions_done = 1;
        }
        free(tri); free(elev); free(pool);
    }
    if (s_fxw_bake_frame < 0 || turokGfxRenderFrame() != s_fxw_bake_frame) return;
    turok_fx_view_now();
    turok_native_stage_op(TGFX_STAGE_WATER_BAKE);
}
static void turok_fx_wbake_apply(void)
{
    const float e[4] = { g_turok_fx.eye[0], g_turok_fx.eye[1], g_turok_fx.eye[2], g_turok_fx.sky_valid ? g_turok_fx.sky_h : 1.0e9f };
    fprintf(stderr, "[fxw-bake] level=%d\n", s_fxw_level);
    tgfx_fx_bake_dump(s_fxw_bake_path, g_turok_fx.proj, e);
}
#endif

/* ============================ the frame boundary ============================ */
static __attribute__((noinline)) void turok_fx_wrefl_end_frame(void)
{
    g_turok_fx_wrefl_cur = NULL;
    s_fxw_shown = s_fxw_draw_n;
    s_fxw_draw_n = 0;
    s_fxw_cursor = 0;
    s_fxw_frame++;
    if (g_cfg_fx_water < TURFX_WATER_MIRROR && !g_cfg_fx_water_warp) {
        if (s_fxw_ngroup || s_fxw_nprobe) {          /* the toggles left: everything goes (cold) */
            fxw_groups_release();
            fxw_probes_release();
            s_fxw_pool_level = -2;
        }
    } else if (!(s_fxw_frame & 63u) && s_fxw_pool_level == s_fxw_level) {
        uint32_t sig = 0;                            /* the collision moved or changed under the same level number */
        if (turok_fx_game_water(NULL, NULL, NULL, 0, &sig) >= 0 && sig != s_fxw_pool_sig) s_fxw_pool_level = -2;
    }
}

static void turok_fx_water_end_frame(void)
{
    g_turok_fx_water_cur = NULL;
    s_fx_water_n = 0;
    s_fx_water_cursor = 0;
}
