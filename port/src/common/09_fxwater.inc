/* === 09_fxwater.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_water 2: the water reflects the scene, and fx_water_warp: the water surface wobbles (turok_fx.h seam 2b;
 * report run-data/water_reflect_2026-12-19/).
 *
 * WHAT IS WATER. A translucent flat world section (08_fx.inc's classifier) counts as water only over one of the
 * level's water POOLS: the collision regions flagged REGFLAG_HASWATER (sun.c turok_fx_game_water), joined across
 * shared edges at one water elevation. Its plane must sit at the pool's elevation and its centre inside the pool's
 * box: translucent corridor floors (levels 21-24) are not water and get nothing.
 *
 * ONE DRAW PER GROUP. The water draws themselves stay plain at fx_water 2. Every water section belongs to a GROUP:
 * its pool's part inside one FXW_CELL x FXW_CELL square of the world grid (the bake places one cube probe per such
 * cell, on the same grid). A group's reflection is one draw of one retained mesh: the group's sections in world
 * space (around the cell's centre, s16), tessellated where their triangles are long (everything a PICA computes is
 * per vertex; the hit point below is not linear across a triangle). Built cold, the first frame a new section of the
 * group is seen (one build a frame, an old mesh retired over two frame boundaries), drawn on every frame at least one
 * of its sections was staged, at the overlay point (after the world, the particles and the heat warp, before the
 * weapon), so the scene copy it may sample already holds the world.
 *
 * THE NEAR FIELD. A cell nearer than the near radius (with hysteresis) draws the fine 48-unit grid whether or not
 * the warp is on: per-vertex H on the coarse 80-unit grid pinches visibly on a look-down view. The warp's own
 * amplitude fades to zero with the distance from the eye (FXW_WARP_R: where the shift falls under half a pixel,
 * scaled by the render size) and only runs when fx_water_warp is on, so with the warp off a near cell pays for the
 * finer mesh alone and stages no copy for it. Both meshes are kept once built, so crossing the radius costs nothing
 * after the first time. The output is continuous across the switch: at zero amplitude the warp term is the water
 * pixel itself.
 *
 * WHAT IS SAMPLED. Per vertex, the mirrored eye ray (its normal tilted by two ripple waves) runs to the pool's proxy
 * box: the hit H. Every group of one pool shares that box, its top, and one cube capture point (the union of the
 * pool's probes and the probe nearest the pool's centre, fitted to the surroundings by the bake; without probes the
 * pool's own box): per-probe boxes and captures pinched the reflection at the cell boundaries between the groups.
 *   C   the pool's cube toward H from its shared capture point (static: baked at build time from the player's ROM);
 *   A   the scene copy at H's screen position, faded toward the screen edges (dynamic, on screen only);
 *   C+A the copy where it has a picture, the cube elsewhere: the shipped variant.
 * A group without a cube (no pack, a pool the bake left out) falls back to A. The warp adds the copy at the vertex's
 * own screen point shifted by two waves, under the reflection.
 * Nothing here runs while fx_water < 2 and fx_water_warp == 0, and nothing writes game state.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxWreflDraw *g_turok_fx_wrefl_cur;

int turok_fx_water_variant(void)
{
    int v = g_cfg_fx_water_var;
    return (v >= TURFX_WVAR_A && v <= TURFX_WVAR_CA) ? v : TURFX_WVAR_SHIP;
}

static int      s_fxw_level = -1;
static uint32_t s_fxw_frame;
static unsigned s_fxw_staged, s_fxw_refused, s_fxw_rejected, s_fxw_built, s_fxw_tris;
/* 09_sunlight.inc's level hook forwards the level number (every level load, before the level's sections). */
static void turok_fx_water_level(int level) { s_fxw_level = level; }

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

/* The pool's unified proxy (the fix for the pinch at the cell boundaries): every group of one pool runs its rays to
 * the same box and top and samples the same cube from the same capture point, so the reflected field is continuous
 * across the boundaries its groups share (per-probe boxes, tops and captures jumped at the 1024-unit seams). Built
 * cold by fxw_pool_proxy_build from the pool and its probes; a pool with no probe keeps the old fallback (its own
 * box, a top fitted to its size). */
#define FXW_TOP_MIN      240.0f   /* a pool's proxy (no probe): the box top over the water, half its larger side */
#define FXW_TOP_MAX      1600.0f
typedef struct { float box[4], top, cap[3]; int cube; } FxwPoolProxy;
static FxwPoolProxy s_fxw_pproxy[FXW_POOL_MAX];

