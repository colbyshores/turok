/* === fx_water.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The water. fx_water 1 and 3 draw the sky into the game's own water draws; 2 (the mirror), 3 (the baked surroundings) and the wobble
 * (fx_water_warp) are overlay draws.
 *
 * WHAT IS WATER. A translucent flat world section over one of the level's water POOLS: the collision regions flagged as water (sun.c
 * turok_fx_game_water), joined across shared edges at one height. Translucent corridor floors are not water.
 *
 * ONE DRAW PER GROUP. A group is a pool's part inside one square of the FXW_CELL grid, or with cubes the water one probe serves plus a band
 * where the neighbours' pictures cross-fade. Its overlay is one draw of one mesh: its sections in world space round the cell's centre, cut
 * finer where their triangles are long (all the overlay computes is per vertex). Built the first frame a new section is seen, one a frame.
 *
 * THE NEAR FIELD. With the wobble on, a near group draws a finer grid, which carries the wobble's short waves: the scene copy sampled at the
 * pixel's own place plus their shift. The amplitude fades to zero with the distance (half a pixel at fxw_warp_radius), so nothing shows at
 * the switch. Both meshes are kept.
 * Not a header; the include order in the host file is load-bearing. */

/* The sky texcoord of a world point on the top sky layer, as CScene__DrawSky builds it:
 *   raw = (p.xz - 0.5 * eye.xz + scroll) * sky_k,   uv = raw * sky_ts (the material's scale)
 * so uv = p.xz * a + b. The whole repeats of the eye's own uv are taken out of b: it keeps the numbers small (f24 on the PICA). */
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
    bt -= (float) turok_fx_f2i(et);   /* the eye's own uv lands in [-0.5, 0.5]); no floorf, no vcvt */
    if (flip_v) { at = -at; bt = 1.0f - bt; }
    out[0] = as; out[1] = at; out[2] = bs; out[3] = bt;
}

#define FXW_POOL_MAX 32
#define FXW_REG_MAX  4096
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
    uint32_t seen;                   /* s_water.frame + 1 of the last frame a section was staged */
    int      first_entry;            /* this frame's first water record of the group: its entry in s_water.draw */
} FxwGroup;
static struct {
    int      level;                             /* the level loaded */
    uint32_t frame;
    TurokFxWaterDraw draw[TURFX_WATER_MAX];     /* this frame's water draws ... */
    uint32_t rec[TURFX_WATER_MAX];              /* ... and their records */
    int      n;
    unsigned refused;                           /* read by the tests */
    WaterPool pool[FXW_POOL_MAX];               /* the level's */
    int      npool, pools_read, cubes;          /* cubes: the baked maps were wanted when the pools were read */
    uint32_t sig;                               /* the collision they were read from */
    FxwGroup group[TURFX_WREFL_MAX];
    int      ngroup;
    uint8_t  order[TURFX_WREFL_MAX];            /* the groups by probe: the draw order the weights are built for */
    TurokFxWaterOverlay over[TURFX_WREFL_MAX];  /* this frame's overlay draws */
    TurokFxWaterDraw over_w[TURFX_WREFL_MAX];   /* their object -> world rows (a translation) and projection */
    int      nover;
} s_water;
static void turok_fx_water_level(int level) { if (level != s_water.level) { s_water.level = level; s_water.pools_read = 0; } }

/* ============================ which draws are water ============================
 * A translucent world section that is flat in world space. Judged where the draw is staged, while fx_water or fx_water_warp is on;
 * it marks the material with TGFX_MF_WATER and keeps the section's object -> world rows and projection in a side table that is
 * read back in stream order at replay. */
_Static_assert(TGFX_RM_COUNT <= 32, "the render-mode masks are one word");
static int fxw_assign(int entry, TGfxMesh m, const float b[5], const float *mv);

/* Called for a staged (not culled) mesh draw while fx_water is on. `mv` is the draw's modelview (object ->
 * world: the projection carries the camera) in the interpreter's row-vector layout, M[i][j] = mv[i*4+j]. */
