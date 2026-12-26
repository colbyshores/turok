/* === 09_fxlight.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * Flames light what stands round them (port/include/turok_fx.h, seam 9; fx_lights, with fx_glow on). Up to three steady
 * flames, the nearest, and in the places left, one at least, the flashes (a muzzle, a shot, an impact), from the last
 * frame's source list (08_fx.inc). A piece of the world within a light's reach is drawn once more, where it was drawn, with the light's round falloff instead of its
 * texture and a blend that brightens what is there: ground, walls and pillars take the same light, each in its own colours.
 * Ground that grows grass is drawn twice: as it lies, and with its depth pulled in front of the blades (not its place), so
 * they are lit as the ground behind them; that one only where a blade was drawn, or it would show through the foot of a wall.
 * Before the actors, particles and water.
 * Not a header; the include order in the host file is load-bearing. */

#define FXL_STEADY_MAX 3            /* torches at once ... */
#define FXL_LIGHTS     4            /* ... and one burst at least: a shot never takes a torch's place */
#define FXL_TRACK      16           /* flames followed from frame to frame */
#define FXL_DRAWS      288          /* the lights' and the shadows' (09_fxshadow.inc) ... */
#define FXL_LIT        128          /* ... of which the lights take no more than these */
#define FXL_NEAR       700.0f       /* full strength within this of the eye ... */
#define FXL_FAR        1300.0f      /* ... nothing past this: a flame lights its place as the player comes closer */
#define FXL_REACH      5.0f         /* the light reaches this many flame radii ... */
#define FXL_REACH_MIN  180.0f
#define FXL_REACH_MAX  420.0f
#define FXL_STEADY     45           /* a flame, no spark, that burned this many frames is a torch, whatever its particles are */
#define FXL_GAP        15           /* a torch in view may show no flame for this many frames: its particles come in puffs */
#define FXL_EASE       0.125f       /* a torch takes or gives up its place among the lights over 8 frames */
#define FXL_SAME       128.0f       /* flames nearer than this are one: a torch's sparks make several sources */
#define FXL_WHITE      0.3f         /* of the light is white: a flame's sprite colour alone turns stone green */
#define FXL_BLADE      14.0f        /* the blades' height (the tallest shell) */
#define FXL_OPA_MASK   ((1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_RA) \
                        | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_RA))

#if defined(PLATFORM_3DS)
#define FXL_EQUAL      0.0f         /* the same vertices through the same program: the depths are equal */
#else
#define FXL_EQUAL      0.002f       /* the PC projects the world's pieces on the CPU: they differ in the last bits */
#endif

/* gain: how strongly it burns; on: how far it has its place among the lights; steady: a torch, else a burst;
 * shot: a burst in flight; big: a flash, not a spark */
typedef struct { float pos[3], reach, gain, on, dist; uint8_t rgb[3], used, seen, steady, shot, big, age, gone; } FxlFlame;
static FxlFlame s_fxl_flame[FXL_TRACK];
typedef struct { float pos[3], reach, col[3]; uint8_t flame, burst, bit; } FxlLight;   /* flame: its place in s_fxl_flame */
static FxlLight s_fxl_light[FXL_LIGHTS];         /* this frame's lights, from the last frame's flames */
typedef struct { TGfxMesh mesh; float mp[16]; TurokFxLightDraw d; uint32_t idx1, cull; uint8_t light; } FxlDraw;
static FxlDraw  s_fxl_draw[FXL_DRAWS];
static int      s_fxl_ndraw, s_fxl_cursor, s_fxl_stencil;
static unsigned s_fxl_stat_draws, s_fxl_stat_full;
static TGfxTex  s_fxl_tex[2];                    /* the falloff over the ground plan, and over the height */
const TurokFxLightDraw *g_turok_fx_light_cur;

/* (1 - r^2)^2 as a 32-texel disc and as a strip; their product is the light at a point. */
static int fxl_textures(void)
{
    const void *owner = s_cur_owner;
    uint8_t px[32 * 32 * 4];
    int k, x, y, c;
    if (s_fxl_tex[0] != TGFX_NULL && s_fxl_tex[1] != TGFX_NULL) return 1;
    s_cur_owner = NULL;                          /* not a level's texture */
    for (k = 0; k < 2; k++) {
        const int h = k ? 8 : 32;
        for (y = 0; y < h; y++) for (x = 0; x < 32; x++) {
            const int u = 2 * x - 31, v = k ? 0 : 2 * y - 31, q = 31 * 31 - u * u - v * v;    /* 31^2 (1 - r^2) */
            const int t = q > 0 ? (q * q / (31 * 31)) * 255 / (31 * 31) : 0;
            for (c = 0; c < 3; c++) px[(y * 32 + x) * 4 + c] = (uint8_t) t;
            px[(y * 32 + x) * 4 + 3] = 255;
        }
        if (s_fxl_tex[k] == TGFX_NULL) s_fxl_tex[k] = tgfx_tex_create(32, h, TGFX_TF_RGBA32, px, 0x66785f6c69676874ULL + (uint64_t) k);
    }
    s_cur_owner = owner;
    return s_fxl_tex[0] != TGFX_NULL && s_fxl_tex[1] != TGFX_NULL;
}

