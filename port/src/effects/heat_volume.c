/* heat_volume.c -- The air over molten lava (fx_heat 2 and 3): the lava pools of the level, the meshes built over them, and which of them
 * are in view. */
#include "heat.h"

/* ============================ the volume over the lava (cold) ============================
 * The collision's lava regions joined into pools (sun.c). A pool is molten when one of its regions has the lava material, or
 * once a lava emitter is seen over it; a mere damage floor gets no heat. A molten pool's meshes are built when first needed:
 *   sheets   - every region triangle cut to cells of FXH_CELL or less, two copies at 6 + H f^2 (f = 1/4, 3/4), fading out
 *              toward the pool's border over FXH_FEATHER;
 *   curtains - every border edge cut to FXH_CELL and stood up 1.4 H in 4 rows, weight (1 - r)^2.
 * Both are cut on an FXH_CHUNK grid, one pool per chunk, with the chunk's origin in the draw's matrix (s16 positions, small
 * numbers for the PICA). */
#define FXH_CELL      96.0f
#define FXH_H         120.0f
#define FXH_FEATHER   72.0f
#define FXH_CHUNK     3688.0f                /* four of the level's 922-unit sections: few draws per view */
#define FXH_TRI_MAX   8192
#define FXH_POOL_MAX  255
#define FXH_CK_MAX    384
#define FXH_NS_MAX    24
#define FXH_NOISE_S   (256.0f / 380.0f)      /* noise texcoord units per world unit (sheets, curtains along) */
#define FXH_NOISE_CV  (256.0f / 160.0f)      /* curtains, up */
/* The two mesh sets; a draw is one chunk of one of them, and a change of level releases the other:
 *   FXH_CURT  fx_heat 2: the curtains alone;
 *   FXH_ALL   fx_heat 3: sheets and curtains in one mesh; the sheets move less by their vertex weight (FXH_SHEET_W). */
enum { FXH_CURT = 1, FXH_ALL = 2 };
/* The volume's two waves (kx, ky, kz per world unit; wave 0 drives screen-up, wave 1 screen-right) and the
 * phase speeds (periods per second) of every wave and noise scroll. */
static const float s_fxh_bwave[2][3] = { { -0.0031f, 0.0143f, 0.0057f }, { 0.0061f, 0.0110f, 0.0023f } };
#define FXH_AMP       0.024f                 /* the volume's displacement, screen heights (the curtains') */
#define FXH_GRADE_G   236                    /* high: the warm grade (green, blue of the copy's multiplier) */
#define FXH_GRADE_B   214
#define FXH_GRADE_FOG 0.25f                  /* the grade is full from this much fog fade above the cut */
#define FXH_SHEET_W   0.667f                 /* the sheets move 2/3 as far (the prototype's 0.016 vs 0.024) */
#define FXH_VIS_MAX 16       /* chunk draws per frame at most */
typedef struct {
    TGfxMesh mesh;
    uint8_t  pool, kind;
    float    org[3];
    float    mn[3], mx[3];                    /* world bounds */
    float    ctr[3], rad;                     /* their bounding sphere: the per-frame cull */
    float    ph[2];                           /* frac(wave_i . origin): the origin's phase, made once (cold) */
} FxhChunk;
static struct {
    int       state;                    /* 1 = a level's lava list is held */
    uint32_t  sig;                      /* the collision it was read from */
    float    *tri;                      /* the lava triangles (world), 9 floats each */
    uint8_t  *edge;                     /* bit c: corner c -> c + 1 is a pool border */
    uint16_t *pool;
    int       ntri, npool;
    uint8_t   molten[FXH_POOL_MAX];     /* 1 = lava material, 2 = confirmed by a lava emitter */
    uint8_t   built[FXH_POOL_MAX];      /* bit kind: that part of the pool is built */
    float     box[FXH_POOL_MAX][6];     /* min xyz, max xyz */
    int32_t   key[FXH_POOL_MAX][6];     /* the same grown by the emitter margins, as order keys */
    uint32_t  seen[FXH_POOL_MAX];       /* the heat clock's field (+1) lava emitters were last staged over it */
    float     level[FXH_POOL_MAX];      /* its volume's strength, 0..1 */
    int       live;                     /* pools with strength > 0: the stage keeps running while any fades */
    int       kind;                     /* the mesh set held (FXH_CURT / FXH_ALL), 0 = none yet */
    FxhChunk  chunk[FXH_CK_MAX];
    int       nchunk;
    float     fog_cut;                  /* the fog fade under which full displacement moves half a target pixel */
    struct { int chunk; float fade, level; } view[FXH_VIS_MAX];   /* this frame's chunks in view: the fog fade, their pool's strength */
    int       nview;
    float     plane[5][4], sx, sw;      /* the frame's frustum (left, right, bottom, top, near), the clip axes' lengths */
} s_vol;

