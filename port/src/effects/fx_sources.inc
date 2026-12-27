/* === fx_sources.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The frame's list of flames, shots and other bright emitters, gathered from the staged particle quads: which particles
 * count (by identity, by colour, by their texture's brightness), how they merge, and each emitter's largest sprite. The
 * glow, the heat warp and the flames' light read it.
 * Not a header; the include order in the host file is load-bearing. */

#define FXGB_MAX     32                              /* signatures at once (particle sprites of one level) */
#define FXGB_TEXELS  4096                            /* particle sprites only (every retail texture is <= 64x64) */
#define FXGB_BRIGHT_LUM 192
#define FXGB_TINT_MIN   160
typedef struct {
    uint64_t hash;                                   /* the SOURCE texture's content hash (0 = free entry) */
    TGfxTex  src;                                    /* the handle it was made for (swept when it dies) */
    uint8_t  tint[3];                                /* the channel maxima */
    uint16_t nbright;                                /* texels with luminance >= FXGB_BRIGHT_LUM */
    uint16_t n;                                      /* texels counted */
} FxgBright;

/* Each emitter's largest sprite, for its halo: a torch is many particles, and one halo each would let a near torch take every
 * slot. Chosen anew each frame by area x alpha, so the halo follows the animation and the flicker. */
typedef struct {
    TGfxVtxDyn v[6];              /* the sprite's own quad, world space, raw UVs kept */
    float   c[3];                 /* world centre */
    float   r2;                   /* squared world radius (the gather's, modelview scale applied) */
    float   dist2;                /* squared distance to the eye (kept for the fog/placement checks) */
    float   fade;                 /* the sprite's own alpha, 0..1 (PRIM a / 255) */
    float   score;                /* r2 * fade: the representative is the largest alpha-weighted particle */
    TGfxTex tex;                  /* the sprite's own texture (its animated frame) */
    float   ts, tt, tq, tu;       /* the sprite's tex_scale / tex_q: the silhouette matches the sprite */
    uint8_t rgb[3];               /* the emitter colour (the emissive pair, as gathered) */
    uint32_t wrap;                /* the source's CLAMP/MIRROR bits: the silhouette folds exactly like the sprite; and its SHOT bit */
    int      valid;               /* this source slot has a glow representative */
} TurokFxHalo;

static struct {
    TurokFxSource list[TURFX_SRC_MAX];
    float         r2[TURFX_SRC_MAX];      /* squared radius while merging */
    float         p2[TURFX_SRC_MAX];      /* the largest single particle's squared radius */
    TurokFxHalo   sprite[TURFX_SRC_MAX];  /* the largest sprite, same index as `list` */
    int           n, finished;            /* finished: radii made and sorted, nearest first */
    unsigned      dropped;
    float         shot_vel[3];            /* of the shot being staged: written by the heat table as it tags the shot, read by the
                                           * gather of the same particle's draw, the next thing particle.c does */
    FxgBright     bright[FXGB_MAX];
    float         inv[256];               /* 1/n and ceil(2^32/n), n = 2..255: the running means divide by a table. floor(x * inv32 / 2^32) */
    uint32_t      inv32[256];             /* == x / n for x < 2^16, which the colour sums are */
} s_src;

/* ============================ the list ============================
 * Merged per emitter, nearest first, capped. The torch and brazier flames carry no emissive flag in the game's data, so a
 * particle is judged by identity (the tables below) and by colour: it runs from ENV (texel 0) to PRIM (texel 1), and a bright
 * saturated or white pair is a flame, plasma or energy; smoke, dust, debris and blood are not. */
/* The velocity of the shot particle being staged: the heat table (turok_fx_heat_particle, fx_heat.inc) writes
 * it when it tags a shot, and the gather of that same particle's draw, the next thing particle.c does, reads it
 * (only for a TGFX_MF_HEATSHOT material, which only that table call sets). */

/* Blood never glows: green blood is as bright and saturated as a flame, so it is told apart by identity. The numbers are
 * parttype.h's PARTICLE_TYPE_*, checked by tools/test_fx_glow.py; the flag is its PARTICLE_BEHAVIOR_BLOODEFFECT. */
