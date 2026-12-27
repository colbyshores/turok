/* === fx_glow.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_glow: the halo round a flame or a shot, the emitter's own sprite enlarged and laid over it, and the masks of the
 * sprites whose shape is in their colour instead of their alpha.
 * Not a header; the include order in the host file is load-bearing. */

/* ---- the halo masks ----
 * A halo is masked by its sprite's own alpha. A star or sparkle carries its shape in the colour and leaves the alpha a weak
 * core, so its halo would vanish; for those the mask is max(alpha, luminance), one byte a texel, made when the texture is
 * decoded (the only place the CPU has the texels) and uploaded at the first halo that needs it. A flame's alpha covers its
 * colour and needs none. Keyed by the source's content hash; an entry whose source died is swept at the next decode. */
#define FXGM_MAX     24                              /* masked textures at once (each <= 4 KB of bits) */
#define FXGM_MARGIN  24                              /* |a - lum| within this is the same shape (9 % of 255) */
#define FXGM_TEXELS  4096                            /* particle sprites only (every retail texture is <= 64x64) */
#define FXGM_HASH_SALT 0x66785f6d61736b31ULL        /* "fx_mask1": the mask's hash, distinct from its source's */
typedef struct {
    uint64_t hash;                  /* the SOURCE texture's content hash (0 = free entry) */
    TGfxTex  src;                   /* the handle it was made for */
    TGfxTex  mask;                  /* the uploaded mask texture (TGFX_NULL until first use) */
    uint8_t *bits;                  /* w*h bytes: max(alpha, luminance) */
    uint16_t w, h;
} FxgMask;
static struct {
    FxgMask  mask[FXGM_MAX];
    uint8_t  rgba[FXGM_TEXELS * 4];     /* a mask's texels on their way up: cold, main thread, not re-entered */
    unsigned dropped, uploads;          /* read by the tests: textures refused for want of a slot; masks uploaded; ... */
    unsigned trimmed;                   /* ... emitters whose halo hit the area floor */
} s_glow;

static int fxgm_lum(const uint8_t *p) { return (p[0] * 77 + p[1] * 150 + p[2] * 28) >> 8; }

/* The entry of a source content hash, or NULL. */
static FxgMask *fxgm_find(uint64_t hash)
{
    int i;
    for (i = 0; i < FXGM_MAX; i++) if (s_glow.mask[i].hash == hash) return &s_glow.mask[i];
    return NULL;
}

/* Retire an entry whose source outlived it (the level-reset path: textures die with their cart block). */
static void fxgm_drop(FxgMask *e)
{
    slot_tex_drop(&e->mask);
    free(e->bits);
    memset(e, 0, sizeof *e);
}

/* 1 when the decoded image carries shape in its colour that its alpha does not cover. Integer only. */
static int fxgm_needs_mask(const uint8_t *rgba, int n)
{
    int i, over = 0;
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        if (fxgm_lum(p) > (int) p[3] + FXGM_MARGIN) over++;
    }
    return over * 20 > n;           /* > 5 % of the texels (the star frames: 24 %; flames: 0 %) */
}

void turok_fx_tex_created(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t content_hash)
{
    FxgMask *e;
    int i, n, slot;
    if (!tex || !rgba || content_hash == 0 || w <= 0 || h <= 0) return;
    for (i = 0; i < FXGM_MAX; i++) {          /* sweep: a level reset died its textures */
        FxgMask *x = &s_glow.mask[i];
        if (x->hash && !(tgfx_tex_alive(x->src) && tgfx_tex_hash(x->src) == x->hash)) fxgm_drop(x);
    }
    fxgb_note(tex, w, h, rgba, content_hash);   /* the sprites whose colour is in the texture (fx_sources) */
    n = w * h;
    if (n > FXGM_TEXELS) return;              /* particle sprites only */
    if (fxgm_find(content_hash)) return;      /* the same content again: the bits would be identical */
    if (!fxgm_needs_mask(rgba, n)) return;    /* alpha already carries the shape (the flames) */
    for (slot = 0; slot < FXGM_MAX; slot++) if (!s_glow.mask[slot].hash) break;
    if (slot == FXGM_MAX) { s_glow.dropped++; return; }
    e = &s_glow.mask[slot];
    e->bits = (uint8_t *) malloc((size_t) n);
    if (!e->bits) return;
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        int l = fxgm_lum(p);
        e->bits[i] = (uint8_t) (l > (int) p[3] ? l : p[3]);   /* the union mask: max(alpha, luminance) */
    }
    e->hash = content_hash; e->src = tex; e->mask = TGFX_NULL;
    e->w = (uint16_t) w; e->h = (uint16_t) h;
}

