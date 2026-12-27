/* === fx_worldpiece.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * A piece of the world drawn a second time with a picture laid over it: a flame's light (fx_lights) or an enemy's shadow
 * (fx_shadows). Which pieces take one, and the table of the frame's draws.
 * Not a header; the include order in the host file is load-bearing. */

#define FX_PIECE_BLADE      14.0f        /* the blades' height (the tallest shell) */
#define FX_PIECE_OPAQUE   ((1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_RA) \
                        | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_RA))

#if defined(PLATFORM_3DS)
#define FX_PIECE_EQUAL      0.0f         /* the same vertices through the same program: the depths are equal */
#else
#define FX_PIECE_EQUAL      0.002f       /* the PC projects the world's pieces on the CPU: they differ in the last bits */
#endif

typedef struct { TGfxMesh mesh; float mp[16]; TurokFxLightDraw d; uint32_t idx1, cull; uint8_t light; } FxPiece;
static struct {
    FxPiece draw[TURFX_LIGHT_MAX];
    int     n, cursor;
    int     stencil;                  /* the frame has used the stencil (OpenGL clears it at the first use) */
} s_piece;
#define FX_PIECE_FLAGS (TGFX_MF_GLOWLIGHT | TGFX_MF_TEX1 | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T | TGFX_MF_NO_MIP)
const TurokFxLightDraw *g_turok_fx_light_cur;

/* Lava, screens, signs: they shine by themselves. */
static int fx_piece_shines(uint16_t cc)
{
    switch (cc) {
        case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_FX_TOTRANSPARENT:
        case TGFX_CC_SELFILLUM_PSEUDO_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_LIT: case TGFX_CC_SELFILLUM_PSEUDO_LIT:
        case TGFX_CC_TRILERP_DECALRGB: case TGFX_CC_SELFILLUM_TEXTURE_PASS2: case TGFX_CC_SELFILLUM_SOLID_PASS2: return 1;
        default: return 0;
    }
}

/* A piece of the world that takes light and shadow: opaque, not an actor's (LIGHTING), not shining by itself. */
static int fx_piece_receives(const TGfxMaterial *mat)
{
    if (mat->key.render >= 32u || !((FX_PIECE_OPAQUE >> mat->key.render) & 1u)) return 0;
    if ((mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN)) == TGFX_MF_LIGHTING && !(mat->key.flags & TGFX_MF_LITBAKED)) return 0;
    return !fx_piece_shines(mat->key.combine);
}

/* What the second draw of a piece adds to its matrix's clip z. Drawn at the share t nearer the eye a point keeps its
 * place on the screen; in clip space that is a constant on z, t / (1 - t) of the clip z at the eye. A blade h high hides
 * the ground behind it from an eye H over it, and that ground is H / (H - h) times as far: t = h / H takes the blades as
 * the ground behind them. `y` = the ground's height. */
static float fx_piece_pull(int over, float y)
{
    const float *P = g_turok_fx.proj, *e = g_turok_fx.eye;
    const float H = e[1] - y;
    const float t = !over ? FX_PIECE_EQUAL : (TURFX_LT(H, 3.0f * FX_PIECE_BLADE) ? 1.0f / 3.0f : FX_PIECE_BLADE / H);
    return (e[0] * P[2] + e[1] * P[6] + e[2] * P[10] + P[14]) * t / (1.0f - t);
}

/* One more piece to draw, its rows to be filled in; NULL = there are `max` already. */
static FxPiece *fx_piece_add(TGfxMesh mesh, const float *mp, uint32_t cull, int max)
{
    FxPiece *d;
    if (s_piece.n >= max) return NULL;
    d = &s_piece.draw[s_piece.n++];
    memset(&d->d, 0, sizeof d->d);
    d->mesh = mesh; d->cull = cull; d->idx1 = 0;
    d->d.fx[1][3] = 1.0f;                    /* the vertex colour plays no part */
    memcpy(d->mp, mp, sizeof d->mp);
    return d;
}

/* Replay: the entry of light record idx1 (records and entries are both in stream order). */
static __attribute__((noinline)) void turok_fx_light_replay(uint32_t idx1)
{
    while (s_piece.cursor < s_piece.n && s_piece.draw[s_piece.cursor].idx1 != idx1) s_piece.cursor++;
    g_turok_fx_light_cur = NULL;
    if (s_piece.cursor < s_piece.n) {
        g_turok_fx_light_cur = &s_piece.draw[s_piece.cursor].d;
    }
}
int turok_fx_grass_marks(void) { return (g_cfg_fx_glow && g_cfg_fx_lights) || g_cfg_fx_shadows >= 2; }
#if !defined(PLATFORM_3DS)
int turok_fx_stencil_first(void) { const int first = !s_piece.stencil; s_piece.stencil = 1; return first; }
#endif
static void turok_fx_piece_end_frame(void) { s_piece.n = 0; s_piece.cursor = 0; s_piece.stencil = 0; g_turok_fx_light_cur = NULL; }