/* Lava, screens, signs: they shine by themselves. */
static int fxl_self_lit(uint16_t cc)
{
    switch (cc) {
        case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_FX_TOTRANSPARENT:
        case TGFX_CC_SELFILLUM_PSEUDO_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_LIT: case TGFX_CC_SELFILLUM_PSEUDO_LIT:
        case TGFX_CC_TRILERP_DECALRGB: case TGFX_CC_SELFILLUM_TEXTURE_PASS2: case TGFX_CC_SELFILLUM_SOLID_PASS2: return 1;
        default: return 0;
    }
}

/* A piece of the world that takes light and shadow: opaque, not an actor's (LIGHTING), not shining by itself. */
static int fxl_receives(const TGfxMaterial *mat)
{
    if (mat->key.render >= 32u || !((FXL_OPA_MASK >> mat->key.render) & 1u)) return 0;
    if ((mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN)) == TGFX_MF_LIGHTING && !(mat->key.flags & TGFX_MF_LITBAKED)) return 0;
    return !fxl_self_lit(mat->key.combine);
}

/* What the second draw of a piece adds to its matrix's clip z. Drawn at the share t nearer the eye a point keeps its
 * place on the screen; in clip space that is a constant on z, t / (1 - t) of the clip z at the eye. A blade h high hides
 * the ground behind it from an eye H over it, and that ground is H / (H - h) times as far: t = h / H takes the blades as
 * the ground behind them. `y` = the ground's height. */
static float fxl_pull(int over, float y)
{
    const float *P = g_turok_fx.proj, *e = g_turok_fx.eye;
    const float H = e[1] - y;
    const float t = !over ? FXL_EQUAL : (TURFX_LT(H, 3.0f * FXL_BLADE) ? 1.0f / 3.0f : FXL_BLADE / H);
    return (e[0] * P[2] + e[1] * P[6] + e[2] * P[10] + P[14]) * t / (1.0f - t);
}

/* For every opaque world piece staged while a light is on: is it within a light's reach? `grass` = it grows grass. */
static __attribute__((noinline)) void turok_fx_light_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv)
{
    const float *mn, *mx;
    float ctr[3], ext[3];
    TGfxMesh floor_;
    int i, k, l;
    if (!fxl_receives(mat) || tgfx_mesh_bounds(m, &mn, &mx) <= 0) return;
    for (i = 0; i < 3; i++) {
        ctr[i] = mv[12 + i]; ext[i] = 0.0f;
        for (k = 0; k < 3; k++) {
            ctr[i] += 0.5f * (mn[k] + mx[k]) * mv[4 * k + i];
            ext[i] += 0.5f * (mx[k] - mn[k]) * __builtin_fabsf(mv[4 * k + i]);
        }
    }
    floor_ = g_cfg_fx_grass ? turok_fx_grass_floor(m, mv) : TGFX_NULL;   /* the piece's sides would show through its neighbours */
    for (l = 0; l < s_fxl_nlight; l++) {
        const FxlLight *L = &s_fxl_light[l];
        const float ir = 0.5f / L->reach;
        float d2 = 0.0f;
        FxlDraw *d;
        for (i = 0; i < 3; i++) {
            const float o = __builtin_fabsf(L->pos[i] - ctr[i]) - ext[i];
            if (TURFX_LT(0.0f, o)) d2 += o * o;
        }
        if (!TURFX_LT(d2, L->reach * L->reach)) continue;
        if (s_fxl_ndraw >= FXL_LIT) { s_fxl_stat_full++; return; }
        d = &s_fxl_draw[s_fxl_ndraw++];
        d->mesh = m; d->light = (uint8_t) l;
        d->cull = mat->key.flags & TGFX_MF_CULL_BACK;
        memcpy(d->mp, mp, sizeof d->mp);
        memset(&d->d, 0, sizeof d->d);
        d->d.bit = L->bit; d->idx1 = 0;
        /* object space -> the light's box, 0..1 across: x and z on the disc, y on the strip. The rows are the grass
         * program's (turok_fx.h): its height ramp is 0.8 + h / 35, undone here. */
        for (k = 0; k < 3; k++) {
            d->d.fx[2][k] = mv[4 * k] * ir;
            d->d.fx[3][k] = mv[4 * k + 2] * ir;
            d->d.fx[4][k] = mv[4 * k + 1] * ir * 35.0f;
        }
        d->d.fx[2][3] = 0.5f + (mv[12] - L->pos[0]) * ir;
        d->d.fx[3][3] = 0.5f + (mv[14] - L->pos[2]) * ir;
        d->d.fx[4][3] = (0.5f - 0.8f + (mv[13] - L->pos[1]) * ir) * 35.0f;
        d->d.fx[1][3] = 1.0f;                    /* the vertex colour plays no part */
        d->mp[14] += fxl_pull(0, 0.0f);
        if (floor_ != TGFX_NULL && s_fxl_ndraw < FXL_LIT) {      /* once more, over the blades */
            FxlDraw *o = &s_fxl_draw[s_fxl_ndraw++];
            *o = *d;
            o->mesh = floor_; o->d.over = 1;
            memcpy(o->mp, mp, sizeof o->mp);
            o->mp[14] += fxl_pull(1, ctr[1]);
        }
    }
}

