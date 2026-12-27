/* === fx_glow.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_glow: the halo round a flame or a shot, the emitter's own sprite enlarged and laid over it, and the masks of the
 * sprites whose shape is in their colour instead of their alpha.
 * Not a header; the include order in the host file is load-bearing. */

/* ---- seam 3b: the halo mask cache (sprites whose shape is in RGB, not in alpha) ----
 * The shaped halo masks by the sprite's own alpha (MODULATERGBA). That is right for the graded-alpha
 * flames and wrong for the star/sparkle sprites: the boss-death sparkles (the +3 halo draws of the
 * warp 3490 cinecam capture, CAPF 1400) are 64x64 CI4_IA frames whose IA16 palette carries the
 * shape in the INTENSITY and leaves alpha a weak core (measured on the decoded bytes: alpha max 204,
 * mean 13/255, and NOT ONE texel with alpha more than 24 over its luminance -- alpha is a strict
 * subset of the RGB shape, and the RGB background is black: lmin == 0). Masking those halos by alpha
 * multiplied the star by ~0: the ON/OFF capture diff was pure black while the [fx] log counted the
 * draws. The union mask max(alpha, luminance) is the sprite's shape for those (soft, never a
 * rectangle -- the shape itself has soft edges on black), and it equals alpha for the graded-alpha
 * flames (their |a - lum| <= 24 everywhere), so a flame's soft alpha silhouette is untouched -- and
 * it keeps the existing path: no mask texture, no look change, the published flame captures hold.
 *
 * The mask is derived at texture creation -- the one place the CPU texels exist (the backends keep
 * only the GPU image): textload.c hands every decoded texture here (cold: once per unique content).
 * A texture whose RGB adds shape beyond alpha (frac(lum > a + 24) > 1/20 -- the star frames measure
 * 0.24, every graded-alpha sprite measured measures 0.000) gets its mask bytes cached, one byte per
 * texel (<= 4 KB); the GPU texture (white, the mask in alpha: MODULATERGBA then multiplies the tint
 * by the mask on the alpha pipe and by 1 on RGB) is uploaded lazily at the first halo that needs it
 * and pinned to this cache (owner NULL, like the dot). Entries are keyed by the source's content
 * hash and swept when the source dies -- a level reset releases its textures with their cart block,
 * and the next level's first texture decode sweeps the dead entries. No per-frame work, no
 * allocation on the halo path (the upload scratch is static). */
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
static FxgMask  s_fxgm[FXGM_MAX];
static unsigned s_fxgm_dropped;     /* useful textures refused for want of a slot (read by the tests) */
static unsigned s_fxgm_uploads;     /* mask textures uploaded (read by the tests) */
static uint8_t  s_fxgm_rgba[FXGM_TEXELS * 4];   /* the upload scratch: cold path, main thread, not re-entered */

/* (fxgm_lum is defined with the mask cache below; fxgb_note uses it through the forward declaration above) */
static int fxgm_lum(const uint8_t *p) { return (p[0] * 77 + p[1] * 150 + p[2] * 28) >> 8; }

/* The entry of a source content hash, or NULL. */
static FxgMask *fxgm_find(uint64_t hash)
{
    int i;
    for (i = 0; i < FXGM_MAX; i++) if (s_fxgm[i].hash == hash) return &s_fxgm[i];
    return NULL;
}

/* Retire an entry whose source outlived it (the level-reset path: textures die with their cart block). */
static void fxgm_drop(FxgMask *e)
{
    slot_tex_drop(&e->mask);
    free(e->bits);
    memset(e, 0, sizeof *e);
}

/* 1 when the decoded image carries shape in RGB that its alpha does not cover. Integer only
 * (9c R2/R3/R11: no float compare, no runtime divide -- the 5 % test is a multiply). */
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
        FxgMask *x = &s_fxgm[i];
        if (x->hash && !(tgfx_tex_alive(x->src) && tgfx_tex_hash(x->src) == x->hash)) fxgm_drop(x);
    }
    fxgb_note(tex, w, h, rgba, content_hash);   /* the DECALRGBA brightness census (seam 3c) */
    n = w * h;
    if (n > FXGM_TEXELS) return;              /* particle sprites only */
    if (fxgm_find(content_hash)) return;      /* the same content again: the bits would be identical */
    if (!fxgm_needs_mask(rgba, n)) return;    /* alpha already carries the shape (the flames) */
    for (slot = 0; slot < FXGM_MAX; slot++) if (!s_fxgm[slot].hash) break;
    if (slot == FXGM_MAX) { s_fxgm_dropped++; return; }
    e = &s_fxgm[slot];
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
            uint8_t *p = &s_fxgm_rgba[(size_t) i * 4];
            p[0] = p[1] = p[2] = 255; p[3] = e->bits[i];
        }
        slot_tex_create(&e->mask, e->w, e->h, s_fxgm_rgba, e->hash ^ FXGM_HASH_SALT);
        if (e->mask != TGFX_NULL) s_fxgm_uploads++;
    }
    return e->mask;
}