/* ============================ the probes (the cube pack) ============================
 * water_cubes.pak, built by tools/make_water_pack.sh from the player's own ROM (never shipped, never committed).
 * Little endian:
 *   header 32 B  char magic[8] "TRKWCP01"; u32 version 1; u32 nlevel; u32 index_off; u32 file_size; u32 top; u32 0
 *   index        nlevel x 16 B: i32 level; u32 region signature (turok_fx_game_water's); u32 nprobe; u32 probe_off
 *   probe        68 B: f32 elev; f32 cell[4] (the water it serves: x0 z0 x1 z1); f32 box[4] (the proxy, fitted);
 *                f32 top; f32 cap[3]; u32 n (level 0's face size); u32 levels; u32 data_off; u32 face_bytes
 *   data         per probe, six faces (+X -X +Y -Y +Z -Z) of `face_bytes`: an ETC1A4 mip chain from n down to 8,
 *                PICA tiled, image row 0 = texture memory row 0 = the face's t = 1 row (tex3ds output)
 * A level whose signature differs (another ROM, another collision) loads no probe. */
#define FXW_PROBE_MAX 48
typedef struct { float elev, cell[4], box[4], top, cap[3]; int cube; } FxwProbe;
static FxwProbe s_fxw_probe[FXW_PROBE_MAX];
static int      s_fxw_nprobe, s_fxw_probe_level = -2, s_fxw_pack_missing;

static uint32_t fxw_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static float fxw_rdf(const uint8_t *p) { union { uint32_t u; float f; } c; c.u = fxw_rd32(p); return c.f; }
static void fxw_probes_release(void)
{
    int i;
    for (i = 0; i < s_fxw_nprobe; i++) if (s_fxw_probe[i].cube) tgfx_fx_cube_release(s_fxw_probe[i].cube);
    s_fxw_nprobe = 0;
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
static __attribute__((noinline)) void fxw_probes_load(int level)
{
    char path[512];
    FILE *fp = NULL;
    uint8_t hd[32], ix[16], pr[68];
    uint32_t nlev, k, nprobe = 0, poff = 0;
    int found = 0;
    s_fxw_probe_level = level;
#if !defined(PLATFORM_3DS)
    {   const char *e = turokEnv(TENV_WATER_CUBES);
        if (e) { snprintf(path, sizeof path, "%s", e); fp = fopen(path, "rb"); } }
#endif
    if (!fp && turokFindDataFile("water_cubes.pak", path, sizeof path)) fp = fopen(path, "rb");
    s_fxw_pack_missing = fp == NULL;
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
    for (k = 0; k < nprobe && s_fxw_nprobe < FXW_PROBE_MAX; k++) {
        FxwProbe *p = &s_fxw_probe[s_fxw_nprobe];
        uint32_t n, levels, doff, fbytes, skip = 0, want = (uint32_t) fxw_face_want(), lv = 0, sz, f, ok = 1;
        uint8_t *chain[6] = { 0 };
        if (fseek(fp, (long) (poff + k * 68u), SEEK_SET) != 0 || fread(pr, 1, 68, fp) != 68) break;
        memset(p, 0, sizeof *p);
        p->elev = fxw_rdf(pr);
        for (f = 0; f < 4; f++) { p->cell[f] = fxw_rdf(pr + 4 + 4 * f); p->box[f] = fxw_rdf(pr + 20 + 4 * f); }
        p->top = fxw_rdf(pr + 36);
        p->cap[0] = fxw_rdf(pr + 40); p->cap[1] = fxw_rdf(pr + 44); p->cap[2] = fxw_rdf(pr + 48);
        n = fxw_rd32(pr + 52); levels = fxw_rd32(pr + 56); doff = fxw_rd32(pr + 60); fbytes = fxw_rd32(pr + 64);
        if (n < 8 || n > 1024 || (n & (n - 1)) || levels < 1) break;
        while ((n >> lv) > want && lv + 1 < levels) { skip += (n >> lv) * (n >> lv); lv++; }   /* ETC1A4: 1 byte a texel */
        sz = fbytes - skip;
        for (f = 0; f < 6 && ok; f++) {
            chain[f] = (uint8_t *) malloc(sz);
            ok = chain[f] && fseek(fp, (long) (doff + f * fbytes + skip), SEEK_SET) == 0 && fread(chain[f], 1, sz, fp) == sz;
        }
        if (ok) p->cube = tgfx_fx_cube_create((int) (n >> lv), (int) (levels - lv), (const uint8_t *const *) chain);
        for (f = 0; f < 6; f++) free(chain[f]);
        s_fxw_nprobe++;          /* a probe whose cube failed still serves its cell, as A */
    }
    fclose(fp);
#if TUROK_DEV
    {   char line[200]; extern int g_cfg_debug;
        snprintf(line, sizeof line, "[fxw] level %d: %d pools, %d probes from %s", level, s_fxw_npool, s_fxw_nprobe, path);
        if (g_cfg_debug) {
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(line); }
#else
            fprintf(stderr, "%s\n", line);
#endif
        } }
#endif
}

