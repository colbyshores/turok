/* === heat_volume.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The air over molten lava (fx_heat 2 and 3): the lava pools of the level, the meshes built over them, and which of them
 * are in view.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ the lava heat volume (cold) ============================
 * The collision's lava regions joined into pools (sun.c). A pool is MOLTEN when one of its regions has the
 * lava ground material, or once a lava emitter (946/947) is seen over it this level; a damage floor alone
 * (levels 12, 13, 21, 23) gets no heat. A molten pool's volume is built the first time it is needed:
 *   sheets   - every region triangle subdivided to cells of FXH_CELL or less, two copies at 6 + H f^2
 *              (f = 1/4, 3/4); feather = distance to the pool's nearest border edge / FXH_FEATHER;
 *   curtains - every border edge cut to FXH_CELL segments and stood up 1.4 H in 4 rows, weight (1 - r)^2.
 * Both are chunked on an FXH_CHUNK grid (one pool per chunk) with the chunk origin folded into the draw's
 * matrix: s16 local positions and small numbers for the PICA's f24 maths. Medium builds the curtain set, high
 * the combined set (FXH_CURT / FXH_ALL below); a tier change releases the other. */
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
/* The two mesh sets, one per tier that draws a volume (each draw is one chunk of one of them):
 *   FXH_CURT  medium: the shore curtains alone;
 *   FXH_ALL   high:   the two sheets AND the curtains in one mesh (one draw per chunk, not two). The sheets'
 *             smaller displacement rides their per-vertex weight (FXH_SHEET_W of the curtains' amplitude). */
enum { FXH_CURT = 0, FXH_ALL = 1 };
/* The volume's two waves (kx, ky, kz per world unit; wave 0 drives screen-up, wave 1 screen-right) and the
 * phase speeds (periods per second) of every wave and noise scroll. */
static const float s_fxh_bwave[2][3] = { { -0.0031f, 0.0143f, 0.0057f }, { 0.0061f, 0.0110f, 0.0023f } };
#define FXH_AMP       0.024f                 /* the volume's displacement, screen heights (the curtains') */
#define FXH_GRADE_G   236                    /* high: the warm grade (green, blue of the copy's multiplier) */
#define FXH_GRADE_B   214
#define FXH_GRADE_FOG 0.25f                  /* the grade is full from this much fog fade above the cut */
#define FXH_SHEET_W   0.667f                 /* the sheets move 2/3 as far (the prototype's 0.016 vs 0.024) */
typedef struct {
    TGfxMesh mesh;
    uint8_t  pool, kind;
    float    org[3];
    float    mn[3], mx[3];                    /* world bounds */
    float    ctr[3], rad;                     /* their bounding sphere: the per-frame cull */
    float    ph[2];                           /* frac(wave_i . origin): the origin's phase, made once (cold) */
} FxhChunk;
static FxhChunk s_fxh_ck[FXH_CK_MAX];
static int      s_fxh_nck;
static float   *s_fxh_tri;                    /* the level's lava triangles (world), 9 floats each */
static uint8_t *s_fxh_edge;
static uint16_t *s_fxh_pool;
static int      s_fxh_ntri, s_fxh_npool;
static uint8_t  s_fxh_molten[FXH_POOL_MAX];   /* 1 = lava material, 2 = confirmed by a lava emitter */
static uint8_t  s_fxh_built[FXH_POOL_MAX];    /* bit kind: that part of the pool is built */
static float    s_fxh_pbox[FXH_POOL_MAX][6];  /* pool bounds: min xyz, max xyz */
static int32_t  s_fxh_pkey[FXH_POOL_MAX][6];  /* the same grown by the emitter margins, as order keys */
static uint32_t s_fxh_frame;                  /* render frames (the meshes' retirement) */
static uint32_t s_fxh_seen[FXH_POOL_MAX];      /* the heat clock's field (+1) lava emitters were last staged over a pool */
static float    s_fxh_plev[FXH_POOL_MAX];      /* the pool's volume strength, 0..1, moved in game time */
static int      s_fxh_vol_live;                /* pools with strength > 0 (the stage keeps running while any fades) */
static uint32_t s_fxh_sig;
static int      s_fxh_kind = -1;              /* the mesh set held (FXH_CURT / FXH_ALL) */
static int      s_fxh_state;                  /* 0 = nothing loaded, 1 = a level's lava list is held */

