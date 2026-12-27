/* fx_worldpiece.c -- A piece of the world drawn a second time with a picture laid over it: a flame's light (fx_lights) or an enemy's shadow
 * (fx_shadows). Which pieces take one, and the table of the frame's draws. */
#include "worldpiece.h"

#if defined(PLATFORM_3DS)
#define FX_PIECE_EQUAL      0.0f         /* the same vertices through the same program: the depths are equal */
#else
#define FX_PIECE_EQUAL      0.002f       /* the PC projects the world's pieces on the CPU: they differ in the last bits */
#endif

static struct {
    FxPiece draw[TURFX_LIGHT_MAX];
    int     n;
    int     stencil;                  /* the frame has used the stencil (OpenGL clears it at the first use) */
} s_piece;

/* What the second draw of a piece adds to its matrix's clip z. Drawn at the share t nearer the eye a point keeps its
 * place on the screen; in clip space that is a constant on z, t / (1 - t) of the clip z at the eye. A blade h high hides
 * the ground behind it from an eye H over it, and that ground is H / (H - h) times as far: t = h / H takes the blades as
 * the ground behind them. `y` = the ground's height. */
float fx_piece_pull(int over, float y)
{
    const float *P = g_turok_fx.proj, *e = g_turok_fx.eye;
    const float H = e[1] - y;
    const float t = !over ? FX_PIECE_EQUAL : (TURFX_LT(H, 3.0f * FX_PIECE_BLADE) ? 1.0f / 3.0f : FX_PIECE_BLADE / H);
    return (e[0] * P[2] + e[1] * P[6] + e[2] * P[10] + P[14]) * t / (1.0f - t);
}

/* One more piece to draw, its rows to be filled in; NULL = there are `max` already. */
FxPiece *fx_piece_add(TGfxMesh mesh, const float *mp, uint32_t cull, int max)
{
    FxPiece *d;
    if (s_piece.n >= max) return NULL;
    d = &s_piece.draw[s_piece.n++];
    memset(&d->d, 0, sizeof d->d);
    d->mesh = mesh; d->cull = cull;
    d->d.fx[1][3] = 1.0f;                    /* the vertex colour plays no part */
    memcpy(d->mp, mp, sizeof d->mp);
    return d;
}

/* Stages it; returns its record, 0 = no room. */
uint32_t fx_piece_stage(const FxPiece *d, const TGfxMaterial *m, const TGfxDrawState *st)
{
    return turok_fx_stage_mesh_mp(d->mesh, m, st, d->mp, (int) (d - s_piece.draw));
}
int turok_fx_grass_marks(void) { return (g_cfg_fx_glow && g_cfg_fx_lights) || g_cfg_fx_shadows >= 2; }
#if !defined(PLATFORM_3DS)
int turok_fx_stencil_first(void) { const int first = !s_piece.stencil; s_piece.stencil = 1; return first; }
#endif
void turok_fx_piece_end_frame(void) { s_piece.n = 0; s_piece.stencil = 0; }
void turok_fx_piece_use(int i) { g_turok_fx_light_cur = &s_piece.draw[i].d; }
FxPiece *fx_pieces(int *n) { *n = s_piece.n; return s_piece.draw; }
int fx_piece_room(void) { return s_piece.n < TURFX_LIGHT_MAX; }