static __attribute__((noinline)) void turok_fx_water_stage(TGfxNativeDraw *d, uint32_t idx1, const float *mv)
{
    const TGfxMesh m = d->mesh;
    const float *mn, *mx;
    float ex, ey, ez, wx, wy, wz, big;
    int i;
    if (!turok_fx_water_cand(d->mat.key.render)) return;
    if (!tgfx_mesh_bounds(m, &mn, &mx)) return;
    ex = mx[0] - mn[0]; ey = mx[1] - mn[1]; ez = mx[2] - mn[2];
    /* the world-space extents of the object box (absolute row sums) */
    wx = fabsf(mv[0]) * ex + fabsf(mv[4]) * ey + fabsf(mv[8]) * ez;
    wy = fabsf(mv[1]) * ex + fabsf(mv[5]) * ey + fabsf(mv[9]) * ez;
    wz = fabsf(mv[2]) * ex + fabsf(mv[6]) * ey + fabsf(mv[10]) * ez;
    big = TURFX_LT(wz, wx) ? wx : wz;
    if (TURFX_LT(big, 64.0f) || TURFX_LT(0.05f * big + 2.0f, wy)) return;   /* small, or not flat: not water */
    if (s_water.n >= TURFX_WATER_MAX) { s_water.refused++; return; }
    for (i = 0; i < 3; i++) {
        s_water.draw[s_water.n].model[i][0] = mv[0 * 4 + i];
        s_water.draw[s_water.n].model[i][1] = mv[1 * 4 + i];
        s_water.draw[s_water.n].model[i][2] = mv[2 * 4 + i];
        s_water.draw[s_water.n].model[i][3] = mv[3 * 4 + i];
    }
    memcpy(s_water.draw[s_water.n].proj, s_nmtx_proj, sizeof s_nmtx_proj);
    s_water.rec[s_water.n] = idx1;
    if (g_cfg_fx_water >= TURFX_WATER_MIRROR || g_cfg_fx_water_warp) {
        /* the reflection and the wobble are drawn per group, at the overlay point: the box and height of the surface, and its group */
        const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
        const float px = cx * mv[0] + cy * mv[4] + cz * mv[8] + mv[12];
        const float py = cx * mv[1] + cy * mv[5] + cz * mv[9] + mv[13];
        const float pz = cx * mv[2] + cy * mv[6] + cz * mv[10] + mv[14];
        float b[5];                              /* world x0, z0, x1, z1 and the water height */
        b[0] = px - 0.5f * wx; b[1] = pz - 0.5f * wz; b[2] = px + 0.5f * wx; b[3] = pz + 0.5f * wz; b[4] = py;
        if (!fxw_assign(s_water.n, m, b, mv)) return;   /* no water pool under it: not water */
    }
    d->fx = (int16_t) s_water.n++;
    if (g_cfg_fx_water == TURFX_WATER_SKY || g_cfg_fx_water == TURFX_WATER_BAKED) d->mat.key.flags |= TGFX_MF_WATER;
}

/* ============================ the pools (the level's water regions) ============================ */
/* Cold: the level's water regions -> pools (elevation and xz box). Read once per level, through GetDataPtr (no
 * cart-cache age, no LRU move), and again when the collision's signature changes (polled every 64th frame). */
static __attribute__((noinline)) void fxw_pools_read(void)
{
    float *tri = (float *) malloc(FXW_REG_MAX * 9 * sizeof(float));
    float *elev = (float *) malloc(FXW_REG_MAX * sizeof(float));
    uint16_t *pool = (uint16_t *) malloc(FXW_REG_MAX * sizeof(uint16_t));
    int n = -1, i, c;
    uint32_t sig = 0;
    s_water.npool = 0;
    if (tri && elev && pool) n = turok_fx_game_water(tri, elev, pool, FXW_REG_MAX, &sig);
    for (i = 0; i < n; i++) {
        WaterPool *p;
        if (pool[i] >= FXW_POOL_MAX) continue;
        p = &s_water.pool[pool[i]];
        if (pool[i] >= s_water.npool) {
            for (c = s_water.npool; c <= pool[i]; c++) {
                s_water.pool[c].elev = elev[i];
                s_water.pool[c].box[0] = s_water.pool[c].box[1] = 1.0e9f;
                s_water.pool[c].box[2] = s_water.pool[c].box[3] = -1.0e9f;
            }
            s_water.npool = pool[i] + 1;
        }
        for (c = 0; c < 3; c++) {
            const float x = tri[i * 9 + c * 3], z = tri[i * 9 + c * 3 + 2];
            if (x < p->box[0]) p->box[0] = x;
            if (z < p->box[1]) p->box[1] = z;
            if (x > p->box[2]) p->box[2] = x;
            if (z > p->box[3]) p->box[3] = z;
        }
    }
    s_water.sig = sig;
    s_water.pools_read = n >= 0;                   /* not loaded yet: read again next time */
    free(tri); free(elev); free(pool);
}

