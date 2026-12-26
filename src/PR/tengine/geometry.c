// geometry.c
//

#include "stdafx.h"

#include "tengine.h"
#include "geometry.h"
#include "romstruc.h"
#include "cartdir.h"
#include "matdefs.h"
#include "textload.h"
#include "shadowt.h"
#include "dlists.h"
#include "tmove.h"

#include "turok_gfx.h"
#include "turok_german.h"
#include "turok_fx.h"       /* fx_sunlight: the render copy of a PRELIT section */
extern void *malloc(size_t);
extern void *calloc(size_t, size_t);
extern int   atoi(const char *);
extern void  free(void *);
/* TGfxCombine and TGfxRender have the values of geometry.h's mode numbers, so a material takes
 * current_combine_mode and current_render_mode as they are. */
_Static_assert((int) TGFX_CC_BLACK_PRIMALPHA_PASS2 == G_CC_ROB_BLACK_PRIMALPHA__G_CC_PASS2,
               "TGFX_CC enum drift vs geometry.h combine modes");
_Static_assert((int) TGFX_CC_MODULATERGBA == G_CC_MODULATERGBA__G_CC_MODULATERGBA,
               "TGFX_CC S10 ids vs geometry.h combine modes");
_Static_assert((int) TGFX_RM_PASS_CLD_SURF_2D == G_RM_PASS__G_RM_CLD_SURF2,
               "TGFX_RM enum drift vs geometry.h render modes");
_Static_assert(G_MTX_PROJECTION == 0x01 && G_MTX_LOAD == 0x02 && G_MTX_PUSH == 0x04,
               "the matrix flags of port/src/common/03_matrix_light.inc");

#include "debug.h"
#include "turok_hwinstr.h"
#include "qa_dev.h"

// globals
DWORD			current_combine_mode ;
DWORD			current_render_mode ;

BOOL			draw_transparent_geometry = TRUE ;
BOOL			draw_intersect_geometry = TRUE ;

DWORD			fx_mode = FXMODE_NONE;

/* Discard nearly transparent texels (alpha under 8/256): on for a MATERIAL_MASK section, but never under an
 * object effect. Not the section flag itself: an effect's fading surface would lose those texels. Part of
 * what a retained section was built from. */
static int		s_dl_ac_thresh = 0;
float			fx_color[5] = { 255, 255, 255, 255, 255 };

/* The two colours of the section in flight: the cart's, replaced by the object effect where there is one
 * (melt, freeze, glare, regeneration, portal: CGameObjectInstance__PreDraw sets fx_mode and fx_color).
 * Recorded where the decision is made, so the material cannot say anything else. */
static BYTE s_turokSecPrim[4] = { 255, 255, 255, 255 };
static BYTE s_turokSecEnv[4]  = {   0,   0,   0, 255 };
#define TUROK_SEC_RESET(ps)	(														\
		s_turokSecPrim[0] = (BYTE) (ps)->m_Color[0],								\
		s_turokSecPrim[1] = (BYTE) (ps)->m_Color[1],								\
		s_turokSecPrim[2] = (BYTE) (ps)->m_Color[2],								\
		s_turokSecPrim[3] = (BYTE) (ps)->m_Color[3],								\
		s_turokSecEnv[0]  = (BYTE) (ps)->m_BlackColor[0],							\
		s_turokSecEnv[1]  = (BYTE) (ps)->m_BlackColor[1],							\
		s_turokSecEnv[2]  = (BYTE) (ps)->m_BlackColor[2],							\
		s_turokSecEnv[3]  = (BYTE) (ps)->m_Color[3] )

static void turokRecordPrimColor(float r, float g, float b, float a)
{
	s_turokSecPrim[0] = (BYTE) r; s_turokSecPrim[1] = (BYTE) g;
	s_turokSecPrim[2] = (BYTE) b; s_turokSecPrim[3] = (BYTE) a;
}
static void turokRecordEnvColor(float r, float g, float b, float a)
{
	s_turokSecEnv[0] = (BYTE) r; s_turokSecEnv[1] = (BYTE) g;
	s_turokSecEnv[2] = (BYTE) b; s_turokSecEnv[3] = (BYTE) a;
}

// CGeometry implementation
/////////////////////////////////////////////////////////////////////////////

void	CGeometry__DrawSection(CGeometry *pThis, Gfx **ppDLP, CIndexedSet *pisSection, CCartCache *pCache, BOOL Inter, int nFrame);
static void CGeometry__DrawSectionSlow(CGeometry *pThis, Gfx **ppDLP, CIndexedSet *pisSection, CCartCache *pCache, BOOL Inter, int nFrame);

// callbacks
void	CGeometry__Decompress(CGeometry *pThis, CCacheEntry **ppceTarget);

/////////////////////////////////////////////////////////////////////////////
void CGeometry__ResetDrawModes(void)
{
	current_render_mode = -1 ;
	current_combine_mode = -1 ;
}

/* fx_mode belongs to one actor: PreDraw sets it, PostDraw clears it. An actor whose animation goes away in the
 * middle of its draw never reaches PostDraw, and its effect would then colour the world. Called where a frame
 * starts and before the HUD, never from CGeometry__ResetDrawModes: DrawShadow calls that one between an actor's
 * PreDraw and his body, and every melt, freeze and teleport fade was lost there. */
void CGeometry__ResetEffect(void)
{
	fx_mode = FXMODE_NONE;
	fx_color[0] = fx_color[1] = fx_color[2] = fx_color[3] = fx_color[4] = 255;
}

/* The render mode word of the last CGeometry__SetRenderMode: a staged draw takes its depth and blend state
 * from it. */
static uint32_t s_native_staged_rm;

/////////////////////////////////////////////////////////////////////////////
void CGeometry__SetCombineMode(Gfx **ppDLP, DWORD mode)
{
	current_combine_mode = mode;
}

/////////////////////////////////////////////////////////////////////////////
void CGeometry__SetRenderMode(Gfx **ppDLP, DWORD mode)
{
	BOOL		quack = (GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE) != 0;	/* no translucent surfaces */
	uint32_t	word;

	current_render_mode = mode;

	switch (mode)
	{
		case G_RM_PASS__G_RM_AA_ZB_XLU_SURF2:
			word = G_RM_PASS | G_RM_AA_ZB_XLU_SURF2; break;
		case G_RM_FOG_SHADE_A__G_RM_AA_ZB_XLU_SURF2:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_AA_ZB_XLU_SURF2); break;
		case G_RM_PASS__G_RM_ZB_XLU_SURF2:
			word = G_RM_PASS | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_ZB_XLU_SURF2); break;
		case G_RM_PASS__G_RM_ZB_CLD_SURF2:
			word = G_RM_PASS | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_ZB_CLD_SURF2); break;
		case G_RM_FOG_SHADE_A__G_RM_AA_ZB_XLU_DECAL2:
			word = G_RM_FOG_SHADE_A | G_RM_AA_ZB_XLU_DECAL2; break;
		case G_RM_FOG_SHADE_A__RM_AA_ZB_XLU_SURF_ZUPD:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : RM_AA_ZB_XLU_SURF_ZUPD(2)); break;
		case G_RM_FOG_SHADE_A__G_RM_AA_ZB_TEX_EDGE2:
			word = G_RM_FOG_SHADE_A | G_RM_AA_ZB_TEX_EDGE2; break;
		case G_RM_FOG_SHADE_A__G_RM_ZB_OPA_DECAL2:
			word = G_RM_FOG_SHADE_A | G_RM_ZB_OPA_DECAL2; break;
		case G_RM_FOG_SHADE_A__G_RM_AA_ZB_OPA_INTER2:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_AA_ZB_OPA_INTER2); break;
		case G_RM_FOG_SHADE_A__G_RM_RA_ZB_OPA_INTER2:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_RA_ZB_OPA_INTER2); break;
		case G_RM_FOG_SHADE_A__G_RM_AA_ZB_OPA_SURF2:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_AA_ZB_OPA_SURF2); break;
		case G_RM_FOG_SHADE_A__G_RM_RA_ZB_OPA_SURF2:
			word = G_RM_FOG_SHADE_A | (quack ? G_RM_ZB_OPA_SURF2 : G_RM_RA_ZB_OPA_SURF2); break;
		case G_RM_AA_ZB_XLU_INTER__G_RM_AA_ZB_XLU_INTER2:
			word = G_RM_AA_ZB_XLU_INTER | G_RM_AA_ZB_XLU_INTER2; break;
		case G_RM_ZB_CLD_SURF__G_RM_ZB_CLD_SURF2:
			word = G_RM_ZB_CLD_SURF | G_RM_ZB_CLD_SURF2; break;
		case G_RM_AA_ZB_XLU_SURF__G_RM_AA_ZB_XLU_SURF2:
			word = G_RM_AA_ZB_XLU_SURF | G_RM_AA_ZB_XLU_SURF2; break;
		case G_RM_ZB_XLU_DECAL__G_RM_ZB_XLU_DECAL2:
			word = G_RM_ZB_XLU_DECAL | G_RM_ZB_XLU_DECAL2; break;
		case RM_ROB_ZB_PCL_SURF_BLEND1__RM_ROB_ZB_PCL_SURF_BLEND2:
			word = RM_ROB_ZB_PCL_SURF_BLEND(1) | RM_ROB_ZB_PCL_SURF_BLEND(2); break;
		case G_RM_AA_ZB_TEX_EDGE__G_RM_AA_ZB_TEX_EDGE2:
			word = G_RM_AA_ZB_TEX_EDGE | G_RM_AA_ZB_TEX_EDGE2; break;
		case G_RM_AA_TEX_EDGE__G_RM_AA_TEX_EDGE2:
			word = G_RM_AA_TEX_EDGE | G_RM_AA_TEX_EDGE2; break;
		case G_RM_CLD_SURF__G_RM_CLD_SURF2:
			word = G_RM_CLD_SURF | G_RM_CLD_SURF2; break;
		case G_RM_NOOP__G_RM_NOOP2:
			word = G_RM_NOOP | G_RM_NOOP2; break;
		case G_RM_XLU_SURF__G_RM_XLU_SURF2:
			word = G_RM_XLU_SURF | G_RM_XLU_SURF2; break;
		case G_RM_VISCVG__G_RM_VISCVG2:
			word = G_RM_VISCVG | G_RM_VISCVG2; break;
		case G_RM_FOG_SHADE_A__G_RM_ZB_CLD_SURF2:
			word = G_RM_FOG_SHADE_A | G_RM_ZB_CLD_SURF2; break;
		case G_RM_FOG_SHADE_A__G_RM_ZB_XLU_DECAL2:
			word = G_RM_FOG_SHADE_A | G_RM_ZB_XLU_DECAL2; break;
		case G_RM_PASS__G_RM_XLU_SURF2:
			word = G_RM_PASS | G_RM_XLU_SURF2; break;
		case G_RM_PASS__G_RM_CLD_SURF2:
			word = G_RM_PASS | G_RM_CLD_SURF2; break;
		default:
			return;
	}
	s_native_staged_rm = word;
	turok_native_walk_render_mode(word);
}