enum { FXG_PT_BLOOD = 9, FXG_PT_GREENBLOOD = 48,
       FXG_PT_SPURT_BLOOD = 51, FXG_PT_GUSH_BLOOD = 52, FXG_PT_FOUNTAIN_BLOOD = 53,
       FXG_PT_ARTERIAL_BLOOD = 55, FXG_PT_SPURT_GBLOOD = 56, FXG_PT_GUSH_GBLOOD = 57,
       FXG_PT_FOUNTAIN_GBLOOD = 58, FXG_PT_ARTERIAL_GBLOOD = 59,
       FXG_PT_KNIFE_L_BLOOD = 60, FXG_PT_KNIFE_L_GBLOOD = 61,
       FXG_PT_KNIFE_R_BLOOD = 63, FXG_PT_KNIFE_R_GBLOOD = 64,
       FXG_PT_KNIFE_F_BLOOD = 66, FXG_PT_KNIFE_F_GBLOOD = 67,
       FXG_PT_TOMAHAWK_L_BLOOD = 69, FXG_PT_TOMAHAWK_L_GBLOOD = 70,
       FXG_PT_TOMAHAWK_R_BLOOD = 72, FXG_PT_TOMAHAWK_R_GBLOOD = 73,
       FXG_PT_TOMAHAWK_F_BLOOD = 75, FXG_PT_TOMAHAWK_F_GBLOOD = 76,
       FXG_PT_KT_FATAL_BLOOD = 78, FXG_PT_KT_FATAL_GBLOOD = 79,
       FXG_PT_PLAYER_IMPACT_BLOOD = 304 };
#define FXG_BLOOD_EFFECT_FLAG (1u << 25)     /* parttype.h PARTICLE_BEHAVIOR_BLOODEFFECT */
/* The known flames glow whatever colours their sprite is drawn with (some torches burn white): torches, fire niches, braziers,
 * burning shrines, and the lava's flame licks by effect flags and texture set. */
enum { FXG_PT_TORCH = 131, FXG_PT_TORCH_WALL = 285, FXG_PT_TORCH_PILLAR = 286,
       FXG_PT_NICHE1 = 181, FXG_PT_NICHE2 = 182, FXG_PT_BRAZIER1 = 190, FXG_PT_BRAZIER2 = 191,
       FXG_PT_SHRINE = 193, FXG_PT_BRAZIER3 = 297 };
#define FXG_LAVA_LICK_FLAG_A 0x4000u
#define FXG_LAVA_LICK_FLAG_B 0x1004000u
#define FXG_LAVA_LICK_SET    946
#define FXG_LAVA_SPLAT_FLAG  0x5008u
#define FXG_LAVA_SPLAT_SET   947
uint32_t turok_fx_glow_particle(uint32_t fl, int ts, int type)
{
    if (fl & FXG_BLOOD_EFFECT_FLAG) return TGFX_MF_NOGLOW;
    switch (type) {
    case FXG_PT_TORCH: case FXG_PT_TORCH_WALL: case FXG_PT_TORCH_PILLAR:
    case FXG_PT_NICHE1: case FXG_PT_NICHE2: case FXG_PT_BRAZIER1: case FXG_PT_BRAZIER2:
    case FXG_PT_SHRINE: case FXG_PT_BRAZIER3:
        return TGFX_MF_GLOWFORCE;
    default:
        break;
    }
    if ((fl == FXG_LAVA_LICK_FLAG_A || fl == FXG_LAVA_LICK_FLAG_B) && ts == FXG_LAVA_LICK_SET)
        return TGFX_MF_GLOWFORCE | TGFX_MF_HEATLAVA;      /* it glows, and lights nothing: the lava under it is as bright */
    if (fl == FXG_LAVA_SPLAT_FLAG && ts == FXG_LAVA_SPLAT_SET) return TGFX_MF_HEATLAVA;
    switch (type) {
    case FXG_PT_BLOOD: case FXG_PT_GREENBLOOD:
    case FXG_PT_SPURT_BLOOD: case FXG_PT_GUSH_BLOOD: case FXG_PT_FOUNTAIN_BLOOD: case FXG_PT_ARTERIAL_BLOOD:
    case FXG_PT_SPURT_GBLOOD: case FXG_PT_GUSH_GBLOOD: case FXG_PT_FOUNTAIN_GBLOOD: case FXG_PT_ARTERIAL_GBLOOD:
    case FXG_PT_KNIFE_L_BLOOD: case FXG_PT_KNIFE_L_GBLOOD: case FXG_PT_KNIFE_R_BLOOD: case FXG_PT_KNIFE_R_GBLOOD:
    case FXG_PT_KNIFE_F_BLOOD: case FXG_PT_KNIFE_F_GBLOOD:
    case FXG_PT_TOMAHAWK_L_BLOOD: case FXG_PT_TOMAHAWK_L_GBLOOD: case FXG_PT_TOMAHAWK_R_BLOOD: case FXG_PT_TOMAHAWK_R_GBLOOD:
    case FXG_PT_TOMAHAWK_F_BLOOD: case FXG_PT_TOMAHAWK_F_GBLOOD:
    case FXG_PT_KT_FATAL_BLOOD: case FXG_PT_KT_FATAL_GBLOOD:
    case FXG_PT_PLAYER_IMPACT_BLOOD:
        return TGFX_MF_NOGLOW;
    default:
        return 0;
    }
}

