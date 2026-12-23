/* === 09_fxshadow.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * Shadows in the shape of the enemy (port/include/turok_fx.h, seam 10; fx_shadows 2). While the game draws an enemy, its
 * parts are noted; once all actors are drawn, each noted enemy is drawn again from where the light comes, in white, into
 * a small image, and the world pieces behind it take that image as a darkening (the flames' second draw, seam 9, with
 * the outline for a texture). The light is the sun where the enemy stands in it, else the nearest flame; without either,
 * and past the nearest few, the enemy keeps the game's round shadow. Before water and particles.
 * Not a header; the include order in the host file is load-bearing. */

#if defined(PLATFORM_3DS)
#define FXS_MAX      3              /* shaped shadows at once */
#else
#define FXS_MAX      TURFX_SIL_MAX
#endif
#define FXS_PARTS    40             /* an enemy's drawn sections */
#define FXS_PIECES   64             /* world pieces near the shadows */
#define FXS_FAR      900.0f         /* past this the round shadow; between NEAR and this one fades into the other */
#define FXS_NEAR     700.0f
#define FXS_DARK     0.5f           /* the shadow's depth */
#define FXS_LENGTH   4.0f           /* it reaches this many enemy sizes behind him, fading */
#define FXS_BIT      0x10           /* one stencil bit for them all: shadows do not add up */

typedef struct { TGfxMesh mesh; float mv[16]; uint32_t skin; } FxsPart;   /* skin: the record's, 0 = not skinned (turok_skin.h) */
typedef struct {
    FxsPart part[FXS_PARTS];
    int     n;
    float   mn[3], mx[3];           /* the parts' box, world */
    float   dir[3];                 /* to the light */
    float   k;                      /* 0..1 */
} FxsActor;
static FxsActor s_fxs[FXS_MAX];
static int      s_fxs_n;
typedef struct { TGfxMesh mesh; float mv[16], mp[16], ctr[3], ext[3]; uint32_t cull; uint8_t grass; } FxsPiece;
static FxsPiece s_fxs_piece[FXS_PIECES];
static int      s_fxs_npiece;
static struct { float c[3], r; } s_fxs_zone[FXS_MAX];    /* last frame's shadows: which world pieces to keep this frame */
static float    s_fxs_near[FXS_MAX + 1], s_fxs_cut = FXS_FAR;   /* the nearest enemies' distances; past the cut: round */
static TGfxTex  s_fxs_strip;
static unsigned s_fxs_stat_actors, s_fxs_stat_parts, s_fxs_stat_draws;

/* An enemy's light from frame to frame. When it changes (the sun and a torch, one torch and the next), his shadow fades
 * into the round one and comes back from the new light: it never swings from one to the other. */
#define FXS_HELD     8
#define FXS_FADE     0.125f         /* a change of light takes 8 frames out and 8 in */
#define FXS_SUN      0xFF           /* the light is the sun, else a flame's place in s_fxl_flame; FXS_NONE = no light */
#define FXS_NONE     0xFE
typedef struct { const void *who; float dir[3], k; uint32_t frame; uint8_t src; } FxsHeld;
static FxsHeld  s_fxs_held[FXS_HELD];
static uint32_t s_fxs_frame = 8;

static int fxs_active(void) { return g_cfg_fx_shadows >= 2; }

/* The light that shapes the shadow at `foot`: the sun, else the nearest of the frame's flames, `keep` before a slightly
 * nearer one. Fills the unit direction to it, returns its strength 0..1 and names it in *src. */