/////////////////////////////////////////////////////////////////////////////
// The combiner selectors of every combine mode, built from the game's own G_CC_* macros by pasting their tokens
// as gDPSetCombineLERP does. Indexed by TGfxCombine.
#define TUROK_CC_ROW(p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,p10,p11,p12,p13,p14,p15)	\
	{	G_CCMUX_##p0, G_CCMUX_##p1, G_CCMUX_##p2,  G_CCMUX_##p3,	\
		G_ACMUX_##p4, G_ACMUX_##p5, G_ACMUX_##p6,  G_ACMUX_##p7,	\
		G_CCMUX_##p8, G_CCMUX_##p9, G_CCMUX_##p10, G_CCMUX_##p11,	\
		G_ACMUX_##p12, G_ACMUX_##p13, G_ACMUX_##p14, G_ACMUX_##p15 }
#define TUROK_CC(A, B)	TUROK_CC_ROW(A, B)
const unsigned char g_turok_cc_selectors[TGFX_CC_COUNT][16] =
{
	[G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_PASS2]				= TUROK_CC(G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA, G_CC_PASS2),
	[G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_FXMODE_TOTRANSPARENT]	= TUROK_CC(G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA, G_CC_FXMODE_TOTRANSPARENT),
	[G_CC_ROB_SELFILLUM_PSEUDO__G_CC_PASS2]							= TUROK_CC(G_CC_ROB_SELFILLUM_PSEUDO, G_CC_PASS2),
	[G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_ROB_LIGHTED2]		= TUROK_CC(G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA, G_CC_ROB_LIGHTED2),
	[G_CC_ROB_SELFILLUM_PSEUDO__G_CC_ROB_LIGHTED2]					= TUROK_CC(G_CC_ROB_SELFILLUM_PSEUDO, G_CC_ROB_LIGHTED2),
	[G_CC_TRILERP__G_CC_DECALRGB2]									= TUROK_CC(G_CC_TRILERP, G_CC_DECALRGB2),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_PASS2]						= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_PASS2),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOTRANSPARENT]			= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_FXMODE_TOTRANSPARENT),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOCOLOR]				= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_FXMODE_TOCOLOR),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_GLARE]					= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_FXMODE_GLARE),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT]	= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT),
	[G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOCOLORANDTRANSPARENT]		= TUROK_CC(G_CC_ROB_SELFILLUM_TEXTURE, G_CC_FXMODE_TOCOLORANDTRANSPARENT),
	[G_CC_TRILERP__G_CC_MODULATERGB2]								= TUROK_CC(G_CC_TRILERP, G_CC_MODULATERGB2),
	[G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_NONE]						= TUROK_CC(G_CC_ROB_LIGHTED_TEXTURE, G_CC_FXMODE_NONE),
	[G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOTRANSPARENT]				= TUROK_CC(G_CC_ROB_LIGHTED_TEXTURE, G_CC_FXMODE_TOTRANSPARENT),
	[G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOCOLOR]					= TUROK_CC(G_CC_ROB_LIGHTED_TEXTURE, G_CC_FXMODE_TOCOLOR),
	[G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT]	= TUROK_CC(G_CC_ROB_LIGHTED_TEXTURE, G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT),
	[G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOCOLORANDTRANSPARENT]		= TUROK_CC(G_CC_ROB_LIGHTED_TEXTURE, G_CC_FXMODE_TOCOLORANDTRANSPARENT),
	[G_CC_ROB_SELFILLUM_SOLID__G_CC_PASS2]							= TUROK_CC(G_CC_ROB_SELFILLUM_SOLID, G_CC_PASS2),
	[G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_NONE]						= TUROK_CC(G_CC_ROB_LIGHTED_SOLID, G_CC_FXMODE_NONE),
	[G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_TOTRANSPARENT]				= TUROK_CC(G_CC_ROB_LIGHTED_SOLID, G_CC_FXMODE_TOTRANSPARENT),
	[G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_TOCOLOR]					= TUROK_CC(G_CC_ROB_LIGHTED_SOLID, G_CC_FXMODE_TOCOLOR),
	[G_CC_ROB_SELFILLUM_SOLID__G_CC_FXMODE_GLARE]					= TUROK_CC(G_CC_ROB_SELFILLUM_SOLID, G_CC_FXMODE_GLARE),
	[G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT]		= TUROK_CC(G_CC_ROB_LIGHTED_SOLID, G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT),
	[G_CC_ROB_DECALRGBA_PRIMALPHA__G_CC_ROB_DECALRGBA_PRIMALPHA]		= TUROK_CC(G_CC_ROB_DECALRGBA_PRIMALPHA, G_CC_ROB_DECALRGBA_PRIMALPHA),
	[G_CC_PRIMITIVE__G_CC_PRIMITIVE]									= TUROK_CC(G_CC_PRIMITIVE, G_CC_PRIMITIVE),
	[G_CC_MULTIBIT_ALPHA__G_CC_PASS2]								= TUROK_CC(G_CC_MULTIBIT_ALPHA, G_CC_PASS2),
	[G_CC_16RGBA_4A__G_CC_PASS2]									= TUROK_CC(G_CC_16RGBA_4A, G_CC_PASS2),
	[G_CC_SHADE__G_CC_SHADE]										= TUROK_CC(G_CC_SHADE, G_CC_SHADE),
	[G_CC_ROB_PSEUDOCOLOR_PRIMALPHA__G_CC_ROB_PSEUDOCOLOR_PRIMALPHA]	= TUROK_CC(G_CC_ROB_PSEUDOCOLOR_PRIMALPHA, G_CC_ROB_PSEUDOCOLOR_PRIMALPHA),
	/* the original sets this mode and falls through to the next one: QUACK_ENV is the second half */
	[G_CC_ROB_QUACK_PRIM__G_CC_ROB_QUACK_PRIM]						= TUROK_CC(G_CC_ROB_QUACK_PRIM, G_CC_ROB_QUACK_ENV),
	[G_CC_ROB_QUACK_ENV__G_CC_ROB_QUACK_ENV]						= TUROK_CC(G_CC_ROB_QUACK_ENV, G_CC_ROB_QUACK_ENV),
	[G_CC_ROB_PSEUDOCOLOR_SHADEALPHA__G_CC_ROB_PSEUDOCOLOR_SHADEALPHA] = TUROK_CC(G_CC_ROB_PSEUDOCOLOR_SHADEALPHA, G_CC_ROB_PSEUDOCOLOR_SHADEALPHA),
	[G_CC_MODULATERGB__G_CC_MODULATERGB]								= TUROK_CC(G_CC_MODULATERGB, G_CC_MODULATERGB),
	[G_CC_ROB_BLACK_PRIMALPHA__G_CC_PASS2]							= TUROK_CC(G_CC_ROB_BLACK_PRIMALPHA, G_CC_PASS2),
	/* the HUD's one-texture form: texel times vertex colour, alpha too */
	[G_CC_MODULATERGBA__G_CC_MODULATERGBA]							= TUROK_CC(G_CC_MODULATERGBA, G_CC_MODULATERGBA),
};
#undef TUROK_CC
#undef TUROK_CC_ROW

void turokMaterialFromSection(CGameSection *pGameSect, CTextureInfo *pTexInfo, BOOL hasTexture,
                              BOOL Inter, TGfxMaterial *pOut)
{
	DWORD	matFlags = pGameSect->m_dwMatFlags;
	DWORD	flags = 0;
	int	i;

	(void) Inter;   /* Inter collapses in the HAL */
	/* A material is a semantic value, not caller stack residue. Zero the whole
	 * record first: fields this builder does not set (notably tex1) and the
	 * representation padding after prim_lod must never leak into a backend. */
	memset(pOut, 0, sizeof(*pOut));

	for (i = 0; i < 4; i++)
	{
		/* Captured at the emit sites: on the fx_mode path these are fx_color, not the cart's
		 * m_Color/m_BlackColor (see s_turokSecPrim). */
		pOut->prim[i] = s_turokSecPrim[i];
		pOut->env[i]  = s_turokSecEnv[i];
	}
	pOut->prim_lod = hasTexture ? (BYTE) pTexInfo->m_pFormat->m_Effect : 0;


	/* The cart's scale is the RSP's 16.16 factor for 10.5 texture coordinates; the renderer multiplies the
	 * raw coordinate once, so the 1/65536, the 1/32 and the texture size go into one number. */
	if (hasTexture && pTexInfo && pTexInfo->m_pFormat)
	{
		DWORD	multU = pGameSect->m_MultU,
				multV = pGameSect->m_MultV;
		float	texW = (float) (1 << pTexInfo->m_pFormat->m_WidthShift),
				texH = (float) (1 << pTexInfo->m_pFormat->m_HeightShift);

		/* a reflection map covers its texture once */
		if (pGameSect->m_dwMatFlags & MATERIAL_REFLECT_MAP)
		{
			multU = (1 << (6 + pTexInfo->m_pFormat->m_WidthShift));
			multV = (1 << (6 + pTexInfo->m_pFormat->m_HeightShift));
		}
		pOut->tex_scale_s = ((float) multU / 65536.0f) / 32.0f / texW;
		pOut->tex_scale_t = ((float) multV / 65536.0f) / 32.0f / texH;
		/* the factor alone: the N64 truncates coordinate * factor to an integer before anything else */
		pOut->tex_q_s = (float) multU / 65536.0f;
		pOut->tex_q_t = (float) multV / 65536.0f;
	}
	else
	{
		pOut->tex_scale_s = 0.0f;
		pOut->tex_scale_t = 0.0f;
		pOut->tex_q_s = 0.0f;
		pOut->tex_q_t = 0.0f;
	}
	pOut->tex = TGFX_NULL;

	pOut->key.combine = (uint16_t) current_combine_mode;
	pOut->key.render  = (uint16_t) current_render_mode;

	/* fog: DrawSection sets G_FOG unless the section folds fog into shade alpha */
	if (!(matFlags & MATERIAL_SHADE_ALPHA))
		flags |= TGFX_MF_FOG;

	/* back-face culling unless the section is double sided */
	if (!(matFlags & MATERIAL_TWO_SIDED))
		flags |= TGFX_MF_CULL_BACK;

	/* texture coordinate wrap / mirror */
	if (matFlags & MATERIAL_DECAL_TEXTURE)
		flags |= TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T;
	if (matFlags & MATERIAL_MIRROR_TEXTURE)
		flags |= TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T;

	if (s_dl_ac_thresh)
		flags |= TGFX_MF_ALPHA_MASK;

	/* reflection map -> texture coordinate generation + lighting */
	if (matFlags & MATERIAL_REFLECT_MAP)
		flags |= TGFX_MF_TEXGEN | TGFX_MF_LIGHTING;

	/* lighting: mirror DrawSection's geometry-mode condition exactly */
	if (	   (fx_mode == FXMODE_GLARE)
		|| (   !(matFlags & MATERIAL_SELF_ILLUMINATED)
			&& (   !(matFlags & MATERIAL_PRELIT)
				|| (   (GetApp()->m_Mode == MODE_GAME)
					&& (   (CTurokMovement.SpiritualTime > 0)
						|| (GetApp()->m_dwCheatFlags & CHEATFLAG_DISCO) ) ) ) ) )
	{
		flags |= TGFX_MF_LIGHTING;
		/* The light bake wrote the section's colours over its normals, so spirit mode lights colours. A component
		 * past 127 read as int8 turned negative: single bright triangles went dark. */
		if ((matFlags & MATERIAL_PRELIT) && fx_mode != FXMODE_GLARE)	/* the glare effect keeps its stock look */
			flags |= TGFX_MF_LITBAKED;
	}

	/* only a mip-mapped texture (MM16RGBA) samples its mip levels */
	if (!(hasTexture && pTexInfo && pTexInfo->m_pFormat
	      && pTexInfo->m_pFormat->m_Format == TEXTURE_FORMAT_MM16RGBA))
		flags |= TGFX_MF_NO_MIP;

	pOut->key.flags = flags;
}



/////////////////////////////////////////////////////////////////////////////
/* ============================================================================
 * The retained world.
 *
 * What a static instance stages is the same from frame to frame, except for matrix, lights and fog, which the stage
 * call takes from the frame. So the first draw of an instance keeps what its sections staged (mesh and material) and
 * which cart cache entries it touched; the next draws stage that again and skip CGeometry__DrawPart, the cart
 * requests, the texture loader and the material. What is kept is the slow path's own output.
 *
 * A replay checks, and falls back to the slow path (which captures again) when one of these fails:
 *   - RetKey: everything a section's material reads: geometry version and flags, object index address, model and
 *     texture, mode and pause, spirit time, cheats, draw_transparent_geometry, draw_intersect_geometry;
 *   - no object effect (fx_mode);
 *   - every cart cache entry is still allocated, unpacked, in the hash table and at the same ROM address. They are
 *     then aged in the slow path's order, so the order of eviction, which is game state, does not change;
 *   - mesh and texture still have their content hash, and the image is on the GPU (tgfx_tex_alive).
 * Never kept (vol 1): more than RET_SECTS sections, an animated texture, a reflection map. Not kept this time
 * (vol 2): a section that staged nothing, or a missing entry. A level change zeroes m_tgfxRetain.
 * The state the slow path leaves behind (modes, colours, current texture) is put back from the capture.
 * ==========================================================================*/
#define RET_SECTS	10
#define RET_SLOTS	256
#define RET_GEOM_MASK	(G_SHADE | G_SHADING_SMOOTH | G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN | G_FOG)

typedef struct {
	DWORD		flags, cheat, addr, mode, pause, spirit, transparent, intersect;
	int			model, texture;
} RetKey;
/* The key is compared word by word: every member has four bytes, so there is no padding. */
_Static_assert(sizeof(DWORD) == 4 && sizeof(int) == 4, "RetKey word compare assumes 4-byte fields");
_Static_assert(sizeof(RetKey) == 10 * sizeof(DWORD), "RetKey must stay padding-free for the word compare");
typedef struct {
	TGfxMesh	mesh;
	TGfxTex		tex;
	uint64_t	mesh_hash, tex_hash;
	TGfxMaterial mat;
	CCacheEntry	*ce;							/* its texture set's cart entry, NULL when untextured */
	ROMAddress	*ce_addr;
	uint32_t	rm;
	uint8_t		gf;
} RetSect;
typedef struct {
	const void	*owner;							/* the instance; NULL = dead slot */
	RetKey		key;
	uint32_t	last_frame, geom_mode, cur_rm, cur_cc, staged_rm;
	CCacheEntry	*ce[2];							/* object index, geometry (each textured section keeps its set's) */
	ROMAddress	*ce_addr[2];
	uint8_t		nsect, cap, entered, vol;
	BYTE		prim[4], env[4];
	RetSect		*sect;							/* room for cap sections */
} RetSlot;

static RetSlot	*s_ret_pool;
static RetSect	*s_ret_sects;					/* RET_SECTS per slot of s_ret_pool */
static uint32_t	s_ret_nocand_frame;				/* the frame, + 1, in which a scan found no free or idle slot; 0 = unknown */
static uint32_t	s_ret_next;
static RetSlot	*s_ret;							/* the slot being captured, else NULL */
static uint32_t	s_ret_n0;						/* staged count at capture begin */

/* The key fields that are not the instance's: what a section's material reads from the frame. */
static void turokRetKeyFrame(RetKey *k)
{
	k->flags = 0;
	k->addr = 0;
	k->model = 0;
	k->texture = 0;
	k->cheat = GetApp()->m_dwCheatFlags;
	k->mode = GetApp()->m_Mode;
	k->pause = GetApp()->m_bPause ? 1 : 0;
	k->spirit = (CTurokMovement.SpiritualTime > 0) ? 1 : 0;
	k->transparent = draw_transparent_geometry;
	k->intersect = draw_intersect_geometry;
}

static void turokRetKey(const CGameStaticInstance *p, RetKey *k)
{
	turokRetKeyFrame(k);
	k->flags = p->m_dwFlags;
	k->addr = (DWORD) p->m_rpObjectIndexAddress;
	k->model = p->ih.m_pEA->m_nModel;
	k->texture = p->ih.m_pEA->m_nTexture;
}

/* Word-wise key equality: identical result to memcmp over the key (padding-free, see the asserts
 * above), without the library call. OR-ing the word XORs keeps it branch-free. */
static int turokRetWordsSame(const void *a, const void *b, int nWords)
{
	const uint32_t *x = (const uint32_t *) a, *y = (const uint32_t *) b;
	uint32_t d = 0;
	int i;
	for (i = 0; i < nWords; i++)
		d |= x[i] ^ y[i];
	return d == 0;
}
#define turokRetKeySame(a, b)	turokRetWordsSame((a), (b), (int) (sizeof(RetKey) / sizeof(uint32_t)))

/* TRUE while everything a capture kept is still what it was: display-list room (DrawPart's own early out), every cart
 * entry (cart.h CCacheEntry__Held: a far store block only while peeking), every mesh and texture by content hash. */
static BOOL turokRetHeld(const RetSlot *s, Gfx **ppDLP)
{
	DWORD	dlistRemain;
	int		i;

	dlistRemain = GLIST_LEN - (((DWORD)*ppDLP) - ((DWORD)CEngineApp__GetFrameData(GetApp())->m_pDisplayList))/sizeof(Gfx);
	if (dlistRemain < DISPLAY_LIST_RESERVE_FRONTEND)
		return FALSE;
	for (i = 0; i < 2; i++)
		if (!CCacheEntry__Held(s->ce[i], s->ce_addr[i]))
			return FALSE;
	for (i = 0; i < s->nsect; i++)		/* sections in a row share a texture set: ask once */
		if (s->sect[i].ce && (!i || s->sect[i].ce != s->sect[i - 1].ce) && !CCacheEntry__Held(s->sect[i].ce, s->sect[i].ce_addr))
			return FALSE;
	for (i = 0; i < s->nsect; i++)
	{
		const RetSect *r = &s->sect[i];
		if (tgfx_mesh_hash(r->mesh) != r->mesh_hash)
			return FALSE;
		if (r->tex && (tgfx_tex_hash(r->tex) != r->tex_hash || !tgfx_tex_alive(r->tex)))
			return FALSE;
	}
	return TRUE;
}

