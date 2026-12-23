/* === 09_fxwater.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_water 2: the water reflects the scene, and fx_water_warp: the water surface wobbles (turok_fx.h seam 2b).
 *
 * WHAT IS WATER. A translucent flat world section (08_fx.inc's classifier) counts as water only over one of the
 * level's water POOLS: the collision regions flagged REGFLAG_HASWATER (sun.c turok_fx_game_water), joined across
 * shared edges at one water elevation. Its plane must sit at the pool's elevation and its centre inside the pool's
 * box: translucent corridor floors (levels 21-24) are not water and get nothing.
 *
 * THE MIRROR. The reflection is the scene itself: the static scenery drawn a second time by a camera mirrored at the
 * water, into a small image, which the water shows at its own screen position. It cannot bend or slide, whatever the
 * shape of the shore. (Cube maps baked per pool or per cell, looked up through a box around the water, were tried first:
 * no box fits a channel round an island, and the reflection pinched where the box was wrong.) Where the mirror image
 * is empty the live sky plane shows. One plane a frame: the nearest visible pool's; another pool reflects the sky.
 *
 * ONE DRAW PER GROUP. The water draws themselves stay plain at fx_water 2. Every water section belongs to a GROUP: its
 * pool's part inside one FXW_CELL x FXW_CELL square of the world grid. A group's overlay is one draw of one retained
 * mesh: the group's sections in world space (around the cell's centre, s16), tessellated where their triangles are long
 * (the Fresnel weight, the ripple and the wobble are per vertex). Built cold, the first frame a new section of the group
 * is seen (one build a frame, an old mesh retired over two frame boundaries), drawn on every frame at least one of its
 * sections was staged, at the overlay point (after the world, the particles and the heat warp, before the weapon).
 *
 * THE NEAR FIELD. With the wobble on, a cell nearer than its radius (with hysteresis) draws a finer grid: the wobble
 * samples the scene copy at the vertex's own screen point, exact only at the vertices. Its amplitude fades to zero with
 * the distance from the eye (FXW_WARP_R: where the shift falls under half a pixel, scaled by the render size), so the
 * output is continuous across the switch. Both meshes are kept once built.
 * Nothing here runs while fx_water < 2 and fx_water_warp == 0, and nothing writes game state.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxWreflDraw *g_turok_fx_wrefl_cur;

static int      s_fxw_level = -1;
static uint32_t s_fxw_frame;
static unsigned s_fxw_staged, s_fxw_refused, s_fxw_rejected, s_fxw_built, s_fxw_tris, s_fxw_mirrored;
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

/* ============================ the groups and their merged mesh ============================ */
#define FXW_GROUP_MAX 96
#define FXW_SEC_MAX   48             /* sections per group */
#define FXW_CELL      1024.0f        /* the group grid (world units, aligned to 0) */
#define FXW_TESS_LEN       160.0f    /* the Fresnel weight and the ripple's ~600-unit waves */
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
    float    org[3];                 /* the merged mesh's origin (world): the cell's centre at the water */
    float    box[4];                 /* the group's water (x0 z0 x1 z1), for the near test */
    TGfxMesh mesh[2];                /* 0 the coarse grid, 1 the warp's fine grid */
    int      dirty[2];
    int      near_;                  /* within the warp's radius (hysteresis) */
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

/* Cold, on a new level: the old level's pools and groups go. */
static __attribute__((noinline)) void fxw_level_update(void)
{
    if (s_fxw_pool_level == s_fxw_level) return;
    fxw_groups_release();
    fxw_pools_read();
}

/* Stage time, from 08_fx.inc's classifier for a water candidate (fx_water 2 or the warp): 0 = not water (no pool
 * under it); else the section joins its group. */
