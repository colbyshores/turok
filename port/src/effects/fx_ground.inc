/* === fx_ground.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_ground: grass on the ground. Copies of a section's floor are lifted a little and drawn with only the blades kept: the
 * instances, the draws and the distance each copy is dropped at.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxGrassDraw *g_turok_fx_grass_cur;

/* ============================ the look ============================
 * World units (SCALING_FACTOR 10.24 per foot: the player is ~60 tall). `band` is the distance below which a chunk
 * draws more than k shells; the ramp's distance end is `range` (clip w). Shell rows: (lift, shade, sway, alpha ref).
 * The refs are fractions of the noise's rank (uniform 0..1), so 1 - ref is the shell's coverage on land. */
typedef struct {
    int   nshell;
    float range;
    float band[TURFX_GRASS_SHELLS_MAX];
    float shell[TURFX_GRASS_SHELLS_MAX][4];
    float sway;                              /* world units of sway at weight 1 */
} FxgLook;
/* The shades stay <= 1 (the vertex colour clamps on the PICA); the lightening comes from the noise rgb and the x2 tint:
 * roots ~0.6 x the ground's colour, the top shell's tips ~1.4 x. Each shell's reference is set just above the distance
 * ramp's value at that shell's chunk band (see the ramp), so a shell has faded out before its chunks stop drawing it. */
static const FxgLook s_fxg_look = {
    4, 480.0f, { 480.0f, 330.0f, 220.0f, 140.0f },
    { { 2.0f, 0.48f, 0.10f, 0.40f }, { 4.0f, 0.64f, 0.30f, 0.58f }, { 6.0f, 0.80f, 0.60f, 0.72f },
      { 8.0f, 0.97f, 1.00f, 0.84f } }, 2.0f,
};

/* ============================ stage: the candidates (per staged world draw) ============================ */
typedef struct {
    const FxgMesh *e;
    float          mp[16];
    float          mv[12];       /* object -> world rows: world_i = dot(mv[i*4..], (x, y, z, 1)) */
    TGfxMaterial   mat;
    uint8_t        bmp, cy2;     /* the ground texture's bitmap, the draw's 2-cycle flag */
} FxgCand;
static FxgCand s_fxg_cand[TURFX_GRASS_CAND];
static int     s_fxg_ncand;

#if TUROK_DEV && !defined(PLATFORM_3DS)
static void fxg_bake_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2);
#endif
/* The floor triangles are found in the piece's own space, and the levels also stand such pieces on their side: the jungle's
 * earth panels between two logs are ground slabs. Lifted along world up, a standing slab's shells stay in its own plane and
 * fight with it in upright stripes (owner report 2026-12-23). So a piece has a floor only as it is placed: its up axis within
 * 45 degrees of the world's. mv: object -> world, columns first. */