/* A hit: the slow path's side effects, in its order (the entries' ages: none while peeking, cart.h), the sections staged
 * again (the stage call re-derives the MP, the lights and the frame draw
 * state), and the trackers the slow path leaves behind. */
static void turokRetStage(RetSlot *s)
{
	int		i;

	for (i = 0; i < 2; i++)
		CCacheEntry__ResetAge(s->ce[i]);
	for (i = 0; i < s->nsect; i++)
		if (s->sect[i].ce)
			CCacheEntry__ResetAge(s->sect[i].ce);
	for (i = 0; i < s->nsect; i++)
	{
		const RetSect	*r = &s->sect[i];

		tgfx_native_stage_or_cull(r->mesh, &r->mat, r->rm, r->gf);
	}
	current_render_mode = s->cur_rm;
	current_combine_mode = s->cur_cc;
	s_native_staged_rm = s->staged_rm;
	turok_native_walk_render_mode(s->staged_rm);
	turok_native_walk_geometry_mode(RET_GEOM_MASK, s->geom_mode);
	memcpy(s_turokSecPrim, s->prim, 4);
	memcpy(s_turokSecEnv, s->env, 4);
	CTextureLoader__InvalidateTextureCache();
	s->last_frame = tgfx_native_frame_no();
}

/* The instance's slot when a replay would hit, else NULL. No side effect. */
static RetSlot *turokRetainReady(CGameStaticInstance *pThis, Gfx **ppDLP)
{
	RetSlot		*s;
	RetKey		k;

	if (!pThis->m_tgfxRetain || fx_mode != FXMODE_NONE || !pThis->ih.m_pEA)
		return NULL;
	s = &s_ret_pool[pThis->m_tgfxRetain - 1];
	if (s->owner != pThis || s->vol)
		return NULL;
	turokRetKey(pThis, &k);
	if (!turokRetKeySame(&k, &s->key) || !turokRetHeld(s, ppDLP))
		return NULL;
	return s;
}

BOOL CGeometry__RetainReplay(CGameStaticInstance *pThis, Gfx **ppDLP, CCartCache *pCache, CCacheEntry *pceTextureSetsIndex)
{
	RetSlot		*s = turokRetainReady(pThis, ppDLP);

	(void) pCache;
	if (!s)
		return FALSE;
	pThis->m_pceObjectIndex = s->ce[0];
	pThis->m_Geometry.m_pceTextureSetsIndex = pceTextureSetsIndex;
	pThis->m_Geometry.m_pceGeometry = s->ce[1];
	tgfx_feed_n64mtx(G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH, &pThis->m_mOrientation);
	turokRetStage(s);
	return TRUE;
}

/* Start capturing into slot s (its section room already set). */
static void turokRetCaptureBegin(RetSlot *s)
{
	s->last_frame = tgfx_native_frame_no();
	s_ret = s;
	tgfx_native_keep_culled(1);		/* turokRetainSect reads every section's record back */
	s_ret_n0 = tgfx_native_staged_count();
}

void CGeometry__RetainBegin(CGameStaticInstance *pThis)
{
	RetSlot		*s;
	uint32_t	i, now = tgfx_native_frame_no();

	if (!s_ret_pool)
	{
		s_ret_pool = (RetSlot *) calloc(RET_SLOTS, sizeof *s_ret_pool);
		s_ret_sects = (RetSect *) calloc(RET_SLOTS * RET_SECTS, sizeof *s_ret_sects);
		if (!s_ret_pool || !s_ret_sects)
		{
			free(s_ret_pool);
			free(s_ret_sects);
			s_ret_pool = NULL;
			s_ret_sects = NULL;
			return;
		}
	}
	i = pThis->m_tgfxRetain;
	if (i && s_ret_pool[i - 1].owner == pThis)
	{
		s = &s_ret_pool[i - 1];
		if (s->vol == 1)
			return;
	}
	else
	{	/* a free slot, else one idle for 2+ frames, else the next in turn */
		uint32_t n;
		/* A scan that found nothing need not run again in this frame: no slot becomes idle within a frame,
		 * and the one place that frees a slot clears the flag. */
		if (s_ret_nocand_frame == now + 1u)
		{
			n = RET_SLOTS;
		}
		else
		{
			for (n = 0; n < RET_SLOTS; n++)
			{
				s = &s_ret_pool[(s_ret_next + n) & (RET_SLOTS - 1)];
				if (!s->owner || s->last_frame + 2 < now)
					break;
			}
			if (n == RET_SLOTS)
				s_ret_nocand_frame = now + 1u;     /* stored as now+1 so that frame 0 is distinguishable from 'unknown' (0) */
		}
		if (n == RET_SLOTS)
			s = &s_ret_pool[s_ret_next & (RET_SLOTS - 1)];
		s_ret_next = (uint32_t) (s - s_ret_pool) + 1;
	}
	memset(s, 0, sizeof *s);
	s->sect = &s_ret_sects[(s - s_ret_pool) * RET_SECTS];
	s->cap = RET_SECTS;
	turokRetCaptureBegin(s);
}

/* DrawSection staged one record: remember it (idx is its 1-based record index). */
static void turokRetainSect(CGameSection *g, int textured, int animMulti, uint32_t idx, int gf)
{
	RetSlot		*s = s_ret;
	RetSect		*r;

	if (s->nsect >= s->cap)
		{ s->vol = 1; return; }
	r = &s->sect[s->nsect++];
	if (!tgfx_native_staged_get(idx, &r->mesh, &r->mat))
		{ s->vol = 2; return; }
	r->tex = r->mat.tex;
	r->mesh_hash = tgfx_mesh_hash(r->mesh);
	r->tex_hash = r->tex ? tgfx_tex_hash(r->tex) : 0;
	r->rm = s_native_staged_rm;
	r->gf = (uint8_t) gf;
	if (!r->mesh_hash || (textured && !r->tex_hash))
		s->vol = 2;
	if ((r->mat.key.flags & TGFX_MF_TEXGEN) || animMulti)
		s->vol = 1;
	r->ce = textured ? g->m_TextureLoader.m_pceTextureSet : NULL;
	if (textured && !r->ce)
		s->vol = 2;
}

/* End a capture: TRUE when it is complete (every section entered staged exactly one record, no fx, no alpha compare left
 * on, every entry present) and its replay state is kept; FALSE when it is not retained this time. */
static BOOL turokRetCaptureEnd(RetSlot *s)
{
	int		i;

	if (s->vol || !s->nsect || s->entered != s->nsect || tgfx_native_staged_count() - s_ret_n0 != s->nsect
		|| fx_mode != FXMODE_NONE || s_dl_ac_thresh)
		return FALSE;
	for (i = 0; i < 2; i++)
	{
		if (!s->ce[i])
			return FALSE;
		s->ce_addr[i] = s->ce[i]->m_rpAddress;
	}
	for (i = 0; i < s->nsect; i++)
		if (s->sect[i].ce)
			s->sect[i].ce_addr = s->sect[i].ce->m_rpAddress;
	s->cur_rm = current_render_mode;
	s->cur_cc = current_combine_mode;
	s->staged_rm = s_native_staged_rm;
	s->geom_mode = tgfx_native_geom_mode() & RET_GEOM_MASK;
	memcpy(s->prim, s_turokSecPrim, 4);
	memcpy(s->env, s_turokSecEnv, 4);
	return TRUE;
}

void CGeometry__RetainEnd(CGameStaticInstance *pThis)
{
	RetSlot		*s = s_ret;

	if (!s)
		return;
	s_ret = NULL;
	tgfx_native_keep_culled(0);
	if (s->vol == 1)
	{	/* volatile for good: park the slot so the instance is neither replayed nor captured again */
		s->owner = pThis;
		pThis->m_tgfxRetain = (DWORD) (s - s_ret_pool) + 1;
		return;
	}
	s->ce[0] = pThis->m_pceObjectIndex;
	s->ce[1] = CGeometry__GetCacheEntry(&pThis->m_Geometry);
	if (!pThis->ih.m_pEA || !turokRetCaptureEnd(s))
	{
		s->owner = NULL;
		s_ret_nocand_frame = 0;			/* a slot is free again */
		return;
	}
	turokRetKey(pThis, &s->key);
	s->owner = pThis;
	pThis->m_tgfxRetain = (DWORD) (s - s_ret_pool) + 1;
}


/* ============================================================================
 * The retained sections: the same for everything the retained world does not cover (actors, simple instances, the
 * instances marked vol).
 *
 * Kept per section: the staged mesh and material, the render mode, the fog bit, the texture set's cart entry and the
 * state the slow path leaves behind. The key: the cheats and the modes the material reads, Inter, the two draw_*
 * switches, s_dl_ac_thresh, and the texture frame of an animated set. Mesh, texture and cart entry are checked as in
 * the retained world, and no section is kept or replayed under an object effect. A section skipped after its texture
 * was loaded (transparent pass, intersect) is kept too (kind 2): it replays the age reset and the state.
 * ==========================================================================*/
#define SEC_SLOTS	512
#define SEC_CHEATS	(CHEATFLAG_QUACKMODE | CHEATFLAG_DISCO)

typedef struct {
	const CGameSection	*owner;				/* NULL = dead slot */
	uint32_t			k0, k1;				/* key */
	int32_t				frame;				/* texture frame, compared only when multi */
	TGfxMesh			mesh;
	TGfxTex				tex;
	uint64_t			mesh_hash, tex_hash;
	CCacheEntry			*ce;
	ROMAddress			*ce_addr;
	TGfxMaterial		mat;
	uint32_t			rm, cur_rm, cur_cc, staged_rm, geom, last_frame;
	BYTE				prim[4], env[4];
	uint8_t				kind;				/* 1 = staged, 2 = skipped, 0 = nothing noted */
	uint8_t				multi, textured, gf, ac_out;
} SecSlot;

static SecSlot	*s_sec_pool;
static uint32_t	s_sec_next;
static SecSlot	s_sec_note;					/* what the slow path in flight produced */

/* The slow path reports what it did (kind 1: staged record idx; kind 2: skipped after the texture load;
 * kind 3: deferred — culled by the hoisted test, so no material and no texture). */
static void turokSectNote(CGameSection *g, int kind, uint32_t idx, int gf, const CTextureInfo *ti)
{
	SecSlot	*n = &s_sec_note;

	n->kind = 0;
	n->textured = (ti != NULL);
	n->multi = (ti && (ti->m_nBitmaps > 1 || ti->m_nPalettes > 1));
	n->gf = (uint8_t) gf;
	if (kind == 1)
	{
		if (!tgfx_native_staged_get(idx, &n->mesh, &n->mat))
			return;
		n->tex = n->mat.tex;
		n->mesh_hash = tgfx_mesh_hash(n->mesh);
		n->tex_hash = n->tex ? tgfx_tex_hash(n->tex) : 0;
		n->rm = s_native_staged_rm;
		if (!n->mesh_hash || (ti && !n->tex_hash) || (DWORD) n->mesh != g->m_tgfxMesh)
			return;
	}
	else if (kind == 3)
	{
		/* A section outside the view: mesh and state, but no material and no texture, because nothing was
		 * decoded. It answers while the section stays out of view, whatever the texture frame (multi = 0). */
		if (!tgfx_native_staged_get(idx, &n->mesh, &n->mat))
			return;
		n->tex = TGFX_NULL;
		n->tex_hash = 0;
		n->mesh_hash = tgfx_mesh_hash(n->mesh);
		n->rm = s_native_staged_rm;
		n->multi = 0;
		if (!n->mesh_hash || (DWORD) n->mesh != g->m_tgfxMesh)
			return;
	}
	n->kind = (uint8_t) kind;
}

static void turokSectTrackers(SecSlot *s)
{
	s->cur_rm = current_render_mode;
	s->cur_cc = current_combine_mode;
	s->staged_rm = s_native_staged_rm;
	s->geom = tgfx_native_geom_mode() & RET_GEOM_MASK;
	memcpy(s->prim, s_turokSecPrim, 4);
	memcpy(s->env, s_turokSecEnv, 4);
	s->ac_out = (uint8_t) s_dl_ac_thresh;
}

/* All checks first, then the slow path's side effects in its order. -1 = nothing touched, else the staged
 * record index (0 for a skipped or culled section that staged none). */
static int turokSectReplay(CGameSection *g, SecSlot *s)
{
	int		idx = 0;

	if (s->textured)
	{
		CCacheEntry *e = s->ce;
		if (!CCacheEntry__Held(e, s->ce_addr))
			return -1;
	}
	if (s->kind == 1 || s->kind == 3)
	{
		if ((DWORD) s->mesh != g->m_tgfxMesh || tgfx_mesh_hash(s->mesh) != s->mesh_hash)
			return -1;
		if (s->kind == 3)
		{
			/* still out of view? If not, the slow path decodes it and keeps it as kind 1 */
			if (!tgfx_native_pretest_culled(s->mesh))
				return -1;
		}
		else if (s->tex && (tgfx_tex_hash(s->tex) != s->tex_hash || !tgfx_tex_alive(s->tex)))
			return -1;
	}
	if (s->textured)
	{
		CCacheEntry__ResetAge(s->ce);
		g->m_TextureLoader.m_pceTextureSet = s->ce;
		/* The replay may have changed what the texture loader believes is current, so it forgets it. Not for
		 * a section out of view (kind 3): that touches no texture, and forgetting would make the next visible
		 * section decode a texture it already has, hundreds of times a frame. */
		if (s->kind != 3)
			CTextureLoader__InvalidateTextureCache();
	}
	current_combine_mode = s->cur_cc;
	memcpy(s_turokSecPrim, s->prim, 4);
	memcpy(s_turokSecEnv, s->env, 4);
	if (s->kind == 1 || s->kind == 3)
	{
		current_render_mode = s->cur_rm;
		s_native_staged_rm = s->staged_rm;
		turok_native_walk_render_mode(s->staged_rm);
		turok_native_walk_geometry_mode(RET_GEOM_MASK, s->geom);
		idx = (s->kind == 3)
			? tgfx_native_stage_culled(s->mesh, &s->mat, s->rm, s->gf)
			: tgfx_native_stage_or_cull(s->mesh, &s->mat, s->rm, s->gf);
		if (idx < 0)
			idx = 0;		/* culled without a record */
	}
	s_dl_ac_thresh = s->ac_out;
	return idx;
}