/* Cold (level load, after the pools and the probes): the unified proxy of every pool. A probe serves the pool whose
 * elevation it shares and whose box holds its cell's centre (the same tests the group's own probe lookup uses).
 * The proxy is the union of those probes' boxes, the highest top, and the cube of the probe whose capture point sits
 * nearest the pool's centre — one panorama, one ray-cast field, continuous across every boundary between the pool's
 * groups. A pool no probe serves keeps the old fallback: the pool's own box, a top fitted to its size. */
static __attribute__((noinline)) void fxw_pool_proxy_build(void)
{
    int i, k;
    for (i = 0; i < s_fxw_npool; i++) {
        const FxwPool *pl = &s_fxw_pool[i];
        FxwPoolProxy *pp = &s_fxw_pproxy[i];
        const float ccx = 0.5f * (pl->box[0] + pl->box[2]), ccz = 0.5f * (pl->box[1] + pl->box[3]);
        float best = 0.0f;
        pp->box[0] = pp->box[1] = 1.0e9f; pp->box[2] = pp->box[3] = -1.0e9f;
        pp->top = 0.0f; pp->cube = 0; pp->cap[0] = pp->cap[1] = pp->cap[2] = 0.0f;
        for (k = 0; k < s_fxw_nprobe; k++) {
            const FxwProbe *p = &s_fxw_probe[k];
            float pcx, pcz;
            if (TURFX_LT(16.0f, fabsf(p->elev - pl->elev))) continue;
            pcx = 0.5f * (p->cell[0] + p->cell[2]); pcz = 0.5f * (p->cell[1] + p->cell[3]);
            if (TURFX_LT(pcx, pl->box[0] - 48.0f) || TURFX_LT(pl->box[2] + 48.0f, pcx)) continue;
            if (TURFX_LT(pcz, pl->box[1] - 48.0f) || TURFX_LT(pl->box[3] + 48.0f, pcz)) continue;
            if (TURFX_LT(p->box[0], pp->box[0])) pp->box[0] = p->box[0];
            if (TURFX_LT(p->box[1], pp->box[1])) pp->box[1] = p->box[1];
            if (TURFX_LT(pp->box[2], p->box[2])) pp->box[2] = p->box[2];
            if (TURFX_LT(pp->box[3], p->box[3])) pp->box[3] = p->box[3];
            if (TURFX_LT(pp->top, p->top)) pp->top = p->top;
            if (p->cube) {
                const float ex = p->cap[0] - ccx, ez = p->cap[2] - ccz;
                const float d2 = ex * ex + ez * ez;
                if (!pp->cube || TURFX_LT(d2, best)) {
                    best = d2; pp->cube = p->cube;
                    pp->cap[0] = p->cap[0]; pp->cap[1] = p->cap[1]; pp->cap[2] = p->cap[2];
                }
            }
        }
        if (TURFX_LT(pp->box[2], pp->box[0])) {          /* no probe serves this pool: the old per-group fallback */
            float top;
            memcpy(pp->box, pl->box, sizeof pp->box);
            top = 0.5f * (TURFX_LT(pl->box[2] - pl->box[0], pl->box[3] - pl->box[1]) ? pl->box[3] - pl->box[1] : pl->box[2] - pl->box[0]);
            if (TURFX_LT(top, FXW_TOP_MIN)) top = FXW_TOP_MIN;
            if (TURFX_LT(FXW_TOP_MAX, top)) top = FXW_TOP_MAX;
            pp->top = pl->elev + top;
        }
    }
}

/* ============================ the groups and their merged mesh ============================ */
#define FXW_GROUP_MAX 96
#define FXW_SEC_MAX   48             /* sections per group */
#define FXW_CELL      1024.0f        /* the group / probe grid (world units, aligned to 0) */
#define FXW_TESS_LEN        80.0f    /* the reflection alone (H is not linear across a triangle: 160 differed visibly from the fine grid) */
#define FXW_TESS_LEN_WARP   48.0f    /* the surface warp: a quarter of its ~120-unit waves, so a vertex grid carries them */
#define FXW_TESS_NMAX        8
typedef struct {
    TGfxMesh mesh;                   /* the source section */
    uint64_t hash;
    float    model[3][4];            /* object -> world rows */
    int32_t  foot[4];                /* its world xz box, whole units: two layers on one footprint are one surface */
} FxwSec;
typedef struct {
    int      pool, cx, cz;           /* the key: the pool and the grid cell */
    int      probe;                  /* the cell's probe, -1 = none (variant A) */
    float    org[3];                 /* the merged mesh's origin (world): the cell's centre at the water */
    float    box[4];                 /* the group's water (x0 z0 x1 z1), for the near test */
    TGfxMesh mesh[2];                /* 0 the coarse grid, 1 the warp's fine grid */
    int      dirty[2], near_;        /* near_: within the warp's radius (hysteresis) */
    int      nsec;
    FxwSec   sec[FXW_SEC_MAX];
    uint32_t seen;                   /* s_fxw_frame + 1 of the last frame a section was staged */
    int      first_entry;            /* this frame's first water record of the group: its 08_fx.inc side-table entry */
} FxwGroup;
static FxwGroup s_fxw_group[FXW_GROUP_MAX];
static int      s_fxw_ngroup;
static TGfxMesh s_fxw_retire[2 * FXW_GROUP_MAX];
static uint8_t  s_fxw_retire_age[2 * FXW_GROUP_MAX];
static int      s_fxw_nretire;