__attribute__((noinline)) void heat_volume_release(void)
{
    int i;
    if (!s_vol.state) return;
    for (i = 0; i < s_vol.nchunk; i++) slot_mesh_drop(&s_vol.chunk[i].mesh);
    s_vol.nchunk = 0;
    free(s_vol.tri);  s_vol.tri = NULL;
    free(s_vol.edge); s_vol.edge = NULL;
    free(s_vol.pool); s_vol.pool = NULL;
    s_vol.ntri = s_vol.npool = 0;
    memset(s_vol.built, 0, sizeof s_vol.built);
    memset(s_vol.seen, 0, sizeof s_vol.seen);
    memset(s_vol.level, 0, sizeof s_vol.level);
    s_vol.live = 0;
    memset(s_vol.molten, 0, sizeof s_vol.molten);
    s_vol.state = 0;
}

/* Poll the collision (cheap: the signature reads three regions) and take the level's lava list when it
 * changed. A cart-cache move of the same block keeps the signature, so nothing is rebuilt. */
static __attribute__((noinline)) void fxh_level_update(void)
{
    uint32_t sig = 0;
    int n, i, k;
    float *tri;
    uint8_t *edge, molten[FXH_POOL_MAX];
    uint16_t *pool;
    if (turok_fx_game_lava(NULL, NULL, NULL, NULL, 0, &sig) < 0) { heat_volume_release(); return; }
    if (s_vol.state && sig == s_vol.sig) return;
    heat_volume_release();
    s_vol.sig = sig;
    s_vol.state = 1;
    tri = (float *) malloc(sizeof(float) * 9 * FXH_TRI_MAX);
    edge = (uint8_t *) malloc(FXH_TRI_MAX);
    pool = (uint16_t *) malloc(sizeof(uint16_t) * FXH_TRI_MAX);
    if (!tri || !edge || !pool) { free(tri); free(edge); free(pool); return; }
    n = turok_fx_game_lava(tri, edge, pool, molten, FXH_TRI_MAX, &sig);
    if (n <= 0) { free(tri); free(edge); free(pool); return; }
    s_vol.tri = (float *) realloc(tri, sizeof(float) * 9 * (size_t) n);
    if (!s_vol.tri) s_vol.tri = tri;
    s_vol.edge = edge; s_vol.pool = pool; s_vol.ntri = n;
    for (i = 0; i < FXH_POOL_MAX; i++) {
        s_vol.molten[i] = molten[i];
        s_vol.box[i][0] = s_vol.box[i][1] = s_vol.box[i][2] = 1.0e30f;
        s_vol.box[i][3] = s_vol.box[i][4] = s_vol.box[i][5] = -1.0e30f;
    }
    for (i = 0; i < n; i++) {
        const int p = s_vol.pool[i];
        if (p + 1 > s_vol.npool) s_vol.npool = p + 1;
        for (k = 0; k < 9; k++) {
            const float v = s_vol.tri[i * 9 + k];
            if (v < s_vol.box[p][k % 3]) s_vol.box[p][k % 3] = v;
            if (v > s_vol.box[p][3 + k % 3]) s_vol.box[p][3 + k % 3] = v;
        }
    }
    for (i = 0; i < s_vol.npool; i++) {   /* an emitter counts over its pool: 32 around it, 200 above it */
        static const float grow[6] = { -32.0f, -32.0f, -32.0f, 32.0f, 200.0f, 32.0f };
        for (k = 0; k < 6; k++) s_vol.key[i][k] = turok_fx_fkey(s_vol.box[i][k] + grow[k]);
    }
}

/* A pool's volume is drawn only while lava emitters are staged over it, or were in the last FXH_HOLD fields: the frustum alone
 * lets a pool behind a wall through, and the game stages the emitters only where its own visibility puts them. The strength
 * rises and falls in game time, so it does not depend on the frame rate and stops in the pause menu. */