void CGeometry__DrawPart(CGeometry *pThis, Gfx **ppDLP, CCartCache *pCache, int nNode, int nPart, BOOL Inter, int nFrame)
{
	CIndexedSet		isGeometry,
						isNodes, isNode,
						isParts, isPart,
						isSection;
	CUnindexedSet	usPartIndices;
	void				*pbNodes, *pbNode,
						*pbPartIndices,
						*pbParts, *pbPart,
						*pbSection;
	DWORD				*partIndices,
						dlistRemain;
	int				nPartIndices, cSection, nSections;

	dlistRemain = GLIST_LEN - (((DWORD)*ppDLP) - ((DWORD)CEngineApp__GetFrameData(GetApp())->m_pDisplayList))/sizeof(Gfx);
	HWI_ZONE_BEGIN(drawp);
	if (dlistRemain < DISPLAY_LIST_RESERVE_FRONTEND)
		{ HWI_ZONE_END(drawp); return; }

	if (nPart < 0)
		{ HWI_ZONE_END(drawp); return; }

	CIndexedSet__ConstructFromRawData(&isGeometry,
												 CCacheEntry__GetData(pThis->m_pceGeometry),
												 FALSE);

	pbNodes = CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_isNodes);
	CIndexedSet__ConstructFromRawData(&isNodes, pbNodes, FALSE);

	if (CIndexedSet__GetBlockCount(&isNodes))
	{
		pbNode = CIndexedSet__GetBlock(&isNodes, nNode);
		CIndexedSet__ConstructFromRawData(&isNode, pbNode, FALSE);

		pbPartIndices = CIndexedSet__GetBlock(&isNode, CART_NODE_usPartIndices);

   	// parts are indirected through indices
		CUnindexedSet__ConstructFromRawData(&usPartIndices, pbPartIndices, FALSE);
		nPartIndices = CUnindexedSet__GetBlockCount(&usPartIndices);

		if (nPartIndices)
		{
   		partIndices = (DWORD*) CUnindexedSet__GetBasePtr(&usPartIndices);

   		pbParts = CIndexedSet__GetBlock(&isNode, CART_NODE_isParts);

   		// all parts in node
			CIndexedSet__ConstructFromRawData(&isParts, pbParts, FALSE);

			// single part
   		{	/* `nPart % nPartIndices` has a RUNTIME divisor, so GCC emits `bl __aeabi_idivmod` — a
			 * software divide — on every drawn part (~76 calls a frame in the heavy scene). The divide
			 * is avoidable and its removal is provable, not assumed: `if (nPart < 0) return;` above makes
			 * nPart >= 0, and for 0 <= nPart < nPartIndices the modulo is the identity. The modulo stays
			 * as the exact fallback for every other input (nPart >= nPartIndices, or a negative count),
			 * so the index cannot differ from what the divide produced. A census over warps 0/4002/6000/
			 * 8000 and 66,886 DrawPart calls took the fast path 100% of the time (max nPart 1, max
			 * nPartIndices 12, no negative nPart), so the divide was being paid to prove nothing. */
				int nPartIndex = nPart;
				if ((unsigned) nPartIndex >= (unsigned) nPartIndices) nPartIndex = nPart % nPartIndices;
   		 		pbPart = CIndexedSet__GetBlock(&isParts, partIndices[nPartIndex]);
			}
			CIndexedSet__ConstructFromRawData(&isPart, pbPart, FALSE);

			nSections = CIndexedSet__GetBlockCount(&isPart);
			for (cSection=0; cSection<nSections; cSection++)
			{
				pbSection = CIndexedSet__GetBlock(&isPart, cSection);
				CIndexedSet__ConstructFromRawData(&isSection, pbSection, FALSE);

				HWI_ZONE_BEGIN(draws);
				CGeometry__DrawSection(pThis, ppDLP, &isSection, pCache, Inter, nFrame);
				HWI_ZONE_END(draws);

				CIndexedSet__Destruct(&isSection);
			}

			CIndexedSet__Destruct(&isParts);
			CIndexedSet__Destruct(&isPart);
		}

		CIndexedSet__Destruct(&isNode);
		CUnindexedSet__Destruct(&usPartIndices);
	}

	CIndexedSet__Destruct(&isGeometry);
	CIndexedSet__Destruct(&isNodes);
	HWI_ZONE_END(drawp);
}

static void CGeometry__DrawSectionSlow(CGeometry *pThis, Gfx **ppDLP, CIndexedSet *pisSection, CCartCache *pCache, BOOL Inter, int nFrame)
{
	CGameSection		*pGameSect;
	DWORD					geomMode;
	unsigned int		tileU, tileV;
	CTextureInfo		textureInfo;
	int					nBitmap, nPalette,
							multU, multV;
	DWORD					newRenderMode;
	int					retAnim;
	int					defer;		/* out of view: no texture, no material */

	newRenderMode = (DWORD) -1;
	retAnim = (nFrame < 0);	/* the texture frame follows the animation clock (WORLD-RETAIN: volatile) */
	defer = 0;

	// in decompressed section, block 0 is the CGameSection struct
	pGameSect = (CGameSection*) CIndexedSet__GetBlock(pisSection, 0);

	TUROK_SEC_RESET(pGameSect);
	if (s_ret)
		s_ret->entered++;

	turokQaForceFx();

	if (pGameSect->m_TextureLoader.m_rpTextureSet)
	{
		HWI_ZONE_BEGIN(texr);
		if (!CTextureLoader__RequestTextureSet(&pGameSect->m_TextureLoader, pCache, "Geometry Texture"))
			{ HWI_ZONE_END(texr); return; }
		HWI_ZONE_END(texr);

		CTextureLoader__GetTextureInfo(&pGameSect->m_TextureLoader, &textureInfo);

		if (nFrame < 0)
		{
			/* PORT: drive world texture animation (torch flames, water, animated decals) from the
			 * 30Hz-paced tick clock, not the per-presented-frame game_frame_number — otherwise at the
			 * port's high/uncapped render rate the frame advanced in huge irregular steps and the flame
			 * looked frozen/shimmering. Guard a 0 m_PlaybackSpeed (would divide by zero). */
			int _ps = textureInfo.m_pFormat->m_PlaybackSpeed;
			if (_ps <= 1)	/* 0 is clamped to 1, and x/1 == x: skip the ARM11 software divide */
				nFrame = g_turok_tex_anim_frame;
			else
				nFrame = g_turok_tex_anim_frame / _ps;
		}

		/* x % 1 == 0 for any x: skip the ARM11 software divide for single-bitmap/palette textures. */
		nBitmap = (textureInfo.m_nBitmaps == 1) ? 0 : nFrame % textureInfo.m_nBitmaps;
		if (textureInfo.m_nPalettes)
			nPalette = (textureInfo.m_nPalettes == 1) ? 0 : nFrame % textureInfo.m_nPalettes;
		else
			nPalette = 0;

		if (pGameSect->m_dwMatFlags & MATERIAL_REFLECT_MAP)
		{
			multU = (1 << (6 + textureInfo.m_pFormat->m_WidthShift));
			multV = (1 << (6 + textureInfo.m_pFormat->m_HeightShift));
		}
		else
		{
			multU = pGameSect->m_MultU;
			multV = pGameSect->m_MultV;
		}

		if (pGameSect->m_dwMatFlags & MATERIAL_DECAL_TEXTURE)
		{
			tileU = G_TX_CLAMP;
			tileV = G_TX_CLAMP;
		}
		else
		{
			tileU = G_TX_WRAP;
			tileV = G_TX_WRAP;
		}

		if (pGameSect->m_dwMatFlags & MATERIAL_MIRROR_TEXTURE)
		{
			tileU |= G_TX_MIRROR;
			tileV |= G_TX_MIRROR;
		}


		/* A section outside the view needs no texture and no material, only its record. The test is the one
		 * the stage call makes below, with the same matrix, mesh and frame state, so the answers agree. Not
		 * while a retained capture is in flight: that reads the material back out of the record. */
		if (!s_ret && fx_mode == FXMODE_NONE
			&& tgfx_native_pretest_culled((TGfxMesh) pGameSect->m_tgfxMesh))
			defer = 1;
		if (!defer)
		{
		HWI_ZONE_BEGIN(texd);
		CTextureLoader__LoadTexture(&pGameSect->m_TextureLoader, ppDLP,
											 nBitmap, nPalette,
											 multU, multV,
											 tileU, tileV,
											 G_TX_NOLOD);
		HWI_ZONE_END(texd);
		}
		turokRecordPrimColor(pGameSect->m_Color[0], pGameSect->m_Color[1], pGameSect->m_Color[2], pGameSect->m_Color[3]);

		if (pGameSect->m_dwMatFlags & MATERIAL_PSEUDOCOLOR)
		{
			turokRecordEnvColor(pGameSect->m_BlackColor[0], pGameSect->m_BlackColor[1], pGameSect->m_BlackColor[2], (fx_mode == FXMODE_NONE) ? pGameSect->m_Color[3] : fx_color[3]);

			if (pGameSect->m_dwMatFlags & MATERIAL_SELF_ILLUMINATED)
			{
				if (pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA)
				{
					if (fx_mode == FXMODE_NONE)
					{
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_PASS2);
					}
					else
					{
						// assume FXMODE_TOTRANSPARENT to keep things simple
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_FXMODE_TOTRANSPARENT);
					}
				}
				else
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_PSEUDO__G_CC_PASS2);
				}
			}
			else
			{
				if (pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA)
				{
					// can't use FXMODE's at the same time as lighted pseudocolor
					CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_PSEUDO_SHADEALPHA__G_CC_ROB_LIGHTED2);
				}
				else
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_PSEUDO__G_CC_ROB_LIGHTED2);
				}
			}
		}
		else
		{
			if (pGameSect->m_dwMatFlags & MATERIAL_SELF_ILLUMINATED)
			{
				if (textureInfo.m_pFormat->m_Format == TEXTURE_FORMAT_MM16RGBA)
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_TRILERP__G_CC_DECALRGB2);
				}
				else if (fx_mode == FXMODE_NONE)
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_PASS2);
				}
				else
				{
					turokRecordEnvColor(fx_color[0], fx_color[1], fx_color[2], fx_color[3]);

					switch (fx_mode)
					{
						case FXMODE_TOTRANSPARENT:
						case FXMODE_TOTRANSPARENT_NOISE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOTRANSPARENT);
							break;

						case FXMODE_TOCOLOR:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOCOLOR);
							break;

						case FXMODE_GLARE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_GLARE);
							break;

						case FXMODE_FROMCOLOR_TOTRANSPARENT:
						case FXMODE_FROMCOLOR_TOTRANSPARENT_NOISE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT);
							break;

						case FXMODE_TOCOLORANDTRANSPARENT:
							turokRecordPrimColor(pGameSect->m_Color[0], pGameSect->m_Color[1], pGameSect->m_Color[2], fx_color[4]);
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_TOCOLORANDTRANSPARENT);
							break;

						default:
							break;
					}
				}
			}
			else
			{
				if (textureInfo.m_pFormat->m_Format == TEXTURE_FORMAT_MM16RGBA)
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_TRILERP__G_CC_MODULATERGB2);
				}
				else if (fx_mode == FXMODE_NONE)
				{
					CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_NONE);
				}
				else
				{
					turokRecordEnvColor(fx_color[0], fx_color[1], fx_color[2], fx_color[3]);

					switch (fx_mode)
					{
						case FXMODE_TOTRANSPARENT:
						case FXMODE_TOTRANSPARENT_NOISE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOTRANSPARENT);
							break;

						case FXMODE_TOCOLOR:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOCOLOR);
							break;

						case FXMODE_GLARE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_TEXTURE__G_CC_FXMODE_GLARE);
							break;

						case FXMODE_FROMCOLOR_TOTRANSPARENT:
						case FXMODE_FROMCOLOR_TOTRANSPARENT_NOISE:
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT);
							break;

						case FXMODE_TOCOLORANDTRANSPARENT:
							turokRecordPrimColor(pGameSect->m_Color[0], pGameSect->m_Color[1], pGameSect->m_Color[2], fx_color[4]);
							CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOCOLORANDTRANSPARENT);
							break;

						default:
							break;
					}
				}
			}
		}
	}
	else
	{
		turokRecordPrimColor(pGameSect->m_Color[0], pGameSect->m_Color[1], pGameSect->m_Color[2], pGameSect->m_Color[3]);

		if (pGameSect->m_dwMatFlags & MATERIAL_SELF_ILLUMINATED)
		{
			CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_SOLID__G_CC_PASS2);
		}
		else
		{

			if (fx_mode == FXMODE_NONE)
			{
				CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_NONE);
			}
			else
			{
				turokRecordEnvColor(fx_color[0], fx_color[1], fx_color[2], fx_color[3]);

				switch (fx_mode)
				{
					case FXMODE_TOTRANSPARENT:
					case FXMODE_TOTRANSPARENT_NOISE:
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_TOTRANSPARENT);
						break;

					case FXMODE_TOCOLOR:
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_TOCOLOR);
						break;

					case FXMODE_GLARE:
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_SELFILLUM_SOLID__G_CC_FXMODE_GLARE);
						break;

					case FXMODE_FROMCOLOR_TOTRANSPARENT:
					case FXMODE_FROMCOLOR_TOTRANSPARENT_NOISE:
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_SOLID__G_CC_FXMODE_FROMCOLOR_TOTRANSPARENT);
						break;

					case FXMODE_TOCOLORANDTRANSPARENT:
						turokRecordPrimColor(pGameSect->m_Color[0], pGameSect->m_Color[1], pGameSect->m_Color[2], fx_color[4]);
						CGeometry__SetCombineMode(ppDLP, G_CC_ROB_LIGHTED_TEXTURE__G_CC_FXMODE_TOCOLORANDTRANSPARENT);
						break;

					default:
						break;
				}
			}
		}
	}

	// Draw transparent materials?
	if ((pGameSect->m_dwMatFlags & MATERIAL_TRANSPARENCY) && (!draw_transparent_geometry))
	{
		turokSectNote(pGameSect, 2, 0, 0, pGameSect->m_TextureLoader.m_rpTextureSet ? &textureInfo : NULL);
		return ;
	}

	// Transparent?
	if (		(pGameSect->m_dwMatFlags & MATERIAL_TRANSPARENCY)
			|| (fx_mode == FXMODE_TOTRANSPARENT)
			|| (fx_mode == FXMODE_FROMCOLOR_TOTRANSPARENT)
			|| (fx_mode == FXMODE_TOCOLORANDTRANSPARENT) )