static int fxg_lies(const float *mv)
{
    return TURFX_LT(0.0f, mv[5]) && TURFX_LE(FXG_UP_COS2 * (mv[4] * mv[4] + mv[5] * mv[5] + mv[6] * mv[6]), mv[5] * mv[5]);
}
/* The flames' light (fx_worldpiece.inc): the floor of a ground piece that grows grass (its object space), else TGFX_NULL. */
static TGfxMesh turok_fx_grass_floor(TGfxMesh m, const float *mv)
{
    if (!fxg_lies(mv)) return TGFX_NULL;
    const FxgMesh *e = s_fxg_map ? fxg_slot(m, 0) : NULL;
    return e && e->grass != TGFX_NULL && tgfx_mesh_hash(m) == e->ghash && tgfx_mesh_hash(e->grass) == e->grhash ? e->grass : TGFX_NULL;
}
/* Called by the common stage for every visible staged mesh draw while fx_grass is on. */
static __attribute__((noinline)) void turok_fx_grass_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp,
                                                            const float *mv, int cy2)
{
    const FxgMesh *e;
    FxgCand *c;
    int i, t;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    if (turok_grassbake_touring()) { fxg_bake_collect(m, mat, mp, mv, cy2); return; }   /* the bake's tour: every draw */
#endif
    if (!s_fxg_map || !mat || mat->tex == TGFX_NULL) return;
    if (mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN | TGFX_MF_WATER)) return;
    e = fxg_slot(m, 0);
    if (!e || e->grass == TGFX_NULL || !fxg_lies(mv)) return;
    for (t = 0; t < s_fxg_ntex && s_fxg_tex[t] != mat->tex; t++) {}
    if (t == s_fxg_ntex || s_fxg_tex_id[t] != e->id) return;
    if (tgfx_mesh_hash(m) != e->ghash || tgfx_mesh_hash(e->grass) != e->grhash) return;
    if (s_fxg_ncand >= TURFX_GRASS_CAND) return;
    c = &s_fxg_cand[s_fxg_ncand++];
    c->e = e;
    memcpy(c->mp, mp, sizeof c->mp);
    for (i = 0; i < 3; i++) {
        c->mv[i * 4 + 0] = mv[0 * 4 + i]; c->mv[i * 4 + 1] = mv[1 * 4 + i];
        c->mv[i * 4 + 2] = mv[2 * 4 + i]; c->mv[i * 4 + 3] = mv[3 * 4 + i];
    }
    c->mat = *mat;
    c->bmp = s_fxg_tex_bmp[t];
    c->cy2 = (uint8_t) cy2;
}

/* ============================ the level's water (cold: polled every 32nd staged frame) ============================ */
#define FXG_WATER_MAX 512
static float    *s_fxg_wbox, *s_fxg_welev;
static int       s_fxg_nw = -1;
static uint32_t  s_fxg_wsig;
static unsigned  s_fxg_frame;
static __attribute__((noinline)) void fxg_water_update(void)
{
    uint32_t sig = 0;
    if (turok_fx_game_water_boxes(NULL, NULL, 0, &sig) < 0) { s_fxg_nw = -1; return; }
    if (s_fxg_nw >= 0 && sig == s_fxg_wsig) return;
    if (!s_fxg_wbox) {   /* one block for the session: the boxes, then the heights */
        s_fxg_wbox = (float *) malloc(FXG_WATER_MAX * 5 * sizeof(float));
        if (!s_fxg_wbox) return;
        s_fxg_welev = s_fxg_wbox + FXG_WATER_MAX * 4;
    }
    s_fxg_nw = turok_fx_game_water_boxes(s_fxg_wbox, s_fxg_welev, FXG_WATER_MAX, &s_fxg_wsig);
}

/* The water surface under an instance's grass: the highest water region whose box meets the instance's world box,
 * else none (a very low plane: the ramp reads land everywhere). Per instance, cached (below). A region more than
 * FXG_DEPTH above the instance's TOP is ignored: there every blade would be under the speckle depth, and the full-game
 * bake found every such match to be another storey's water (a pool on a terrace above the jungle floor overlaps it in
 * x and z: 256 grass instances in 11 levels lost all their shells to it). */
static float fxg_water_y(const float wmn[3], const float wmx[3])
{
    float y = -1.0e6f;
    int i;
    for (i = 0; i < s_fxg_nw; i++) {
        const float *b = &s_fxg_wbox[i * 4];
        if (TURFX_LT(b[1], wmn[0] - 4.0f) || TURFX_LT(wmx[0] + 4.0f, b[0])
            || TURFX_LT(b[3], wmn[2] - 4.0f) || TURFX_LT(wmx[2] + 4.0f, b[2])) continue;
        if (TURFX_LT(wmn[1] - FXG_DEPTH - 8.0f, s_fxg_welev[i]) && TURFX_LE(s_fxg_welev[i], wmx[1] + FXG_DEPTH)
            && TURFX_LT(y, s_fxg_welev[i])) y = s_fxg_welev[i];
    }
    return y;
}