/* scene.c, after the world and its grass: the lit pieces. */
void turok_fx_stage_lights(void)
{
    TGfxMaterial m;
    TGfxDrawState st;
    int i, k;
    s_fxl_closed = 1;
    if (!s_fxl_ndraw || !fxl_textures()) { s_fxl_ndraw = 0; return; }
    memset(&m, 0, sizeof m);
    m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
    m.key.render  = (uint16_t) TGFX_RM_FX_LIGHT;
    m.tex = s_fxl_tex[0]; m.tex1 = s_fxl_tex[1];
    m.prim[3] = m.env[0] = m.env[1] = m.env[2] = m.env[3] = 255;
    m.tex_scale_s = m.tex_scale_t = 1.0f;
    st = *tgfx_drawstate_get_frame();
    st.gf = 0; st.df = 0; st.cy2 = 0;
    st.dt = 1; st.du = 0; st.dc = 1; st.dsp = 0;
    st.zm = (uint8_t) TGFX_ZMODE_INTER;          /* equal depths pass */
    for (i = 0; i < s_fxl_ndraw; i++) {
        FxlDraw *d = &s_fxl_draw[i];
        m.key.flags = d->cull | TGFX_MF_GLOWLIGHT | TGFX_MF_TEX1 | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T | TGFX_MF_NO_MIP;
        for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * s_fxl_light[d->light].col[k]);
        d->idx1 = turok_fx_stage_mesh_mp(d->mesh, &m, &st, d->mp);
        s_fxl_stat_draws += d->idx1 != 0;
    }
}

/* A level is loaded (09_sunlight.inc's level hook): its flames are not the last one's. */
static void turok_fx_light_level(void) { s_fxl_nlight = 0; memset(s_fxl_flame, 0, sizeof s_fxl_flame); }

/* The game draws no flame off the screen, so one that is missing there may still burn. */
static int fxl_on_screen(const float p[3])
{
    const float *P = g_turok_fx.proj;
    const float cx = p[0] * P[0] + p[1] * P[4] + p[2] * P[8] + P[12], cy = p[0] * P[1] + p[1] * P[5] + p[2] * P[9] + P[13];
    const float cw = 0.9f * (p[0] * P[3] + p[1] * P[7] + p[2] * P[11] + P[15]);
    return TURFX_LT(0.0f, cw) && TURFX_LT(__builtin_fabsf(cx), cw) && TURFX_LT(__builtin_fabsf(cy), cw);
}

/* This frame's flames, followed from the last one: a torch keeps one light through its sparks and puffs and burns on
 * where nobody looks; a burst is there at once and gone as fast. */