//			|| (fx_mode == FXMODE_TOTRANSPARENT_NOISE)
//			|| (fx_mode == FXMODE_FROMCOLOR_TOTRANSPARENT_NOISE) )
	{
		if (fx_mode == FXMODE_NONE)
		{
			if (pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA)
			{
				newRenderMode = G_RM_PASS__G_RM_ZB_CLD_SURF2;
			}
			else
			{
				if (pGameSect->m_dwMatFlags & MATERIAL_INTERSECT)
				{
					newRenderMode = G_RM_FOG_SHADE_A__G_RM_AA_ZB_XLU_DECAL2;
				}
				else
				{
					newRenderMode = G_RM_FOG_SHADE_A__G_RM_AA_ZB_XLU_SURF2;
				}
			}
		}
		else
		{
			if (pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA)
			{
				// can't have fog and alpha shading at the same time
				newRenderMode = G_RM_PASS__G_RM_ZB_CLD_SURF2;
			}
			else
			{
				newRenderMode = G_RM_FOG_SHADE_A__RM_AA_ZB_XLU_SURF_ZUPD;
			}
		}
	}
	else
	{
		if (pGameSect->m_dwMatFlags & MATERIAL_MASK)
		{
			CGeometry__SetRenderMode(ppDLP, G_RM_FOG_SHADE_A__G_RM_AA_ZB_TEX_EDGE2);
			s_dl_ac_thresh = 1;   /* published to the native material (see its definition) */
		}
		else
		{
			if (pGameSect->m_dwMatFlags & MATERIAL_INTERSECT)
			{
				if (!draw_intersect_geometry)
				{
					turokSectNote(pGameSect, 2, 0, 0, pGameSect->m_TextureLoader.m_rpTextureSet ? &textureInfo : NULL);
					return ;
				}

				newRenderMode = G_RM_FOG_SHADE_A__G_RM_ZB_OPA_DECAL2;
			}
			else
			{
				/* The RA blender word: its AA twin differs in IM_RD alone, which no backend reads
				 * (tgfx_drawstate_apply_rendermode maps both ids to one case). */
				if (Inter)
				{
					newRenderMode = G_RM_FOG_SHADE_A__G_RM_RA_ZB_OPA_INTER2;
				}
				else
				{
					newRenderMode = G_RM_FOG_SHADE_A__G_RM_RA_ZB_OPA_SURF2;
				}
			}
		}
	}

	if (newRenderMode != (DWORD) -1)
		CGeometry__SetRenderMode(ppDLP, newRenderMode);

	geomMode = G_SHADE | G_SHADING_SMOOTH | G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN;
	if (pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA)
		geomMode |= G_FOG;

	turok_native_walk_geometry_mode(geomMode, 0);

	geomMode = 0;
	if (!(pGameSect->m_dwMatFlags & MATERIAL_SHADE_ALPHA))
		geomMode |= G_FOG;

	if (fx_mode == FXMODE_GLARE)
		geomMode |= G_LIGHTING;

	// light non-self-illuminated objects
	if (!(pGameSect->m_dwMatFlags & MATERIAL_SELF_ILLUMINATED))
	{
		// Light also in spirit mode!
		if (	 (!(pGameSect->m_dwMatFlags & MATERIAL_PRELIT))
			 || (   (GetApp()->m_Mode == MODE_GAME)
				  && (   (CTurokMovement.SpiritualTime > 0)
						|| (GetApp()->m_dwCheatFlags & CHEATFLAG_DISCO) ) ) )
		{
			geomMode |= G_LIGHTING;
		}
	}

	// shading must always be on for fog
	geomMode |= G_SHADE | G_SHADING_SMOOTH;

	// only draw backs of double sided faces (normals will face wrong direction)
	if (!(pGameSect->m_dwMatFlags & MATERIAL_TWO_SIDED))
		geomMode |= G_CULL_BACK;

	// reflection maps
	if (pGameSect->m_dwMatFlags & MATERIAL_REFLECT_MAP)
		geomMode |= G_TEXTURE_GEN | G_LIGHTING;

	turok_native_walk_geometry_mode(0, geomMode);

	/* Stage the section: mesh, material, draw state. A section without a mesh draws nothing. */
	{
		TGfxMaterial	mat;

		if (!defer)
		{
			turokMaterialFromSection(pGameSect, &textureInfo,
					pGameSect->m_TextureLoader.m_rpTextureSet ? TRUE : FALSE,
					Inter, &mat);
			/* CTextureLoader__LoadTexture (called above) published the decoded, content-hash-deduped
			 * TGfxTex for this section into g_turok_native_tex. Untextured sections keep the null
			 * handle (their material has no texture). */
			mat.tex = pGameSect->m_TextureLoader.m_rpTextureSet ? g_turok_native_tex : TGFX_NULL;
		}
		else
		{
			/* never drawn; kept only as the placeholder a section out of view stages again */
			memset(&mat, 0, sizeof mat);
		}

		{
			/* This section owns its draw state. Fog/aspect/cycle/depth-source come from the
			 * frame-owned explicit base; the render-mode word this section emitted supplies the
			 * combiner/depth bits; G_FOG is the geometry mode just set. */
			TGfxDrawState	ds = *tgfx_drawstate_get_frame();

			tgfx_drawstate_apply_rendermode(&ds, s_native_staged_rm);
			ds.gf = (geomMode & G_FOG) ? 1 : 0;
			uint32_t	idx = defer
				? tgfx_native_stage_state_pre((TGfxMesh) pGameSect->m_tgfxMesh, &mat, &ds, 1)
				: tgfx_native_stage_state((TGfxMesh) pGameSect->m_tgfxMesh, &mat, &ds);
			if (idx != 0)
			{
				if (s_ret)
					turokRetainSect(pGameSect, pGameSect->m_TextureLoader.m_rpTextureSet != NULL,
									retAnim && pGameSect->m_TextureLoader.m_rpTextureSet
									&& (textureInfo.m_nBitmaps > 1 || textureInfo.m_nPalettes > 1), idx, ds.gf);
				turokSectNote(pGameSect, defer ? 3 : 1, idx, ds.gf, pGameSect->m_TextureLoader.m_rpTextureSet ? &textureInfo : NULL);
			}
		}
	}

	if (pGameSect->m_dwMatFlags & MATERIAL_MASK)
	{
		s_dl_ac_thresh = 0;
	}
}

void CGeometry__DrawSection(CGeometry *pThis, Gfx **ppDLP, CIndexedSet *pisSection, CCartCache *pCache, BOOL Inter, int nFrame)
{
	CGameSection	*g;
	SecSlot			*s;
	uint32_t		k0, k1, i, now;
	int32_t			fe;
	int				idx;

	if (fx_mode != FXMODE_NONE)
	{
		CGeometry__DrawSectionSlow(pThis, ppDLP, pisSection, pCache, Inter, nFrame);
		return;
	}
	if (!s_sec_pool)
	{
		s_sec_pool = (SecSlot *) calloc(SEC_SLOTS, sizeof *s_sec_pool);
		if (!s_sec_pool)
		{
			CGeometry__DrawSectionSlow(pThis, ppDLP, pisSection, pCache, Inter, nFrame);
			return;
		}
	}

	g = (CGameSection *) CIndexedSet__GetBlock(pisSection, 0);
	k0 = GetApp()->m_dwCheatFlags & SEC_CHEATS;
	k1 = (GetApp()->m_Mode == MODE_GAME ? 1u : 0u) | (CTurokMovement.SpiritualTime > 0 ? 2u : 0u)
		| (Inter ? 4u : 0u) | (draw_transparent_geometry ? 16u : 0u)
		| (draw_intersect_geometry ? 32u : 0u) | (s_dl_ac_thresh ? 64u : 0u) | (nFrame < 0 ? 128u : 0u);
	fe = (nFrame < 0) ? g_turok_tex_anim_frame : nFrame;

	i = g->m_tgfxFast;
	if (i)
	{
		s = &s_sec_pool[i - 1];
		/* A slot kept out of view (kind 3) has no material, so it cannot serve a retained capture, which
		 * reads the material back: the slow path makes a real one. */
		if (s->owner == g && s->k0 == k0 && s->k1 == k1 && (!s->multi || s->frame == fe)
			&& !(s->kind == 3 && s_ret))
		{
			idx = turokSectReplay(g, s);
			if (idx >= 0)
			{
				if (s_ret)
				{
					s_ret->entered++;
					if (idx)
						turokRetainSect(g, s->textured, (nFrame < 0) && s->multi, (uint32_t) idx, s->gf);
				}
				s->last_frame = tgfx_native_frame_no();
				return;
			}
		}
	}
	s_sec_note.kind = 0;
	CGeometry__DrawSectionSlow(pThis, ppDLP, pisSection, pCache, Inter, nFrame);
	if (!s_sec_note.kind || fx_mode != FXMODE_NONE || (s_sec_note.textured && !g->m_TextureLoader.m_pceTextureSet))
		return;

	/* capture */
	i = g->m_tgfxFast;
	now = tgfx_native_frame_no();
	if (i && s_sec_pool[i - 1].owner == g)
		s = &s_sec_pool[i - 1];
	else
	{
		uint32_t n;
		for (n = 0; n < SEC_SLOTS; n++)
		{
			s = &s_sec_pool[(s_sec_next + n) & (SEC_SLOTS - 1)];
			if (!s->owner || s->last_frame + 2 < now)
				break;
		}
		if (n == SEC_SLOTS)
			s = &s_sec_pool[s_sec_next & (SEC_SLOTS - 1)];
		s_sec_next = (uint32_t) (s - s_sec_pool) + 1;
	}
	*s = s_sec_note;
	s->owner = g;
	s->k0 = k0;
	s->k1 = k1;
	s->frame = fe;
	s->ce = g->m_TextureLoader.m_pceTextureSet;
	s->ce_addr = s->textured ? s->ce->m_rpAddress : NULL;
	s->last_frame = now;
	turokSectTrackers(s);
	g->m_tgfxFast = (DWORD) (s - s_sec_pool) + 1;
}

/* ============================================================================
 * The blob shadow: one quad (shadow_vtxs), one 16x16 intensity texture (shadowt.h) and two render modes, all
 * constant; only the matrix and the alpha change.
 * ==========================================================================*/
#define TUROK_SHADOW_MESH_HASH	0x736861646f773031ULL	/* "shadow01" */
#define TUROK_SHADOW_TEX_HASH	0x736861646f773032ULL	/* "shadow02" */

static TGfxTex turokNativeShadowTex(void)
{
	static TGfxTex	s_tex;
	static int		s_tried;
	unsigned char	rgba[16 * 16 * 4];
	int			i;

	if (s_tex != TGFX_NULL || s_tried)
		return s_tex;

	for (i = 0; i < 16 * 16; i++)
	{
		unsigned char iv = shadow_texture[i];

		rgba[4*i + 0] = iv;
		rgba[4*i + 1] = iv;
		rgba[4*i + 2] = iv;
		rgba[4*i + 3] = iv;
	}

	s_tex = tgfx_tex_create(16, 16, TGFX_TF_RGBA32, rgba, TUROK_SHADOW_TEX_HASH);
	/* Only a successful create is one-shot. Setting s_tried before the attempt
	 * made one transient allocation/upload failure remove shadows for the
	 * whole session; a null result now retries on the next shadow draw. */
	s_tried = (s_tex != TGFX_NULL);
	return s_tex;
}

static TGfxMesh turokNativeShadowMesh(void)
{
	static TGfxMesh		s_mesh;
	static int		s_tried;
	static const uint16_t	idx[6] = { 0, 1, 2, 2, 3, 0 };  /* shadow_geom_dl's gsSP2Triangles order */

	if (s_mesh != TGFX_NULL || s_tried)
		return s_mesh;

	s_mesh = tgfx_mesh_create((const TGfxVtxN64 *) shadow_vtxs, 4, idx, 6, TUROK_SHADOW_MESH_HASH);
	/* As with the texture above: latch only success, so a transient linear
	 * allocation failure is retried instead of losing the shadow mesh. */
	s_tried = (s_mesh != TGFX_NULL);
	return s_mesh;
}

/* Stages one shadow; 0 = it could not. */
static uint32_t turokNativeStageShadow(BOOL Decal, BYTE Alpha, const TGfxDrawState *st)
{
	TGfxMesh	mesh = turokNativeShadowMesh();
	TGfxTex		tex  = turokNativeShadowTex();
	TGfxMaterial	mat;

	if (mesh == TGFX_NULL || tex == TGFX_NULL)
		return 0;

	memset(&mat, 0, sizeof(mat));
	mat.key.combine = (uint16_t) TGFX_CC_BLACK_PRIMALPHA_PASS2;
	mat.key.render  = (uint16_t) (Decal ? TGFX_RM_FOG_SHADE_A_ZB_XLU_DECAL
	                                    : TGFX_RM_FOG_SHADE_A_ZB_CLD_SURF);
	/* Fogged like the ground it lies on. Clamped, or filtering would bring in the opposite edge. */
	mat.key.flags   = TGFX_MF_FOG | TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T;
	mat.tex         = tex;
	mat.prim[0] = mat.prim[1] = mat.prim[2] = 255;
	mat.prim[3] = Alpha;
	/* The original's texture scale is one half; the coordinates are 10.5 fixed point over 16 texels. */
	mat.tex_scale_s = (0x8000 / 65536.0f) / 32.0f / 16.0f;
	mat.tex_scale_t = mat.tex_scale_s;
	mat.tex_q_s = mat.tex_q_t = (float) (0x8000 / 65536.0f);

	return tgfx_native_stage_state(mesh, &mat, st);
}


void CGeometry__DrawShadow(Gfx **ppDLP, Mtx *pmShadow, BOOL Decal, BYTE Alpha)
{
	TGfxDrawState	ds;

	turok_native_walk_matrix_n64(G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH, pmShadow);

	/* The shadow has its own depth state (a decal writes no depth): with the state of the draw before it, it
	 * would z-fight the ground it lies on. Its fog bit is set whatever the fog setting says; with fog off
	 * the frame's fog factor is 0. */
	turok_native_walk_geometry_mode(G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN, 0);
	turok_native_walk_geometry_mode(0, G_SHADE | G_SHADING_SMOOTH | G_FOG);
	s_native_staged_rm = G_RM_FOG_SHADE_A | (Decal ? G_RM_ZB_XLU_DECAL2 : G_RM_ZB_CLD_SURF2);
	turok_native_walk_render_mode(s_native_staged_rm);

	ds = *tgfx_drawstate_get_frame();
	tgfx_drawstate_apply_rendermode(&ds, s_native_staged_rm);
	ds.gf = 1;
	turokNativeStageShadow(Decal, Alpha, &ds);

	CGeometry__ResetDrawModes();
	CTextureLoader__InvalidateTextureCache();
}