#define FXG_INST_N 128
static FxgInst s_fxg_inst[FXG_INST_N];
static uint8_t s_fxg_inst_at[256];     /* where a key was last found: tried before the search */
static uint32_t fxg_mv_key(const float *mv)
{
    uint32_t h = 2166136261u, b;
    int i;
    for (i = 0; i < 12; i++) { memcpy(&b, &mv[i], 4); h = (h ^ b) * 16777619u; }
    return h;
}
/* The ground's colour combiner (g_turok_cc_selectors: G_CCMUX ids, (a - b) * c + d per cycle) evaluated with the
 * identity's mean texel for TEXEL0/TEXEL1 and a white shade, so the blades take the ground's colour, tint and
 * night/fog-free brightness; the vertex shade is applied per vertex when the combiner reads it. Cold: evaluated when
 * an instance is first seen or its material colours change. */
static float fxg_cc_rgb(int m, int k, const float t[3], const TGfxMaterial *mt, const float cb[4])
{
    switch (m) {
    case 0:  return cb[k];
    case 1: case 2: return t[k];
    case 3:  return (float) mt->prim[k] * (1.0f / 255.0f);
    case 4: case 6: case 8: case 9: case 11: return 1.0f;
    case 5:  return (float) mt->env[k] * (1.0f / 255.0f);
    case 7:  return cb[3];
    case 10: return (float) mt->prim[3] * (1.0f / 255.0f);
    case 12: return (float) mt->env[3] * (1.0f / 255.0f);
    case 14: return (float) mt->prim_lod * (1.0f / 255.0f);
    default: return 0.0f;
    }
}
static void fxg_tint(FxgInst *in, const FxgCand *c)
{
    const unsigned char *sel = g_turok_cc_selectors[c->mat.key.combine < TGFX_CC_COUNT ? c->mat.key.combine : 0];
    const uint8_t *mean = s_fxg_ids[c->e->id].rgb[c->bmp & 7];
    float t[3], cb[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, o[3];
    int cyc, k, uses = 0;
    for (k = 0; k < 3; k++) t[k] = (float) mean[k] * (1.0f / 255.0f);
    for (cyc = 0; cyc < (c->cy2 ? 2 : 1); cyc++) {
        const unsigned char *r = &sel[cyc * 8];
        for (k = 0; k < 4; k++) uses |= (r[k] == 4);
        for (k = 0; k < 3; k++) {
            float v = (fxg_cc_rgb(r[0], k, t, &c->mat, cb) - fxg_cc_rgb(r[1], k, t, &c->mat, cb))
                      * fxg_cc_rgb(r[2], k, t, &c->mat, cb) + fxg_cc_rgb(r[3], k, t, &c->mat, cb);
            o[k] = TURFX_LT(v, 0.0f) ? 0.0f : (TURFX_LT(1.0f, v) ? 1.0f : v);
        }
        cb[0] = o[0]; cb[1] = o[1]; cb[2] = o[2];
    }
    for (k = 0; k < 3; k++) {   /* x2: the noise stores the colour at half, so tips can be lighter than the ground */
        const float g2 = 2.0f * o[k];
        in->tint[k] = (uint8_t) (TURFX_LT(1.0f, g2) ? 255 : (int) (g2 * 255.0f + 0.5f));
    }
    in->shade = (uint8_t) uses;
}
static void fxg_tint_key(uint8_t key[12], const FxgCand *c)
{
    key[0] = (uint8_t) c->mat.key.combine; key[1] = c->cy2; key[2] = c->bmp; key[3] = c->mat.prim_lod;
    memcpy(&key[4], c->mat.prim, 4);
    memcpy(&key[8], c->mat.env, 4);
}

/* The world box of a shell mesh under an instance's object -> world rows M (world_i = M[i*4..] . (x, y, z, 1)): the
 * mask pack's key. One function for the run time and the bake, so both compute it the same way. 0 = no bounds. */
static int fxg_world_box(TGfxMesh grass, const float *M, float wmn[3], float wmx[3])
{
    const float *mn, *mx;
    int i, j;
    if (!tgfx_mesh_bounds(grass, &mn, &mx)) return 0;
    for (i = 0; i < 3; i++) {
        float a = M[i * 4 + 3], b = M[i * 4 + 3];
        for (j = 0; j < 3; j++) {
            const float p = M[i * 4 + j] * mn[j], q = M[i * 4 + j] * mx[j];
            a += TURFX_LT(p, q) ? p : q;
            b += TURFX_LT(p, q) ? q : p;
        }
        wmn[i] = a; wmx[i] = b;
    }
    return 1;
}

/* A level loads (turok_fx_level: cold). The instance cache is flushed (its
 * water and masks belong to the old level), and the level's mask blob is read while the ground detail is on (else at
 * its first staged frame). A respawn or a reload of the same level keeps everything. */
static int s_fxg_level = -1;
static void turok_fx_grass_level(int level)
{
    int i;
#if TUROK_DEV && !defined(PLATFORM_3DS)
    turok_grassbake_level(level);
#endif
    if (level == s_fxg_level) return;
    s_fxg_level = level;
    for (i = 0; i < FXG_INST_N; i++) {
        slot_tex_drop(&s_fxg_inst[i].mask);
        memset(&s_fxg_inst[i], 0, sizeof s_fxg_inst[i]);
    }
    s_gm_want = level;
    if (g_cfg_fx_grass) fxg_gm_load(level);
}

#if TUROK_DEV && !defined(PLATFORM_3DS)
/* The bake's tour (turok_grassbake_touring): every staged world draw, culled or not, goes to the bake with what the
 * grass collect makes of it; a grass identity's instance goes with its runtime key (fxg_world_box: the same function
 * fxg_instance keys the pack with) and the collision's water under it. No candidate list, no cap. */
static void fxg_bake_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2)
{
    const FxgMesh *e;
    float rows[12], wmn[3], wmx[3];
    int i, t, kind = 0, set = -1, bmp = -1;
    (void) mp; (void) cy2;
    if (!mat) return;
    for (i = 0; i < 3; i++) {
        rows[i * 4 + 0] = mv[0 * 4 + i]; rows[i * 4 + 1] = mv[1 * 4 + i];
        rows[i * 4 + 2] = mv[2 * 4 + i]; rows[i * 4 + 3] = mv[3 * 4 + i];
    }
    e = s_fxg_map ? fxg_slot(m, 0) : NULL;
    if (e && e->grass != TGFX_NULL && tgfx_mesh_hash(m) == e->ghash && tgfx_mesh_hash(e->grass) == e->grhash
        && mat->tex != TGFX_NULL && !(mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN | TGFX_MF_WATER))) {
        for (t = 0; t < s_fxg_ntex && s_fxg_tex[t] != mat->tex; t++) {}
        if (t < s_fxg_ntex && s_fxg_tex_id[t] == e->id) { kind = 1; bmp = s_fxg_tex_bmp[t]; }
        else if (turok_grassbake_texture_identity(mat->tex, &set, &bmp) && set == s_fxg_ids[e->id].set)
            kind = (bmp >= 0 && bmp < 8 && ((s_fxg_ids[e->id].bmask >> bmp) & 1u)) ? 3 : 2;   /* 3: grass, yet untagged */
        else
            kind = turok_grassbake_texture_identity(mat->tex, &set, &bmp) ? 2 : 3;
    }
    turok_grassbake_draw(m, mat, rows, kind);
    if (kind == 1 && fxg_world_box(e->grass, rows, wmn, wmx)) {
        if (s_fxg_nw < 0) fxg_water_update();
        turok_grassbake_instance(wmn, wmx, fxg_water_y(wmn, wmx), m, rows, s_fxg_ids[e->id].set, bmp);
    }
}
#endif