static float fxs_light(const float foot[3], int sun, uint8_t keep, uint8_t *src, float dir[3])
{
    float best = 1.0e9f, k = 0.0f, d;
    int i;
    *src = FXS_NONE;
    if (sun && TURFX_LT(0.1f, g_turok_fx.sun_dir[1])) {
        memcpy(dir, g_turok_fx.sun_dir, 3 * sizeof(float));
        *src = FXS_SUN;
        return 1.0f;
    }
    for (i = 0; i < s_fxl_nlight; i++) {
        const FxlLight *L = &s_fxl_light[i];
        const float x = L->pos[0] - foot[0], y = L->pos[1] - (foot[1] + 60.0f), z = L->pos[2] - foot[2];
        const float d2 = x * x + y * y + z * z, r = 1.5f * L->reach, rank = L->flame == keep ? 0.6f * d2 : d2;
        if (!TURFX_LT(rank, best) || !TURFX_LT(d2, r * r) || !TURFX_LT(400.0f, d2)) continue;
        best = rank;
        *src = L->flame;
        d = 1.0f / sqrtf(d2);
        dir[0] = x * d; dir[1] = TURFX_LT(y * d, 0.25f) ? 0.25f : y * d; dir[2] = z * d;   /* never from below */
        k = fxr_clamp01((r - 1.0f / d) * (2.0f / r)) * L->col[0];
    }
    if (*src == FXS_NONE) return 0.0f;
    d = 1.0f / sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    for (i = 0; i < 3; i++) dir[i] *= d;
    return k;
}

/* romstruc.c, before enemy `who` is drawn: `foot` where he stands, `sun` = the sun shines there. Returns how much of his
 * shadow is shaped, 0..256; the game fades its round one by it. */
int turok_fx_shadow_begin(const void *who, const float foot[3], int sun)
{
    const float *e;
    float dx, dy, dz, d, k, lk, dir[3] = { 0.0f, 1.0f, 0.0f };
    uint8_t src;
    FxsHeld *h = &s_fxs_held[0];
    FxsActor *a;
    int i;
    s_fxs_cur = -1;
    if (!fxs_active()) return 0;
    turok_fx_view_now();
    e = g_turok_fx.eye;
    dx = foot[0] - e[0]; dy = foot[1] - e[1]; dz = foot[2] - e[2];
    d = sqrtf(dx * dx + dy * dy + dz * dz);
    for (i = FXS_MAX; i > 0 && TURFX_LT(d, s_fxs_near[i - 1]); i--) s_fxs_near[i] = s_fxs_near[i - 1];
    if (TURFX_LT(d, s_fxs_near[i])) s_fxs_near[i] = d;
    if (s_fxs_n >= FXS_MAX || !TURFX_LT(d, s_fxs_cut)) return 0;
    k = fxr_clamp01((FXS_FAR - d) * (1.0f / (FXS_FAR - FXS_NEAR))) * fxr_clamp01((s_fxs_cut - d) * (1.0f / 60.0f));
    for (i = 0; i < FXS_HELD; i++) {             /* his entry, else the one unused the longest */
        if (s_fxs_held[i].who == who) { h = &s_fxs_held[i]; break; }
        if (s_fxs_held[i].frame < h->frame) h = &s_fxs_held[i];
    }
    if (h->who != who || h->frame + 4 < s_fxs_frame) { h->who = who; h->src = FXS_NONE; h->k = -1.0f; }   /* not seen lately */
    h->frame = s_fxs_frame;
    lk = fxs_light(foot, sun, h->src, &src, dir);
    if (h->src != src && TURFX_LT(FXS_FADE, h->k)) h->k -= FXS_FADE;      /* another light: first the old shadow goes */
    else {
        if (TURFX_LT(h->k, 0.0f)) h->k = lk;     /* just come into view: nothing to fade from */
        else if (h->src != src) h->k = 0.0f;
        else h->k = TURFX_LT(h->k + FXS_FADE, lk) ? h->k + FXS_FADE : lk;
        h->src = src;
        memcpy(h->dir, dir, sizeof h->dir);
    }
    a = &s_fxs[s_fxs_n];
    k *= h->k;
    if (!TURFX_LT(0.02f, k)) return 0;
    a->k = k; a->n = 0;
    for (i = 0; i < 3; i++) { a->dir[i] = h->dir[i]; a->mn[i] = 1.0e9f; a->mx[i] = -1.0e9f; }
    s_fxs_cur = s_fxs_n++;
    return turok_fx_f2i(256.0f * k);
}
void turok_fx_shadow_end(void) { s_fxs_cur = -1; }

