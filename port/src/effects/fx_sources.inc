/* === fx_sources.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The frame's list of flames, shots and other bright emitters, gathered from the staged particle quads: which particles
 * count (by identity, by colour, by their texture's brightness), how they merge, and each emitter's largest sprite. The
 * glow, the heat warp and the flames' light read it.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ seam 3: the per-frame source list ============================
 * Bright emitters gathered from the frame's staged particle billboards (the one place every particle,
 * near or far, passes through), merged per emitter, nearest first, capped. Classification is data, not
 * behaviour bits: the torch and brazier flames carry no emissive flag (DESIGN census), so a particle is a
 * source when its colour pair is bright and saturated. A particle's colour runs from ENV (texel 0) to
 * PRIM (texel 1) under G_CC_ROB_PSEUDOCOLOR_PRIMALPHA; the flames measured at warps 2046/2766 draw
 * PRIM 255,255,255 over ENV 247,203,0, the smoke and dust 173,173,156 / 140,139,113 and 215,210,174 /
 * 114,114,86. Fire, plasma and energy pass; smoke, dust, blood (dark) and grey debris do not. */
static TurokFxSource s_fx_src[TURFX_SRC_MAX];
static float         s_fx_src_r2[TURFX_SRC_MAX];   /* squared radius while merging */
static float         s_fx_src_p2[TURFX_SRC_MAX];   /* the largest single particle's squared radius */
static int           s_fx_src_n;
static unsigned      s_fx_src_dropped;
/* The velocity of the shot particle being staged: the heat table (turok_fx_heat_particle, fx_heat.inc) writes
 * it when it tags a shot, and the gather of that same particle's draw, the next thing particle.c does, reads it
 * (only for a TGFX_MF_HEATSHOT material, which only that table call sets). */
static float         s_fx_shot_vel[3];

/* Blood never glows (owner: killing an enemy must not light up the room). The particle draw tags a blood
 * particle's material while fx_glow is on (particle.c); the gather below skips tagged draws; the stage strips
 * the tag like the heat tags, so no backend sees it. The type numbers are parttype.h's PARTICLE_TYPE_* — the
 * same census discipline as the heat table, cross-checked by tools/test_fx_glow.py — and the flag is
 * parttype.h's PARTICLE_BEHAVIOR_BLOODEFFECT (1 << 25), which marks the effects that follow the blood option
 * (red or green). Red blood is usually too dark for the emissive test anyway; GREEN blood is not: a bright
 * green passes it exactly like a flame, which is why the exclusion is by identity, not by colour. */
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
/* The known emitters by identity: the same census turok_fx_heat_particle proved (fx_heat.inc) — the player's
 * torches (131; 285 wall/floor, 286 PILLAR — the owner's stone-pillar torches), the fire niches, braziers and
 * burning shrines (181/182/190/191/193/297, set 919), and the lava-lick effect pair (flags 0x4000/0x1004000 on
 * texture set 946). These glow whatever their sprite's colour pair draws: the pillar flames in the owner's photo
 * are bright WHITE, and a white or blue-white pair fails the saturation test that catches orange fire — but a
 * torch is a torch. Blood is checked FIRST: a blood effect carrying the flag never reaches this list. */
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

/* ---- seam 3c: the texture brightness census (DECALRGBA sprites have no colour in the material) ----
 * A CI4_RGBA / CI8_RGBA particle draws through DECALRGBA_PRIMALPHA with ENV white: the sprite's colour is in
 * the texture, invisible to the material. The census is made once per texture decode (the same cold hook as
 * the halo mask cache, seam 3b) for every particle-sized texture: the three channel maxima and the count of
 * bright texels. A sprite with a bright core (>= 1/16 of its texels at luminance >= 192, every channel
 * reaching >= 160) is a flame/energy sprite; a dark or dim-warm one (debris, wet smoke) is not. The tint is
 * the channel maxima: a white flame tints white, a blue-white one blue. Integer only (9c R2/R11: the 1/16
 * test is a shift). Entries are keyed by content hash and swept with the mask cache when the source dies. */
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
static FxgBright s_fxgb[FXGB_MAX];