/* The pool a water section at height h with xz box bx lies in, -1 when none (not water). */
static __attribute__((noinline)) int fxw_pool_of(float h, const float bx[4])
{
    const float cx = 0.5f * (bx[0] + bx[2]), cz = 0.5f * (bx[1] + bx[3]);
    int i;
    for (i = 0; i < s_water.npool; i++) {
        const WaterPool *p = &s_water.pool[i];
        if (TURFX_LT(16.0f, fabsf(p->elev - h))) continue;
        if (TURFX_LT(cx, p->box[0] - 48.0f) || TURFX_LT(p->box[2] + 48.0f, cx)) continue;
        if (TURFX_LT(cz, p->box[1] - 48.0f) || TURFX_LT(p->box[3] + 48.0f, cz)) continue;
        return i;
    }
    return -1;
}

/* ============================ the groups and their meshes ============================ */
static void fxw_groups_release(void)
{
    int i;
    for (i = 0; i < s_water.ngroup; i++) { slot_mesh_drop(&s_water.group[i].mesh[0]); slot_mesh_drop(&s_water.group[i].mesh[1]); }
    s_water.ngroup = 0;
}
/* floor(v / FXW_CELL) without vcvt or floorf: the nearest of v/CELL - 0.5 (|v| < 2^22 * CELL) */
static int fxw_cell(float v) { return turok_fx_f2i(v * (1.0f / FXW_CELL) - 0.5f); }
static int16_t fxw_s16(float f)
{
    const int32_t i = turok_fx_f2i(f);
    return (int16_t) (i < -32768 ? -32768 : (i > 32767 ? 32767 : i));
}

/* Cold, on a new level or when the baked maps are switched on or off: the last pools, probes and groups go. */
static __attribute__((noinline)) void fxw_level_update(void)
{
    fxw_groups_release();
    water_cube_release();
    fxw_pools_read();
    s_water.cubes = g_cfg_fx_water == TURFX_WATER_BAKED;
    if (s_water.pools_read && s_water.cubes) water_cube_load(s_water.level, s_water.sig, s_water.pool, s_water.npool);
}