/* The mesh's box in the world; with `skin` the actor's posed box (the mesh is then only one section of what is drawn). */
static int fxs_world_box(TGfxMesh m, const float *mv, uint32_t skin, float ctr[3], float ext[3])
{
    const float *mn = s_skin_box[0], *mx = s_skin_box[1];
    int i, k;
    if (!skin && tgfx_mesh_bounds(m, &mn, &mx) <= 0) return 0;
    for (i = 0; i < 3; i++) {
        ctr[i] = mv[12 + i]; ext[i] = 0.0f;
        for (k = 0; k < 3; k++) {
            ctr[i] += 0.5f * (mn[k] + mx[k]) * mv[4 * k + i];
            ext[i] += 0.5f * (mx[k] - mn[k]) * __builtin_fabsf(mv[4 * k + i]);
        }
    }
    return 1;
}

/* For every mesh staged while an enemy is being drawn (his parts), or while shadows were near (the world). */
static __attribute__((noinline)) void turok_fx_shadow_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv)
{
    float ctr[3], ext[3];
    int i, z;
    if (s_fxs_cur >= 0) {
        FxsActor *a = &s_fxs[s_fxs_cur];
        const uint32_t skin = s_native_draws[s_native_count].skin;   /* the record being staged */
        if (a->n >= FXS_PARTS || !(mat->key.flags & TGFX_MF_LIGHTING) || !fxs_world_box(m, mv, skin, ctr, ext)) return;
        a->part[a->n].mesh = m; a->part[a->n].skin = skin;
        memcpy(a->part[a->n++].mv, mv, 16 * sizeof(float));
        for (i = 0; i < 3; i++) {
            if (TURFX_LT(ctr[i] - ext[i], a->mn[i])) a->mn[i] = ctr[i] - ext[i];
            if (TURFX_LT(a->mx[i], ctr[i] + ext[i])) a->mx[i] = ctr[i] + ext[i];
        }
        return;
    }
    if (s_fxs_npiece >= FXS_PIECES || !fxl_receives(mat) || !fxs_world_box(m, mv, 0, ctr, ext)) return;
    for (z = 0; z < s_fxs_nzone; z++) {
        float d2 = 0.0f;
        for (i = 0; i < 3; i++) {
            const float o = __builtin_fabsf(s_fxs_zone[z].c[i] - ctr[i]) - ext[i];
            if (TURFX_LT(0.0f, o)) d2 += o * o;
        }
        if (TURFX_LT(d2, s_fxs_zone[z].r * s_fxs_zone[z].r)) {
            FxsPiece *p = &s_fxs_piece[s_fxs_npiece++];
            const TGfxMesh fl = g_cfg_fx_grass ? turok_fx_grass_floor(m) : TGFX_NULL;
            p->mesh = fl != TGFX_NULL ? fl : m; p->grass = fl != TGFX_NULL;
            p->cull = mat->key.flags & TGFX_MF_CULL_BACK;
            memcpy(p->mv, mv, sizeof p->mv); memcpy(p->mp, mp, sizeof p->mp);
            memcpy(p->ctr, ctr, sizeof p->ctr); memcpy(p->ext, ext, sizeof p->ext);
            return;
        }
    }
}

/* Along the light: nothing before the enemy, full just behind him, fading to its length. */
static int fxs_texture(void)
{
    const void *owner = s_cur_owner;
    uint8_t px[32 * 8 * 4];
    int x, y, c;
    if (s_fxs_strip != TGFX_NULL) return 1;
    s_cur_owner = NULL;                          /* not a level's texture */
    for (y = 0; y < 8; y++) for (x = 0; x < 32; x++) {
        const int t = x < 2 ? 0 : (x < 4 ? 255 * (x - 1) / 3 : (x < 16 ? 255 : 255 * (31 - x) / 16));
        for (c = 0; c < 3; c++) px[(y * 32 + x) * 4 + c] = (uint8_t) t;
        px[(y * 32 + x) * 4 + 3] = 255;
    }
    s_fxs_strip = tgfx_tex_create(32, 8, TGFX_TF_RGBA32, px, 0x66785f7368616477ULL);
    s_cur_owner = owner;
    return s_fxs_strip != TGFX_NULL;
}