static __attribute__((noinline)) int turok_fx_wrefl_assign(int entry, TGfxMesh m, const float b[5], const float *mv)
{
    int32_t ft[4];
    int pool, g, i, k, cx, cz;
    FxwGroup *G;
    FxwSec *S;
    if (s_fxw_pool_level != s_fxw_level) fxw_level_update();
    pool = fxw_pool_of(b[4], b);
    if (pool < 0) { s_fxw_rejected++; return 0; }
    cx = fxw_cell(0.5f * (b[0] + b[2]));
    cz = fxw_cell(0.5f * (b[1] + b[3]));
    for (g = 0; g < s_fxw_ngroup; g++)
        if (s_fxw_group[g].pool == pool && s_fxw_group[g].cx == cx && s_fxw_group[g].cz == cz) break;
    G = &s_fxw_group[g];
    if (g == s_fxw_ngroup) {
        if (s_fxw_ngroup >= FXW_GROUP_MAX) { s_fxw_refused++; return 0; }
        s_fxw_ngroup++;
        memset(G, 0, sizeof *G);
        G->pool = pool; G->cx = cx; G->cz = cz;
        G->org[0] = ((float) cx + 0.5f) * FXW_CELL; G->org[1] = (float) turok_fx_f2i(s_fxw_pool[pool].elev); G->org[2] = ((float) cz + 0.5f) * FXW_CELL;
        G->box[0] = G->box[1] = 1.0e9f; G->box[2] = G->box[3] = -1.0e9f;
        G->first_entry = -1;
    }
    if (G->seen != s_fxw_frame + 1) { G->seen = s_fxw_frame + 1; G->first_entry = entry; }
    /* a section new to the group: the merged mesh is rebuilt (cold). The water at 1105 is two translucent layers on
     * one footprint (two meshes): one reflection per footprint, or the blend would lay it on twice. */
    for (i = 0; i < 4; i++) ft[i] = turok_fx_f2i(b[i]);
    for (k = 0; k < G->nsec; k++) {
        FxwSec *old = &G->sec[k];
        const int32_t *o = old->foot;
        if (o[0] - ft[0] < 3 && ft[0] - o[0] < 3 && o[1] - ft[1] < 3 && ft[1] - o[1] < 3
            && o[2] - ft[2] < 3 && ft[2] - o[2] < 3 && o[3] - ft[3] < 3 && ft[3] - o[3] < 3) {
            if (tgfx_mesh_hash(old->mesh) != old->hash) {   /* its mesh died with a level reset: this is the reloaded one */
                old->mesh = m; old->hash = tgfx_mesh_hash(m);
                G->dirty[0] = G->dirty[1] = 1;
            }
            return 1;
        }
    }
    if (G->nsec >= FXW_SEC_MAX) return 1;
    S = &G->sec[G->nsec++];
    memcpy(S->foot, ft, sizeof S->foot);
    S->mesh = m; S->hash = tgfx_mesh_hash(m);
    for (i = 0; i < 3; i++) { S->model[i][0] = mv[i]; S->model[i][1] = mv[4 + i]; S->model[i][2] = mv[8 + i]; S->model[i][3] = mv[12 + i]; }
    G->dirty[0] = G->dirty[1] = 1;
    if (TURFX_LT(b[0], G->box[0])) G->box[0] = b[0];
    if (TURFX_LT(b[1], G->box[1])) G->box[1] = b[1];
    if (TURFX_LT(G->box[2], b[2])) G->box[2] = b[2];
    if (TURFX_LT(G->box[3], b[3])) G->box[3] = b[3];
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
        fprintf(stderr, "[fxw-group] pool %d cell %d,%d: %d sections -> %d tris, %d verts (%s grid)\n",
                G->pool, G->cx, G->cz, G->nsec, noi / 3, nov, fine ? "warp" : "reflection");
#endif
    free(ov); free(oi);
    return out;
}

/* ============================ the mirror ============================
 * The water shows the scenery through a camera mirrored at its surface: the game walks the static scenery once more
 * (scene.c CScene__DrawMirrored) under the mirrored projection, clipped at the water, into a small image that the
 * overlay samples at the vertex's own screen point. One plane a frame: the nearest visible pool's; another pool shows
 * the sky. */