#define FXH_HOLD      60                     /* fields (1 s) a pool stays at strength after its last emitter */
#define FXH_FADE_IN   16.0f                  /* fields to full strength */
#define FXH_FADE_OUT  30.0f                  /* fields to none */
#define FXH_HELD(p) (s_vol.seen[p] && g_turok_fx.heat_fields + 1u - s_vol.seen[p] <= (uint32_t) FXH_HOLD)

/* Distance in xz from p to the segment ab. */
static float fxh_seg_dist(const float *p, const float *a, const float *b)
{
    const float abx = b[0] - a[0], abz = b[2] - a[2], apx = p[0] - a[0], apz = p[2] - a[2];
    const float l2 = abx * abx + abz * abz;
    float t = l2 > 0.0f ? (apx * abx + apz * abz) / l2 : 0.0f, dx, dz;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    dx = apx - t * abx; dz = apz - t * abz;
    return sqrtf(dx * dx + dz * dz);
}

/* One built vertex before chunking: world position, noise texcoord, displacement weight, alpha. */
typedef struct { float p[3]; float s, t; uint8_t w, a; int32_t ck; } FxhV;   /* ck: the chunk key, -1 = emitted */

/* The chunk key of a world point: its cell on the FXH_CHUNK grid. */
static int fxh_cell(float v) { return (int) floorf(v * (1.0f / FXH_CHUNK)); }

/* Turn a triangle list (3 FxhV per triangle, all of one pool and kind) into chunk meshes. */
static __attribute__((noinline)) void fxh_emit_chunks(FxhV *v, int nv, int pool, int kind)
{
    TGfxVtxN64 *ov;
    uint16_t *oi;
    int i, done = 0;
    if (nv < 3) return;
    ov = (TGfxVtxN64 *) malloc(sizeof(TGfxVtxN64) * (size_t) nv);
    oi = (uint16_t *) malloc(sizeof(uint16_t) * (size_t) nv);
    if (!ov || !oi) { free(ov); free(oi); return; }
    /* the cell of each triangle: its centroid's */
    for (i = 0; i < nv; i += 3) {
        const float cx = (v[i].p[0] + v[i + 1].p[0] + v[i + 2].p[0]) * (1.0f / 3.0f);
        const float cz = (v[i].p[2] + v[i + 1].p[2] + v[i + 2].p[2]) * (1.0f / 3.0f);
        const int key = (fxh_cell(cx) & 0xFF) | ((fxh_cell(cz) & 0xFF) << 8);
        v[i].ck = v[i + 1].ck = v[i + 2].ck = key;
    }
    while (done < nv) {
        int key = -1, n = 0, j;
        float mn[3] = { 1.0e30f, 1.0e30f, 1.0e30f }, mx[3] = { -1.0e30f, -1.0e30f, -1.0e30f }, org[3];
        FxhChunk *c;
        for (i = 0; i < nv; i += 3) if (v[i].ck != -1) { key = v[i].ck; break; }
        if (key < 0 || s_vol.nchunk >= FXH_CK_MAX) break;
        for (i = 0; i < nv; i += 3) {
            if (v[i].ck != key) continue;
            for (j = 0; j < 3; j++) {
                int a;
                for (a = 0; a < 3; a++) {
                    if (v[i + j].p[a] < mn[a]) mn[a] = v[i + j].p[a];
                    if (v[i + j].p[a] > mx[a]) mx[a] = v[i + j].p[a];
                }
            }
        }
        for (j = 0; j < 3; j++) org[j] = floorf(0.5f * (mn[j] + mx[j]));
        for (i = 0; i < nv && n + 3 <= 65535; i += 3) {
            if (v[i].ck != key) continue;
            for (j = 0; j < 3; j++) {
                const FxhV *q = &v[i + j];
                TGfxVtxN64 *o = &ov[n];
                o->x = fx_s16(q->p[0] - org[0]); o->y = fx_s16(q->p[1] - org[1]); o->z = fx_s16(q->p[2] - org[2]);
                o->flag = 1;
                o->s = fx_s16(q->s); o->t = fx_s16(q->t);
                o->cn.rgba[0] = q->w; o->cn.rgba[1] = 255; o->cn.rgba[2] = 255; o->cn.rgba[3] = q->a;
                oi[n] = (uint16_t) n;
                n++;
            }
            v[i].ck = v[i + 1].ck = v[i + 2].ck = -1;
            done += 3;
        }
        c = &s_vol.chunk[s_vol.nchunk];
        slot_mesh_create(&c->mesh, ov, n, oi, n, 0x6678687400000000ULL ^ ((uint64_t) s_vol.sig << 24)
                                   ^ ((uint64_t) pool << 16) ^ ((uint64_t) (kind == FXH_ALL) << 15) ^ (uint64_t) s_vol.nchunk);
        if (c->mesh == TGFX_NULL) continue;
        c->pool = (uint8_t) pool; c->kind = (uint8_t) kind;
        for (j = 0; j < 3; j++) { c->org[j] = org[j]; c->mn[j] = mn[j]; c->mx[j] = mx[j]; c->ctr[j] = 0.5f * (mn[j] + mx[j]); }
        { int w; for (w = 0; w < 2; w++) {
            const float q = s_fxh_bwave[w][0] * org[0] + s_fxh_bwave[w][1] * org[1] + s_fxh_bwave[w][2] * org[2];
            c->ph[w] = q - floorf(q); } }
        c->rad = 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) + (mx[2] - mn[2]) * (mx[2] - mn[2]));
        s_vol.nchunk++;
    }
    free(ov); free(oi);
}