/* The halo mask texture of a source texture, or TGFX_NULL when the source's own alpha already shapes
 * the halo (then the halo keeps drawing the sprite itself). Cold on first use, a handle read after. */
static __attribute__((noinline)) TGfxTex turok_fx_halo_mask(TGfxTex src)
{
    uint64_t hash = tgfx_tex_hash(src);
    FxgMask *e = hash ? fxgm_find(hash) : NULL;
    int i, n;
    if (!e) return TGFX_NULL;
    if (!(tgfx_tex_alive(e->src) && tgfx_tex_hash(e->src) == e->hash)) { fxgm_drop(e); return TGFX_NULL; }
    if (e->mask == TGFX_NULL || !tgfx_tex_alive(e->mask)) {
        n = (int) e->w * (int) e->h;
        for (i = 0; i < n; i++) {               /* white with the mask in alpha */
            uint8_t *p = &s_glow.rgba[(size_t) i * 4];
            p[0] = p[1] = p[2] = 255; p[3] = e->bits[i];
        }
        slot_tex_create(&e->mask, e->w, e->h, s_glow.rgba, e->hash ^ FXGM_HASH_SALT);
        if (e->mask != TGFX_NULL) s_glow.uploads++;
    }
    return e->mask;
}

/* The halo of one flame or shot: additive draws of the emitter's largest sprite, enlarged and feathered, depth-tested against
 * the world: a halo behind a wall or its own torch pillar is hidden. */

static void turok_fx_overlay_material(TGfxMaterial *m, TGfxDrawState *st)
{
    memset(m, 0, sizeof *m);
    m->key.combine = (uint16_t) TGFX_CC_MODULATERGBA;        /* texel * vertex colour, both pipes */
    m->key.render  = (uint16_t) TGFX_RM_FX_ADD;              /* additive, depth-tested: occlusion holds */
    m->key.flags   = TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T;
    m->prim[0] = m->prim[1] = m->prim[2] = m->prim[3] = 255;
    m->env[0] = m->env[1] = m->env[2] = m->env[3] = 255;
    m->tex_scale_s = m->tex_scale_t = 1.0f;
    *st = *tgfx_drawstate_get_frame();
    st->gf = 0; st->df = 0; st->cy2 = 0;
    st->dt = 1; st->du = 0; st->dc = 1; st->dsp = 0;
    st->zm = (uint8_t) TGFX_ZMODE_OPA;                        /* strict depth test and no decal pull: the halo lies in the plane of its sprite, which writes no depth, and a pull
 * would show it through the pillar in front of the flame */
}

#define TURFX_HALO_AREA    2.0f       /* total halo area per eye, NDC units (the screen is 4) */
/* One draw per emitter: a tight bright rim (IN) under a wider soft one (OUT); fx_glow 2 adds a third, very soft one (FAR). The
 * sprite's wrap and mirror bits come along: its texcoords run past 1 where it mirrors. The area budget (nearest first) keeps
 * a row of torches from flooding the screen: a far halo loses its enlargement, down to a thin rim, never the whole halo. The
 * gain stays under 1, so the tinted colour cannot wrap. */