static void fxw_retire(TGfxMesh m)
{
    if (m == TGFX_NULL) return;
    if (s_fxw_nretire < 2 * FXW_GROUP_MAX) { s_fxw_retire[s_fxw_nretire] = m; s_fxw_retire_age[s_fxw_nretire++] = 0; }
    else tgfx_mesh_release(m);
}
static void fxw_groups_release(void)
{
    int i;
    for (i = 0; i < s_fxw_ngroup; i++) { fxw_retire(s_fxw_group[i].mesh[0]); fxw_retire(s_fxw_group[i].mesh[1]); }
    s_fxw_ngroup = 0;
}
/* floor(v / FXW_CELL) without vcvt or floorf (9c R2/R6): nearest of v/CELL - 0.5 (|v| < 2^22 * CELL) */
static int fxw_cell(float v) { return turok_fx_f2i(v * (1.0f / FXW_CELL) - 0.5f); }
static int16_t fxw_s16(float f)
{
    const int32_t i = turok_fx_f2i(f);
    return (int16_t) (i < -32768 ? -32768 : (i > 32767 ? 32767 : i));
}

/* Cold, on a new level: the pools and the probes of the old level go. */
static __attribute__((noinline)) void fxw_level_update(void)
{
    if (s_fxw_pool_level == s_fxw_level && s_fxw_probe_level == s_fxw_level) return;
    fxw_groups_release();
    fxw_probes_release();
    fxw_pools_read();
    if (s_fxw_pool_level == s_fxw_level) { fxw_probes_load(s_fxw_level); fxw_pool_proxy_build(); }
}

/* Stage time, from 08_fx.inc's classifier for a water candidate (fx_water 2 or the warp): 0 = not water (no pool
 * under it); else the section joins its group (probe or pool) and the entry remembers the group. */