/* Build one part of one pool. Cold: once per pool and part per level. */
static __attribute__((noinline)) void fxh_build_pool(int pool, int kind)
{
    FxhV *v;
    int cap = 0, nv = 0, i, c, nb = 0;
    float *bseg;
    if (!s_vol.tri) return;
    /* the pool's border edges */
    for (i = 0; i < s_vol.ntri; i++) if (s_vol.pool[i] == pool) for (c = 0; c < 3; c++) if (s_vol.edge[i] & (1u << c)) nb++;
    bseg = (float *) malloc(sizeof(float) * 6 * (size_t) (nb ? nb : 1));
    if (!bseg) return;
    nb = 0;
    for (i = 0; i < s_vol.ntri; i++) if (s_vol.pool[i] == pool) for (c = 0; c < 3; c++) if (s_vol.edge[i] & (1u << c)) {
        memcpy(&bseg[nb * 6], &s_vol.tri[i * 9 + c * 3], 3 * sizeof(float));
        memcpy(&bseg[nb * 6 + 3], &s_vol.tri[i * 9 + ((c + 1) % 3) * 3], 3 * sizeof(float));
        nb++;
    }
    /* size the vertex list: the sheets (FXH_ALL only), then the curtains (both kinds) */
    if (kind == FXH_ALL) {
        for (i = 0; i < s_vol.ntri; i++) {
            const float *P = &s_vol.tri[i * 9];
            float e = 0.0f, l;
            int ns;
            if (s_vol.pool[i] != pool) continue;
            for (c = 0; c < 3; c++) {
                const float *a = P + c * 3, *b = P + ((c + 1) % 3) * 3;
                l = sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[2] - a[2]) * (b[2] - a[2]));
                if (l > e) e = l;
            }
            ns = (int) (e * (1.0f / FXH_CELL)) + 1;
            if (ns > FXH_NS_MAX) ns = FXH_NS_MAX;
            cap += 2 * 3 * ns * ns;          /* two sheets, ns^2 sub-triangles of 3 vertices */
        }
    }
    {
        for (i = 0; i < nb; i++) {
            const float *A = &bseg[i * 6], *B = A + 3;
            const float len = sqrtf((B[0] - A[0]) * (B[0] - A[0]) + (B[2] - A[2]) * (B[2] - A[2]));
            int ns = (int) (len * (1.0f / FXH_CELL)) + 1;
            if (ns > 32) ns = 32;
            cap += ns * 4 * 6;
        }
    }
    v = (FxhV *) malloc(sizeof(FxhV) * (size_t) (cap ? cap : 1));
    if (!v) { free(bseg); return; }
    if (kind == FXH_ALL) {
        static float lat[(FXH_NS_MAX + 1) * (FXH_NS_MAX + 2) / 2][4];   /* x, y, z, feather */
        int *near_seg = (int *) malloc(sizeof(int) * (size_t) (nb ? nb : 1));
        if (!near_seg) { free(v); free(bseg); return; }
        for (i = 0; i < s_vol.ntri; i++) {
            const float *P0 = &s_vol.tri[i * 9], *P1 = P0 + 3, *P2 = P0 + 6;
            float e = 0.0f, l, tb[4];
            int ns, a, b, k, q, sh, nn = 0, s2;
            if (s_vol.pool[i] != pool) continue;
            /* the border segments that can be within the feather of this triangle (its xz box, grown) */
            tb[0] = tb[1] = P0[0]; tb[2] = tb[3] = P0[2];
            for (c = 1; c < 3; c++) {
                if (P0[c * 3] < tb[0]) tb[0] = P0[c * 3];
                if (P0[c * 3] > tb[1]) tb[1] = P0[c * 3];
                if (P0[c * 3 + 2] < tb[2]) tb[2] = P0[c * 3 + 2];
                if (P0[c * 3 + 2] > tb[3]) tb[3] = P0[c * 3 + 2];
            }
            for (s2 = 0; s2 < nb; s2++) {
                const float *A = &bseg[s2 * 6], *B = A + 3;
                if ((A[0] < B[0] ? A[0] : B[0]) > tb[1] + FXH_FEATHER || (A[0] > B[0] ? A[0] : B[0]) < tb[0] - FXH_FEATHER
                    || (A[2] < B[2] ? A[2] : B[2]) > tb[3] + FXH_FEATHER || (A[2] > B[2] ? A[2] : B[2]) < tb[2] - FXH_FEATHER)
                    continue;
                near_seg[nn++] = s2;
            }
            for (c = 0; c < 3; c++) {
                const float *pa = P0 + c * 3, *pb = P0 + ((c + 1) % 3) * 3;
                l = sqrtf((pb[0] - pa[0]) * (pb[0] - pa[0]) + (pb[2] - pa[2]) * (pb[2] - pa[2]));
                if (l > e) e = l;
            }
            ns = (int) (e * (1.0f / FXH_CELL)) + 1;
            if (ns > FXH_NS_MAX) ns = FXH_NS_MAX;
            /* the barycentric lattice, row a has ns + 1 - a points; feather per lattice point */
            for (a = 0, k = 0; a <= ns; a++)
                for (b = 0; b <= ns - a; b++, k++) {
                    const float u = (float) a / (float) ns, w2 = (float) b / (float) ns, w0 = 1.0f - u - w2;
                    float dmin = FXH_FEATHER;
                    int s;
                    lat[k][0] = w0 * P0[0] + u * P1[0] + w2 * P2[0];
                    lat[k][1] = w0 * P0[1] + u * P1[1] + w2 * P2[1];
                    lat[k][2] = w0 * P0[2] + u * P1[2] + w2 * P2[2];
                    for (s = 0; s < nn; s++) {
                        const float *A = &bseg[near_seg[s] * 6], *B = A + 3;
                        /* cheap reject: the segment's xz box farther than the feather */
                        if (lat[k][0] < (A[0] < B[0] ? A[0] : B[0]) - dmin || lat[k][0] > (A[0] > B[0] ? A[0] : B[0]) + dmin
                            || lat[k][2] < (A[2] < B[2] ? A[2] : B[2]) - dmin || lat[k][2] > (A[2] > B[2] ? A[2] : B[2]) + dmin)
                            continue;
                        { const float d = fxh_seg_dist(lat[k], A, B); if (d < dmin) dmin = d; }
                    }
                    lat[k][3] = dmin * (1.0f / FXH_FEATHER);
                }
            /* the sub-triangles, both sheets */
            for (sh = 0; sh < 2; sh++) {
                const float f = sh ? 0.75f : 0.25f, hgt = 6.0f + FXH_H * f * f;
                const float wk = sh ? 0.61f : 1.0f;           /* the upper sheet moves less ... */
                const float ak = sh ? 0.50f : 0.73f;          /* ... and is fainter: the air is hottest at the surface */
                for (a = 0; a < ns; a++)
                    for (b = 0; b < ns - a; b++)
                        for (q = 0; q < 2; q++) {
                            int ix[3], t3;
                            /* lattice index of (a, b): rows before a hold sum_{r<a} (ns + 1 - r) points */
#define FXH_LI(A_, B_) ((A_) * (ns + 1) - ((A_) * ((A_) - 1)) / 2 + (B_))
                            if (q == 0) { ix[0] = FXH_LI(a, b); ix[1] = FXH_LI(a + 1, b); ix[2] = FXH_LI(a, b + 1); }
                            else {
                                if (a + b + 2 > ns) continue;
                                ix[0] = FXH_LI(a + 1, b); ix[1] = FXH_LI(a + 1, b + 1); ix[2] = FXH_LI(a, b + 1);
                            }
#undef FXH_LI
                            if (nv + 3 > cap) continue;
                            for (t3 = 0; t3 < 3; t3++) {
                                FxhV *o = &v[nv++];
                                const float *L = lat[ix[t3]];
                                o->p[0] = L[0]; o->p[1] = L[1] + hgt; o->p[2] = L[2];
                                o->s = L[0] * FXH_NOISE_S; o->t = L[2] * FXH_NOISE_S;
                                o->w = fx_u8(255.0f * (L[3] * wk * FXH_SHEET_W));
                                o->a = fx_u8(255.0f * (L[3] * ak));
                            }
                        }
            }
        }
        free(near_seg);
    }
    {
        for (i = 0; i < nb; i++) {
            const float *A = &bseg[i * 6], *B = A + 3;
            const float len = sqrtf((B[0] - A[0]) * (B[0] - A[0]) + (B[2] - A[2]) * (B[2] - A[2]));
            int ns = (int) (len * (1.0f / FXH_CELL)) + 1, sgi, r, qq;
            if (ns > 32) ns = 32;
            for (sgi = 0; sgi < ns; sgi++)
                for (r = 0; r < 4; r++) {
                    const float u0 = (float) sgi / (float) ns, u1 = (float) (sgi + 1) / (float) ns;
                    const float r0 = (float) r * 0.25f, r1 = (float) (r + 1) * 0.25f;
                    const float qd[6][2] = { {u0, r0}, {u1, r0}, {u1, r1}, {u0, r0}, {u1, r1}, {u0, r1} };
                    if (nv + 6 > cap) break;
                    for (qq = 0; qq < 6; qq++) {
                        FxhV *o = &v[nv++];
                        const float u = qd[qq][0], rr = qd[qq][1], wgt = (1.0f - rr) * (1.0f - rr);
                        o->p[0] = A[0] + (B[0] - A[0]) * u;
                        o->p[1] = A[1] + (B[1] - A[1]) * u + FXH_H * 1.4f * rr;
                        o->p[2] = A[2] + (B[2] - A[2]) * u;
                        o->s = (o->p[0] + o->p[2]) * FXH_NOISE_S;
                        o->t = o->p[1] * FXH_NOISE_CV;
                        o->w = fx_u8(255.0f * wgt);
                        o->a = fx_u8(255.0f * (0.9f * wgt));
                    }
                }
        }
    }
    fxh_emit_chunks(v, nv, pool, kind);
    free(v);
    free(bseg);
    s_vol.built[pool] |= (uint8_t) (1u << kind);
}