static void fxl_follow(void)
{
    const TurokFxSource *src;
    const float *e = g_turok_fx.eye;
    int n = turok_fx_sources(&src), i, j, k;
    for (j = 0; j < FXL_TRACK; j++) s_fxl_flame[j].seen = 0;
    for (i = 0; i < n; i++) {
        const TurokFxSource *s = &src[i];
        const int torch = (s->kinds & TURFX_SRC_TORCH) != 0;
        int big;
        FxlFlame *f = NULL;
        float r, best = FXL_SAME * FXL_SAME, ease;
        if (!(s->kinds & TURFX_SRC_LIGHT) || TURFX_LT(FXL_FAR * FXL_FAR, s->dist2)) continue;
        r = FXL_REACH * s->radius;
        big = TURFX_LT(FXL_REACH_MIN, r);
        for (j = 0; j < FXL_TRACK; j++) {
            FxlFlame *g = &s_fxl_flame[j];
            const float dx = g->pos[0] - s->pos[0], dy = g->pos[1] - s->pos[1], dz = g->pos[2] - s->pos[2], d2 = dx * dx + dy * dy + dz * dz;
            if (g->used && (g->steady || (!torch && big == g->big)) && TURFX_LT(d2, best)) { best = d2; f = g; }   /* a flash is no spark's */
        }
        if (f && f->seen) continue;              /* more of the same flame; the nearest source spoke for it */
        if (TURFX_LT(r, FXL_REACH_MIN)) r = FXL_REACH_MIN;
        if (TURFX_LT(FXL_REACH_MAX, r)) r = FXL_REACH_MAX;
        if (!f) {
            for (j = 0; j < FXL_TRACK && s_fxl_flame[j].used; j++) {}
            for (k = 0; k < FXL_TRACK && j == FXL_TRACK; k++)            /* full: a burst that is over makes room, a spark for a flash */
                if (!s_fxl_flame[k].steady && (!s_fxl_flame[k].seen || (big && !s_fxl_flame[k].big))) j = k;
            if (j == FXL_TRACK) continue;
            f = &s_fxl_flame[j];
            memset(f, 0, sizeof *f);
            memcpy(f->pos, s->pos, sizeof f->pos);
            f->reach = r; f->used = 1; f->steady = (uint8_t) torch;
        }
        f->seen = 1; f->gone = 0; f->shot = (s->kinds & TURFX_SRC_SHOT) != 0; f->big = (uint8_t) big;
        ease = f->steady ? 0.15f : 1.0f;         /* a torch's sparks wander: its light does not */
        for (k = 0; k < 3; k++) f->pos[k] += (s->pos[k] - f->pos[k]) * ease;
        f->reach += (r - f->reach) * (f->steady ? 0.1f : 0.5f);
        memcpy(f->rgb, s->rgb, sizeof f->rgb);
        f->gain = f->steady ? f->gain + (1.0f - f->gain) * 0.2f : 1.0f;
        if (!f->steady && !f->shot && f->age < 255 && ++f->age >= FXL_STEADY && f->big) f->steady = 1;   /* a spark never is */
    }
    for (j = 0; j < FXL_TRACK; j++) {
        FxlFlame *f = &s_fxl_flame[j];
        float dx, dy, dz;
        if (!f->used) continue;
        dx = f->pos[0] - e[0]; dy = f->pos[1] - e[1]; dz = f->pos[2] - e[2];
        f->dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (f->seen) continue;
        if (!f->steady) f->gain *= 0.55f;
        else if (TURFX_LT(FXL_FAR, f->dist)) f->gain = 0.0f;                         /* its light ended there */
        else if (fxl_on_screen(f->pos) && (f->gone >= FXL_GAP || ++f->gone >= FXL_GAP)) f->gain *= 0.8f;   /* it went out */
        if (TURFX_LT(f->gain, 0.02f)) f->used = 0;
    }
}

/* Which of two bursts lights: one that burns over one that fades out, a flash over a spark (an energy shot leaves a trail of
 * sparks that hang in the air, all of them nearer than the wall it hits). Of flashes an impact over a shot in flight, the
 * newer, the nearer; of sparks the nearer. */
static int fxl_before(const FxlFlame *a, const FxlFlame *b)
{
    if (a->seen != b->seen) return a->seen;
    if (a->big != b->big) return a->big;
    if (a->big && a->shot != b->shot) return b->shot;
    if (a->big && a->age != b->age) return a->age < b->age;
    return TURFX_LT(a->dist, b->dist);
}

static void fxl_light(const FxlFlame *f)
{
    static const uint8_t bit[FXL_LIGHTS] = { 2, 4, 8, 32 };      /* the stencil's bit 0 is the sun probe's, 16 the shadows' */
    const int top = f->rgb[0] > f->rgb[1] ? (f->rgb[0] > f->rgb[2] ? f->rgb[0] : f->rgb[2]) : (f->rgb[1] > f->rgb[2] ? f->rgb[1] : f->rgb[2]);
    FxlLight *L = &s_fxl_light[s_fxl_nlight];
    float w;
    const float g = f->gain * f->on * fxr_clamp01((FXL_FAR - f->dist) * (1.0f / (FXL_FAR - FXL_NEAR))) * (1.0f - turok_fx_fog_at(f->pos, &w));
    int k;
    if (!TURFX_LT(0.02f, g) || top < 1) return;
    memcpy(L->pos, f->pos, sizeof L->pos); L->reach = f->reach; L->flame = (uint8_t) (f - s_fxl_flame); L->burst = !f->steady;
    L->bit = bit[s_fxl_nlight++];
    for (k = 0; k < 3; k++) L->col[k] = g * (FXL_WHITE + (1.0f - FXL_WHITE) * (float) f->rgb[k] / (float) top);
}