static int s_fxw_entry_group[TURFX_WATER_MAX];
static __attribute__((noinline)) int turok_fx_wrefl_assign(int entry, TGfxMesh m, const float b[5], const float *mv)
{
    int pool, probe = -1, g, i, k, cx, cz;
    FxwGroup *G;
    uint64_t h;
    if (s_fxw_pool_level != s_fxw_level || s_fxw_probe_level != s_fxw_level) fxw_level_update();
    pool = fxw_pool_of(b[4], b);
    if (pool < 0) { s_fxw_rejected++; return 0; }
    cx = fxw_cell(0.5f * (b[0] + b[2]));
    cz = fxw_cell(0.5f * (b[1] + b[3]));
    for (g = 0; g < s_fxw_ngroup; g++)
        if (s_fxw_group[g].pool == pool && s_fxw_group[g].cx == cx && s_fxw_group[g].cz == cz) break;
    if (g == s_fxw_ngroup) {
        const float ox = ((float) cx + 0.5f) * FXW_CELL, oz = ((float) cz + 0.5f) * FXW_CELL;
        if (s_fxw_ngroup >= FXW_GROUP_MAX) { s_fxw_refused++; return 0; }
        /* the cell's probe: the bake placed it on the same grid, at the pool's elevation */
        for (i = 0; i < s_fxw_nprobe; i++) {
            const FxwProbe *p = &s_fxw_probe[i];
            if (TURFX_LT(16.0f, fabsf(p->elev - s_fxw_pool[pool].elev))) continue;
            if (TURFX_LT(ox, p->cell[0]) || TURFX_LT(p->cell[2], ox) || TURFX_LT(oz, p->cell[1]) || TURFX_LT(p->cell[3], oz)) continue;
            probe = i;
            break;
        }
        G = &s_fxw_group[s_fxw_ngroup++];
        memset(G, 0, sizeof *G);
        G->pool = pool; G->cx = cx; G->cz = cz; G->probe = probe;
        G->org[0] = ox; G->org[1] = (float) turok_fx_f2i(s_fxw_pool[pool].elev); G->org[2] = oz;
        G->box[0] = G->box[1] = 1.0e9f; G->box[2] = G->box[3] = -1.0e9f;
        G->first_entry = -1;
    }
    G = &s_fxw_group[g];
    s_fxw_entry_group[entry] = g;
    if (G->seen != s_fxw_frame + 1) { G->seen = s_fxw_frame + 1; G->first_entry = entry; }
    /* a section new to the group: the merged mesh is rebuilt (cold). The water at 1105 is two translucent layers on
     * one footprint (two meshes): one reflection per footprint, or the blend would lay it on twice. */
    h = tgfx_mesh_hash(m);
    {   int32_t ft[4];
        for (i = 0; i < 4; i++) ft[i] = turok_fx_f2i(b[i]);
        for (k = 0; k < G->nsec; k++) {
            const int32_t *o = G->sec[k].foot;
            if (o[0] - ft[0] < 3 && ft[0] - o[0] < 3 && o[1] - ft[1] < 3 && ft[1] - o[1] < 3
                && o[2] - ft[2] < 3 && ft[2] - o[2] < 3 && o[3] - ft[3] < 3 && ft[3] - o[3] < 3) break;
        }
        if (k == G->nsec && G->nsec < FXW_SEC_MAX) memcpy(G->sec[G->nsec].foot, ft, sizeof ft); }
    if (k == G->nsec && G->nsec < FXW_SEC_MAX) {
        FxwSec *S = &G->sec[G->nsec++];
        S->mesh = m; S->hash = h;
        for (i = 0; i < 3; i++) { S->model[i][0] = mv[i]; S->model[i][1] = mv[4 + i]; S->model[i][2] = mv[8 + i]; S->model[i][3] = mv[12 + i]; }
        G->dirty[0] = G->dirty[1] = 1;
        if (TURFX_LT(b[0], G->box[0])) G->box[0] = b[0];
        if (TURFX_LT(b[1], G->box[1])) G->box[1] = b[1];
        if (TURFX_LT(G->box[2], b[2])) G->box[2] = b[2];
        if (TURFX_LT(G->box[3], b[3])) G->box[3] = b[3];
    }
    return 1;
}

/* Cold: the group's merged mesh, its sections in world space around the origin, each triangle cut into an n x n
 * grid (n per section, from its longest edge in world units: two triangles of one section share their cut points). */
static __attribute__((noinline)) TGfxMesh fxw_group_build(FxwGroup *G, int fine)
{
    const float len = fine ? FXW_TESS_LEN_WARP : FXW_TESS_LEN;
    int s, total_v = 0, total_i = 0, nov = 0, noi = 0;
    int nsec_n[FXW_SEC_MAX];
    TGfxVtxN64 *ov;
    uint16_t *oi;
    TGfxMesh out;
    const void *owner = s_cur_owner;
    uint64_t hh = 0x6678777400000000ULL ^ (uint64_t) (uint32_t) (G->cx * 7919 + G->cz * 131 + G->pool) ^ ((uint64_t) fine << 40);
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
    if (!total_v) return TGFX_NULL;
    ov = (TGfxVtxN64 *) malloc((size_t) total_v * sizeof *ov);
    oi = (uint16_t *) malloc((size_t) total_i * sizeof *oi);
    if (!ov || !oi) { free(ov); free(oi); return TGFX_NULL; }
    for (s = 0; s < G->nsec; s++) {
        const FxwSec *S = &G->sec[s];
        const TGfxVtxN64 *v; const uint16_t *ix; int nv, ni, t, i, j, r;
        const int n = nsec_n[s];
        const float inv = n ? 1.0f / (float) n : 0.0f;
        if (!n || !tgfx_mesh_geometry(S->mesh, &v, &nv, &ix, &ni)) continue;
        for (t = 0; t + 2 < ni; t += 3) {
            float p[3][3];
            const int base = nov;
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
                    TGfxVtxN64 *o = &ov[nov++];
                    memset(o, 0, sizeof *o);
                    o->x = fxw_s16(p[0][0] + (p[1][0] - p[0][0]) * a + (p[2][0] - p[0][0]) * bb);
                    o->y = fxw_s16(p[0][1] + (p[1][1] - p[0][1]) * a + (p[2][1] - p[0][1]) * bb);
                    o->z = fxw_s16(p[0][2] + (p[1][2] - p[0][2]) * a + (p[2][2] - p[0][2]) * bb);
                    o->flag = 1;
                    o->cn.rgba[0] = o->cn.rgba[1] = o->cn.rgba[2] = o->cn.rgba[3] = 255;
                }
            /* row i of the lattice starts at base + sum_{r<i} (n + 1 - r) */
            for (i = 0; i < n; i++) {
                const int r0 = base + i * (n + 1) - (i * (i - 1)) / 2;
                const int r1 = r0 + (n + 1 - i);
                for (j = 0; j < n - i; j++) {
                    oi[noi++] = (uint16_t) (r0 + j); oi[noi++] = (uint16_t) (r1 + j); oi[noi++] = (uint16_t) (r0 + j + 1);
                    if (j + 1 < n - i) { oi[noi++] = (uint16_t) (r0 + j + 1); oi[noi++] = (uint16_t) (r1 + j); oi[noi++] = (uint16_t) (r1 + j + 1); }
                }
            }
        }
    }
    s_cur_owner = NULL;                           /* the effects' own mesh: released here, never by a cart block */
    out = tgfx_mesh_create(ov, nov, oi, noi, hh);
    s_cur_owner = owner;
    s_fxw_built++;
    s_fxw_tris += (unsigned) (noi / 3);