/* Lava emitters over a pool: the pool is in view (the occlusion stand-in above), and a flag-only damage floor
 * with lava emitters over it is molten after all. */
static __attribute__((noinline)) void fxh_confirm_pools(void)
{
    const TurokFxSource *src;
    const int n = turok_fx_sources(&src);
    int i, p;
    for (i = 0; i < n; i++) {
        int32_t k[3];
        if (!(src[i].kinds & TURFX_SRC_LAVA)) continue;
        k[0] = turok_fx_fkey(src[i].pos[0]); k[1] = turok_fx_fkey(src[i].pos[1]); k[2] = turok_fx_fkey(src[i].pos[2]);
        for (p = 0; p < s_vol.npool; p++) {
            const int32_t *b = s_vol.key[p];        /* the pool's box, grown, as order keys (made at load) */
            if (k[0] >= b[0] && k[0] <= b[3] && k[2] >= b[2] && k[2] <= b[5] && k[1] >= b[1] && k[1] <= b[4]) {
                if (!s_vol.molten[p]) s_vol.molten[p] = 2;
                s_vol.seen[p] = g_turok_fx.heat_fields + 1u;
            }
        }
    }
}

/* The frame's frustum as five planes (left, right, bottom, top, near w >= 1), unit normals, from the world
 * projection (row-vector: clip_j = p . column j + P[12 + j]); and the clip axes' lengths for the extents. */