static __attribute__((noinline)) void fxh_release_all(void)
{
    int i;
    for (i = 0; i < s_fxh_nck; i++) slot_mesh_drop(&s_fxh_ck[i].mesh);
    s_fxh_nck = 0;
    free(s_fxh_tri);  s_fxh_tri = NULL;
    free(s_fxh_edge); s_fxh_edge = NULL;
    free(s_fxh_pool); s_fxh_pool = NULL;
    s_fxh_ntri = s_fxh_npool = 0;
    memset(s_fxh_built, 0, sizeof s_fxh_built);
    memset(s_fxh_seen, 0, sizeof s_fxh_seen);
    memset(s_fxh_plev, 0, sizeof s_fxh_plev);
    s_fxh_vol_live = 0;
    memset(s_fxh_molten, 0, sizeof s_fxh_molten);
    s_fxh_state = 0;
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
    if (turok_fx_game_lava(NULL, NULL, NULL, NULL, 0, &sig) < 0) {
        if (s_fxh_state) fxh_release_all();
        return;
    }
    if (s_fxh_state && sig == s_fxh_sig) return;
    fxh_release_all();
    s_fxh_sig = sig;
    s_fxh_state = 1;
    tri = (float *) malloc(sizeof(float) * 9 * FXH_TRI_MAX);
    edge = (uint8_t *) malloc(FXH_TRI_MAX);
    pool = (uint16_t *) malloc(sizeof(uint16_t) * FXH_TRI_MAX);
    if (!tri || !edge || !pool) { free(tri); free(edge); free(pool); return; }
    n = turok_fx_game_lava(tri, edge, pool, molten, FXH_TRI_MAX, &sig);
    if (n <= 0) { free(tri); free(edge); free(pool); return; }
    s_fxh_tri = (float *) realloc(tri, sizeof(float) * 9 * (size_t) n);
    if (!s_fxh_tri) s_fxh_tri = tri;
    s_fxh_edge = edge; s_fxh_pool = pool; s_fxh_ntri = n;
    for (i = 0; i < FXH_POOL_MAX; i++) {
        s_fxh_molten[i] = molten[i];
        s_fxh_pbox[i][0] = s_fxh_pbox[i][1] = s_fxh_pbox[i][2] = 1.0e30f;
        s_fxh_pbox[i][3] = s_fxh_pbox[i][4] = s_fxh_pbox[i][5] = -1.0e30f;
    }
    for (i = 0; i < n; i++) {
        const int p = s_fxh_pool[i];
        if (p + 1 > s_fxh_npool) s_fxh_npool = p + 1;
        for (k = 0; k < 9; k++) {
            const float v = s_fxh_tri[i * 9 + k];
            if (v < s_fxh_pbox[p][k % 3]) s_fxh_pbox[p][k % 3] = v;
            if (v > s_fxh_pbox[p][3 + k % 3]) s_fxh_pbox[p][3 + k % 3] = v;
        }
    }
    for (i = 0; i < s_fxh_npool; i++) {   /* an emitter counts over its pool: 32 around it, 200 above it */
        static const float grow[6] = { -32.0f, -32.0f, -32.0f, 32.0f, 200.0f, 32.0f };
        for (k = 0; k < 6; k++) s_fxh_pkey[i][k] = turok_fx_fkey(s_fxh_pbox[i][k] + grow[k]);
    }
}

/* The cull's occlusion stand-in: a pool's volume is drawn only while lava emitters (946/947, the census's
 * best lava detector) are staged over it or were in the last FXH_HOLD fields of GAME time. The frustum alone
 * admits a pool behind a wall (warp 8032: chunks in view from inside a corridor, nothing on screen, no
 * emitters drawn); the game stages the emitters only where its own visibility puts them. Read from the source
 * list the frame already built (fxh_confirm_pools): no per-section work. The volume fades: its strength (the
 * displacement and the high tier's grade) rises over FXH_FADE_IN fields while held and falls over FXH_FADE_OUT
 * fields after, from wherever it is (a pool seen again mid-fade turns back up). Game time (the heat clock: 60 Hz
 * fields of unpaused game time + the render part of the step), so the fades take the same time at any FPS above
 * the tick, stop while paused, and do not depend on render frames (the first ship counted 45 render frames). */
