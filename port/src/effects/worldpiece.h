/* worldpiece.h -- a piece of the world drawn once more with a picture laid over it (fx_worldpiece.c): what the flames' light (fx_lights.c) and the
 * shaped shadows (fx_shadows.c) share. */
#ifndef WORLDPIECE_H
#define WORLDPIECE_H
#include "fx.h"

typedef struct { TGfxMesh mesh; float mp[16]; TurokFxLightDraw d; uint32_t cull; uint8_t light; } FxPiece;
#define FX_PIECE_BLADE 14.0f        /* the blades' height (the tallest shell) */
#define FX_PIECE_FLAGS (TGFX_MF_GLOWLIGHT | TGFX_MF_TEX1 | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T | TGFX_MF_NO_MIP)
float    fx_piece_pull(int over, float y);
FxPiece *fx_piece_add(TGfxMesh mesh, const float *mp, uint32_t cull, int max);
uint32_t fx_piece_stage(const FxPiece *d, const TGfxMaterial *m, const TGfxDrawState *st);
FxPiece *fx_pieces(int *n);                                           /* the frame's table */
int      fx_piece_room(void);                                         /* it takes one more */
void     turok_fx_piece_use(int i);                                    /* the replay reaches a piece's record */
void     turok_fx_piece_end_frame(void);

#define FX_PIECE_OPAQUE   ((1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_INTER_RA) \
                        | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_AA) | (1u << TGFX_RM_FOG_SHADE_A_OPA_SURF_RA))

/* Lava, screens, signs: they shine by themselves. */
static inline int fx_piece_shines(uint16_t cc)
{
    switch (cc) {
        case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_FX_TOTRANSPARENT:
        case TGFX_CC_SELFILLUM_PSEUDO_PASS2: case TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_LIT: case TGFX_CC_SELFILLUM_PSEUDO_LIT:
        case TGFX_CC_TRILERP_DECALRGB: case TGFX_CC_SELFILLUM_TEXTURE_PASS2: case TGFX_CC_SELFILLUM_SOLID_PASS2: return 1;
        default: return 0;
    }
}

/* Asked for every world draw while flames or shadows want pieces. A piece that takes light and shadow: opaque, not an actor's (LIGHTING), not shining by itself. */
static inline int fx_piece_receives(const TGfxMaterial *mat)
{
    if (mat->key.render >= 32u || !((FX_PIECE_OPAQUE >> mat->key.render) & 1u)) return 0;
    if ((mat->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN)) == TGFX_MF_LIGHTING && !(mat->key.flags & TGFX_MF_LITBAKED)) return 0;
    return !fx_piece_shines(mat->key.combine);
}

#endif /* WORLDPIECE_H */