/* ---- the sprites' brightness ----
 * A CI4_RGBA / CI8_RGBA particle has its colour in the texture, not in the material. Its texture is judged once, at the decode:
 * a bright core (1/16 of the texels at FXGB_BRIGHT_LUM or more, every channel reaching FXGB_TINT_MIN) makes a flame or energy
 * sprite, tinted by the channels' maxima. Keyed by content hash, swept with the source texture. Integer only. */

static void fxgb_note(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t hash)
{
    FxgBright *e = NULL;
    int i, n, slot;
    if (!tex || !rgba || hash == 0 || w <= 0 || h <= 0) return;
    n = w * h;
    if (n > FXGB_TEXELS) return;                     /* particle sprites only */
    for (i = 0; i < FXGB_MAX; i++) {
        if (s_src.bright[i].hash == hash) return;          /* the same content again */
        if (!s_src.bright[i].hash && !e) e = &s_src.bright[i];
        else if (s_src.bright[i].hash && !(tgfx_tex_alive(s_src.bright[i].src) && tgfx_tex_hash(s_src.bright[i].src) == s_src.bright[i].hash))
            memset(&s_src.bright[i], 0, sizeof s_src.bright[i]), e = e ? e : &s_src.bright[i];   /* dead: reuse */
    }
    if (!e) { for (slot = 0; slot < FXGB_MAX; slot++) if (!s_src.bright[slot].hash) { e = &s_src.bright[slot]; break; } }
    if (!e) return;                                  /* census full: the sprite simply classifies by material */
    memset(e, 0, sizeof *e);
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        if (p[0] > e->tint[0]) e->tint[0] = p[0];
        if (p[1] > e->tint[1]) e->tint[1] = p[1];
        if (p[2] > e->tint[2]) e->tint[2] = p[2];
        if (fx_luminance(p) >= FXGB_BRIGHT_LUM) e->nbright++;
    }
    e->hash = hash; e->src = tex; e->n = (uint16_t) n;
}

/* The DECALRGBA classification: 1 when the sprite's own pixels are a bright core; its tint copy is the
 * channel maxima. Per particle draw (gather), integer only, a <= 32-entry scan keyed by the texture hash. */
static __attribute__((noinline)) int fxgb_bright(TGfxTex tex, uint8_t rgb[3])
{
    const uint64_t hash = tgfx_tex_hash(tex);
    int i;
    if (!hash) return 0;
    for (i = 0; i < FXGB_MAX; i++) {
        const FxgBright *e = &s_src.bright[i];
        if (e->hash != hash) continue;
        if (!(tgfx_tex_alive(e->src) && tgfx_tex_hash(e->src) == hash)) return 0;   /* died: not classified */
        if (e->tint[0] < FXGB_TINT_MIN || e->tint[1] < FXGB_TINT_MIN || e->tint[2] < FXGB_TINT_MIN) return 0;
        if ((int) e->nbright * 16 < (int) e->n) return 0;                           /* < 1/16 bright texels */
        rgb[0] = e->tint[0]; rgb[1] = e->tint[1]; rgb[2] = e->tint[2];
        return 1;
    }
    return 0;
}

/* The render modes a billboard can reach in the particle draw (particle.c CParticle__Draw). No world mode is among them: world
 * geometry never glows. */
#define FXG_RM_GLOWABLE ((1u << TGFX_RM_ZB_CLD_SURF) | (1u << TGFX_RM_CLD_SURF) | (1u << TGFX_RM_ZB_XLU_DECAL) \
                       | (1u << TGFX_RM_PCL_SURF_BLEND) | (1u << TGFX_RM_TEX_EDGE) | (1u << TGFX_RM_TEX_EDGE_NODEPTH) \
                       | (1u << TGFX_RM_XLU_SURF))