#define FXH_HOLD      60                     /* fields (1 s) a pool stays at strength after its last emitter */
#define FXH_FADE_IN   16.0f                  /* fields to full strength */
#define FXH_FADE_OUT  30.0f                  /* fields to none */
#define FXH_HELD(p) (s_fxh_seen[p] && g_turok_fx.heat_fields + 1u - s_fxh_seen[p] <= (uint32_t) FXH_HOLD)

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

static int16_t fxh_s16(float v) { return (int16_t) (v < -32767.0f ? -32767.0f : (v > 32767.0f ? 32767.0f : (v < 0.0f ? v - 0.5f : v + 0.5f))); }
static uint8_t fxh_u8(float v) { return (uint8_t) (v <= 0.0f ? 0 : (v >= 1.0f ? 255 : (int) (v * 255.0f + 0.5f))); }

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
        if (key < 0 || s_fxh_nck >= FXH_CK_MAX) break;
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
                o->x = fxh_s16(q->p[0] - org[0]); o->y = fxh_s16(q->p[1] - org[1]); o->z = fxh_s16(q->p[2] - org[2]);
                o->flag = 1;
                o->s = fxh_s16(q->s); o->t = fxh_s16(q->t);
                o->cn.rgba[0] = q->w; o->cn.rgba[1] = 255; o->cn.rgba[2] = 255; o->cn.rgba[3] = q->a;
                oi[n] = (uint16_t) n;
                n++;
            }
            v[i].ck = v[i + 1].ck = v[i + 2].ck = -1;
            done += 3;
        }
        c = &s_fxh_ck[s_fxh_nck];
        slot_mesh_create(&c->mesh, ov, n, oi, n, 0x6678687400000000ULL ^ ((uint64_t) s_fxh_sig << 24)
                                   ^ ((uint64_t) pool << 16) ^ ((uint64_t) kind << 15) ^ (uint64_t) s_fxh_nck);
        if (c->mesh == TGFX_NULL) continue;
        c->pool = (uint8_t) pool; c->kind = (uint8_t) kind;
        for (j = 0; j < 3; j++) { c->org[j] = org[j]; c->mn[j] = mn[j]; c->mx[j] = mx[j]; c->ctr[j] = 0.5f * (mn[j] + mx[j]); }
        { int w; for (w = 0; w < 2; w++) {
            const float q = s_fxh_bwave[w][0] * org[0] + s_fxh_bwave[w][1] * org[1] + s_fxh_bwave[w][2] * org[2];
            c->ph[w] = q - floorf(q); } }
        c->rad = 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) + (mx[2] - mn[2]) * (mx[2] - mn[2]));
        s_fxh_nck++;
    }
    free(ov); free(oi);
}

/* Build one part of one pool. Cold: once per pool and part per level. */
static __attribute__((noinline)) void fxh_build_pool(int pool, int kind)
{
    FxhV *v;
    int cap = 0, nv = 0, i, c, nb = 0;
    float *bseg;
    if (!s_fxh_tri) return;
    /* the pool's border edges */
    for (i = 0; i < s_fxh_ntri; i++) if (s_fxh_pool[i] == pool) for (c = 0; c < 3; c++) if (s_fxh_edge[i] & (1u << c)) nb++;
    bseg = (float *) malloc(sizeof(float) * 6 * (size_t) (nb ? nb : 1));
    if (!bseg) return;
    nb = 0;
    for (i = 0; i < s_fxh_ntri; i++) if (s_fxh_pool[i] == pool) for (c = 0; c < 3; c++) if (s_fxh_edge[i] & (1u << c)) {
        memcpy(&bseg[nb * 6], &s_fxh_tri[i * 9 + c * 3], 3 * sizeof(float));
        memcpy(&bseg[nb * 6 + 3], &s_fxh_tri[i * 9 + ((c + 1) % 3) * 3], 3 * sizeof(float));
        nb++;
    }
    /* size the vertex list: the sheets (FXH_ALL only), then the curtains (both kinds) */
    if (kind == FXH_ALL) {
        for (i = 0; i < s_fxh_ntri; i++) {
            const float *P = &s_fxh_tri[i * 9];
            float e = 0.0f, l;
            int ns;
            if (s_fxh_pool[i] != pool) continue;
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
        for (i = 0; i < s_fxh_ntri; i++) {
            const float *P0 = &s_fxh_tri[i * 9], *P1 = P0 + 3, *P2 = P0 + 6;
            float e = 0.0f, l, tb[4];
            int ns, a, b, k, q, sh, nn = 0, s2;
            if (s_fxh_pool[i] != pool) continue;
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
                                o->w = fxh_u8(L[3] * wk * FXH_SHEET_W);
                                o->a = fxh_u8(L[3] * ak);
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
                        o->w = fxh_u8(wgt);
                        o->a = fxh_u8(0.9f * wgt);
                    }
                }
        }
    }
    fxh_emit_chunks(v, nv, pool, kind);
    free(v);
    free(bseg);
    s_fxh_built[pool] |= (uint8_t) (1u << kind);
}