#if !defined(PLATFORM_3DS)
    if (turokEnv(TENV_FXW_CENSUS))
        fprintf(stderr, "[fxw-group] pool %d cell %d,%d probe %d: %d sections -> %d tris, %d verts (%s grid)\n",
                G->pool, G->cx, G->cz, G->probe, G->nsec, noi / 3, nov, fine ? "warp" : "reflection");
#endif
    free(ov); free(oi);
    return out;
}

/* ============================ the overlay draws ============================ */
#define FXW_DRAW_MAX FXW_GROUP_MAX
static TurokFxWreflDraw s_fxw_draw[FXW_DRAW_MAX];
static TurokFxWaterDraw s_fxw_wd[FXW_DRAW_MAX];   /* the group's object -> world rows (a translation) and projection */
static uint32_t         s_fxw_draw_idx[FXW_DRAW_MAX];
static int              s_fxw_draw_n, s_fxw_cursor;
#define FXW_RIPPLE_AMP   0.035f   /* the normal's tilt (radians, about): the reflection's wobble */
#define FXW_WARP_AMP     0.6f     /* the refraction wobble, A: a shift of A * (render width) / w pixels (world-scale): 400 px, 30 units away: 8 px */
#define FXW_WARP_FADE    0.4f     /* the amplitude fades to zero over the last 40 % of the radius */
#define FXW_GLINT_GAIN   3.0f

/* The warp's radius: where its shift A * W / w falls under half a pixel (W the render width: the 3DS panel's 400),
 * w >= 2 * A * W; |eye - W| >= w, so the fade on the eye distance is conservative. fx_warp_r (dev) scales it. */
static float fxw_warp_radius(void)
{
    int w = 400, h = 240;
#if !defined(PLATFORM_3DS)
    tgfx_target_size(&w, &h);
#endif
    (void) h;
    return 2.0f * FXW_WARP_AMP * (float) w * (float) g_cfg_fx_warp_r * 0.01f;
}