void CGeometry__RequestBlock(CGeometry *pThis, CCartCache *pCache,
	  						 		  ROMAddress *rpGeometryAddress, DWORD GeometrySize,
									  CCacheEntry *pceTextureSetsIndex)
{
	// necessary for decompressing sections
	pThis->m_pceTextureSetsIndex = pceTextureSetsIndex;

	// the German version's block of this object, if the level is German
	rpGeometryAddress = turokGermanGeometry(rpGeometryAddress, &GeometrySize);

	// make sure current version is used
	pThis->m_pceGeometry = NULL;

	// request geometry data (will be decompressed)
	CCartCache__RequestBlock(pCache,
									 pThis, (pfnCACHENOTIFY) CGeometry__Decompress, NULL,
									 &pThis->m_pceGeometry,
                            rpGeometryAddress, GeometrySize,
                            "Object Geometry");
}

/* TRUE when every texture set the part CGeometry__DrawPart would draw for node nNode uses is at hand (with g_cartPeekOnly set:
 * resident, or from the far store, which builds one block a frame). Same part index rule as DrawPart. Copies the section's
 * loader, so the section is left as it is. Adds the part's mesh vertices to *pnVerts when it is given. */
BOOL CGeometry__PartTexturesAtHand(CIndexedSet *pisNodes, int nNode, int nPart, CCartCache *pCache, int *pnVerts)
{
	CIndexedSet		isNode, isParts, isPart, isSection;
	CUnindexedSet	usPartIndices;
	CGameSection	*pSection;
	CTextureLoader	textureLoader;
	DWORD			*partIndices;
	int				nPartIndices, cSection, nSections;
	BOOL			atHand = TRUE;

	if (nPart < 0 || nNode >= CIndexedSet__GetBlockCount(pisNodes))
		return TRUE;		/* DrawPart draws nothing */
	CIndexedSet__ConstructFromRawData(&isNode, CIndexedSet__GetBlock(pisNodes, nNode), FALSE);
	CUnindexedSet__ConstructFromRawData(&usPartIndices, CIndexedSet__GetBlock(&isNode, CART_NODE_usPartIndices), FALSE);
	nPartIndices = CUnindexedSet__GetBlockCount(&usPartIndices);
	if (nPartIndices)
	{
		partIndices = (DWORD*) CUnindexedSet__GetBasePtr(&usPartIndices);
		CIndexedSet__ConstructFromRawData(&isParts, CIndexedSet__GetBlock(&isNode, CART_NODE_isParts), FALSE);
		CIndexedSet__ConstructFromRawData(&isPart, CIndexedSet__GetBlock(&isParts,
				partIndices[((unsigned) nPart < (unsigned) nPartIndices) ? nPart : nPart % nPartIndices]), FALSE);
		nSections = CIndexedSet__GetBlockCount(&isPart);
		for (cSection=0; cSection<nSections && atHand; cSection++)
		{
			CIndexedSet__ConstructFromRawData(&isSection, CIndexedSet__GetBlock(&isPart, cSection), FALSE);
			pSection = (CGameSection*) CIndexedSet__GetBlock(&isSection, 0);
			if (pSection->m_TextureLoader.m_rpTextureSet)
			{
				textureLoader = pSection->m_TextureLoader;
				atHand = CTextureLoader__RequestTextureSet(&textureLoader, pCache, "Geometry Texture (far)");
			}
			if (pnVerts && pSection->m_tgfxMesh)
			{
				const float	*pMin, *pMax;
				*pnVerts += tgfx_mesh_bounds((TGfxMesh) pSection->m_tgfxMesh, &pMin, &pMax);
			}
			CIndexedSet__Destruct(&isSection);
		}
		CIndexedSet__Destruct(&isPart);
		CIndexedSet__Destruct(&isParts);
	}
	CUnindexedSet__Destruct(&usPartIndices);
	CIndexedSet__Destruct(&isNode);
	return atHand;
}

/* The far translucent scenery (scene.c CScene__DrawFarTransparentOne), with g_cartPeekOnly set: TRUE when the object index,
 * the geometry (at its lighting version) and the texture sets of node 0's part nPart are all at hand, so the draw that
 * follows is whole, and adds the vertices it submits to *pnVerts when it is given. Fetches into locals: the instance is
 * not touched. */
BOOL CGeometry__FarAtHand(CCartCache *pCache, ROMAddress *rpObjectIndex, DWORD dwVersion, int nPart, CCacheEntry *pceTextureSetsIndex,
								  int *pnVerts)
{
	CCacheEntry		*pceIndex = NULL;
	CGeometry		geometry;
	CIndexedSet		isIndex, isGeometry, isNodes;
	ROMAddress		*rpGeometry;
	DWORD			size;
	BOOL			atHand = FALSE;

	CCartCache__RequestBlock(pCache, NULL, NULL, NULL, &pceIndex, rpObjectIndex, IS_INDEX_SIZE(CART_GRAPHOBJ_nItems), "Static Object Index (far)");
	if (!pceIndex)
		return FALSE;
	CIndexedSet__ConstructFromRawData(&isIndex, CCacheEntry__GetData(pceIndex), FALSE);
	rpGeometry = CIndexedSet__GetROMAddressAndSize(&isIndex, rpObjectIndex, CART_GRAPHOBJ_isGeometry, &size);
	CIndexedSet__Destruct(&isIndex);
	memset(&geometry, 0, sizeof(geometry));
	CGeometry__RequestBlock(&geometry, pCache, (ROMAddress*) ((DWORD) rpGeometry | dwVersion), size, pceTextureSetsIndex);
	if (geometry.m_pceGeometry)
	{
		CIndexedSet__ConstructFromRawData(&isGeometry, CCacheEntry__GetData(geometry.m_pceGeometry), FALSE);
		CIndexedSet__ConstructFromRawData(&isNodes, CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_isNodes), FALSE);
		atHand = CGeometry__PartTexturesAtHand(&isNodes, 0, nPart, pCache, pnVerts);
		CIndexedSet__Destruct(&isNodes);
		CIndexedSet__Destruct(&isGeometry);
	}
	return atHand;
}

#define BOUNDS_CHECK_THRESHOLD	24

/* --------------------------------------------------------------------------
 * Builds a section's mesh from the decoded polygon stream.
 *
 * A facet names three slots of the RSP's 32-entry vertex cache, not three vertices, and the cache is loaded in
 * halves: a chunk goes to slot 0 or 16 and the other half stays. So the load loop is repeated here to know which
 * vertex a slot holds. (vault: turok/findings/polystream-vertex-cache-slot-map)
 *
 * Meshes are shared by content hash, except those of a multi-part node, whose hash is salted: CGeometry__Morph
 * rewrites such a mesh in place.
 * -------------------------------------------------------------------------- */
static uint64_t turokNativeHash(const void *a, size_t na, const void *b, size_t nb)
{
	const unsigned char	*p;
	uint64_t		h = 1469598103934665603ULL;	/* FNV-1a 64 */
	size_t		i;

	p = (const unsigned char *) a;
	for (i = 0; i < na; i++) { h ^= p[i]; h *= 1099511628211ULL; }
	p = (const unsigned char *) b;
	for (i = 0; i < nb; i++) { h ^= p[i]; h *= 1099511628211ULL; }
	return h;
}

static TGfxMesh turokNativeBuildSectionMesh(WORD *facets, int nFacets, Vtx *newVertices, int nVertices,
							 uint64_t hashSalt, DWORD texSet, const void *rpSet)
{
	int			slot[VERTEX_CACHE_SIZE];
	int			nVertexLoads, cVertexLoad, cVertex, cFacet, i, k;
	uint16_t	*idx;
	TGfxMesh	mesh;
	uint64_t	hash;

	if (nVertices <= 0 || nFacets <= 0)
		return TGFX_NULL;

	if (nVertices <= VERTEX_CACHE_SIZE)
		nVertexLoads = 1;
	else
	{
		nVertexLoads = 1 + ((nVertices - VERTEX_CACHE_SIZE) / (VERTEX_CACHE_SIZE/2));
		if ((nVertices - VERTEX_CACHE_SIZE) % (VERTEX_CACHE_SIZE/2))
			nVertexLoads++;
	}

	idx = (uint16_t*) malloc((size_t) nFacets * 3 * sizeof(uint16_t));
	if (!idx)
		return TGFX_NULL;

	for (i = 0; i < VERTEX_CACHE_SIZE; i++)
		slot[i] = -1;

	cVertex = 0;
	cFacet = 0;
	k = 0;
	for (cVertexLoad = 0; cVertexLoad < nVertexLoads && cFacet < nFacets; cVertexLoad++)
	{
		int	count, base, v0;

		if (cVertexLoad == 0)
		{
			count = (nVertices < VERTEX_CACHE_SIZE) ? nVertices : VERTEX_CACHE_SIZE;
			base = 0;
			v0 = 0;
		}
		else
		{
			int rem = nVertices - cVertex;
			count = (rem < (VERTEX_CACHE_SIZE/2)) ? rem : (VERTEX_CACHE_SIZE/2);
			base = cVertex;
			v0 = (cVertexLoad & 1) ? 0 : (VERTEX_CACHE_SIZE/2);
		}
		for (i = 0; i < count; i++)
			slot[v0 + i] = base + i;
		cVertex += count;

		while (cFacet < nFacets)
		{
			WORD	poly = facets[cFacet++];
			int		a = slot[POLYSTREAM_GETVA(poly)];
			int		b = slot[POLYSTREAM_GETVB(poly)];
			int		c = slot[POLYSTREAM_GETVC(poly)];

			if (a >= 0 && b >= 0 && c >= 0 &&
			    a < nVertices && b < nVertices && c < nVertices)
			{
				idx[k++] = (uint16_t) a;
				idx[k++] = (uint16_t) b;
				idx[k++] = (uint16_t) c;
			}
			if (POLYSTREAM_ISLASTINRUN(poly))
				break;
		}
	}

	hash = turokNativeHash(newVertices, (size_t) nVertices * sizeof(Vtx),
	                       idx, (size_t) k * sizeof(uint16_t));
	/* Multi-part nodes get a per-section salt: a morph destination must never dedup onto a
	 * frame-source part's mesh, because CGeometry__Morph updates the destination in place. */
	if (hashSalt) { hash ^= hashSalt; if (!hash) hash = 1; }
	mesh = tgfx_mesh_create((const TGfxVtxN64*) newVertices, nVertices, idx, k, hash);
	/* fx_grass: the shell mesh of a grass-textured section, built from the same vertices (render side only) */
	if (g_cfg_fx_grass && !hashSalt)
		turok_fx_grass_section(mesh, hash, (const TGfxVtxN64*) newVertices, nVertices, idx, k, (int) texSet, rpSet);

	free(idx);
	return mesh;
}