/* The world projection's clip of a world point. */
static void fxh_clip(const float *P, const float p[3], float c[4])
{
    int j;
    for (j = 0; j < 4; j++) c[j] = p[0] * P[j] + p[1] * P[4 + j] + p[2] * P[8 + j] + P[12 + j];
}

static float s_fxh_vfcull = 0.03f;   /* the volume's fog cut: its full displacement moves half a target pixel */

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
        for (p = 0; p < s_fxh_npool; p++) {
            const int32_t *b = s_fxh_pkey[p];        /* the pool's box, grown, as order keys (made at load) */
            if (k[0] >= b[0] && k[0] <= b[3] && k[2] >= b[2] && k[2] <= b[5] && k[1] >= b[1] && k[1] <= b[4]) {
                if (!s_fxh_molten[p]) s_fxh_molten[p] = 2;
                s_fxh_seen[p] = g_turok_fx.heat_fields + 1u;
            }
        }
    }
}

/* The frame's frustum as five planes (left, right, bottom, top, near w >= 1), unit normals, from the world
 * projection (row-vector: clip_j = p . column j + P[12 + j]); and the clip axes' lengths for the extents. */
static float s_fxh_pl[5][4], s_fxh_sx, s_fxh_sw;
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
        for (k = 0; k < 4; k++) s_fxh_pl[i][k] = n[k];
    }
    s_fxh_sx = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
    s_fxh_sw = sqrtf(P[3] * P[3] + P[7] * P[7] + P[11] * P[11]);
}

/* Is a chunk in view (its bounding sphere against the planes) and not fogged out? Grows the x extent; *fade =
 * the fog fade at the nearest clip w the sphere reaches (1 when it reaches the eye). The fog cut is the half-pixel
 * one: the shader scales the displacement by the same fade, so the step at the cut is under FXH_CULL_PX. */
static __attribute__((noinline)) int fxh_chunk_visible(const FxhChunk *c, const float fog[2], float xr[2], float *fade)
{
    float q[4], wn;
    int i;
    for (i = 0; i < 5; i++)
        if (TURFX_LT(s_fxh_pl[i][0] * c->ctr[0] + s_fxh_pl[i][1] * c->ctr[1] + s_fxh_pl[i][2] * c->ctr[2] + s_fxh_pl[i][3], -c->rad))
            return 0;
    fxh_clip(g_turok_fx.proj, c->ctr, q);
    wn = q[3] - c->rad * s_fxh_sw;                                    /* the nearest clip w the sphere reaches */
    if (TURFX_LE(wn, 1.0f)) { xr[0] = -1.0f; xr[1] = 1.0f; *fade = 1.0f; return 1; }
    *fade = wn * fog[0] + fog[1];
    if (TURFX_LT(*fade, s_fxh_vfcull)) return 0;                      /* fogged under half a pixel */
    { const float iw = 1.0f / wn, x = q[0] * iw, r = c->rad * s_fxh_sx * iw;
      if (TURFX_LT(x - r, xr[0])) xr[0] = x - r;
      if (TURFX_LT(xr[1], x + r)) xr[1] = x + r; }
    return 1;
}

/* Every pool's volume strength toward held (1) or not (0), in game time. */
static __attribute__((noinline)) void fxh_pool_levels(float dt)
{
    const float up = dt * (1.0f / FXH_FADE_IN), dn = dt * (1.0f / FXH_FADE_OUT);
    int p, live = 0;
    for (p = 0; p < s_fxh_npool; p++) {
        float l = s_fxh_plev[p];
        if (FXH_HELD(p)) { l += up; if (TURFX_LT(1.0f, l)) l = 1.0f; }
        else             { l -= dn; if (TURFX_LT(l, 0.0f)) l = 0.0f; }
        s_fxh_plev[p] = l;
        live += TURFX_LT(0.0f, l);
    }
    s_fxh_vol_live = live;
}