static void fxgb_note(TGfxTex tex, int w, int h, const uint8_t *rgba, uint64_t hash)
{
    FxgBright *e = NULL;
    int i, n, slot;
    if (!tex || !rgba || hash == 0 || w <= 0 || h <= 0) return;
    n = w * h;
    if (n > FXGB_TEXELS) return;                     /* particle sprites only */
    for (i = 0; i < FXGB_MAX; i++) {
        if (s_fxgb[i].hash == hash) return;          /* the same content again */
        if (!s_fxgb[i].hash && !e) e = &s_fxgb[i];
        else if (s_fxgb[i].hash && !(tgfx_tex_alive(s_fxgb[i].src) && tgfx_tex_hash(s_fxgb[i].src) == s_fxgb[i].hash))
            memset(&s_fxgb[i], 0, sizeof s_fxgb[i]), e = e ? e : &s_fxgb[i];   /* dead: reuse */
    }
    if (!e) { for (slot = 0; slot < FXGB_MAX; slot++) if (!s_fxgb[slot].hash) { e = &s_fxgb[slot]; break; } }
    if (!e) return;                                  /* census full: the sprite simply classifies by material */
    memset(e, 0, sizeof *e);
    for (i = 0; i < n; i++) {
        const uint8_t *p = rgba + (size_t) i * 4;
        if (p[0] > e->tint[0]) e->tint[0] = p[0];
        if (p[1] > e->tint[1]) e->tint[1] = p[1];
        if (p[2] > e->tint[2]) e->tint[2] = p[2];
        if (fxgm_lum(p) >= FXGB_BRIGHT_LUM) e->nbright++;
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
        const FxgBright *e = &s_fxgb[i];
        if (e->hash != hash) continue;
        if (!(tgfx_tex_alive(e->src) && tgfx_tex_hash(e->src) == hash)) return 0;   /* died: not classified */
        if (e->tint[0] < FXGB_TINT_MIN || e->tint[1] < FXGB_TINT_MIN || e->tint[2] < FXGB_TINT_MIN) return 0;
        if ((int) e->nbright * 16 < (int) e->n) return 0;                           /* < 1/16 bright texels */
        rgb[0] = e->tint[0]; rgb[1] = e->tint[1]; rgb[2] = e->tint[2];
        return 1;
    }
    return 0;
}

/* The particle draw's own render-mode decisions (particle.c CParticle__Draw): every mode a billboard can reach
 * — ZB_CLD_SURF (PARTICLE_BEHAVIOR_ZBUFFER), CLD_SURF (without it), ZB_XLU_DECAL (ground intersection),
 * PCL_SURF_BLEND (PARTICLE_BEHAVIOR_SPARKLE), the TEX_EDGE pair (pen-and-ink cheats), and XLU_SURF (the fx
 * system's translucent surface). World/opaque modes are NOT in the mask: a glow classification must never
 * fire on world geometry. */
#define FXG_RM_GLOWABLE ((1u << TGFX_RM_ZB_CLD_SURF) | (1u << TGFX_RM_CLD_SURF) | (1u << TGFX_RM_ZB_XLU_DECAL) \
                       | (1u << TGFX_RM_PCL_SURF_BLEND) | (1u << TGFX_RM_TEX_EDGE) | (1u << TGFX_RM_TEX_EDGE_NODEPTH) \
                       | (1u << TGFX_RM_XLU_SURF))

/* The emissive classes (owner 2026-12-22: the classification was too narrow — pillar flames drew no halo):
 *  * CI4_IA sprites (PSEUDOCOLOR_PRIMALPHA): the colour runs ENV (texel 0) -> PRIM (texel 1).
 *      - saturated flame: mx >= 160 and mx - mn >= 96 (the measured torch pair PRIM 255,255,255 over
 *        ENV 247,203,0). Fire, plasma, energy.
 *      - white-hot / pale / blue-white: mn >= 192 and mx >= 224 — every channel bright. The owner's pillar
 *        flames are bright white and fail the saturation test (a white pair has no range), yet they must
 *        glow. The measured smoke/dust/debris pairs (173,173,156 / 140,139,113 / 215,210,174 / 114,114,86)
 *        all have their darkest channel at 174 or below: warm grey is not white-hot.
 *  * CI4_RGBA / CI8_RGBA sprites (DECALRGBA_PRIMALPHA): ENV is white — the colour is IN the texture, so the
 *    material alone cannot classify it. The texture's brightness census (seam 3b, made once per decode)
 *    decides: a sprite with a bright core glows, tinted by its own channel maxima.
 * A faded particle (PRIM a < 24) never glows. The source colour rgb is a quarter PRIM, three quarters ENV
 * for the IA pair (the flame's body colour); for a decal sprite it is the texture census' tint. */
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