/* Does the material glow, and in which colour?
 *   a colour pair (PSEUDOCOLOR_PRIMALPHA, ENV -> PRIM): saturated (a flame, plasma), or bright in every channel (white-hot);
 *     warm grey smoke and dust have a darker channel; the colour is a quarter PRIM and three quarters ENV
 *   a coloured sprite (DECALRGBA_PRIMALPHA): its texture has a bright core (above), and gives the tint
 * A faded particle (PRIM alpha < 24) never glows. */
enum { FXG_PASS_SATURATED = 1, FXG_PASS_WHITE = 2, FXG_PASS_DECAL = 3, FXG_PASS_FORCE = 4 };
static int turok_fx_emissive(const TGfxMaterial *m, uint8_t rgb[3])
{
    int mx, mn, k;
    if (!(((uint32_t) 1 << m->key.render) & FXG_RM_GLOWABLE)) return 0;
    if (m->prim[3] < 24) return 0;                            /* a particle that has faded out */
    if (m->key.combine == TGFX_CC_DECALRGBA_PRIMALPHA)
        return fxgb_bright(m->tex, rgb) ? FXG_PASS_DECAL : 0;
    if (m->key.combine != TGFX_CC_PSEUDOCOLOR_PRIMALPHA) return 0;
    mx = mn = m->env[0];
    for (k = 1; k < 3; k++) { if (m->env[k] > mx) mx = m->env[k]; if (m->env[k] < mn) mn = m->env[k]; }
    if (!(mx >= 160 && mx - mn >= 96) && !(mn >= 192 && mx >= 224)) return 0;
    for (k = 0; k < 3; k++) rgb[k] = (uint8_t) (((int) m->prim[k] + 3 * (int) m->env[k]) >> 2);
    return (mx - mn >= 96) ? FXG_PASS_SATURATED : FXG_PASS_WHITE;
}

static __attribute__((noinline)) void turok_fx_halo_capture(TurokFxHalo *h, const TGfxVtxDyn *v, const float *M,
                                                            const TGfxMaterial *mat, const float w[3],
                                                            float r2, const uint8_t rgb[3])
{
    const float ex = w[0] - g_turok_fx.eye[0], ey = w[1] - g_turok_fx.eye[1], ez = w[2] - g_turok_fx.eye[2];
    int i;
    for (i = 0; i < 6; i++) {
        const TGfxVtxDyn *p = &v[i];
        TGfxVtxDyn *o = &h->v[i];
        o->x = p->x * M[0] + p->y * M[4] + p->z * M[8]  + M[12];
        o->y = p->x * M[1] + p->y * M[5] + p->z * M[9]  + M[13];
        o->z = p->x * M[2] + p->y * M[6] + p->z * M[10] + M[14];
        o->u = p->u; o->v = p->v;                                   /* raw UVs: the same sprite frame is sampled */
    }
    h->c[0] = w[0]; h->c[1] = w[1]; h->c[2] = w[2];
    h->r2 = r2; h->dist2 = ex * ex + ey * ey + ez * ez;
    h->fade = (float) mat->prim[3] * (1.0f / 255.0f);
    h->score = r2 * h->fade;
    h->tex = mat->tex;
    h->ts = mat->tex_scale_s; h->tt = mat->tex_scale_t;
    h->tq = mat->tex_q_s; h->tu = mat->tex_q_t;
    h->rgb[0] = rgb[0]; h->rgb[1] = rgb[1]; h->rgb[2] = rgb[2];
    h->wrap = mat->key.flags & (TGFX_MF_SHOT | TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T);
    h->valid = 1;
}

/* 1/n (float) and ceil(2^32/n) for n = 2..255, made once: the gather's running means divide by a table.
 * floor(x * ceil(2^32/n) / 2^32) == x / n exactly for x < 2^16 (x * n < 2^32), which the colour sums are. */
static __attribute__((noinline)) void turok_fx_inv_init(void)
{
    int n;
    for (n = 1; n < 256; n++) {
        s_src.inv[n] = 1.0f / (float) n;
        s_src.inv32[n] = n > 1 ? (uint32_t) ((0x100000000ULL + (uint64_t) n - 1u) / (uint64_t) n) : 0xFFFFFFFFu;
    }
}

/* Every staged dynamic draw while fx_glow or fx_heat is on. A particle is one textured quad (6 vertices), drawn through the
 * modelview on top of the native stack. Its kinds: GLOW | LIGHT for a flame's colours (fx_glow), HEAT for one the game tagged
 * from the heat table (fx_heat). Sources merge only with sources of a shared kind, so one effect's setting never moves the
 * other's. */