/* The largest stretch of an instance's 3x3 (its biggest row or column length: exact for a rotation times a scale, either
 * order), so a chunk's object radius times it bounds every vertex's world offset from the chunk centre (the drop rules
 * lean on it). */
static float fxg_stretch(const float *M)
{
    float s2 = 0.0f;
    int i;
    for (i = 0; i < 3; i++) {
        const float c2 = M[i] * M[i] + M[4 + i] * M[4 + i] + M[8 + i] * M[8 + i];
        const float r2 = M[i * 4] * M[i * 4] + M[i * 4 + 1] * M[i * 4 + 1] + M[i * 4 + 2] * M[i * 4 + 2];
        if (TURFX_LT(s2, c2)) s2 = c2;
        if (TURFX_LT(s2, r2)) s2 = r2;
    }
    return __builtin_sqrtf(s2);
}

static __attribute__((noinline)) const FxgInst *fxg_instance(const FxgCand *c)
{
    const uint32_t key = fxg_mv_key(c->mv);
    FxgInst *in = NULL;
    const float *M = c->mv;
    float wmn[3], wmx[3], inv[9], det, wy;
    int i, j, old = 0;
    uint8_t tk[12];
    uint8_t *at = &s_fxg_inst_at[(key ^ (uint32_t) c->e->grass) & 255u];
    fxg_tint_key(tk, c);
    i = *at;
    if (s_fxg_inst[i].grass != c->e->grass || s_fxg_inst[i].key != key) i = 0;
    for (; i < FXG_INST_N; i++) {
        if (s_fxg_inst[i].grass == c->e->grass && s_fxg_inst[i].key == key) {
            in = &s_fxg_inst[i];
            *at = (uint8_t) i;
            in->seen = s_fxg_frame;
            if (in->mask == TGFX_NULL && in->gm_ent && in->gm_ent - 1u + FXG_GM_ENT <= s_gm_nent * FXG_GM_ENT)
                fxg_mask_attach(in, s_gm_blob + in->gm_ent - 1u);   /* released while idle: made again (cold) */
            if (memcmp(in->tkey, tk, sizeof tk)) { memcpy(in->tkey, tk, sizeof tk); fxg_tint(in, c); }
            return in;
        }
        if (s_fxg_inst[i].seen < s_fxg_inst[old].seen) old = i;
    }
    in = &s_fxg_inst[old];
    slot_tex_drop(&in->mask);
    memset(in, 0, sizeof *in);        /* keyed only once complete: a failed build below leaves a free slot */
    in->seen = s_fxg_frame;
    /* the world box of the shell mesh (the mask pack's key), and the water under it */
    if (!fxg_world_box(c->e->grass, M, wmn, wmx)) return NULL;
    wy = fxg_water_y(wmn, wmx);
    /* world up and the sway direction in object space: the inverse of the instance's 3x3 (rows M) */
    inv[0] = M[5] * M[10] - M[6] * M[9];  inv[1] = M[2] * M[9] - M[1] * M[10]; inv[2] = M[1] * M[6] - M[2] * M[5];
    inv[3] = M[6] * M[8] - M[4] * M[10];  inv[4] = M[0] * M[10] - M[2] * M[8]; inv[5] = M[2] * M[4] - M[0] * M[6];
    inv[6] = M[4] * M[9] - M[5] * M[8];   inv[7] = M[1] * M[8] - M[0] * M[9];  inv[8] = M[0] * M[5] - M[1] * M[4];
    det = M[0] * inv[0] + M[1] * inv[3] + M[2] * inv[6];
    if (!TURFX_LT(1.0e-9f, fabsf(det))) return NULL;
    det = 1.0f / det;
    for (i = 0; i < 3; i++) {
        in->fx[0][i] = inv[i * 3 + 1] * det;                                    /* (0, 1, 0) */
        in->fx[1][i] = (inv[i * 3 + 0] * 0.8f + inv[i * 3 + 2] * 0.6f) * det;   /* the sway: world (0.8, 0, 0.6) */
    }

    /* noise s, t: world x, z per tile, the instance's offset reduced to one tile (cold, so floorf is fine) */
    for (j = 0; j < 4; j++) {
        in->fx[2][j] = M[0 * 4 + j] * (1.0f / FXG_NOISE_TILE);
        in->fx[3][j] = M[2 * 4 + j] * (1.0f / FXG_NOISE_TILE);
        in->fx[4][j] = M[1 * 4 + j];
    }
    in->ntile[0] = floorf(in->fx[2][3]);
    in->ntile[1] = floorf(in->fx[3][3]);
    in->fx[2][3] -= in->ntile[0];
    in->fx[3][3] -= in->ntile[1];
    {   /* the pack: the visible water instead of the collision's, and the mask */
        const uint8_t *pe = fxg_gm_find(wmn);
        if (pe && (fxg_rd32(pe + 28) & 1u)) wy = fxg_rdf(pe + 12);
        if (pe && (fxg_rd32(pe + 28) & 4u)) wy = -1.0e6f;   /* no plane: the mask carries the water texel by texel */
        if (pe && (fxg_rd32(pe + 28) & 2u)) fxg_mask_attach(in, pe);
    }
    in->fx[4][3] -= wy;                                                         /* height above the water */
    in->wy = wy;
    memcpy(in->tkey, tk, sizeof tk);
    fxg_tint(in, c);
    in->grass = c->e->grass; in->key = key;
    return in;
}