/* The shaped halo of one glowing EMITTER (owner ruling 2026-12-22, twice: the halo is the sprite's own
 * silhouette enlarged and feathered, additive through the sprite's alpha mask — never a radial blob; and
 * after the pillar report: the halo is per EMITTER, not per sprite). A torch is many flame particles; the
 * old per-sprite capture let one close torch fill all 24 slots and starve every other pillar in view —
 * halos appeared and vanished with the camera angle (owner: "not showing up at all angles around the
 * pillar ... a class of bug", halo dropped=11629). The representative is the emitter's largest
 * alpha-weighted particle of THIS frame (score = r2 * fade), so the halo follows the animation and the
 * flicker, and it moves with the source through the finish sort and the source cap's eviction: every
 * gathered emitter gets a halo, fairly, at every angle. The sprite's own wrap/mirror bits ride along:
 * particle.c binds the sprite G_TX_WRAP|G_TX_MIRROR and folds the mirror into the UVs (multU doubles
 * under PARTICLE_BEHAVIOR_MIRRORWIDTH, so raw UVs run 0..2) — a halo that clamps where the sprite
 * mirrors samples the clamped edge instead of the folded sprite: wrong silhouette, missing halo. */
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
static TurokFxHalo  s_fx_halo[TURFX_SRC_MAX];   /* one representative per merged emitter, SAME index as s_fx_src */
static unsigned     s_fx_halo_trimmed;          /* glow emitters whose halo hit the area floor (read by the tests) */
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
static float    s_fx_inv[256];
static uint32_t s_fx_inv32[256];
static __attribute__((noinline)) void turok_fx_inv_init(void)
{
    int n;
    for (n = 1; n < 256; n++) {
        s_fx_inv[n] = 1.0f / (float) n;
        s_fx_inv32[n] = n > 1 ? (uint32_t) ((0x100000000ULL + (uint64_t) n - 1u) / (uint64_t) n) : 0xFFFFFFFFu;
    }
}

/* Called for every staged dynamic draw while fx_glow or fx_heat is on. A particle is one textured quad (6
 * vertices), drawn through the modelview on top of the native stack. Its kinds: GLOW|LIGHT for an emissive
 * colour pair (fx_glow), HEAT for a particle the game tagged from the heat table (fx_heat). Sources merge only
 * with sources that share a kind, so one effect's toggle never moves the other effect's sources. An emissive
 * quad is also captured for the shaped halo (turok_fx_halo_capture): the halo is per sprite, the source per
 * merged emitter. */