/* scene.c, once the actors are drawn: the outlines, then the darkened pieces. */
void turok_fx_stage_shadows(void)
{
    TGfxMaterial m;
    TGfxDrawState st;
    float ax[FXS_MAX][3][3], c[FXS_MAX][3], R[FXS_MAX];    /* right, up, away from the light; centre; half size */
    int a, i, k, p;
    s_fxs_cur = -1;
    s_fxs_nzone = 0;
    if (!s_fxs_n || !fxs_texture()) return;
    memset(&m, 0, sizeof m);
    m.key.combine = (uint16_t) TGFX_CC_PRIMITIVE;
    m.key.render  = (uint16_t) TGFX_RM_FOG_SHADE_A_OPA_SURF_RA;
    m.prim[0] = m.prim[1] = m.prim[2] = m.prim[3] = m.env[3] = 255;
    m.tex_scale_s = m.tex_scale_t = 1.0f;
    st = *tgfx_drawstate_get_frame();
    st.gf = 0; st.df = 0; st.cy2 = 0; st.dt = 0; st.du = 0; st.dc = 0; st.dsp = 0; st.zm = (uint8_t) TGFX_ZMODE_OPA;
    for (a = 0; a < s_fxs_n; a++) {
        FxsActor *A = &s_fxs[a];
        const float *L = A->dir;
        float h, r2 = 0.0f;
        s_fxs_stat_actors++;
        for (i = 0; i < 3; i++) { const float e = 0.5f * (A->mx[i] - A->mn[i]); c[a][i] = 0.5f * (A->mn[i] + A->mx[i]); r2 += e * e; }
        if (!A->n || TURFX_LT(600.0f * 600.0f, r2)) { A->n = 0; continue; }
        R[a] = 0.95f * sqrtf(r2) + 4.0f;         /* the box's corners are empty; the margin keeps the image's edge clear */
        h = 1.0f / sqrtf(L[0] * L[0] + L[2] * L[2] + 1.0e-6f);
        ax[a][0][0] = L[2] * h; ax[a][0][1] = 0.0f; ax[a][0][2] = -L[0] * h;
        ax[a][1][0] = L[1] * ax[a][0][2]; ax[a][1][1] = L[2] * ax[a][0][0] - L[0] * ax[a][0][2]; ax[a][1][2] = -L[1] * ax[a][0][0];
        for (i = 0; i < 3; i++) ax[a][2][i] = -L[i];
        {   const uint32_t op = turok_native_stage_op(TGFX_STAGE_SIL_ON);
            if (!op) { A->n = 0; continue; }
            s_native_draws[op - 1].dyn_off = a; }
        for (p = 0; p < A->n; p++) {
            const float *mv = A->part[p].mv;
            float mp[16];
            memset(mp, 0, sizeof mp);
            for (k = 0; k < 4; k++) for (i = 0; i < 2; i++) {
                float v = mv[4 * k] * ax[a][i][0] + mv[4 * k + 1] * ax[a][i][1] + mv[4 * k + 2] * ax[a][i][2];
                if (k == 3) v -= c[a][0] * ax[a][i][0] + c[a][1] * ax[a][i][1] + c[a][2] * ax[a][i][2];
#if defined(PLATFORM_3DS)
                if (i == 1) v = -v;              /* the grass program reads its texture upside down (1 - t) */
#endif
                mp[4 * k + i] = v / R[a];
            }
            mp[15] = 1.0f;
            {   const uint32_t idx = turok_fx_stage_mesh_mp(A->part[p].mesh, &m, &st, mp);
                if (idx) {   /* tested: the outline is inside its image, no eye culls it */
                    s_native_draws[idx - 1].skin = A->part[p].skin; s_native_draws[idx - 1].tested = 1; s_fxs_stat_parts++; } }
        }
        turok_native_stage_op(TGFX_STAGE_SIL_OFF);
        /* the pieces to keep in the next frame */
        for (i = 0; i < 3; i++) s_fxs_zone[s_fxs_nzone].c[i] = c[a][i] + ax[a][2][i] * 0.5f * FXS_LENGTH * R[a];
        s_fxs_zone[s_fxs_nzone++].r = (0.5f * FXS_LENGTH + 1.5f) * R[a];
    }
    m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
    m.key.render  = (uint16_t) TGFX_RM_FX_LIGHT;
    m.tex1 = s_fxs_strip;
    st.dt = 1; st.dc = 1; st.zm = (uint8_t) TGFX_ZMODE_INTER;      /* equal depths pass */
    for (a = 0; a < s_fxs_n; a++) {
        const FxsActor *A = &s_fxs[a];
        const float ir = 0.5f / (A->n ? R[a] : 1.0f), iq = 1.0f / (FXS_LENGTH * (A->n ? R[a] : 1.0f));
        float w, g;
        if (!A->n) continue;
        g = FXS_DARK * A->k * (1.0f - turok_fx_fog_at(c[a], &w));
        for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * g);
        for (p = 0; p < s_fxs_npiece && s_fxl_ndraw < FXL_DRAWS; p++) {
            const FxsPiece *q = &s_fxs_piece[p];
            FxlDraw *d;
            for (i = 0; i < 3; i++) {            /* the piece's box against the shadow's, along its three axes */
                const float *x = ax[a][i];
                const float o = (q->ctr[0] - c[a][0]) * x[0] + (q->ctr[1] - c[a][1]) * x[1] + (q->ctr[2] - c[a][2]) * x[2];
                const float e = q->ext[0] * __builtin_fabsf(x[0]) + q->ext[1] * __builtin_fabsf(x[1]) + q->ext[2] * __builtin_fabsf(x[2]);
                if (TURFX_LT((i < 2 ? R[a] : FXS_LENGTH * R[a]) + e, o) || TURFX_LT(o, (i < 2 ? -R[a] : 0.0f) - e)) break;
            }
            if (i < 3) continue;
            d = &s_fxl_draw[s_fxl_ndraw++];
            memset(&d->d, 0, sizeof d->d);
            d->mesh = q->mesh; d->cull = q->cull;
            memcpy(d->mp, q->mp, sizeof d->mp);
            for (k = 0; k < 4; k++) {            /* object space -> the image, and along the light through the height ramp */
                float v[3];
                for (i = 0; i < 3; i++) {
                    const float *x = ax[a][i];
                    v[i] = q->mv[4 * k] * x[0] + q->mv[4 * k + 1] * x[1] + q->mv[4 * k + 2] * x[2];
                    if (k == 3) v[i] -= c[a][0] * x[0] + c[a][1] * x[1] + c[a][2] * x[2];
                }
                d->d.fx[2][k] = v[0] * ir + (k == 3 ? 0.5f : 0.0f);
                d->d.fx[3][k] = v[1] * ir + (k == 3 ? 0.5f : 0.0f);
                d->d.fx[4][k] = (v[2] * iq - (k == 3 ? 0.8f : 0.0f)) * 35.0f;
            }
            d->d.fx[1][3] = 1.0f;
            d->d.bit = FXS_BIT; d->d.sil = (uint8_t) (a + 1);
            d->mp[14] += fxl_pull(q->grass, q->ctr[1]);
            m.key.flags = d->cull | TGFX_MF_GLOWLIGHT | TGFX_MF_SHADE | TGFX_MF_TEX1 | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T | TGFX_MF_NO_MIP;
            d->idx1 = turok_fx_stage_mesh_mp(d->mesh, &m, &st, d->mp);
            s_fxs_stat_draws += d->idx1 != 0;
        }
    }
}