static __attribute__((noinline)) void fxh_frustum(void)
{
    const float *P = g_turok_fx.proj;
    static const signed char ax[5] = { 0, 0, 1, 1, -1 }, sg[5] = { 1, -1, 1, -1, 0 };
    int i, k;
    for (i = 0; i < 5; i++) {
        float n[4], l;
        for (k = 0; k < 4; k++) {
            const int r = k < 3 ? k * 4 : 12;
            n[k] = P[r + 3] + (ax[i] >= 0 ? (float) sg[i] * P[r + ax[i]] : 0.0f);
        }
        if (ax[i] < 0) n[3] -= 1.0f;
        l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (TURFX_LT(0.0f, l)) { l = 1.0f / l; for (k = 0; k < 4; k++) n[k] *= l; }
        for (k = 0; k < 4; k++) s_vol.plane[i][k] = n[k];
    }
    s_vol.sx = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
    s_vol.sw = sqrtf(P[3] * P[3] + P[7] * P[7] + P[11] * P[11]);
}

/* Is a chunk in view (its bounding sphere against the planes) and not fogged out? Grows the x extent; *fade =
 * the fog fade at the nearest clip w the sphere reaches (1 when it reaches the eye). The fog cut is the half-pixel
 * one: the shader scales the displacement by the same fade, so the step at the cut is under FXH_CULL_PX. */