static __attribute__((noinline)) void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim)
{
    const float *M;
    float c[3], w[3], r2 = 0.0f, sc2, d2;
    uint8_t rgb[3], kinds = 0;
    TurokFxHalo cand;
    int i, j, far_i, has_cand;
    if (prim != TGFX_PRIM_TRIS || nv != 6 || !mat) return;
    if (!s_fx_inv32[2]) turok_fx_inv_init();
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
    for (j = 0; j < s_fx_src_n; j++) {
        TurokFxSource *s = &s_fx_src[j];
        const float dx = w[0] - s->pos[0], dy = w[1] - s->pos[1], dz = w[2] - s->pos[2];
        const float big = TURFX_LT(r2, s_fx_src_r2[j]) ? s_fx_src_r2[j] : r2;
        d2 = dx * dx + dy * dy + dz * dz;
        if ((s->kinds & kinds) && !((s->kinds ^ kinds) & TURFX_SRC_SHOT) && TURFX_LE(d2, 4.0f * big)) {
            const float a = s_fx_inv[s->n < 255 ? s->n + 1 : 255];
            for (i = 0; i < 3; i++) s->pos[i] += (w[i] - s->pos[i]) * a;
            /* the running mean colour: a Q16 reciprocal of the count, not a runtime divide (9c R11) */
            if (s->n < 255)
                for (i = 0; i < 3; i++)
                    s->rgb[i] = (uint8_t) (((uint64_t) ((uint32_t) s->rgb[i] * (uint32_t) s->n + rgb[i]) * s_fx_inv32[s->n + 1]) >> 32);
            if (TURFX_LT(s_fx_src_r2[j], r2 + 0.25f * d2)) s_fx_src_r2[j] = r2 + 0.25f * d2;
            if (TURFX_LT(w[1], s->lowest)) s->lowest = w[1];
            if (TURFX_LT(s_fx_src_p2[j], r2)) s_fx_src_p2[j] = r2;
            s->kinds |= kinds;
            s->n++;
            /* the emitter's halo is its largest alpha-weighted particle (the representative follows the
             * animation and the flicker; the halo moves with the source, never starves a whole emitter) */
            if (has_cand && (!s_fx_halo[j].valid || TURFX_LT(s_fx_halo[j].score, cand.score))) s_fx_halo[j] = cand;
            return;
        }
    }
    {   const float ex = w[0] - g_turok_fx.eye[0], ey = w[1] - g_turok_fx.eye[1], ez = w[2] - g_turok_fx.eye[2];
        d2 = ex * ex + ey * ey + ez * ez; }
    if (s_fx_src_n < TURFX_SRC_MAX) {
        j = s_fx_src_n++;
    } else {                                                  /* full: replace the farthest if this is nearer */
        far_i = 0;
        for (j = 1; j < TURFX_SRC_MAX; j++) if (TURFX_LT(s_fx_src[far_i].dist2, s_fx_src[j].dist2)) far_i = j;
        s_fx_src_dropped++;
        if (TURFX_LE(s_fx_src[far_i].dist2, d2)) return;
        j = far_i;
    }
    for (i = 0; i < 3; i++) { s_fx_src[j].pos[i] = w[i]; s_fx_src[j].rgb[i] = rgb[i]; }
    s_fx_src_r2[j] = r2;
    s_fx_src_p2[j] = r2;
    s_fx_src[j].lowest = w[1];
    s_fx_src[j].kinds = kinds;
    s_fx_src[j].n = 1;
    s_fx_src[j].dist2 = d2;
    if (has_cand) s_fx_halo[j] = cand;                            /* a new emitter takes its representative */
    else s_fx_halo[j].valid = 0;                                  /* an evicted slot never keeps a stale halo */
    if (kinds & TURFX_SRC_SHOT) memcpy(s_fx_src[j].vel, s_fx_shot_vel, sizeof s_fx_src[j].vel);
    else memset(s_fx_src[j].vel, 0, sizeof s_fx_src[j].vel);
}

/* Finish the list for its consumers: radii, distances, nearest first (insertion sort, at most 24). */
static int s_fx_src_final;
static __attribute__((noinline)) void turok_fx_sources_finish(void)
{
    int i, j;
    if (s_fx_src_final) return;
    for (i = 0; i < s_fx_src_n; i++) {
        TurokFxSource *s = &s_fx_src[i];
        const float ex = s->pos[0] - g_turok_fx.eye[0], ey = s->pos[1] - g_turok_fx.eye[1], ez = s->pos[2] - g_turok_fx.eye[2];
        /* a cluster is at most twice its largest flame across: rising sparks must not inflate it */
        s->radius = sqrtf(TURFX_LT(s_fx_src_r2[i], 4.0f * s_fx_src_p2[i]) ? s_fx_src_r2[i] : 4.0f * s_fx_src_p2[i]);
        s->dist2 = ex * ex + ey * ey + ez * ez;
    }
    for (i = 1; i < s_fx_src_n; i++) {
        TurokFxSource t = s_fx_src[i];
        TurokFxHalo th = s_fx_halo[i];                 /* the halo travels with its emitter */
        for (j = i; j > 0 && TURFX_LT(t.dist2, s_fx_src[j - 1].dist2); j--) {
            s_fx_src[j] = s_fx_src[j - 1];
            s_fx_halo[j] = s_fx_halo[j - 1];
        }
        s_fx_src[j] = t;
        s_fx_halo[j] = th;
    }
    s_fx_src_final = 1;
}

int turok_fx_sources(const TurokFxSource **out)
{
    turok_fx_sources_finish();
    if (out) *out = s_fx_src;
    return s_fx_src_n;
}

static void turok_fx_sources_end_frame(void)
{
    int i;
    for (i = 0; i < s_fx_src_n; i++) s_fx_halo[i].valid = 0;   /* representatives die with their sources */
    s_fx_src_n = 0;
    s_fx_src_final = 0;
}