/* ============================ stage: the records (after the environment) ============================ */
/* The squared distance from the eye to an object-space point of the candidate. */
static inline float fxg_eye_d2(const FxgCand *c, const float *q, const float *eye)
{
    float w[3];
    int j;
    for (j = 0; j < 3; j++)
        w[j] = c->mv[j * 4] * q[0] + c->mv[j * 4 + 1] * q[1] + c->mv[j * 4 + 2] * q[2] + c->mv[j * 4 + 3] - eye[j];
    return w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
}
typedef struct { TurokFxGrassDraw d; uint32_t idx1; } FxgDraw;
#define FXG_CKPOOL   (TURFX_GRASS_MAX * TURFX_GRASS_CK_MAX * 3)
static FxgDraw  s_fxg_draw[TURFX_GRASS_MAX];
static int      s_fxg_ndraw, s_fxg_cursor;
static uint16_t s_fxg_ckpool[FXG_CKPOOL];
static int      s_fxg_nckpool;

#define FXG_SWAY_HZ  0.23f
#define FXG_Q16_SWAY ((uint32_t) (FXG_SWAY_HZ * (65536.0f / 60.0f) + 0.5f))
/* -frac(speed * t) of the heat clock, as fxh_phase: Q16 fixed point on the integer fields (no float->int). */
static float fxg_phase(uint32_t speed_q16, float speed)
{
    const TurokFxFrame *f = &g_turok_fx;
    const uint32_t q = (f->heat_fields * speed_q16) & 0xFFFFu;
    return -((float) q * (1.0f / 65536.0f) + f->heat_sub * (speed * (1.0f / 60.0f)));
}