void CGeometry__Decompress(CGeometry *pThis, CCacheEntry **ppceTarget)
{
	int				allocSize,
						dispListSize, verticesSize,
						cNode, nNodes,
						cPart, nParts,
						cSection, nSections,
						cVertex, nVertices,
						nVertexLoads,
						cFacet, nFacets, nFacetLoads, nThisFacetLoad,
						gameSectionSize,
						newSectionSize,
						offset,
						nodesOffset, nodeOffset,
						partsOffset, partOffset,
						sectionOffset;
	void				*pbGeometry,
						*pbGeometryInfo,
						*pbNodes, *pbNode,
						*pbChildNodeIndices,
						*pbPartIndices,
						*pbParts, *pbPart,
						*pbSection, *pbNewSection,
						*pbROMSection,
						*pbPStream,
						*pbVertices,
						*pbNewGeometry,
						*pbNewGeometryInfo,
						*pbNewNodes, *pbNewNode,
						*pbNewChildNodeIndices,
						*pbNewPartIndices,
						*pbNewParts, *pbNewPart;
	CGameSection	*pbNewGameSection;
	CIndexedSet		isGeometry, isNewGeometry,
						isNodes, isNode,
						isParts, isPart,
						isSection, isNewSection,
						isNewPart, isNewParts,
						isNewNodes, isNewNode;
	CUnindexedSet	usVertices,
						usPStream;
	DWORD				childNodeIndicesSize,
						partIndicesSize,
						*pVertexCount;
	BYTE				*pBytes;
	Vtx				*vertices, *newVertices, *pVert, *boundsVertices;
	BYTE				*inBytes, *pOutPlace;
	const void		*pSunVerts;
	int				cBlock, cSize;
	BOOL				boundsCheck;
	int				dir[3], dot;
	WORD				*facets;
	short				minX, minY, minZ, maxX, maxY, maxZ;
	WORD				poly, nextPoly;
	BOOL				last;

	if (!CCacheEntry__DecompressTemp(*ppceTarget))
		return;

	// calculate allocation size
	allocSize = 0;

	// geometry
	pbGeometry = CCacheEntry__GetData(pThis->m_pceGeometry);
	CIndexedSet__ConstructFromRawData(&isGeometry, pbGeometry, FALSE);
	allocSize += IS_INDEX_SIZE(CART_GEOMETRY_nItems);

	// geometry info
	pbGeometryInfo = CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_info);
	allocSize += FixAlignment(sizeof(CGameGeometryInfo), IS_ALIGNMENT);

	// nodes
	pbNodes = CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_isNodes);
	CIndexedSet__ConstructFromRawData(&isNodes, pbNodes, FALSE);
	nNodes = CIndexedSet__GetBlockCount(&isNodes);
	allocSize += IS_INDEX_SIZE(nNodes);

	for (cNode=0; cNode<nNodes; cNode++)
	{
		// node
		pbNode = CIndexedSet__GetBlock(&isNodes, cNode);
		CIndexedSet__ConstructFromRawData(&isNode, pbNode, FALSE);
		allocSize += IS_INDEX_SIZE(CART_NODE_nItems);

		// child node indices
		pbChildNodeIndices = CIndexedSet__GetBlockAndSize(&isNode, CART_NODE_usChildNodeIndices, &childNodeIndicesSize);
		allocSize += childNodeIndicesSize;

		// part indices
		pbPartIndices = CIndexedSet__GetBlockAndSize(&isNode, CART_NODE_usPartIndices, &partIndicesSize);
		allocSize += partIndicesSize;

		// parts
		pbParts = CIndexedSet__GetBlock(&isNode, CART_NODE_isParts);
		CIndexedSet__ConstructFromRawData(&isParts, pbParts, FALSE);
		nParts = CIndexedSet__GetBlockCount(&isParts);
		allocSize += IS_INDEX_SIZE(nParts);

		for (cPart=0; cPart<nParts; cPart++)
		{
			// part
			pbPart = CIndexedSet__GetBlock(&isParts, cPart);
			CIndexedSet__ConstructFromRawData(&isPart, pbPart, FALSE);
			nSections = CIndexedSet__GetBlockCount(&isPart);
			allocSize += IS_INDEX_SIZE(nSections);

			for (cSection=0; cSection<nSections; cSection++)
			{
				// section
				pbSection = CIndexedSet__GetBlock(&isPart, cSection);
				CIndexedSet__ConstructFromRawData(&isSection, pbSection, FALSE);
				allocSize += IS_INDEX_SIZE(2);

				// poly stream
				pbPStream = CIndexedSet__GetBlock(&isSection, CART_SECTION_usPStream);
				CUnindexedSet__ConstructFromRawData(&usPStream, pbPStream, FALSE);
				nFacets = CUnindexedSet__GetBlockCount(&usPStream);
				facets = (WORD*) CUnindexedSet__GetBasePtr(&usPStream);
				/* PORT: poly-stream facets are big-endian packed 16-bit WORDs (vtx indices bits 0/5/10,
				 * LASTINRUN bit 15). Swap ONCE here in the size pass; the build pass shares this blob.
				 * CGeometry__Decompress is a one-time decompress callback, so no re-entry double-swap. */
				{ int _f; for (_f = 0; _f < nFacets; _f++) facets[_f] = ORDERBYTES(facets[_f]); }

				// vertices
				pbVertices = CIndexedSet__GetBlock(&isSection, CART_SECTION_usVertices);
				CUnindexedSet__ConstructFromRawData(&usVertices, pbVertices, FALSE);
				nVertices = CUnindexedSet__GetBlockCount(&usVertices);

				// gameSection struct
				gameSectionSize = FixAlignment(sizeof(CGameSection), IS_ALIGNMENT);
				allocSize += gameSectionSize;

				// number of vertex loads required
				if (nVertices == 0)
				{
					nVertexLoads = 0;
				}
				else if (nVertices <= VERTEX_CACHE_SIZE)
				{
					nVertexLoads = 1;
				}
				else
				{
					nVertexLoads = 1 + ((nVertices - VERTEX_CACHE_SIZE) / (VERTEX_CACHE_SIZE/2));

					if ((nVertices - VERTEX_CACHE_SIZE) % (VERTEX_CACHE_SIZE/2))
						nVertexLoads++;
				}

				// number of polygon draw commands required
				nFacetLoads = nThisFacetLoad = 0;
				for (cFacet=0; cFacet<nFacets; cFacet++)
				{
					if (nThisFacetLoad)
					{
						nThisFacetLoad = 0;
						nFacetLoads++;
					}
					else
					{
						if (POLYSTREAM_ISLASTINRUN(facets[cFacet]))
							nFacetLoads++;
						else
							nThisFacetLoad++;
					}
				}

				dispListSize = (nVertexLoads + nFacetLoads + 1)*sizeof(Gfx);
				verticesSize = nVertices*sizeof(Vtx);

				// bounds check
				boundsCheck = (nNodes && (nVertices > BOUNDS_CHECK_THRESHOLD));
				if (boundsCheck)
				{
					dispListSize += 2*sizeof(Gfx);
					verticesSize += 8*sizeof(Vtx);
				}

				newSectionSize = 8 + dispListSize + verticesSize;
				newSectionSize = FixAlignment(newSectionSize, IS_ALIGNMENT);

				allocSize += newSectionSize;

				CIndexedSet__Destruct(&isSection);
				CUnindexedSet__Destruct(&usPStream);
				CUnindexedSet__Destruct(&usVertices);
			}

			CIndexedSet__Destruct(&isPart);
		}

		CIndexedSet__Destruct(&isParts);
		CIndexedSet__Destruct(&isNode);
	}

	// allocate block for decompressed data
	pBytes = CCacheEntry__AllocDataForReplacement(pThis->m_pceGeometry, allocSize);
	if (pBytes)
	{
		// isNewGeometry
		pbNewGeometry = pBytes;
		CIndexedSet__ConstructFromRawData(&isNewGeometry, pbNewGeometry, FALSE);

		// isNewGeometry index
		offset = IS_INDEX_SIZE(CART_GEOMETRY_nItems);
		CIndexedSet__SetBlockCount(&isNewGeometry, 0);
		CIndexedSet__SetNextOffset(&isNewGeometry, offset);

		// scaler
		pbNewGeometryInfo = pBytes + offset;
		CGameGeometryInfo__TakeFromROMGeometryInfo((CGameGeometryInfo*) pbNewGeometryInfo, (CROMGeometryInfo*) pbGeometryInfo);

		offset += FixAlignment(sizeof(CGameGeometryInfo), IS_ALIGNMENT);
		CIndexedSet__SetBlockCount(&isNewGeometry, 1);
		CIndexedSet__SetNextOffset(&isNewGeometry, offset);

		// isNewNodes
		pbNewNodes = pBytes + offset;
		CIndexedSet__ConstructFromRawData(&isNewNodes, pbNewNodes, FALSE);

		// isNewNodes index
		nodesOffset = IS_INDEX_SIZE(nNodes);
		CIndexedSet__SetBlockCount(&isNewNodes, 0);
		CIndexedSet__SetNextOffset(&isNewNodes, nodesOffset);

		for (cNode=0; cNode<nNodes; cNode++)
		{
			// isNode
			pbNode = CIndexedSet__GetBlock(&isNodes, cNode);
			CIndexedSet__ConstructFromRawData(&isNode, pbNode, FALSE);

			// isNewNode
			pbNewNode = pBytes + offset + nodesOffset;
			CIndexedSet__ConstructFromRawData(&isNewNode, pbNewNode, FALSE);

			// isNewNode index
			nodeOffset = IS_INDEX_SIZE(CART_NODE_nItems);
			CIndexedSet__SetBlockCount(&isNewNode, 0);
			CIndexedSet__SetNextOffset(&isNewNode, nodeOffset);

			// usChildNodeIndices
			pbChildNodeIndices = CIndexedSet__GetBlockAndSize(&isNode, CART_NODE_usChildNodeIndices, &childNodeIndicesSize);

			// usNewChildNodeIndices
			pbNewChildNodeIndices = pBytes + offset + nodesOffset + nodeOffset;
			memcpy(pbNewChildNodeIndices, pbChildNodeIndices, childNodeIndicesSize);
			/* PORT: DWORD child-node indices are big-endian; DoDraw recurses with them as nNode.
			 * Swap the DATA only (skip the US header — swapping it corrupts the block-count). */
			{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewChildNodeIndices,FALSE);
			  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
			  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }

			nodeOffset += childNodeIndicesSize;
			CIndexedSet__SetBlockCount(&isNewNode, 1);
			CIndexedSet__SetNextOffset(&isNewNode, nodeOffset);

			// usPartIndices
			pbPartIndices = CIndexedSet__GetBlockAndSize(&isNode, CART_NODE_usPartIndices, &partIndicesSize);

			// usNewChildNodeIndices
			pbNewPartIndices = pBytes + offset + nodesOffset + nodeOffset;
			memcpy(pbNewPartIndices, pbPartIndices, partIndicesSize);
			/* PORT: DWORD part indices are big-endian (DrawPart partIndices[...]). Swap DATA only. */
			{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewPartIndices,FALSE);
			  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
			  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }

			nodeOffset += partIndicesSize;
			CIndexedSet__SetBlockCount(&isNewNode, 2);
			CIndexedSet__SetNextOffset(&isNewNode, nodeOffset);

			// isParts
			pbParts = CIndexedSet__GetBlock(&isNode, CART_NODE_isParts);
			CIndexedSet__ConstructFromRawData(&isParts, pbParts, FALSE);
			nParts = CIndexedSet__GetBlockCount(&isParts);

			// isNewParts
			pbNewParts = pBytes + offset + nodesOffset + nodeOffset;
			CIndexedSet__ConstructFromRawData(&isNewParts, pbNewParts, FALSE);

			// isNewParts index
			partsOffset = IS_INDEX_SIZE(nParts);
			CIndexedSet__SetBlockCount(&isNewParts, 0);
			CIndexedSet__SetNextOffset(&isNewParts, partsOffset);

			for (cPart=0; cPart<nParts; cPart++)
			{
				// isPart
				pbPart = CIndexedSet__GetBlock(&isParts, cPart);
				CIndexedSet__ConstructFromRawData(&isPart, pbPart, FALSE);
				nSections = CIndexedSet__GetBlockCount(&isPart);

				// isNewPart
				pbNewPart = pBytes + offset + nodesOffset + nodeOffset + partsOffset;
				CIndexedSet__ConstructFromRawData(&isNewPart, pbNewPart, FALSE);

				// isNewPart index
				partOffset = IS_INDEX_SIZE(nSections);
				CIndexedSet__SetBlockCount(&isNewPart, 0);
				CIndexedSet__SetNextOffset(&isNewPart, partOffset);

				for (cSection=0; cSection<nSections; cSection++)
				{
					// isSection
					pbSection = CIndexedSet__GetBlock(&isPart, cSection);
					CIndexedSet__ConstructFromRawData(&isSection, pbSection, FALSE);

					// isNewSection
					pbNewSection = pBytes + offset + nodesOffset + nodeOffset + partsOffset + partOffset;
					CIndexedSet__ConstructFromRawData(&isNewSection, pbNewSection, FALSE);

					// isNewSection index
					sectionOffset = IS_INDEX_SIZE(2);
					CIndexedSet__SetBlockCount(&isNewSection, 0);
					CIndexedSet__SetNextOffset(&isNewSection, sectionOffset);

					// romSection
               pbROMSection = CIndexedSet__GetBlock(&isSection, CART_SECTION_section);

               // newGameSection
               pbNewGameSection = (CGameSection*) (pBytes + offset + nodesOffset + nodeOffset + partsOffset + partOffset + sectionOffset);

               CGameSection__TakeFromRomSection(pbNewGameSection, pbROMSection,
																pThis->m_pceTextureSetsIndex);
				pbNewGameSection->m_tgfxMesh = (DWORD) TGFX_NULL;	/* set below once the mesh is built */
				pbNewGameSection->m_tgfxFast = 0;

					gameSectionSize = FixAlignment(sizeof(CGameSection), IS_ALIGNMENT);
         		sectionOffset += gameSectionSize;
         		CIndexedSet__SetBlockCount(&isNewSection, 1);
         		CIndexedSet__SetNextOffset(&isNewSection, sectionOffset);

					// poly stream
					pbPStream = CIndexedSet__GetBlock(&isSection, CART_SECTION_usPStream);
					CUnindexedSet__ConstructFromRawData(&usPStream, pbPStream, FALSE);
					nFacets = CUnindexedSet__GetBlockCount(&usPStream);
					facets = (WORD*) CUnindexedSet__GetBasePtr(&usPStream);

					// vertices
					pbVertices = CIndexedSet__GetBlock(&isSection, CART_SECTION_usVertices);
					CUnindexedSet__ConstructFromRawData(&usVertices, pbVertices, FALSE);
					nVertices = CUnindexedSet__GetBlockCount(&usVertices);
					vertices = (Vtx*) CUnindexedSet__GetBasePtr(&usVertices);

					// number of vertex loads required
					if (nVertices == 0)
					{
						nVertexLoads = 0;
					}
					else if (nVertices <= VERTEX_CACHE_SIZE)
					{
						nVertexLoads = 1;
					}
					else
					{
						nVertexLoads = 1 + ((nVertices - VERTEX_CACHE_SIZE) / (VERTEX_CACHE_SIZE/2));

						if ((nVertices - VERTEX_CACHE_SIZE) % (VERTEX_CACHE_SIZE/2))
							nVertexLoads++;
					}

					// number of polygon draw commands required
					nFacetLoads = nThisFacetLoad = 0;
					for (cFacet=0; cFacet<nFacets; cFacet++)
					{
						if (nThisFacetLoad)
						{
							nFacetLoads++;
							nThisFacetLoad = 0;
						}
						else
						{
							if (POLYSTREAM_ISLASTINRUN(facets[cFacet]))
								nFacetLoads++;
							else
								nThisFacetLoad++;
						}
					}

   				/* Nothing is written here any more, but the size of a block decides what the cart cache
   				 * evicts, and that is game state: the room stays. */
   				dispListSize = (nVertexLoads + nFacetLoads + 1)*sizeof(Gfx);
   				verticesSize = nVertices*sizeof(Vtx);

					// bounds check
					boundsCheck = (nNodes && (nVertices > BOUNDS_CHECK_THRESHOLD));
					if (boundsCheck)
					{
						dispListSize += 2*sizeof(Gfx);
						verticesSize += 8*sizeof(Vtx);
					}

   				newSectionSize = 8 + dispListSize + verticesSize;
   				newSectionSize = FixAlignment(newSectionSize, IS_ALIGNMENT);

   				// vertex count
					pVertexCount = (DWORD*) (pBytes + offset + nodesOffset + nodeOffset + partsOffset + partOffset + sectionOffset);
					*pVertexCount = nVertices;

   				// new vertices
   				newVertices = (Vtx*) (((BYTE*)pVertexCount) + 8 + dispListSize);
					// bounds check
					if (boundsCheck)
					{
						boundsVertices = newVertices;
						newVertices += 8;
					}

					// vertex address
					pVertexCount++;
					*pVertexCount = (DWORD) newVertices;

					// deinterleave and copy outside of CUnindexedSet
					pOutPlace = (BYTE*) newVertices;
					inBytes = (BYTE*) vertices;
					for (cBlock=0; cBlock<nVertices; cBlock++)
					{
						for (cSize=0; cSize<sizeof(Vtx); cSize++)
						{
							*pOutPlace = inBytes[cSize*nVertices + cBlock];
							pOutPlace++;
						}
					}
					/* PORT: the de-interleave is a pure byte-plane transpose (no byte swap). Each Vtx's
					 * six 16-bit fields (ob[0..2] pos, flag, tc[0..1]) are big-endian — swap them. The
					 * cn[4]/n[3]/a fields are single BYTEs (shared union tail) and stay raw. */
					for (cBlock=0; cBlock<nVertices; cBlock++)
					{
						Vtx *vt = &newVertices[cBlock];
						vt->v.ob[0]=ORDERBYTES(vt->v.ob[0]); vt->v.ob[1]=ORDERBYTES(vt->v.ob[1]); vt->v.ob[2]=ORDERBYTES(vt->v.ob[2]);
						vt->v.flag =ORDERBYTES(vt->v.flag);
						vt->v.tc[0]=ORDERBYTES(vt->v.tc[0]); vt->v.tc[1]=ORDERBYTES(vt->v.tc[1]);
					}

					pSunVerts = NULL;
					// light vertices
					if (		(pbNewGameSection->m_dwMatFlags & MATERIAL_PRELIT)
							&& !(GetApp()->m_dwCheatFlags & CHEATFLAG_PURDYCOLORS) )
					{
						switch (CACHE_BLOCK_GETVERSION(CCacheEntry__GetRequestedAddress(pThis->m_pceGeometry)))
						{
							case 0:
								// rotate 0
								dir[0] = GetApp()->m_Scene.m_LightDirection[0];
								dir[1] = GetApp()->m_Scene.m_LightDirection[1];
								dir[2] = GetApp()->m_Scene.m_LightDirection[2];
								break;

							case 1:
								// rotate 90
								dir[0] = -GetApp()->m_Scene.m_LightDirection[2];
								dir[1] = GetApp()->m_Scene.m_LightDirection[1];
								dir[2] = GetApp()->m_Scene.m_LightDirection[0];
								break;

							case 2:
								// rotate 180
								dir[0] = -GetApp()->m_Scene.m_LightDirection[0];
								dir[1] = GetApp()->m_Scene.m_LightDirection[1];
								dir[2] = -GetApp()->m_Scene.m_LightDirection[2];
								break;

							case 3:
								// rotate 270
								dir[0] = GetApp()->m_Scene.m_LightDirection[2];
								dir[1] = GetApp()->m_Scene.m_LightDirection[1];
								dir[2] = -GetApp()->m_Scene.m_LightDirection[0];
								break;

							default:
								break;
						}

						/* fx_sunlight: the mesh's colours from the level's re-baked curve, taken from a render copy
						 * while the normals are still there; the cached section keeps the game's bake below. Morph
						 * nodes (nParts >= 3) re-upload the game's colours each frame, so they stay stock. */
						if (nParts < 3)
							pSunVerts = turok_sunlight_section(newVertices, nVertices, dir);
						for (cVertex=0; cVertex<nVertices; cVertex++)
						{
							pVert = &newVertices[cVertex];

							dot = ((pVert->n.n[0]*dir[0]
									+ pVert->n.n[1]*dir[1]
									+ pVert->n.n[2]*dir[2]) + 16384) >> 9;

							dot = (dot < 0) ? 0 : ((dot > 63) ? 63 : dot);

							pVert->v.cn[0] = light_table_red[dot];
							pVert->v.cn[1] = light_table_green[dot];
							pVert->v.cn[2] = light_table_blue[dot];
						}
					}

				/* Build the native mesh from the same decoded stream. The mesh is owned by this cache
				 * entry: when the cart cache drops the block (it re-decompresses at a new address by
				 * design) the handle is released at end of frame.
				 * `nParts >= 3` is CGeometry__Morph's gate, but it is also how
				 * AI_OBJECT_CHARACTER_HUMAN1 and the player select a switchable model part, and every
				 * part is a complete static model, so every part gets a mesh. A true morph node's
				 * destination part is stale after decompress; CGeometry__Morph re-uploads it each frame
				 * through tgfx_mesh_update_verts(). The dedup hash is salted for these nodes so a morph
				 * destination cannot alias a frame-source part's mesh. There is no display-list
				 * fallback: a section without a mesh draws nothing. */
				{
					uint64_t hashSalt = 0;
					if (nParts >= 3)
						hashSalt = (uint64_t)(uintptr_t) newVertices * 0x9E3779B97F4A7C15ULL;
					tgfx_owner_begin(*ppceTarget);
					pbNewGameSection->m_tgfxMesh =
						(DWORD) turokNativeBuildSectionMesh(facets, nFacets,
						                                     pSunVerts ? (Vtx*) pSunVerts : newVertices, nVertices,
						                                     hashSalt, ORDERBYTES(((CROMSection*) pbROMSection)->m_nTextureSet),
						                                     (const void*) pbNewGameSection->m_TextureLoader.m_rpTextureSet);
					tgfx_owner_end();
				}


					sectionOffset += newSectionSize;
					CIndexedSet__SetBlockCount(&isNewSection, 2);
					CIndexedSet__SetNextOffset(&isNewSection, sectionOffset);

   				partOffset += sectionOffset;
   				CIndexedSet__SetBlockCount(&isNewPart, cSection + 1);
   				CIndexedSet__SetNextOffset(&isNewPart, partOffset);

					CIndexedSet__Destruct(&isSection);
					CIndexedSet__Destruct(&isNewSection);
            }

				partsOffset += partOffset;
				CIndexedSet__SetBlockCount(&isNewParts, cPart + 1);
				CIndexedSet__SetNextOffset(&isNewParts, partsOffset);

				CIndexedSet__Destruct(&isPart);
				CUnindexedSet__Destruct(&usPStream);
				CUnindexedSet__Destruct(&usVertices);
			}

			nodeOffset += partsOffset;
			CIndexedSet__SetBlockCount(&isNewNode, 4);
			CIndexedSet__SetNextOffset(&isNewNode, nodeOffset);

			nodesOffset += nodeOffset;
			CIndexedSet__SetBlockCount(&isNewNodes, cNode + 1);
			CIndexedSet__SetNextOffset(&isNewNodes, nodesOffset);

			CIndexedSet__Destruct(&isNode);
			CIndexedSet__Destruct(&isNewNode);
			CIndexedSet__Destruct(&isParts);
			CIndexedSet__Destruct(&isNewParts);
		}

		offset += nodesOffset;
		CIndexedSet__SetBlockCount(&isNewGeometry, 2);
		CIndexedSet__SetNextOffset(&isNewGeometry, offset);

		CIndexedSet__Destruct(&isNewGeometry);
		CIndexedSet__Destruct(&isNewNodes);
	}

	CCacheEntry__DeallocAndReplaceData(pThis->m_pceGeometry, pBytes, allocSize);

	CIndexedSet__Destruct(&isNodes);
	CIndexedSet__Destruct(&isGeometry);
}