#define FXW_MIRROR_SINK 8.0f        /* the mirrored scenery is cut this far under the water: a ripple at the shore finds the bank, not a gap */
static int   s_fxw_mirror_pool = -1;
static float s_fxw_mirror_save[16];
/* The water plane y >= h - sink in the mirrored camera's clip space, straight from the camera. A clip position's x, y and w
 * are the eye-relative point along the camera's three axes (the matrix columns, orthogonal), so the point's height is a
 * weighted sum of them; the constant term rides on z = A w + B. (An inverse of the matrix costs accuracy in single floats.) */
static void turok_fx_mirror_plane(const float m[16], const float eye[3], float h, float out[4])
{
    static const int col[3] = { 0, 1, 3 };
    const float ww = 1.0f / (m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
    const float A = (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) * ww;
    const float B = eye[0] * m[2] + eye[1] * m[6] + eye[2] * m[10] + m[14];
    const float k = (h + FXW_MIRROR_SINK - eye[1]) / B;
    int i;
    for (i = 0; i < 3; i++) {
        const int c = col[i];
        out[c] = -m[4 + c] / (m[c] * m[c] + m[4 + c] * m[4 + c] + m[8 + c] * m[8 + c]);
    }
    out[2] = k;
    out[3] -= k * A;
}
/* The part of the screen the pool's drawn cells can cover (x0, y0, x1, y1), a little wide: the scenery outside it cannot
 * show in the water, so the game's walk skips it. In units of the game's view corners, +-1 = the corner `ur` (up right, a
 * world point), which lies outside the screen. 0 = no part. */
#define FXW_RECT_PAD 0.03f          /* the ripple's shift */
static int turok_fx_mirror_rect(const float m[16], float h, const float ur[3], float r[4])
{
    const float uw = ur[0] * m[3] + ur[1] * m[7] + ur[2] * m[11] + m[15];
    int g, i, k;
    r[0] = r[1] = 1.0f; r[2] = r[3] = -1.0f;
    for (g = 0; g < s_fxw_ngroup; g++) {
        const FxwGroup *G = &s_fxw_group[g];
        float v[4][3];                                      /* clip x, y, w of the cell's corners, in ring order */
        if (G->pool != s_fxw_mirror_pool || G->seen != s_fxw_frame + 1) continue;
        for (i = 0; i < 4; i++) {
            const float x = G->box[(i == 1 || i == 2) ? 2 : 0], z = G->box[i >= 2 ? 3 : 1];
            for (k = 0; k < 3; k++) { const int c = k == 2 ? 3 : k; v[i][k] = x * m[c] + h * m[4 + c] + z * m[8 + c] + m[12 + c]; }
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
int turok_fx_mirror_begin(const float ur[3], float *h, float rect[4])
{
    const TurokFxFrame *f = &g_turok_fx;
    float best = 0.0f;
    int g, i;
    s_fxw_mirror_pool = -1;
    if (g_cfg_fx_water < 2 || !tgfx_mirror_available()) return 0;
    turok_fx_view_now();
    for (g = 0; g < s_fxw_ngroup; g++) {
        const FxwGroup *G = &s_fxw_group[g];
        float dx, dz, d2;
        if (G->seen != s_fxw_frame + 1 || !TURFX_LT(G->org[1] + 1.0f, f->eye[1])) continue;
        dx = TURFX_LT(f->eye[0], G->box[0]) ? G->box[0] - f->eye[0] : (TURFX_LT(G->box[2], f->eye[0]) ? f->eye[0] - G->box[2] : 0.0f);
        dz = TURFX_LT(f->eye[2], G->box[1]) ? G->box[1] - f->eye[2] : (TURFX_LT(G->box[3], f->eye[2]) ? f->eye[2] - G->box[3] : 0.0f);
        d2 = dx * dx + dz * dz;
        if (s_fxw_mirror_pool < 0 || TURFX_LT(d2, best)) { best = d2; s_fxw_mirror_pool = G->pool; *h = G->org[1]; }
    }
    if (s_fxw_mirror_pool < 0) return 0;
    if (!turok_fx_mirror_rect(s_nmtx_proj, *h, ur, rect)) { s_fxw_mirror_pool = -1; return 0; }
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
    s_fxw_mirrored++;
    memcpy(s_nmtx_proj, s_fxw_mirror_save, sizeof s_nmtx_proj);
    s_nat_mp_valid = 0;
}

/* ============================ the overlay draws ============================
 * The overlay lies this far over the water. The decal depth bias is a constant in stored depth, which on the 3DS is 30
 * units at 300 and hundreds at 1000: the reflection showed through the banks. */
#define FXW_LIFT 1.0f
#define FXW_DRAW_MAX FXW_GROUP_MAX
static TurokFxWreflDraw s_fxw_draw[FXW_DRAW_MAX];
static TurokFxWaterDraw s_fxw_wd[FXW_DRAW_MAX];   /* the group's object -> world rows (a translation) and projection */
static uint32_t         s_fxw_draw_idx[FXW_DRAW_MAX];
static int              s_fxw_draw_n, s_fxw_cursor;
#define FXW_RIPPLE_AMP   1.5f     /* the reflection's ripple: a shift of AMP * (render width) / w pixels, as the wobble's */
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
        if (warp && G->near_) copy = 1;
    }
    /* the wobble samples the scene copy: one per eye, shared with the heat warp (which may have staged it with a
     * narrower extent: the water widens it to the whole width, the heat draws sample the same texture). */
    if (copy) {
        if (!s_scene_copy_n) tgfx_native_stage_scene_copy(-1.0f, 1.0f);
        else { s_scene_copy_x[0] = -1.0f; s_scene_copy_x[1] = 1.0f; }
    }
    for (g = 0; g < s_fxw_ngroup && s_fxw_draw_n < FXW_DRAW_MAX; g++) {
        FxwGroup *G = &s_fxw_group[g];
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
            if (nm != TGFX_NULL) {                      /* else its sections are not there yet: the next frame asks again */
                built = 1;
                fxw_retire(G->mesh[fine]);
                G->mesh[fine] = nm; G->dirty[fine] = 0;
            }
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
        for (k = 0; k < 4; k++) mp[12 + k] += G->org[0] * w->proj[k] + (G->org[1] + FXW_LIFT) * w->proj[4 + k] + G->org[2] * w->proj[8 + k];
        memset(e, 0, sizeof *e);
        e->w = w;
        e->mirror = G->pool == s_fxw_mirror_pool;
        e->plane[0] = h;
        e->plane[1] = FXW_RIPPLE_AMP;
        e->plane[2] = phase;
        /* the surface (fx_water_warp, near cells only): the wobble, the reflection kind under it, glints */
        {   const float kf = 1.0f / (FXW_WARP_FADE * (TURFX_LT(1.0f, R) ? R : 1.0f));
            e->warp[0] = (warp && nf) ? FXW_WARP_AMP : 0.0f;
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
        if (g_cfg_fx_water < 2 && !(warp && nf)) continue;   /* fx_water 0/1 + warp: a cell the warp does not reach has nothing */
        memset(&m, 0, sizeof m);
        m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
        m.key.render  = (uint16_t) TGFX_RM_FX_BLEND;   /* the reflection over the water, the framebuffer alpha kept */
        m.key.flags   = TGFX_MF_WREFL;
        if (e->mirror && g_cfg_fx_water >= 2) m.key.flags |= TGFX_MF_WR_MIRROR;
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
        st.zm = (uint8_t) TGFX_ZMODE_OPA;               /* no decal pull: FXW_LIFT puts it over the water */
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
        if (s_fxw_ngroup) {                          /* the toggles left: everything goes (cold) */
            fxw_groups_release();
            s_fxw_pool_level = -2;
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
            snprintf(b, sizeof b, "[fxw] level=%d frames=%u staged=%u refused=%u rejected=%u pools=%d groups=%d mirrored=%u built=%u tris=%u",
                     s_fxw_level, frames, s_fxw_staged, s_fxw_refused, s_fxw_rejected, s_fxw_npool, s_fxw_ngroup, s_fxw_mirrored, s_fxw_built, s_fxw_tris);
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
            fprintf(stderr, "%s\n", b);
#endif
            frames = 0; s_fxw_staged = s_fxw_refused = s_fxw_rejected = s_fxw_mirrored = 0;
        }
    }
#endif
}