/* Who lights the next frame: the nearest torches, each easing into its place and out of it, then the bursts. A torch's place
 * is given up only for a clearly nearer flame, and taken only when one is free: no light jumps, none swings to another. */
static void fxl_choose(void)
{
    const float *e = g_turok_fx.eye, *fwd = g_turok_fx.fwd;
    int pick[FXL_STEADY_MAX + 1], burst[FXL_LIGHTS + 1], np = 0, nb = 0, held = 0, i, j;
    for (j = 0; j < FXL_TRACK; j++) {
        FxlFlame *f = &s_fxl_flame[j];
        const float ahead = (f->pos[0] - e[0]) * fwd[0] + (f->pos[1] - e[1]) * fwd[1] + (f->pos[2] - e[2]) * fwd[2];
        if (!f->used) { f->on = 0.0f; continue; }
        if (TURFX_LT(0.0f, f->on)) f->dist *= 0.8f;
        if (!f->steady) {
            for (i = nb; i > 0 && fxl_before(f, &s_fxl_flame[burst[i - 1]]); i--) burst[i] = burst[i - 1];
            if (i < FXL_LIGHTS) { burst[i] = j; if (nb < FXL_LIGHTS) nb++; }
            continue;
        }
        held += TURFX_LT(0.0f, f->on);
        if (TURFX_LT(ahead, -f->reach)) continue;                /* nothing it lights is in view */
        for (i = np; i > 0 && TURFX_LT(f->dist, s_fxl_flame[pick[i - 1]].dist); i--) pick[i] = pick[i - 1];
        if (i < FXL_STEADY_MAX) { pick[i] = j; if (np < FXL_STEADY_MAX) np++; }
    }
    s_fxl_nlight = 0;
    for (j = 0; j < FXL_TRACK; j++) {
        FxlFlame *f = &s_fxl_flame[j];
        const float dist = TURFX_LT(0.0f, f->on) ? f->dist * 1.25f : f->dist;
        int in = 0;
        if (!f->used) continue;
        f->dist = dist;
        if (!f->steady) { f->on = 0.0f; continue; }
        for (i = 0; i < np; i++) in |= pick[i] == j;
        if (in && !TURFX_LT(0.0f, f->on)) in = held++ < FXL_STEADY_MAX;
        f->on = in ? (TURFX_LT(f->on + FXL_EASE, 1.0f) ? f->on + FXL_EASE : 1.0f) : f->on - FXL_EASE;
        if (TURFX_LT(0.0f, f->on)) fxl_light(f); else f->on = 0.0f;
    }
    for (i = 0; i < nb && s_fxl_nlight < FXL_LIGHTS; i++) {
        FxlFlame *f = &s_fxl_flame[burst[i]];
        if (i && !f->big) break;                 /* sparks: one light at most, and none beside a flash */
        f->on = 1.0f;
        fxl_light(f);
    }
}

/* At the overlay point: the next frame's lights. */
static __attribute__((noinline)) void turok_fx_light_update(void)
{
    turok_fx_view_now();
    fxl_follow();
    fxl_choose();
}

/* Replay: the entry of light record idx1 (records and entries are both in stream order). */
static __attribute__((noinline)) void turok_fx_light_replay(uint32_t idx1)
{
    while (s_fxl_cursor < s_fxl_ndraw && s_fxl_draw[s_fxl_cursor].idx1 != idx1) s_fxl_cursor++;
    g_turok_fx_light_cur = NULL;
    if (s_fxl_cursor < s_fxl_ndraw) {
        g_turok_fx_light_cur = &s_fxl_draw[s_fxl_cursor].d;
    }
}
int turok_fx_grass_marks(void) { return (g_cfg_fx_glow && g_cfg_fx_lights) || g_cfg_fx_shadows >= 2; }
#if !defined(PLATFORM_3DS)
int turok_fx_stencil_first(void) { const int first = !s_fxl_stencil; s_fxl_stencil = 1; return first; }
#endif
static void turok_fx_light_end_frame(void)
{
    s_fxl_ndraw = 0; s_fxl_cursor = 0; s_fxl_stencil = 0; s_fxl_closed = 0; g_turok_fx_light_cur = NULL;
    if (!(g_cfg_fx_glow && g_cfg_fx_lights) && s_fxl_nlight) turok_fx_light_level();
}