static __attribute__((noinline)) void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim)
{
    const float *M;
    float c[3], w[3], r2 = 0.0f, sc2, d2;
    uint8_t rgb[3], kinds = 0;
    TurokFxHalo cand;
    int i, j, far_i, has_cand;
    if (prim != TGFX_PRIM_TRIS || nv != 6 || !mat) return;
    if (!s_src.inv32[2]) turok_fx_inv_init();
    if (g_cfg_fx_heat && (mat->key.flags & TGFX_MF_HEATSRC)) {
        /* a shot is its own kind: it never merges into a flame (it would drag the flame's plume along) */
        kinds = (mat->key.flags & TGFX_MF_HEATSHOT) ? TURFX_SRC_SHOT
              : (mat->key.flags & TGFX_MF_HEATLAVA) ? TURFX_SRC_HEAT | TURFX_SRC_LAVA : TURFX_SRC_HEAT;
        rgb[0] = mat->prim[0]; rgb[1] = mat->prim[1]; rgb[2] = mat->prim[2];
    }
    if (g_cfg_fx_glow && !(mat->key.flags & TGFX_MF_NOGLOW)) {
        int cls = 0;
        if (mat->key.flags & TGFX_MF_GLOWFORCE) {
            /* a known emitter (torch / pillar torch / niche / brazier / lava lick): it glows whatever the
             * sprite pair draws — white-hot and decal-sprite flames fail the colour test but are flames */
            if (mat->prim[3] >= 24) {
                for (i = 0; i < 3; i++) rgb[i] = (uint8_t) (((int) mat->prim[i] + 3 * (int) mat->env[i]) >> 2);
                cls = FXG_PASS_FORCE;
            }
        } else {
            cls = turok_fx_emissive(mat, rgb);
        }
        if (cls) {
            kinds |= (mat->key.flags & TGFX_MF_HEATLAVA) ? TURFX_SRC_GLOW : TURFX_SRC_GLOW | TURFX_SRC_LIGHT;
            if (cls == FXG_PASS_FORCE && !(mat->key.flags & TGFX_MF_HEATLAVA)) kinds |= TURFX_SRC_TORCH;
        }
    }
    if (!kinds) return;
    turok_fx_view_now();
    M = s_nmtx_stack[s_nmtx_depth];
    c[0] = c[1] = c[2] = 0.0f;
    for (i = 0; i < 6; i++) { c[0] += v[i].x; c[1] += v[i].y; c[2] += v[i].z; }
    for (i = 0; i < 3; i++) c[i] *= (1.0f / 6.0f);
    for (i = 0; i < 6; i++) {
        const float dx = v[i].x - c[0], dy = v[i].y - c[1], dz = v[i].z - c[2], q = dx * dx + dy * dy + dz * dz;
        if (TURFX_LT(r2, q)) r2 = q;
    }
    sc2 = M[0] * M[0] + M[1] * M[1] + M[2] * M[2];            /* the modelview's scale, squared */
    r2 *= sc2;
    for (i = 0; i < 3; i++) w[i] = c[0] * M[0 * 4 + i] + c[1] * M[1 * 4 + i] + c[2] * M[2 * 4 + i] + M[3 * 4 + i];
    /* the glow's own silhouette, as the representative CANDIDATE for the emitter this particle belongs to */
    has_cand = (kinds & TURFX_SRC_GLOW) ? (turok_fx_halo_capture(&cand, v, M, mat, w, r2, rgb), 1) : 0;
    /* merge into a source within twice the larger radius: one torch is many flame particles (a shot merges only
     * with shots: a burst is one trail, and a flame never takes a shot's velocity) */
    for (j = 0; j < s_src.n; j++) {
        TurokFxSource *s = &s_src.list[j];
        const float dx = w[0] - s->pos[0], dy = w[1] - s->pos[1], dz = w[2] - s->pos[2];
        const float big = TURFX_LT(r2, s_src.r2[j]) ? s_src.r2[j] : r2;
        d2 = dx * dx + dy * dy + dz * dz;
        if ((s->kinds & kinds) && !((s->kinds ^ kinds) & TURFX_SRC_SHOT) && TURFX_LE(d2, 4.0f * big)) {
            const float a = s_src.inv[s->n < 255 ? s->n + 1 : 255];
            for (i = 0; i < 3; i++) s->pos[i] += (w[i] - s->pos[i]) * a;
            /* the running mean colour, by a Q16 reciprocal of the count instead of a divide */
            if (s->n < 255)
                for (i = 0; i < 3; i++)
                    s->rgb[i] = (uint8_t) (((uint64_t) ((uint32_t) s->rgb[i] * (uint32_t) s->n + rgb[i]) * s_src.inv32[s->n + 1]) >> 32);
            if (TURFX_LT(s_src.r2[j], r2 + 0.25f * d2)) s_src.r2[j] = r2 + 0.25f * d2;
            if (TURFX_LT(w[1], s->lowest)) s->lowest = w[1];
            if (TURFX_LT(s_src.p2[j], r2)) s_src.p2[j] = r2;
            s->kinds |= kinds;
            s->n++;
            /* the emitter's halo is its largest alpha-weighted particle (the representative follows the
             * animation and the flicker; the halo moves with the source, never starves a whole emitter) */
            if (has_cand && (!s_src.sprite[j].valid || TURFX_LT(s_src.sprite[j].score, cand.score))) s_src.sprite[j] = cand;
            return;
        }
    }
    {   const float ex = w[0] - g_turok_fx.eye[0], ey = w[1] - g_turok_fx.eye[1], ez = w[2] - g_turok_fx.eye[2];
        d2 = ex * ex + ey * ey + ez * ez; }
    if (s_src.n < TURFX_SRC_MAX) {
        j = s_src.n++;
    } else {                                                  /* full: replace the farthest if this is nearer */
        far_i = 0;
        for (j = 1; j < TURFX_SRC_MAX; j++) if (TURFX_LT(s_src.list[far_i].dist2, s_src.list[j].dist2)) far_i = j;
        s_src.dropped++;
        if (TURFX_LE(s_src.list[far_i].dist2, d2)) return;
        j = far_i;
    }
    for (i = 0; i < 3; i++) { s_src.list[j].pos[i] = w[i]; s_src.list[j].rgb[i] = rgb[i]; }
    s_src.r2[j] = r2;
    s_src.p2[j] = r2;
    s_src.list[j].lowest = w[1];
    s_src.list[j].kinds = kinds;
    s_src.list[j].n = 1;
    s_src.list[j].dist2 = d2;
    if (has_cand) s_src.sprite[j] = cand;                            /* a new emitter takes its representative */
    else s_src.sprite[j].valid = 0;                                  /* an evicted slot never keeps a stale halo */
    if (kinds & TURFX_SRC_SHOT) memcpy(s_src.list[j].vel, s_src.shot_vel, sizeof s_src.list[j].vel);
    else memset(s_src.list[j].vel, 0, sizeof s_src.list[j].vel);
}