/* The distance bands scale with the render height: a blade's size on screen goes as height / distance, so a band
 * at H lines sits H / 240 times farther than the same band on the 3DS top screen and covers the same pixels (the
 * same mip levels of the noise, the same dissolve on screen). The 3DS keeps the values above (a constant 1: no work
 * per frame); the PC follows its target height, capped at FXG_RES_CAP (720 lines: farther costs fill for blades
 * too small to see through the fog). Every band, the range and the chunk LOD scale together, so the drop proof
 * (a chunk drops a shell only past its band) holds at every scale. */
#define FXG_RES_CAP 3.0f
static float fxg_res_scale(void)
{
#if defined(PLATFORM_3DS)
    return 1.0f;
#else
    int w = 0, h = 0;
    float k;
    tgfx_target_size(&w, &h);
    k = (float) h * (1.0f / 240.0f);
    return TURFX_LT(k, 1.0f) ? 1.0f : (TURFX_LT(FXG_RES_CAP, k) ? FXG_RES_CAP : k);
#endif
}

void turok_fx_stage_grass(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    TGfxDrawState st;
    float phase, rk, inv_range;
    int ci;
    if (!g_cfg_fx_grass) return;
    if (s_gm_want != s_gm_level && s_gm_want >= 0) fxg_gm_load(s_gm_want);   /* turned on mid-level (once) */
    if (!(s_fxg_frame & 31u) || s_fxg_nw < 0) fxg_water_update();
    if (!s_fxg_ncand) return;
    if (turok_fx_grass_noise_tex() == TGFX_NULL || turok_fx_grass_ramp_tex() == TGFX_NULL) return;
    rk = fxg_res_scale();
    inv_range = 1.0f / (s_fxg_look.range * rk);   /* once a frame (9c R7) */
    turok_fx_view_now();
    phase = fxg_phase(FXG_Q16_SWAY, FXG_SWAY_HZ);
    st = *tgfx_drawstate_get_frame();
    st.df = 0; st.cy2 = 0;
    st.dt = 1; st.du = 1; st.dc = 1; st.dsp = 0;
    st.zm = (uint8_t) TGFX_ZMODE_OPA;
    for (ci = 0; ci < s_fxg_ncand && s_fxg_ndraw < TURFX_GRASS_MAX; ci++) {
        const FxgCand *c = &s_fxg_cand[ci];
        const FxgMesh *e = c->e;
        const FxgInst *in;
        FxgDraw *dr;
        TGfxMaterial m;
        uint32_t idx;
        int k, j, nsh = 0, nck = 0;
        const float scale = fxg_stretch(c->mv);
        if (s_fxg_nckpool + e->nck * 3 > FXG_CKPOOL) break;
        {   /* most ground in view is past the widest band (band[0]): one test instead of one per chunk, and before the
             * instance is made (its mask is a texture: a level's first frame made one for all the ground in sight) */
            const float b = s_fxg_look.band[0] * rk + e->all[3] * scale;
            if (!TURFX_LT(fxg_eye_d2(c, e->all, f->eye), b * b)) continue;
        }
        in = fxg_instance(c);
        if (!in) continue;
        /* the chunk LOD: shells per chunk from the distance of its sphere to the eye (float keys, integer compares);
         * the bands narrow with the shell, so the first one missed ends the count */
        for (k = 0; k < e->nck; k++) {
            const float *q = e->ckc[k];
            const float d2 = fxg_eye_d2(c, q, f->eye);
            int s = 0;
            for (j = 0; j < s_fxg_look.nshell; j++) {
                const float b = s_fxg_look.band[j] * rk + q[3] * scale;
                if (!TURFX_LT(d2, b * b)) break;
                s = j + 1;
            }
            if (!s) continue;
            s_fxg_ckpool[s_fxg_nckpool + nck * 3] = e->ck[k][0];
            s_fxg_ckpool[s_fxg_nckpool + nck * 3 + 1] = e->ck[k][1];
            s_fxg_ckpool[s_fxg_nckpool + nck * 3 + 2] = (uint16_t) s;
            if (s > nsh) nsh = s;
            nck++;
        }
        if (!nck) continue;
        /* the record: the shell mesh with the ground's matrix; the noise texture, tinted by the identity */
        m = c->mat;
        m.key.flags = (c->mat.key.flags & (TGFX_MF_FOG | TGFX_MF_CULL_BACK)) | TGFX_MF_GRASS
                      | (in->mask != TGFX_NULL ? TGFX_MF_GRASSMASK : 0u);
        m.tex = turok_fx_grass_noise_tex();
        m.tex1 = TGFX_NULL;
        m.prim[0] = in->tint[0]; m.prim[1] = in->tint[1]; m.prim[2] = in->tint[2];
        m.prim[3] = 255;
        m.env[0] = m.env[1] = m.env[2] = 128; m.env[3] = 255;   /* the noise colour's fade target (0.5, x2 = the tint) */
        m.tex_scale_s = m.tex_scale_t = 1.0f;
        m.tex_q_s = m.tex_q_t = 0.0f;
        idx = turok_fx_stage_mesh_mp(e->grass, &m, &st, c->mp);
        if (!idx) continue;
        dr = &s_fxg_draw[s_fxg_ndraw];
        memcpy(dr->d.fx, in->fx, sizeof in->fx);
        dr->d.fx[0][3] = in->shade ? 1.0f : 0.0f;          /* colour = vertex * w0 + w1 (the shade, or white) */
        dr->d.fx[1][3] = in->shade ? 0.0f : 1.0f;
        /* the eye in the instance's noise frame (s, t in noise tiles, height above its water): the vertex program's
         * distance is |(s, t, h) - this| with s, t scaled back to world units. Three multiply-adds per record. */
        dr->d.fx[5][0] = f->eye[0] * (1.0f / FXG_NOISE_TILE) - in->ntile[0];
        dr->d.fx[5][1] = f->eye[2] * (1.0f / FXG_NOISE_TILE) - in->ntile[1];
        dr->d.fx[5][2] = f->eye[1] - in->wy;
        dr->d.fx[5][3] = phase;
        memset(dr->d.fx[6], 0, sizeof dr->d.fx[6]);
        memcpy(dr->d.fx[7], in->mrow, sizeof dr->d.fx[7]);
        dr->d.fx[7][3] = inv_range;                         /* ramp t per world unit of eye distance */
        dr->d.mask = in->mask;
        for (k = 0; k < TURFX_GRASS_SHELLS_MAX; k++) {
            memcpy(dr->d.shell[k], s_fxg_look.shell[k], sizeof dr->d.shell[k]);
            dr->d.shell[k][1] -= 1.0f;                      /* the row carries shade - 1: the vertex program fades it */
            dr->d.shell[k][2] *= s_fxg_look.sway;
        }
        dr->d.nshell = nsh;
        dr->d.nck = nck;
        dr->d.ck = &s_fxg_ckpool[s_fxg_nckpool];
        dr->idx1 = idx;
        s_fxg_nckpool += nck * 3;
        s_fxg_ndraw++;
    }
}