/* The group of a pool's probe (or, without probes, of a grid cell), made on first sight; -1 = no room. */
static int fxw_group_of(int pool, int probe, int cx, int cz)
{
    FxwGroup *G;
    int g, i;
    for (g = 0; g < s_water.ngroup; g++) {
        G = &s_water.group[g];
        if (G->pool == pool && G->probe == probe && G->cx == cx && G->cz == cz) return g;
    }
    if (s_water.ngroup >= TURFX_WREFL_MAX) return -1;
    g = s_water.ngroup++;
    G = &s_water.group[g];
    memset(G, 0, sizeof *G);
    G->pool = pool; G->probe = probe; G->cx = cx; G->cz = cz;
    G->org[0] = ((float) cx + 0.5f) * FXW_CELL; G->org[1] = (float) turok_fx_f2i(s_water.pool[pool].elev); G->org[2] = ((float) cz + 0.5f) * FXW_CELL;
    G->box[0] = G->box[1] = 1.0e9f; G->box[2] = G->box[3] = -1.0e9f;
    G->first_entry = -1;
    for (i = g; i > 0 && s_water.group[s_water.order[i - 1]].probe > probe; i--) s_water.order[i] = s_water.order[i - 1];
    s_water.order[i] = (uint8_t) g;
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
    G = &s_water.group[g];
    if (G->seen != s_water.frame + 1) { G->seen = s_water.frame + 1; G->first_entry = entry; }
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

/* A water candidate, while something is laid over the water (the cubes, the mirror, the wobble): 0 = not water (no pool under it);
 * else the section joins its grid cell's group, or that of every probe that can carry weight on it. */
static __attribute__((noinline)) int fxw_assign(int entry, TGfxMesh m, const float b[5], const float *mv)
{
    uint8_t probe[WATER_PROBE_MAX];
    int32_t ft[4];
    int pool, i, n;
    if (!s_water.pools_read || s_water.cubes != (g_cfg_fx_water == TURFX_WATER_BAKED)) fxw_level_update();
    pool = fxw_pool_of(b[4], b);
    if (pool < 0) return 0;
    for (i = 0; i < 4; i++) ft[i] = turok_fx_f2i(b[i]);
    n = water_cube_serving(pool, b, probe);
    if (!n) fxw_join(fxw_group_of(pool, -1, fxw_cell(0.5f * (b[0] + b[2])), fxw_cell(0.5f * (b[1] + b[3]))), entry, m, b, ft, mv);
    for (i = 0; i < n; i++) {
        const float *c = water_cube_cell(probe[i]);
        fxw_join(fxw_group_of(pool, probe[i], fxw_cell(0.5f * (c[0] + c[2])), fxw_cell(0.5f * (c[1] + c[3]))), entry, m, b, ft, mv);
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
    water_cube_weights(B->G->pool, B->G->probe, (float) x + B->G->org[0], (float) z + B->G->org[2], &w, &later);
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
        n = turok_fx_f2i(sqrtf(lmax) / len + 0.4999f);   /* ceil, solved */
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

/* ============================ the overlay draws ============================
 * One draw per group: the wobble of the surface and what it reflects. It lies FXW_LIFT over the water: the decal depth bias is a constant
 * in stored depth, on the 3DS 30 units at 300 and hundreds at 1000, and the reflection would show through the banks. */
#define FXW_LIFT 1.0f
#define FXW_RIPPLE_TILT  0.035f   /* the cube reflection's ripple: the normal's tilt (radians, about) */
#define FXW_RIPPLE_AMP   1.5f     /* the mirror's: a shift of AMP * (render width) / w pixels, as the wobble's */
#define FXW_WARP_AMP     0.6f     /* the wobble, A: a shift of A * (render width) / w pixels: 400 pixels wide, 30 units away: 8 */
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

static int water_in_view(int *i, const float **box, float *h)
{
    while (*i < s_water.ngroup) {
        const FxwGroup *G = &s_water.group[(*i)++];
        if (G->seen != s_water.frame + 1) continue;
        *box = G->box; *h = G->org[1];
        return 1;
    }
    return 0;
}

/* Which groups are near (in under R + 128, out over R + 384, the horizontal distance to the group's water: an eye distance over R puts every
 * vertex out of the wobble's reach). Returns 1 when one of them wobbles, `pools` = the pools that wobble as a whole. */
static int fxw_near_groups(float R, int warp, uint32_t *pools)
{
    const float rin = R + 128.0f, rout = R + 384.0f;
    int g, any = 0;
    *pools = 0;                                 /* one bit a pool (FXW_POOL_MAX 32) */
    for (g = 0; g < s_water.ngroup; g++) {
        FxwGroup *G = &s_water.group[g];
        float d2;
        if (G->seen != s_water.frame + 1) continue;
        d2 = water_dist2(G->box, g_turok_fx.eye);
        if (TURFX_LT(d2, rin * rin)) G->near_ = 1;
        else if (TURFX_LT(rout * rout, d2)) G->near_ = 0;
        if (!warp || !G->near_) continue;
        any = 1;
        /* without a draw of its own the wobble makes a group replace the water's pixel, where the others blend over it: groups that share a
         * band must do the same, so with cubes a pool wobbles as one (zero amplitude past the radius) */
        if (!TURFX_WARP_PASS && G->probe >= 0) *pools |= 1u << G->pool;
    }
    return any;
}

/* One group's draw over the water record `water`: its reflection (`method`, TURFX_OVER_*), its wobble, or on the PC both. */
static void fxw_overlay(const FxwGroup *G, int fine, int method, int reflect, int wobble, const TGfxNativeDraw *water, float R, float phase)
{
    const TurokFxFrame *f = &g_turok_fx;
    const float h = G->org[1], c[3] = { G->org[0], h, G->org[2] };
    const int image = reflect && method == TURFX_OVER_MIRROR && water_mirror_image();
    TurokFxWaterOverlay *e = &s_water.over[s_water.nover];
    TurokFxWaterDraw *w = &s_water.over_w[s_water.nover];
    TGfxMaterial m;
    TGfxDrawState st;
    float mp[16], fog, wv, share = 0.0f;
    uint32_t flags = TGFX_MF_WREFL;
    int i, k;
    /* the group's rows: a translation by its origin; the projection its first water record was staged with */
    memset(w->model, 0, sizeof w->model);
    for (i = 0; i < 3; i++) { w->model[i][i] = 1.0f; w->model[i][3] = G->org[i]; }
    memcpy(w->proj, s_water.draw[G->first_entry].proj, sizeof w->proj);
    /* mp = T(origin) * proj (row vectors): the projection with its translation row moved by the origin */
    memcpy(mp, w->proj, sizeof mp);
    for (k = 0; k < 4; k++) mp[12 + k] += G->org[0] * w->proj[k] + (G->org[1] + FXW_LIFT) * w->proj[4 + k] + G->org[2] * w->proj[8 + k];
    memset(e, 0, sizeof *e);
    e->w = w;
    e->phase = phase;
    /* what it reflects */
    e->method = (uint8_t) method;
    e->ripple = method == TURFX_OVER_CUBE ? FXW_RIPPLE_TILT : FXW_RIPPLE_AMP;
    if (method == TURFX_OVER_CUBE) {
        water_cube_params(G->probe, h, water, w->proj, &e->of.cube);
        share = 1.0f;
        flags |= TGFX_MF_WR_BAKED;
    } else if (method == TURFX_OVER_MIRROR) {
        e->of.mirror.image = image;
        share = water_mirror_share(h, image);
        if (image) flags |= TGFX_MF_WR_MIRROR;
    }
    /* the wobble */
    if (wobble) {
        const float up = fabsf(f->eye[1] - h - FXW_LIFT) * (1.0f / FXW_WARP_LOW);
        e->wobble = FXW_WARP_AMP;
        if (TURFX_WARP_PASS && TURFX_LT(up, 1.0f)) e->wobble *= up;
        flags |= TGFX_MF_WR_WARP;
    }
    e->reach[1] = 1.0f / (FXW_WARP_FADE * (TURFX_LT(1.0f, R) ? R : 1.0f));
    e->reach[0] = R * e->reach[1];
#if !defined(PLATFORM_3DS)
    e->glint = (g_cfg_fx_water_warp >= 2 && fine) ? FXW_GLINT_GAIN : 0.0f;
#endif
    e->sun[0] = f->sun_dir[0]; e->sun[1] = f->sun_dir[1]; e->sun[2] = f->sun_dir[2];
    e->sun[3] = TURFX_LT(0.05f, f->sun_dir[1]) ? 1.0f : 0.0f;
    /* a blend that keeps the framebuffer's alpha; no decal pull: FXW_LIFT puts it over the water */
    fx_overlay(&m, &st, TGFX_CC_MODULATERGBA, TGFX_RM_FX_BLEND, flags, TGFX_ZMODE_OPA);
    m.tex = reflect && f->sky_valid ? f->sky_tex : TGFX_NULL;
    /* the PICA plan's constant: the sky tint, and the strength faded by the fog at the group's centre (the GL program fogs per vertex;
     * the PICA's fog factor rides the alpha lane, so one fade per group) */
    fog = water->st_gf ? turok_fx_fog_at(c, &wv) : 0.0f;
    for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * f->sky_tint[k]);   /* tint <= 1 */
    m.prim[3] = (uint8_t) turok_fx_f2i(TURFX_WATER_STRENGTH * share * (1.0f - fog) * 255.0f);
    e->strength = (float) m.prim[3] * (1.0f / 255.0f);
    memcpy(st.fog, water->st_fog, sizeof st.fog);     /* the water's own fog and aspect */
    st.fmul = water->st_fmul; st.foff = water->st_foff; st.gf = water->st_gf; st.df = water->st_df;
    st.ao = water->st_ao; st.asc = water->st_asc; st.arat = water->st_arat; st.afb = water->st_afb;
    if (turok_fx_stage_mesh_mp(G->mesh[fine], &m, &st, mp, s_water.nover)) s_water.nover++;
}

static __attribute__((noinline)) void turok_fx_water_overlays(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const int warp = g_cfg_fx_water_warp != 0, mirror = g_cfg_fx_water == TURFX_WATER_MIRROR;
    const float R = fxw_warp_radius();   /* the near radius: the wobble's and the fine grid's reach */
    float phase;
    uint32_t pools;
    int o, pass, built = 0;
    water_cube_frame();
    if (!s_water.n) return;
    turok_fx_view_now();
    {   const uint32_t q = (f->heat_fields * 1311u) & 0xFFFFu;   /* ~1.2 periods per second, Q16 (no float->int) */
        phase = (float) q * (1.0f / 65536.0f) + f->heat_sub * (1311.0f / 65536.0f); }
    if (fxw_near_groups(R, warp, &pools)) tgfx_native_stage_scene_copy(-1.0f, 1.0f);   /* the wobble samples it, over the whole width */
    /* pass 0: the near groups' wobble (TURFX_WARP_PASS); pass 1: the reflections, over all of it */
    for (pass = TURFX_WARP_PASS ? 0 : 1; pass < 2; pass++) for (o = 0; o < s_water.ngroup && s_water.nover < TURFX_WREFL_MAX; o++) {
        FxwGroup *G = &s_water.group[s_water.order[o]];
        const int cube = pass && G->probe >= 0 && water_cube_ready(G->probe);
        const int wob = warp && pass == !TURFX_WARP_PASS;       /* this pass draws the wobble */
        const int want = G->near_ && (wob || mirror);           /* the fine grid; a cube's picture has faded out where the coarse one would bend it */
        int fine, wobble;
        uint32_t rec;
        if (G->seen != s_water.frame + 1 || (!pass && !(warp && G->near_))) continue;
        if (!mirror && !cube && !(wob && want)) continue;       /* the water draw's own sky is all there is */
        if ((G->dirty[want] || (G->mesh[want] == TGFX_NULL && !G->none[want])) && !built) {   /* one build a frame (cold) */
            if (fxw_group_build(G, want)) { built = 1; G->dirty[want] = 0; }   /* else its sections are not there yet: the next frame asks again */
        }
        fine = want && G->mesh[1] != TGFX_NULL;                 /* the fine grid not built yet: coarse, no wobble, this frame */
        if (G->mesh[fine] == TGFX_NULL || (!pass && !fine)) continue;
        wobble = wob && (fine || (G->probe >= 0 && ((pools >> G->pool) & 1u)));
        if (!mirror && !cube && !wobble) continue;
        if (G->first_entry < 0 || G->first_entry >= s_water.n) continue;
        rec = s_water.rec[G->first_entry];
        if (!rec || rec > s_native_count) continue;
        fxw_overlay(G, fine, cube ? TURFX_OVER_CUBE : mirror ? TURFX_OVER_MIRROR : TURFX_OVER_NONE, pass, wobble, &s_native_draws[rec - 1], R, phase);
    }
}

/* ============================ the end of a frame ============================ */
static __attribute__((noinline)) void turok_fx_water_end_frame(void)
{
    water_mirror_end_frame(s_water.nover);
    s_water.n = s_water.nover = 0;
    s_water.frame++;
    if (g_cfg_fx_water < TURFX_WATER_MIRROR && !g_cfg_fx_water_warp) {
        if (s_water.ngroup || water_cube_probes()) {   /* the settings left: everything goes (cold) */
            fxw_groups_release();
            water_cube_release();
            s_water.pools_read = 0;
        }
    } else if (!(s_water.frame & 63u) && s_water.pools_read) {
        uint32_t sig = 0;                              /* the collision moved or changed under the same level number */
        if (turok_fx_game_water(NULL, NULL, NULL, 0, &sig) >= 0 && sig != s_water.sig) s_water.pools_read = 0;
    }
}
static void turok_fx_water_use(int i) { g_turok_fx_water_cur = &s_water.draw[i]; }
static void turok_fx_overlay_use(int i) { g_turok_fx_water_over = &s_water.over[i]; }
