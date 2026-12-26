// menu_effects.c: OPTIONS > DISPLAY > EFFECTS.

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "turok_config.h"

//------------------------------------------------------------------------
// EFFECTS submenu (graphics effects, port/include/turok_fx.h) — a sub-mode of the options screen, entered
// from the DISPLAY submenu. One row per effect; activate (A / Enter) cycles its setting, back (or B) saves
// turok.cfg and returns. Every setting applies at the next frame.
// State = FILE-SCOPE STATICS ONLY (the struct-growth layout gotcha). LARGE_FONT: lowercase, digits, spaces.
//------------------------------------------------------------------------
#include "turok_fx.h"
static char	text_fx_water_off[]  = {"water reflection off"};
static char	text_fx_water_1[]    = {"water reflects sky"};
static char	text_fx_water_2[]    = {"water live mirror"};
static char	text_fx_water_3[]    = {"water baked mirror"};
static char	text_fx_wwarp_off[]  = {"water ripple off"};
static char	text_fx_wwarp_1[]    = {"water ripple on"};
static char	text_fx_wwarp_2[]    = {"water ripple glints"};
static char	text_fx_glow_off[]   = {"glow off"};
static char	text_fx_glow_1[]     = {"glow halos"};
static char	text_fx_glow_2[]     = {"glow halos wide"};
static char	text_fx_light_off[]  = {"flame light off"};
static char	text_fx_light_on[]   = {"flame light on"};
static char	text_fx_rays_off[]   = {"sun rays off"};
static char	text_fx_rays_on[]    = {"sun rays on"};
static char	text_fx_shad_off[]   = {"sun shadows off"};
static char	text_fx_shad_on[]    = {"sun shadows on"};
static char	text_fx_shad_2[]     = {"sun shadows shaped"};
/* fx_sunlight: baked when a level loads (no per frame cost), so a change shows from the next level on */
static char	text_fx_sunl_off[]   = {"sunlight stock"};
static char	text_fx_sunl_1[]     = {"sunlight low at load"};
static char	text_fx_sunl_2[]     = {"sunlight mid at load"};
static char	text_fx_sunl_3[]     = {"sunlight high at load"};
static char	text_fx_pre_off[]    = {"preset off"};
static char	text_fx_pre_low[]    = {"preset low"};
static char	text_fx_pre_med[]    = {"preset medium"};
static char	text_fx_pre_high[]   = {"preset high"};
static char	text_fx_pre_custom[] = {"preset custom"};
/* the cost hint beside each effect row: which processor pays most (the device estimates, DEVICE_PLAN). The
 * sunlight row has none: it costs nothing per frame (a load-time re-bake, its labels say "at load"). */
static char	text_fx_cost_gpu[]   = {"gpu"};
static char	text_fx_cost_cpu[]   = {"cpu"};
static char	text_fx_heat_off[]   = {"heat warp off"};
static char	text_fx_heat_1[]     = {"heat warp low"};
static char	text_fx_heat_2[]     = {"heat warp medium"};
static char	text_fx_heat_3[]     = {"heat warp high"};
static char	text_fx_grass_off[]  = {"ground detail off"};
static char	text_fx_grass_on[]   = {"ground detail on"};
/* the ground detail row (the shell grass, turok_fx.h seam 7) costs both processors (a record per grass section,
 * shells of fill): "cpu+gpu". The large font has no '+' (it would draw a K), so the plus is the small font's glyph
 * between two large-font words. */
static char	text_fx_cost_plus[]  = {"+"};
static char	text_fx_back[]       = {"back"};
static int	s_FxActive = 0;		/* 1 = the effects submenu is showing */
static int	s_FxSel    = 0;		/* selected row 0..FX_ROWS-1 */
#define FX_ROW_PRESET	(0)			/* derived from the rows below (turok_fx_preset_get), never stored */
#define FX_ROW_WATER	(1)
#define FX_ROW_WWARP	(2)
#define FX_ROW_GLOW		(3)
#define FX_ROW_LIGHT	(4)			/* with the glow on */
#define FX_ROW_RAYS		(5)
#define FX_ROW_SHADOWS	(6)
#define FX_ROW_SUNLIGHT	(7)
#define FX_ROW_HEAT		(8)
#define FX_ROW_GRASS	(9)
#define FX_ROWS			(11)
#define FX_WIDTH		(280)		/* the longest label (21 large glyphs at 0.8) + the cost column */
#define FX_HEIGHT		(196)		/* 12 top + FX_ROWS x FX_ROW_SP + 8 */
#define FX_COST_X		(FX_X + FX_WIDTH - 12 - 3*8)	/* three glyphs at the cost column's 0.6 scale (7.2 px) */
#define FX_X			((320/2) - (FX_WIDTH/2))
#define FX_Y			((240/2) - (FX_HEIGHT/2))
#define FX_ROW_SP		(16)
#define FX_MENU_Y		(FX_Y + 12)

void options_fx_open(void) { s_FxActive = 1 ; s_FxSel = 0 ; }
int  options_fx_active(void) { return s_FxActive ; }