/* Replay side: the side-table entry of grass record `idx1` (records and entries are both in index order). */
static __attribute__((noinline)) void turok_fx_grass_replay(uint32_t idx1)
{
    while (s_fxg_cursor < s_fxg_ndraw && s_fxg_draw[s_fxg_cursor].idx1 < idx1) s_fxg_cursor++;
    g_turok_fx_grass_cur = (s_fxg_cursor < s_fxg_ndraw && s_fxg_draw[s_fxg_cursor].idx1 == idx1)
                           ? &s_fxg_draw[s_fxg_cursor].d : NULL;
}

static void turok_fx_grass_end_frame(void)
{
    if (!(g_cfg_fx_grass | s_fxg_ncand | s_fxg_ndraw)) return;   /* off and nothing left over: no work */
    {   /* one instance a frame: a mask unseen for FXG_MASK_IDLE frames is released (its entry remakes it at its next
         * sight), so the mask textures alive are those of the ground recently in view */
        static unsigned sweep;
        FxgInst *in = &s_fxg_inst[sweep++ & (FXG_INST_N - 1)];
        if (in->mask != TGFX_NULL && s_fxg_frame - in->seen > FXG_MASK_IDLE) slot_tex_drop(&in->mask);
    }
    g_turok_fx_grass_cur = NULL;
    s_fxg_ncand = 0;
    s_fxg_ndraw = 0;
    s_fxg_cursor = 0;
    s_fxg_nckpool = 0;
    s_fxg_frame++;
}