/* ============================ seam 4: the overlay point ============================
 * The glow's overlays, staged with the world projection (identity model) after the world, particles and fx
 * and before the weapon's depth reset: one additive draw per glowing emitter for its shaped halo (the sprite's
 * own silhouette enlarged, turok_fx_build_halos). fx_glow 2 is the wider, softer
 * halo tier. */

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
    st->zm = (uint8_t) TGFX_ZMODE_OPA;                        /* strict depth test, NO decal pull: the halo is a
                                                             * billboard in open air, coplanar with its source
                                                             * sprite (which writes no depth). The world depth
                                                             * buffer already holds the opaque geometry (torch
                                                             * pillar / bowl), so OPA (PICA GPU_GREATER strict /
                                                             * GL LESS, offset 0) makes a halo BEHIND that
                                                             * geometry fail depth and one IN FRONT pass —
                                                             * occluded exactly like the flame sprite itself
                                                             * (owner bug 1). DEC applied the
                                                             * TGFX3DS_DEPTH_DECAL_BIAS 0.0015 stored-depth pull
                                                             * (52u@400, 185u@800) so the halo bled over the
                                                             * pillar in front of the flame. */
}

#define TURFX_HALO_AREA    2.0f       /* total halo area per eye, NDC units (the screen is 4) */
/* The shaped halos (owner ruling 2026-12-22, twice: a halo is the glowing sprite's own silhouette slightly
 * enlarged, additive through the sprite's alpha mask with a feathered edge — never a radial blob; and after
 * the pillar report: ONE halo per EMITTER — the representative sprite of the merged source, so a close torch
 * can no longer fill the cap with its own particles and starve every other pillar in view, which was the
 * angle-dependent class of bug). Each glowing source becomes ONE additive draw of enlarged copies of its
 * representative: fx_glow 1 draws two — a tight bright rim (K_IN) under a wider soft stroke (K_OUT);
 * fx_glow 2 adds a THIRD, wider very-soft feathered layer (K_FAR, low gain) and is the softer tier — the
 * ground light pools that used to define tier 2 are gone (owner: no yellow blob at the base of the lamp).
 * The wide low-gain outer feather is what blends the light into the pillar surfaces around the flame where
 * depth permits: additive and depth-tested, it lands on the geometry behind the flame instead of pooling on
 * the floor. The copies are coplanar with the sprite and
 * depth-tested OPA (strict nearer, NO decal pull), so a halo behind a wall or the emitting torch pillar
 * itself fails depth and one in front passes — occlusion by walls AND by the pillar the light comes from
 * both hold without a camera pull (owner bug 1: DEC's decal bias let the halo draw over the pillar).
 * The halo samples with the SOURCE's wrap/mirror bits (particle.c folds G_TX_MIRROR into the raw UVs, which
 * then run 0..2 under MIRRORWIDTH: clamping where the sprite mirrors reads the edge texels and the silhouette
 * is wrong or empty). The area budget (NDC, nearest first) keeps a torch-lined corridor from flooding the
 * screen: a far halo trims its ENLARGEMENT first (the sprite itself always draws full size — only the halo
 * excess is trimmed) down to a floor — an emitter is never starved whole. Fog and the sprite's own fade
 * scale the gain; the gain stays under 1 so the tinted vertex colour cannot wrap. */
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
    if (!s_fx_src_n) return;
    /* the sources are already nearest-first (turok_fx_sources_finish sorted them and moved the halos with them) */
    turok_fx_overlay_material(&m, &st);
    for (i = 0; i < s_fx_src_n; i++) {
        const TurokFxSource *src = &s_fx_src[i];
        const TurokFxHalo *h = &s_fx_halo[i];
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
            if (TURFX_LE(left, 0.0f)) { trim = TURFX_HALO_TRIM_MIN; s_fx_halo_trimmed++; }
            else {
                trim = left / a;                                   /* trim the enlargement, not the sprite */
                if (TURFX_LT(trim, TURFX_HALO_TRIM_MIN)) { trim = TURFX_HALO_TRIM_MIN; s_fx_halo_trimmed++; }
                a = left;
            }
        }
        area += a;
        gain = (1.0f - fog) * h->fade;
        m.key.flags = h->wrap;                                     /* the source's wrap/mirror: UVs folded to
                                                                    * 0..2 by MIRRORWIDTH must NOT clamp here */
        m.tex = h->tex;                                            /* the sprite's own frame, its own mapping */
        { TGfxTex mk = turok_fx_halo_mask(h->tex);                 /* the RGB-shape sprites (stars, sparkles) */
          if (mk != TGFX_NULL) m.tex = mk; }                       /* draw through their union mask (seam 3b) */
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