/* Finish the list for its consumers: radii, distances, nearest first (insertion sort, at most 24). */
static __attribute__((noinline)) void turok_fx_sources_finish(void)
{
    int i, j;
    if (s_src.finished) return;
    for (i = 0; i < s_src.n; i++) {
        TurokFxSource *s = &s_src.list[i];
        const float ex = s->pos[0] - g_turok_fx.eye[0], ey = s->pos[1] - g_turok_fx.eye[1], ez = s->pos[2] - g_turok_fx.eye[2];
        /* a cluster is at most twice its largest flame across: rising sparks must not inflate it */
        s->radius = sqrtf(TURFX_LT(s_src.r2[i], 4.0f * s_src.p2[i]) ? s_src.r2[i] : 4.0f * s_src.p2[i]);
        s->dist2 = ex * ex + ey * ey + ez * ez;
    }
    for (i = 1; i < s_src.n; i++) {
        TurokFxSource t = s_src.list[i];
        TurokFxHalo th = s_src.sprite[i];                 /* the halo travels with its emitter */
        for (j = i; j > 0 && TURFX_LT(t.dist2, s_src.list[j - 1].dist2); j--) {
            s_src.list[j] = s_src.list[j - 1];
            s_src.sprite[j] = s_src.sprite[j - 1];
        }
        s_src.list[j] = t;
        s_src.sprite[j] = th;
    }
    s_src.finished = 1;
}

int turok_fx_sources(const TurokFxSource **out)
{
    turok_fx_sources_finish();
    if (out) *out = s_src.list;
    return s_src.n;
}

static void turok_fx_sources_end_frame(void)
{
    int i;
    for (i = 0; i < s_src.n; i++) s_src.sprite[i].valid = 0;   /* representatives die with their sources */
    s_src.n = 0;
    s_src.finished = 0;
}