#define TURFX_HALO_K_IN     1.15f     /* the tight rim: a quarter of the sprite over its own size */
#define TURFX_HALO_K_OUT    1.45f     /* the wider soft stroke around it */
#define TURFX_HALO_K_FAR    1.85f     /* tier 2 only: the wide, very soft outer feather */
#define TURFX_HALO_GAIN_IN  0.55f
#define TURFX_HALO_GAIN_OUT 0.22f
#define TURFX_HALO_GAIN_FAR 0.10f     /* tier 2 only: soft enough to blend into nearby surfaces */
#define TURFX_HALO_TRIM_MIN 0.25f     /* the budget's floor: an emitter is trimmed to a thin rim, never dropped */
static __attribute__((noinline)) void turok_fx_build_halos(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const float *P = f->proj;
    const float sx = sqrtf(P[0] * P[0] + P[4] * P[4] + P[8] * P[8]);
    TGfxMaterial m;
    TGfxDrawState st;
    float area = 0.0f;
    const float kmax = (g_cfg_fx_glow >= 2) ? TURFX_HALO_K_FAR : TURFX_HALO_K_OUT;
    const int L0 = (g_cfg_fx_glow >= 2) ? 0 : 1;      /* tier 1 skips the FAR feather: layers L0..2 */
    int i, L, k;
    if (!s_src.n) return;
    /* the sources are already nearest-first (turok_fx_sources_finish sorted them and moved the halos with them) */
    turok_fx_overlay_material(&m, &st);
    for (i = 0; i < s_src.n; i++) {
        const TurokFxSource *src = &s_src.list[i];
        const TurokFxHalo *h = &s_src.sprite[i];
        TGfxVtxDyn q[18];
        float w, fog, r, a, trim, gain;
        if (!(src->kinds & TURFX_SRC_GLOW) || !h->valid) continue;
        fog = turok_fx_fog_at(h->c, &w);
        if (TURFX_LE(w, 1.0f) || TURFX_LT(0.97f, fog)) continue;   /* behind the eye, or fogged out */
        r = sqrtf(h->r2) * kmax * sx / w;                         /* the outermost stroke's NDC half-width */
        if (TURFX_LT(r, 0.0075f)) continue;                        /* under ~1.5 px on the 400-wide panel */
        a = 3.14159265f * r * r;
        trim = 1.0f;
        if (TURFX_LT(TURFX_HALO_AREA, area + a)) {                 /* nearest first: the far ones shrink ... */
            const float left = TURFX_HALO_AREA - area;
            if (TURFX_LE(left, 0.0f)) { trim = TURFX_HALO_TRIM_MIN; s_glow.trimmed++; }
            else {
                trim = left / a;                                   /* trim the enlargement, not the sprite */
                if (TURFX_LT(trim, TURFX_HALO_TRIM_MIN)) { trim = TURFX_HALO_TRIM_MIN; s_glow.trimmed++; }
                a = left;
            }
        }
        area += a;
        gain = (1.0f - fog) * h->fade;
        m.key.flags = h->wrap;                                     /* the source's wrap/mirror: UVs folded to
                                                                    * 0..2 by MIRRORWIDTH must NOT clamp here */
        m.tex = h->tex;                                            /* the sprite's own frame, its own mapping */
        { TGfxTex mk = turok_fx_halo_mask(h->tex);                 /* the RGB-shape sprites (stars, sparkles) */
          if (mk != TGFX_NULL) m.tex = mk; }                       /* draw through their mask */
        m.tex_scale_s = h->ts; m.tex_scale_t = h->tt;
        m.tex_q_s = h->tq; m.tex_q_t = h->tu;
        for (L = L0; L < 3; L++) {          /* outermost stroke first, the rim on top (tier 1 skips FAR) */
            const float kk = 1.0f + ((L == 0) ? TURFX_HALO_K_FAR - 1.0f
                                   : (L == 1) ? TURFX_HALO_K_OUT - 1.0f : TURFX_HALO_K_IN - 1.0f) * trim;
            const float g = gain * ((L == 0) ? TURFX_HALO_GAIN_FAR
                                  : (L == 1) ? TURFX_HALO_GAIN_OUT : TURFX_HALO_GAIN_IN);
            for (k = 0; k < 6; k++) {
                const TGfxVtxDyn *p = &h->v[k];
                TGfxVtxDyn *o = &q[(L - L0) * 6 + k];
                o->x = h->c[0] + (p->x - h->c[0]) * kk;
                o->y = h->c[1] + (p->y - h->c[1]) * kk;
                o->z = h->c[2] + (p->z - h->c[2]) * kk;
                o->u = p->u; o->v = p->v;                          /* the same sprite frame, sampled unchanged */
                o->rgba[0] = (uint8_t) turok_fx_f2i((float) h->rgb[0] * g);   /* g <= 0.55: in range */
                o->rgba[1] = (uint8_t) turok_fx_f2i((float) h->rgb[1] * g);
                o->rgba[2] = (uint8_t) turok_fx_f2i((float) h->rgb[2] * g);
                o->rgba[3] = 255;
            }
        }
        turok_fx_stage_dyn_mp(q, (3 - L0) * 6, &m, TGFX_PRIM_TRIS, &st, f->proj);
    }
}