static void turok_fx_shadow_end_frame(void)
{
    int i;
    s_fxs_cut = s_fxs_near[FXS_MAX];             /* the first enemy past the count: he and those behind him stay round */
    if (!TURFX_LT(s_fxs_cut, FXS_FAR)) s_fxs_cut = FXS_FAR;
    for (i = 0; i <= FXS_MAX; i++) s_fxs_near[i] = 1.0e9f;
    if (!s_fxs_n) s_fxs_nzone = 0;
    s_fxs_n = 0; s_fxs_cur = -1; s_fxs_npiece = 0;
    s_fxs_frame++;
#if TUROK_DEV
    {   extern int g_cfg_debug;
        if (g_cfg_debug && (s_fxs_frame % 120u) == 0u && (s_fxs_stat_draws | s_fxl_stat_draws)) {
            char b[160];
            snprintf(b, sizeof b, "[fxshadow] frames=120 enemies=%u parts=%u pieces=%u | light pieces=%u full=%u",
                     s_fxs_stat_actors, s_fxs_stat_parts, s_fxs_stat_draws, s_fxl_stat_draws, s_fxl_stat_full);
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
            fprintf(stderr, "%s\n", b);
#endif
            s_fxs_stat_actors = s_fxs_stat_parts = s_fxs_stat_draws = s_fxl_stat_draws = s_fxl_stat_full = 0;
        }
    }
#endif
}