static __attribute__((noinline)) int fxh_chunk_visible(const FxhChunk *c, const float fog[2], float xr[2], float *fade)
{
    float q[4], wn;
    int i;
    for (i = 0; i < 5; i++)
        if (TURFX_LT(s_vol.plane[i][0] * c->ctr[0] + s_vol.plane[i][1] * c->ctr[1] + s_vol.plane[i][2] * c->ctr[2] + s_vol.plane[i][3], -c->rad))
            return 0;
    fxh_clip(g_turok_fx.proj, c->ctr, q);
    wn = q[3] - c->rad * s_vol.sw;                                    /* the nearest clip w the sphere reaches */
    if (TURFX_LE(wn, 1.0f)) { xr[0] = -1.0f; xr[1] = 1.0f; *fade = 1.0f; return 1; }
    *fade = wn * fog[0] + fog[1];
    if (TURFX_LT(*fade, s_vol.fog_cut)) return 0;                      /* fogged under half a pixel */
    { const float iw = 1.0f / wn, x = q[0] * iw, r = c->rad * s_vol.sx * iw;
      if (TURFX_LT(x - r, xr[0])) xr[0] = x - r;
      if (TURFX_LT(xr[1], x + r)) xr[1] = x + r; }
    return 1;
}

/* Every pool's volume strength toward held (1) or not (0), in game time. */
static __attribute__((noinline)) void fxh_pool_levels(float dt)
{
    const float up = dt * (1.0f / FXH_FADE_IN), dn = dt * (1.0f / FXH_FADE_OUT);
    int p, live = 0;
    for (p = 0; p < s_vol.npool; p++) {
        float l = s_vol.level[p];
        if (FXH_HELD(p)) { l += up; if (TURFX_LT(1.0f, l)) l = 1.0f; }
        else             { l -= dn; if (TURFX_LT(l, 0.0f)) l = 0.0f; }
        s_vol.level[p] = l;
        live += TURFX_LT(0.0f, l);
    }
    s_vol.live = live;
}

/* ============================ what the stage calls (heat.h) ============================ */
static int fxh_kind_wanted(void) { return g_cfg_fx_heat >= 3 ? FXH_ALL : FXH_CURT; }
void heat_volume_poll(int again)
{
    const int want = fxh_kind_wanted();
    if (s_vol.kind == want && !again) return;
    if (s_vol.state && s_vol.kind != want) heat_volume_release();   /* the level of the setting changed: the other mesh set */
    fxh_level_update();
    s_vol.kind = want;
}
int heat_volume_live(void) { return s_vol.live; }