static __attribute__((noinline)) void turok_fx_wrefl_stage(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const int want_var = turok_fx_water_variant();
    const int warp = g_cfg_fx_water_warp != 0;
    const float R = fxw_warp_radius();   /* the near radius: the fine grid's reach; the warp's too, when it is on */
    float phase;
    int g, copy = 0, built = 0;
    if (!s_fx_water_n) return;
    turok_fx_view_now();
    {   const uint32_t q = (f->heat_fields * 1311u) & 0xFFFFu;   /* ~1.2 periods per second, Q16 (no float->int) */
        phase = (float) q * (1.0f / 65536.0f) + f->heat_sub * (1311.0f / 65536.0f); }
    /* which groups draw, the near field (hysteresis: in under R + 128, out over R + 384, horizontal distance to the
     * group's water: an eye distance over R puts every vertex out of the warp's reach), and the copy */
    for (g = 0; g < s_fxw_ngroup; g++) {
        FxwGroup *G = &s_fxw_group[g];
        const int cube = s_fxw_pproxy[G->pool].cube != 0;
        int var = 0;
        if (G->seen != s_fxw_frame + 1) continue;
        /* the near field (hysteresis: in under R + 128, out over R + 384, horizontal distance to the group's water):
         * the fine grid within the radius whether or not the warp is on (per-vertex H on the coarse grid pinches on
         * a look-down view); an eye distance over R puts every vertex out of the warp's reach */
        {   const float dx = TURFX_LT(f->eye[0], G->box[0]) ? G->box[0] - f->eye[0] : (TURFX_LT(G->box[2], f->eye[0]) ? f->eye[0] - G->box[2] : 0.0f);
            const float dz = TURFX_LT(f->eye[2], G->box[1]) ? G->box[1] - f->eye[2] : (TURFX_LT(G->box[3], f->eye[2]) ? f->eye[2] - G->box[3] : 0.0f);
            const float d2 = dx * dx + dz * dz, rin = R + 128.0f, rout = R + 384.0f;
            if (TURFX_LT(d2, rin * rin)) G->near_ = 1;
            else if (TURFX_LT(rout * rout, d2)) G->near_ = 0;
        }
        if (g_cfg_fx_water >= 2) var = cube ? want_var : TURFX_WVAR_A;   /* no cube: A, never the sky alone */
        if (var == TURFX_WVAR_A || var == TURFX_WVAR_CA || (warp && G->near_)) copy = 1;
    }
    /* A and the warp sample the scene copy: one per eye, shared with the heat warp (which may have staged it with a
     * narrower extent: the water widens it to the whole width, the heat draws sample the same texture). */
    if (copy) {
        if (!s_scene_copy_n) tgfx_native_stage_scene_copy(-1.0f, 1.0f);
        else { s_scene_copy_x[0] = -1.0f; s_scene_copy_x[1] = 1.0f; }
    }
    for (g = 0; g < s_fxw_ngroup && s_fxw_draw_n < FXW_DRAW_MAX; g++) {
        FxwGroup *G = &s_fxw_group[g];
        const int cube = s_fxw_pproxy[G->pool].cube != 0;
        const int fine = G->near_;
        TurokFxWreflDraw *e;
        TurokFxWaterDraw *w;
        TGfxNativeDraw *rd;
        TGfxMaterial m;
        TGfxDrawState st;
        float mp[16], h, fog, wv;
        uint32_t idx;
        int i, k, nf;
        if (G->seen != s_fxw_frame + 1) continue;
        if ((G->dirty[fine] || G->mesh[fine] == TGFX_NULL) && !built) {   /* one build a frame (cold) */
            TGfxMesh nm = fxw_group_build(G, fine);
            built = 1;
            fxw_retire(G->mesh[fine]);
            G->mesh[fine] = nm; G->dirty[fine] = 0;
        }
        nf = fine && G->mesh[1] != TGFX_NULL;           /* the fine grid not built yet: coarse, no warp, this frame */
        if (G->mesh[nf] == TGFX_NULL) continue;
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
        for (k = 0; k < 4; k++) mp[12 + k] += G->org[0] * w->proj[k] + G->org[1] * w->proj[4 + k] + G->org[2] * w->proj[8 + k];
        memset(e, 0, sizeof *e);
        e->w = w;
        e->var = g_cfg_fx_water >= 2 ? (cube ? want_var : TURFX_WVAR_A) : 0;
        /* the pool's unified proxy (fxw_pool_proxy_build): every group of the pool runs its rays to the same box and
         * top and samples the same cube from the same capture point — the reflected field is continuous across the
         * cell boundaries between the groups (per-probe boxes and captures pinched there) */
        {   const FxwPoolProxy *pp = &s_fxw_pproxy[G->pool];
            memcpy(e->box, pp->box, sizeof e->box);
            e->plane[1] = pp->top;
            if (cube && (e->var == TURFX_WVAR_C || e->var == TURFX_WVAR_CA)) {
                e->cube = pp->cube;
                e->cap[0] = pp->cap[0]; e->cap[1] = pp->cap[1]; e->cap[2] = pp->cap[2]; e->cap[3] = 1.0f;
            }
        }
        e->plane[0] = h;
        e->plane[2] = FXW_RIPPLE_AMP;
        e->plane[3] = phase;
        /* the surface (fx_water_warp, near cells only): the wobble, the reflection kind under it, glints */
        {   const float kf = 1.0f / (FXW_WARP_FADE * (TURFX_LT(1.0f, R) ? R : 1.0f));
            e->warp[0] = (warp && nf) ? FXW_WARP_AMP : 0.0f;   /* the fine grid alone (warp off) must not wobble */
            e->wfade[0] = R * kf; e->wfade[1] = kf; e->wfade[2] = R; e->wfade[3] = 0.0f; }
        e->warp[1] = g_cfg_fx_water >= 2 ? 2.0f : (float) g_cfg_fx_water;
#if defined(PLATFORM_3DS)
        e->warp[2] = 0.0f;                         /* no glint path on the PICA */
#else
        e->warp[2] = (g_cfg_fx_water_warp >= 2 && nf) ? FXW_GLINT_GAIN : 0.0f;
#endif
        e->warp[3] = phase;
        e->sun[0] = f->sun_dir[0]; e->sun[1] = f->sun_dir[1]; e->sun[2] = f->sun_dir[2];
        e->sun[3] = TURFX_LT(0.05f, f->sun_dir[1]) ? 1.0f : 0.0f;
        if (!e->var && !(warp && nf)) continue;    /* fx_water 0/1 + warp: a cell the warp does not reach has nothing */
        memset(&m, 0, sizeof m);
        m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
        m.key.render  = (uint16_t) TGFX_RM_FX_BLEND;   /* the reflection over the water, the framebuffer alpha kept */
        m.key.flags   = TGFX_MF_WREFL;
        if (e->cube) m.key.flags |= TGFX_MF_WR_CUBE;
        if (e->var == TURFX_WVAR_A || e->var == TURFX_WVAR_CA) m.key.flags |= TGFX_MF_WR_A;
        if (warp && nf) m.key.flags |= TGFX_MF_WR_WARP;
        m.tex = f->sky_valid ? f->sky_tex : TGFX_NULL;
        /* the PICA plan's constant: the sky tint, and the strength faded by the fog at the group's centre (the GL
         * program fogs per vertex; the PICA's fog factor rides the alpha lane, so one fade per group) */
        {   float c[3];
            c[0] = G->org[0]; c[1] = h; c[2] = G->org[2];
            fog = rd->st_gf ? turok_fx_fog_at(c, &wv) : 0.0f;
            for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * f->sky_tint[k]);   /* tint <= 1 */
            m.prim[3] = (uint8_t) turok_fx_f2i(TURFX_WATER_STRENGTH * (1.0f - fog) * (g_cfg_fx_water >= 1 ? 255.0f : 0.0f)); }
        m.env[0] = m.env[1] = m.env[2] = m.env[3] = 255;
        m.tex_scale_s = m.tex_scale_t = 1.0f;
        st = *tgfx_drawstate_get_frame();
        memcpy(st.fog, rd->st_fog, sizeof st.fog);     /* the water's own fog */
        st.fmul = rd->st_fmul; st.foff = rd->st_foff;
        st.gf = rd->st_gf; st.df = rd->st_df; st.cy2 = 0;
        st.dt = 1; st.du = 0; st.dc = 1; st.dsp = 0;
        st.zm = (uint8_t) TGFX_ZMODE_DEC;               /* the decal pull: on the water's own plane */
        st.ao = rd->st_ao; st.asc = rd->st_asc; st.arat = rd->st_arat; st.afb = rd->st_afb;
        idx = turok_fx_stage_mesh_mp(G->mesh[nf], &m, &st, mp);
        if (!idx) { s_fxw_refused++; continue; }
        s_fxw_draw_idx[s_fxw_draw_n++] = idx;
        s_fxw_staged++;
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
    extern int turokGfxRenderFrame(void);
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
    int i, k;
    g_turok_fx_wrefl_cur = NULL;
    s_fxw_draw_n = 0;
    s_fxw_cursor = 0;
    s_scene_copy_n = 0;
    s_fxw_frame++;
    for (i = 0, k = 0; i < s_fxw_nretire; i++) {
        if (++s_fxw_retire_age[i] >= 2) { tgfx_mesh_release(s_fxw_retire[i]); continue; }
        s_fxw_retire[k] = s_fxw_retire[i]; s_fxw_retire_age[k++] = s_fxw_retire_age[i];
    }
    s_fxw_nretire = k;
    if (g_cfg_fx_water < 2 && !g_cfg_fx_water_warp) {
        if (s_fxw_ngroup || s_fxw_nprobe) {          /* the toggles left: everything goes (cold) */
            fxw_groups_release();
            fxw_probes_release();
            s_fxw_pool_level = s_fxw_probe_level = -2;
        }
    } else if (!(s_fxw_frame & 63u) && s_fxw_pool_level == s_fxw_level) {
        uint32_t sig = 0;                            /* the collision moved or changed under the same level number */
        if (turok_fx_game_water(NULL, NULL, NULL, 0, &sig) >= 0 && sig != s_fxw_pool_sig) s_fxw_pool_level = -2;
    }
#if TUROK_DEV
    {   extern int g_cfg_debug;
        static unsigned frames;
        if (g_cfg_debug && (g_cfg_fx_water >= 2 || g_cfg_fx_water_warp) && ++frames >= 120) {
            char b[220];
            snprintf(b, sizeof b, "[fxw] level=%d frames=%u var=%d staged=%u refused=%u rejected=%u pools=%d probes=%d%s groups=%d built=%u tris=%u",
                     s_fxw_level, frames, turok_fx_water_variant(), s_fxw_staged, s_fxw_refused, s_fxw_rejected, s_fxw_npool,
                     s_fxw_nprobe, s_fxw_pack_missing ? " (no pack)" : "", s_fxw_ngroup, s_fxw_built, s_fxw_tris);
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
            fprintf(stderr, "%s\n", b);
#endif
            frames = 0; s_fxw_staged = s_fxw_refused = s_fxw_rejected = 0;
        }
    }
#endif
}