void CGeometry__MorphInc(CGeometry *pThis, int nNode, float Increment)
{
	CIndexedSet				isGeometry;
	CGameGeometryInfo		*pInfo;

	if (!pThis->m_pceGeometry)
		return;

	CIndexedSet__ConstructFromRawData(&isGeometry,
												 CCacheEntry__GetData(pThis->m_pceGeometry),
												 FALSE);

	pInfo = (CGameGeometryInfo*) CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_info);
	// only one morph per frame
	if (pInfo->m_MorphFrameNumber != frame_number)
	{
		/* PORT: m_cMorph is a float in the byte-parsed geometry-info block; a direct
		 * read-modify-write emits vldr/vstr which fault on a non-4-aligned buffer on ARM11.
		 * Route through the unaligned-safe accessor (integer ldr) + a noinline byte store. */
		float _cMorph = turok_rd_f32(&pInfo->m_cMorph) + Increment;
		turok_memcpy_unaligned(&pInfo->m_cMorph, &_cMorph, sizeof _cMorph);

		CGeometry__Morph(pThis, nNode, _cMorph);
	}


	CIndexedSet__Destruct(&isGeometry);
}

void CGeometry__Morph(CGeometry *pThis, int nNode, float Frame)
{
	CIndexedSet				isGeometry,
								isNodes, isNode,
								isParts, isFramePart[2], isDestPart,
								isSection[2], isDestSection;
	CGameGeometryInfo		*pInfo;
	void						*pbNodes, *pbNode,
								*pbParts, *pbPart,
								*pbSection, *pbData;
	int						nParts,
								cSection, nDestSections, nSections[2],
								nDestVertices, nVertices[2], cVert;

	float						fraction;
	int						frame,
								i,
								c1, c2,
								s1, s2;

	Vtx						*destVertices, *pDestVert,
								*vertices[2], *pV1, *pV2;

	if (!pThis->m_pceGeometry)
		return;

	CIndexedSet__ConstructFromRawData(&isGeometry,
												 CCacheEntry__GetData(pThis->m_pceGeometry),
												 FALSE);

	pInfo = (CGameGeometryInfo*) CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_info);
	// only one morph per frame
	if (pInfo->m_MorphFrameNumber != frame_number)
	{
		pInfo->m_MorphFrameNumber = frame_number;

		pbNodes = CIndexedSet__GetBlock(&isGeometry, CART_GEOMETRY_isNodes);
		CIndexedSet__ConstructFromRawData(&isNodes, pbNodes, FALSE);

		if (nNode < CIndexedSet__GetBlockCount(&isNodes))
		{
			pbNode = CIndexedSet__GetBlock(&isNodes, nNode);
			CIndexedSet__ConstructFromRawData(&isNode, pbNode, FALSE);

   		pbParts = CIndexedSet__GetBlock(&isNode, CART_NODE_isParts);

   		// all parts in node
			CIndexedSet__ConstructFromRawData(&isParts, pbParts, FALSE);

			nParts = CIndexedSet__GetBlockCount(&isParts);
			if (nParts >= 3)
			{
				pbPart = CIndexedSet__GetBlock(&isParts, even_odd);
				CIndexedSet__ConstructFromRawData(&isDestPart, pbPart, FALSE);
				nDestSections = CIndexedSet__GetBlockCount(&isDestPart);

				while (Frame < 0)
					Frame += nParts - 2;
				while (Frame >= (nParts - 2))
					Frame -= nParts - 2;

				/* PORT: float store into the byte-parsed geometry-info block — vstr faults on a
				 * non-4-aligned buffer on ARM11; write via a noinline byte copy from an aligned local. */
				turok_memcpy_unaligned(&pInfo->m_cMorph, &Frame, sizeof Frame);

				fraction = Frame - (int) Frame;
				c2 = (int) (fraction*256);
				c1 = 256 - c2;

				s2 = (int) (fraction*65536);
				s1 = 65536 - s2;

				for (i=0; i<2; i++)
				{
					frame = ((((int) Frame) + i) % (nParts - 2)) + 2;
					pbPart = CIndexedSet__GetBlock(&isParts, frame);

					CIndexedSet__ConstructFromRawData(&isFramePart[i], pbPart, FALSE);

					nSections[i] = CIndexedSet__GetBlockCount(&isFramePart[i]);
				}


				if ((nSections[0] == nDestSections) && (nSections[1] == nDestSections))
				{
					for (cSection=0; cSection<nDestSections; cSection++)
					{
						pbSection = CIndexedSet__GetBlock(&isDestPart, cSection);
						CIndexedSet__ConstructFromRawData(&isDestSection, pbSection, FALSE);

						pbData = CIndexedSet__GetBlock(&isDestSection, 1);
						nDestVertices = *((DWORD*) pbData);
						destVertices = (Vtx*) *(((DWORD*) pbData) + 1);

						for (i=0; i<2; i++)
						{
							pbSection = CIndexedSet__GetBlock(&isFramePart[i], cSection);
							CIndexedSet__ConstructFromRawData(&isSection[i], pbSection, FALSE);

							pbData = CIndexedSet__GetBlock(&isSection[i], 1);
							nVertices[i] = *((DWORD*) pbData);
							vertices[i] = (Vtx*) *(((DWORD*) pbData) + 1);
						}

						if ((nVertices[0] == nDestVertices) && (nVertices[1] == nDestVertices))
						{
							for (cVert=0; cVert<nDestVertices; cVert++)
							{
								pDestVert = &destVertices[cVert];

								pV1 = &vertices[0][cVert];
								pV2 = &vertices[1][cVert];

	#define BlendShort(s1, s2, v1, v2) ((short) ((((v1)*(int)(s1)) + ((v2)*(int)(s2))) >> 16))
	#define BlendChar(c1, c2, v1, v2) ((signed char) ((((v1)*(int)(c1)) + ((v2)*(int)(c2))) >> 8))

								pDestVert->n.ob[0] = BlendShort(s1, s2, pV1->n.ob[0], pV2->n.ob[0]);
								pDestVert->n.ob[1] = BlendShort(s1, s2, pV1->n.ob[1], pV2->n.ob[1]);
								pDestVert->n.ob[2] = BlendShort(s1, s2, pV1->n.ob[2], pV2->n.ob[2]);

								pDestVert->n.n[0] = BlendChar(c1, c2, pV1->n.n[0], pV2->n.n[0]);
								pDestVert->n.n[1] = BlendChar(c1, c2, pV1->n.n[1], pV2->n.n[1]);
								pDestVert->n.n[2] = BlendChar(c1, c2, pV1->n.n[2], pV2->n.n[2]);
							}
						}

						/* Native mesh: the destination part's VBO/AABB was built at decompress
						 * from the initial array. Mirror this frame's in-place blend into the
						 * mesh so the drawn part (portals, morph props, animated water) is the
						 * live pose rather than the decompress-time one. */
						if (nDestVertices > 0 &&
						    (nVertices[0] == nDestVertices) && (nVertices[1] == nDestVertices)) {
							CGameSection *pGameSect = (CGameSection*) CIndexedSet__GetBlock(&isDestSection, 0);
							if (pGameSect && pGameSect->m_tgfxMesh != (DWORD) TGFX_NULL)
								tgfx_mesh_update_verts((TGfxMesh) pGameSect->m_tgfxMesh,
								                       (const TGfxVtxN64 *) destVertices, nDestVertices);
						}

						CIndexedSet__Destruct(&isDestSection);
						CIndexedSet__Destruct(&isSection[0]);
						CIndexedSet__Destruct(&isSection[1]);
					}
				}

				CIndexedSet__Destruct(&isDestPart);
				CIndexedSet__Destruct(&isFramePart[0]);
				CIndexedSet__Destruct(&isFramePart[1]);
			}

			CIndexedSet__Destruct(&isParts);
			CIndexedSet__Destruct(&isNode);
		}

		CIndexedSet__Destruct(&isNodes);
	}

	CIndexedSet__Destruct(&isGeometry);
}