/* The fog cut: FXH_AMP screen heights up, 0.21 of it sideways, move FXH_CULL_PX pixels. */
static float fxh_fog_cut(void)
{
    int w = 0, h = 0;
    float fw, px;
    tgfx_target_size(&w, &h);
    fw = (float) (w < 16 ? 16 : w); px = FXH_AMP * (float) (h < 16 ? 16 : h);
    if (TURFX_LT(px, 0.21f * FXH_AMP * fw)) px = 0.21f * FXH_AMP * fw;
    return FXH_CULL_PX / px;
}
int heat_volume_cull(const float fog[2], float xr[2], float dt)
{
    const int want = fxh_kind_wanted();
    int i;
    s_vol.nview = 0;
    if (!s_vol.state) return 0;
    s_vol.fog_cut = fxh_fog_cut();
    fxh_confirm_pools();
    fxh_pool_levels(dt);
    fxh_frustum();
    /* A pool is built the first time it is seen (lava emitters over it), one a frame: the cold build does not stall one frame, and a pool never
     * seen costs no memory. */
    for (i = 0; i < s_vol.npool; i++) {
        if (!s_vol.molten[i] || (s_vol.built[i] & (1u << want)) || !FXH_HELD(i)) continue;
        fxh_build_pool(i, want);
        break;
    }
    for (i = 0; i < s_vol.nchunk && s_vol.nview < FXH_VIS_MAX; i++) {
        const FxhChunk *c = &s_vol.chunk[i];
        if (!s_vol.molten[c->pool] || !TURFX_LT(0.0f, s_vol.level[c->pool]) || c->kind != want) continue;
        if (!fxh_chunk_visible(c, fog, xr, &s_vol.view[s_vol.nview].fade)) continue;
        s_vol.view[s_vol.nview].chunk = i;
        s_vol.view[s_vol.nview++].level = s_vol.level[c->pool];
    }
    return s_vol.nview;
}

/* The chunks in view, each its own draw: the time's phases once a frame, the origin's per chunk. */
void heat_volume_draw(TGfxMaterial *m, const TGfxDrawState *st, const float fog[2])
{
    const float *P = g_turok_fx.proj;
    const float ph0 = fx_phase(FX_Q16(1.17f), 1.17f), ph1 = fx_phase(FX_Q16(0.9f), 0.9f), phn = fx_phase(FX_Q16(0.2f), 0.2f);
    int j, k;
    for (j = 0; j < s_vol.nview; j++) {
        const FxhChunk *c = &s_vol.chunk[s_vol.view[j].chunk];
        const float level = s_vol.view[j].level;
        TurokFxHeatDraw h;
        float mp[16];
        memcpy(mp, P, sizeof mp);
        for (k = 0; k < 4; k++) mp[12 + k] = c->org[0] * P[k] + c->org[1] * P[4 + k] + c->org[2] * P[8 + k] + P[12 + k];
        memset(&h, 0, sizeof h);
        /* wave 0 drives screen-up, wave 1 screen-right (x/y = 0.21: the shimmer is mostly vertical) */
        for (k = 0; k < 3; k++) { h.wave[0][k] = s_fxh_bwave[0][k]; h.wave[1][k] = s_fxh_bwave[1][k]; }
        h.wave[0][3] = ph0 + c->ph[0];
        h.wave[1][3] = ph1 + c->ph[1];
        h.disp[0] = FXH_AMP * level; h.disp[3] = 0.21f * FXH_AMP * level;
        if (g_cfg_fx_heat >= 3) {
            /* the warm grade fades out with the fog toward the cut (full from FXH_GRADE_FOG above it), so a fogged chunk leaving at the cut takes no
             * visible grade with it, and with the pool's strength */
            float g = (s_vol.view[j].fade - s_vol.fog_cut) * (1.0f / FXH_GRADE_FOG);
            int g8;
            if (TURFX_LT(1.0f, g)) g = 1.0f;
            g *= level;
            g8 = turok_fx_f2i(g * 256.0f);
            if (g8 < 0) g8 = 0;
            m->prim[1] = (uint8_t) (255 - (((255 - FXH_GRADE_G) * g8) >> 8));
            m->prim[2] = (uint8_t) (255 - (((255 - FXH_GRADE_B) * g8) >> 8));
        }
        h.ramp[0] = 1.0f / 260.0f; h.ramp[1] = -40.0f / 260.0f;          /* small near the eye, full past 300 */
        h.ramp[2] = fog[0]; h.ramp[3] = fog[1];
        h.noise[0] = h.noise[1] = 1.0f / 256.0f;
        h.noise[3] = phn;                                               /* the shimmer patches drift up */
        turok_fx_stage_mesh_mp(c->mesh, m, st, mp, fxh_push(&h));
    }
}