INT32 options_fx_update(COptions *pThis)
{
	int back = 0 ;
	(void)pThis ;
	if (CEngineApp__MenuDown(GetApp())) { BarTimer = 0 ; if (++s_FxSel >= FX_ROWS) s_FxSel = 0 ; }
	if (CEngineApp__MenuUp(GetApp()))   { BarTimer = 0 ; if (--s_FxSel < 0) s_FxSel = FX_ROWS-1 ; }
	if (g_turok_menu_cancel) { g_turok_menu_cancel = 0 ; back = 1 ; }
	if (!back && CTControl__IsUseMenu(pCTControl))
	{
		switch (s_FxSel)
		{
			case FX_ROW_PRESET:  turok_fx_preset_next() ; break ;
			case FX_ROW_WATER:   g_cfg_fx_water   = turok_fx_water_next() ; break ;
			case FX_ROW_WWARP:   g_cfg_fx_water_warp = (g_cfg_fx_water_warp + 1) % (TURFX_WARP_MAX + 1) ; break ;
			case FX_ROW_GLOW:    g_cfg_fx_glow    = (g_cfg_fx_glow + 1) % 3 ; break ;
			case FX_ROW_LIGHT:   g_cfg_fx_lights  = !g_cfg_fx_lights ; break ;
			case FX_ROW_RAYS:    g_cfg_fx_rays    = !g_cfg_fx_rays ; break ;
			case FX_ROW_SHADOWS: g_cfg_fx_shadows = (g_cfg_fx_shadows + 1) % 3 ; break ;
			case FX_ROW_SUNLIGHT: g_cfg_fx_sunlight = (g_cfg_fx_sunlight + 1) % (TURFX_SUNLIGHT_MAX + 1) ; break ;
			case FX_ROW_HEAT:    g_cfg_fx_heat    = (g_cfg_fx_heat + 1) % 4 ; break ;
			case FX_ROW_GRASS:   g_cfg_fx_grass   = !g_cfg_fx_grass ; break ;
			default:             back = 1 ; break ;
		}
	}
	if (back)
	{
		turokConfigSave() ;
		s_FxActive = 0 ;
		s_FxSel = 0 ;
	}
	return -1 ;
}

void options_fx_draw(COptions *pThis)
{
	static char *glow_lbl[3] = { text_fx_glow_off, text_fx_glow_1, text_fx_glow_2 } ;
	static char *sunl_lbl[TURFX_SUNLIGHT_MAX + 1] = { text_fx_sunl_off, text_fx_sunl_1, text_fx_sunl_2, text_fx_sunl_3 } ;
	static char *wwarp_lbl[3] = { text_fx_wwarp_off, text_fx_wwarp_1, text_fx_wwarp_2 } ;
	static char *water_lbl[4] = { text_fx_water_off, text_fx_water_1, text_fx_water_2, text_fx_water_3 } ;	/* by stored value */
	static char *shad_lbl[3] = { text_fx_shad_off, text_fx_shad_on, text_fx_shad_2 } ;
	static char *heat_lbl[4] = { text_fx_heat_off, text_fx_heat_1, text_fx_heat_2, text_fx_heat_3 } ;
	static char *pre_lbl[5]  = { text_fx_pre_off, text_fx_pre_low, text_fx_pre_med, text_fx_pre_high, text_fx_pre_custom } ;
	int   i, y ;
	char *line, *cost ;
	if (pThis->m_Alpha == 0)
		return ;
	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(FX_X, FX_Y, FX_X+FX_WIDTH, FX_Y+FX_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;
	y = FX_MENU_Y + s_FxSel * FX_ROW_SP ;
	CPause__InitPolygon() ;
	CPause__DrawBar(FX_X+8, y-1, FX_WIDTH-16, FX_ROW_SP, pThis->m_Alpha) ;
	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = FX_MENU_Y ;
	for (i = 0; i < FX_ROWS; i++)
	{
		cost = NULL ;
		switch (i)
		{
			case FX_ROW_PRESET:  line = pre_lbl[turok_fx_preset_get() % 5] ; break ;
			case FX_ROW_WATER:   line = water_lbl[g_cfg_fx_water & 3] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_WWARP:   line = wwarp_lbl[g_cfg_fx_water_warp % (TURFX_WARP_MAX + 1)] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_GLOW:    line = glow_lbl[g_cfg_fx_glow % 3] ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_LIGHT:   line = g_cfg_fx_lights ? text_fx_light_on : text_fx_light_off ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_RAYS:    line = g_cfg_fx_rays ? text_fx_rays_on : text_fx_rays_off ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_SHADOWS: line = shad_lbl[g_cfg_fx_shadows % 3] ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_SUNLIGHT: line = sunl_lbl[g_cfg_fx_sunlight % (TURFX_SUNLIGHT_MAX + 1)] ; break ;
			case FX_ROW_HEAT:    line = heat_lbl[g_cfg_fx_heat % 4] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_GRASS:   line = g_cfg_fx_grass ? text_fx_grass_on : text_fx_grass_off ; cost = text_fx_cost_cpu ; break ;
			default:             line = text_fx_back ; break ;
		}
		COnScreen__SetRowColor(i == s_FxSel) ;
		COnScreen__DrawText(line, FX_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		if (cost && i == FX_ROW_GRASS)
		{	/* "cpu+gpu": cpu, the small font's plus, gpu, ending where the other rows' hint ends */
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(text_fx_cost_cpu, FX_COST_X - 27, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__PrepareSmallFont() ;
			COnScreen__SetFontScale(0.75, 0.75) ;
			COnScreen__DrawText(text_fx_cost_plus, FX_COST_X - 6, y + 3, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__PrepareLargeFont() ;
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(text_fx_cost_gpu, FX_COST_X, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__SetFontScale(0.8, 0.6) ;
		}
		else if (cost)
		{
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(cost, FX_COST_X, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__SetFontScale(0.8, 0.6) ;
		}
		y += FX_ROW_SP ;
	}
}
