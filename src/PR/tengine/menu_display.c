// menu_display.c: OPTIONS > DISPLAY.

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "turok_config.h"
#include "turok_hdtex.h"
#include "turok_models.h"
#include "turok_german.h"
#include "turok_language.h"

static char	text_fpscap_on[]  = {"30 fps cap on"};	// framecap30 1: present at most every 2nd display refresh
static char	text_fpscap_off[] = {"30 fps cap off"};	// framecap30 0 (PC default; the 3DS default is on)
static char	text_hdtex_on[]   = {"hd textures"};		// hdtex 1: the HD pack over the n64 set (port/src/common/08_hdtex.inc)
static char	text_hdtex_off[]  = {"n64 textures"};		// hdtex 0 (default): the cart's own textures, baked (n64_textures.pak)
static char	text_hdtex_raw[]  = {"n64 textures raw"};	// the n64 set without the baked pack: the runtime decode
/* The texture row's label (what is actually drawn) and its action. Without hd_textures.pak the row
 * names the n64 set it shows and does nothing. */
static char *options_hdtex_label(void)
{
	return (turokHdInstalled() && turokHdEnabled()) ? text_hdtex_on
	     : turokN64PackInstalled() ? text_hdtex_off : text_hdtex_raw;
}
static void options_hdtex_toggle(void)
{
	if (turokHdInstalled())
		turokHdSetEnabled(!turokHdEnabled());
}
static char	text_models_old[] = {"original models"};	// new_models 0 (default), or no pack
static char	text_models_new[] = {"new models"};		// new_models 1: the model pack's (port/include/turok_models.h)
/* As the texture row: without new_models.pak it names the original set and does nothing. */
static char *options_models_label(void)
{
	return turokModelsEnabled() ? text_models_new : text_models_old;
}
static void options_models_toggle(void)
{
	if (turokModelsInstalled())
		turokModelsSetEnabled(!turokModelsEnabled());
}
static char	text_language[] = {"language english"};	// each language says its own (port/include/turok_language.h); german is the German version
static char	text_effects[] = {"effects"};	/* -> the EFFECTS submenu (graphics effects), defined below */
/* The frame readout (turok.cfg perf_readout, port/include/turok_perfstats.h): off, the corner readout, or the
 * readout plus a line every 5 s to perf.log. The row cycles through the three. */
static char	text_perf_off[] = {"frame stats off"};
static char	text_perf_on[]  = {"frame stats on"};
static char	text_perf_log[] = {"frame stats log"};
static char *options_perf_label(void)
{
	return g_cfg_perf_readout == 2 ? text_perf_log : g_cfg_perf_readout == 1 ? text_perf_on : text_perf_off;
}
static void options_perf_step(int step)
{
	g_cfg_perf_readout += step;
	if (g_cfg_perf_readout > 2) g_cfg_perf_readout = 0;
	if (g_cfg_perf_readout < 0) g_cfg_perf_readout = 2;
}
static char	text_crosshair_off[] = {"crosshair off"};	// crosshair 0 (default)
static char	text_crosshair_on[]  = {"crosshair on"};	// crosshair 1: onscrn.c COnScreen__StageCrosshair
static char	text_crosshair_dot[] = {"crosshair dot"};	// crosshair 2: a small white dot
/* ── DISPLAY submenu (3D, HUD, crosshair, 30 fps cap, antialiasing, textures, models, frame stats, effects, language) ──
 * Shared by the PC and the 3DS: a sub-mode of the options screen. The main-menu row "display" opens a small box, one row
 * per DISPLAY_ROW_* that display_row_shown() has on this machine. State = FILE-SCOPE STATICS ONLY (never COptions/CEngineApp
 * fields — the struct-growth layout-corruption gotcha). The rows drive turok.cfg values applied LIVE
 * (turok3dsRefreshStereo; the fps cap is read at every present; turokHdSetEnabled re-selects every texture at its next
 * draw), so a toggle takes effect immediately. LARGE_FONT = plain words + digits only (no ':' / '-' / '.'). */
static char	text_back_row[]     = {"back"};
static int	s_DisplayActive = 0;	/* 1 = the display submenu is showing */
static int	s_DisplaySel    = 0;	/* selected row, a DISPLAY_ROW_* */
#define DISPLAY_ROW_3DSTYLE		(0)			/* 3DS */
#define DISPLAY_ROW_STRENGTH	(1)			/* 3DS */
#define DISPLAY_ROW_HUD			(2)			/* 3DS: health, lives and ammo on the top / bottom screen */
#define DISPLAY_ROW_CROSSHAIR	(3)
#define DISPLAY_ROW_FPSCAP		(4)
#define DISPLAY_ROW_AA			(5)			/* 3DS: 2x antialiasing */
#define DISPLAY_ROW_HDTEX		(6)
#define DISPLAY_ROW_MODELS		(7)			/* original / new models */
#define DISPLAY_ROW_PERF		(8)			/* frame stats off / on / log */
#define DISPLAY_ROW_EFFECTS		(9)			/* -> the EFFECTS submenu (graphics effects) */
#define DISPLAY_ROW_LANGUAGE	(10)
#define DISPLAY_ROW_BACK		(11)
#define DISPLAY_ROWS			(12)
#define DISPLAY_WIDTH			(216)
#define DISPLAY_HEIGHT			(20 + display_rows_above(DISPLAY_ROWS) * DISPLAY_ROW_SP)	/* 12 top + the rows + 8 bottom */
#define DISPLAY_X				((320/2) - (DISPLAY_WIDTH/2))
#define DISPLAY_Y				((240/2) - (DISPLAY_HEIGHT/2))
#define DISPLAY_ROW_SP			(16)
#define DISPLAY_MENU_Y			(DISPLAY_Y + 12)
/* Is this row in the menu? The selection, the box height, the selection bar and the drawing all ask here. */
static int display_row_shown(int row)
{
	switch (row)
	{
#ifndef PLATFORM_3DS
		case DISPLAY_ROW_3DSTYLE:
		case DISPLAY_ROW_STRENGTH:
		case DISPLAY_ROW_HUD:
		case DISPLAY_ROW_AA:
			return 0;
#endif
		default:
			return 1;
	}
}
static int display_rows_above(int row)	/* the rows shown above this one */
{
	int i, n = 0;
	for (i = 0; i < row; i++) n += display_row_shown(i);
	return n;
}
static int display_row_next(int row, int dir)	/* the next row shown, dir +1 down / -1 up, around the ends */
{
	do row = (row + dir + DISPLAY_ROWS) % DISPLAY_ROWS; while (!display_row_shown(row));
	return row;
}

#ifdef PLATFORM_3DS
/* The display submenu's 3DS rows. */
static char	text_3d_classic[]   = {"3d style classic"};	// stereo_deep 0: the shallow 3D of the first releases
static char	text_3d_deep[]      = {"3d style deep"};	// stereo_deep 1 (default): as deep as Forsaken; cutscenes stay classic
static char	text_hud_top[]      = {"hud on top screen"};	// hud_bottom 0: health, lives and ammo as on the N64
static char	text_hud_bottom[]   = {"hud on bottom screen"};	// hud_bottom 1 (default): along the top of the bottom screen, over the map if it is up
static char	text_aa_off[]       = {"2x antialiasing off"};
static char	text_aa_on[]        = {"2x antialiasing on"};
static char	text_str_low[]      = {"3d depth low"};		// stereo_strength named levels (avoid the font '.' gap)
static char	text_str_med[]      = {"3d depth med"};
static char	text_str_high[]     = {"3d depth high"};
static char	text_str_max[]      = {"3d depth max"};
static char	*s_str_labels[4]    = { text_str_low, text_str_med, text_str_high, text_str_max };
static const float s_str_levels[4] = { 1.0f, 1.5f, 2.0f, 3.0f };	/* stereo_strength cycler values */
static int display_strength_index(void)
{
	int i, best = 0; float bd = 1e9f;
	for (i = 0; i < 4; i++) { float d = g_cfg_stereo_strength - s_str_levels[i]; if (d < 0) d = -d; if (d < bd) { bd = d; best = i; } }
	return best;
}
#endif

void options_display_open(void) { s_DisplayActive = 1 ; s_DisplaySel = display_row_next(DISPLAY_ROW_BACK, 1) ; }
int  options_display_active(void) { return s_DisplayActive ; }

//------------------------------------------------------------------------
// DISPLAY submenu — a sub-mode of the options screen. Every row activates (A / Enter): it toggles, cycles or opens a
// submenu; on PC left / right change a setting as well. Back saves + returns. All applied LIVE. On the 3DS B (cancel)
// also backs out. Stereo is only visible on real HW.
//------------------------------------------------------------------------
INT32 options_display_update(COptions *pThis)
{
	(void)pThis ;

	if (CEngineApp__MenuDown(GetApp()))
	{
		BarTimer = 0 ;
		s_DisplaySel = display_row_next(s_DisplaySel, 1) ;
	}
	if (CEngineApp__MenuUp(GetApp()))
	{
		BarTimer = 0 ;
		s_DisplaySel = display_row_next(s_DisplaySel, -1) ;
	}

	{	int back = 0, step = 0 ;
		if (g_turok_menu_cancel) { g_turok_menu_cancel = 0 ; back = 1 ; }	/* B = back out of the submenu */

		if (!back && CTControl__IsUseMenu(pCTControl))
			step = 1 ;
#ifndef PLATFORM_3DS
		else if (s_DisplaySel != DISPLAY_ROW_EFFECTS && s_DisplaySel != DISPLAY_ROW_BACK)
			step = options_step(options_delta()) ;
#endif
		if (step)
		{
			switch (s_DisplaySel)
			{
#ifdef PLATFORM_3DS
				case DISPLAY_ROW_3DSTYLE:
					g_cfg_stereo_deep ^= 1 ; turok3dsRefreshStereo() ; break ;
				case DISPLAY_ROW_STRENGTH:
					g_cfg_stereo_strength = s_str_levels[(display_strength_index() + 1) & 3] ;
					turok3dsRefreshStereo() ; break ;
				case DISPLAY_ROW_HUD:
					g_cfg_hud_bottom ^= 1 ; break ;
				case DISPLAY_ROW_AA:
					g_cfg_antialias ^= 1 ; break ;	/* the next frame's targets (gfx_3ds.c) */
#endif
				case DISPLAY_ROW_CROSSHAIR:
					g_cfg_crosshair = (g_cfg_crosshair + step + 3) % 3 ; break ;
				case DISPLAY_ROW_FPSCAP:
					g_cfg_framecap30 ^= 1 ; break ;
				case DISPLAY_ROW_HDTEX:
					options_hdtex_toggle() ; break ;
				case DISPLAY_ROW_MODELS:
					options_models_toggle() ; break ;
				case DISPLAY_ROW_PERF:
					options_perf_step(step) ; break ;
				case DISPLAY_ROW_EFFECTS:
					MenuEffects_Open() ; return -1 ;
				case DISPLAY_ROW_LANGUAGE:
					g_cfg_language = (g_cfg_language + step + TUROK_LANGUAGES) % TUROK_LANGUAGES ;
					turokGermanPrepare() ; break ;
				default: /* DISPLAY_ROW_BACK */
					back = 1 ; break ;
			}
		}

		if (back)
		{
			turokConfigSave() ;			/* persist the choices */
			s_DisplayActive = 0 ;
		}
	}

	return -1 ;
}

void options_display_draw(COptions *pThis)
{
	int   i, y ;
	char *line ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(DISPLAY_X, DISPLAY_Y,
							  DISPLAY_X+DISPLAY_WIDTH, DISPLAY_Y+DISPLAY_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = DISPLAY_MENU_Y + display_rows_above(s_DisplaySel) * DISPLAY_ROW_SP ;
	CPause__InitPolygon() ;
	CPause__DrawBar(DISPLAY_X+8, y-1, DISPLAY_WIDTH-16, DISPLAY_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT: plain words + digits, no ':' / '-' / '.')
	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = DISPLAY_MENU_Y ;
	for (i = 0; i < DISPLAY_ROWS; i++)
	{
		if (!display_row_shown(i))
			continue ;
		switch (i)
		{
#ifdef PLATFORM_3DS
			case DISPLAY_ROW_3DSTYLE:  line = g_cfg_stereo_deep ? text_3d_deep : text_3d_classic ; break ;
			case DISPLAY_ROW_STRENGTH: line = s_str_labels[display_strength_index()] ; break ;
			case DISPLAY_ROW_HUD:      line = g_cfg_hud_bottom ? text_hud_bottom : text_hud_top ; break ;
			case DISPLAY_ROW_AA:       line = g_cfg_antialias ? text_aa_on : text_aa_off ; break ;
#endif
			case DISPLAY_ROW_CROSSHAIR: line = g_cfg_crosshair == 2 ? text_crosshair_dot : g_cfg_crosshair ? text_crosshair_on : text_crosshair_off ; break ;
			case DISPLAY_ROW_FPSCAP:   line = g_cfg_framecap30 ? text_fpscap_on : text_fpscap_off ; break ;
			case DISPLAY_ROW_HDTEX:    line = options_hdtex_label() ; break ;
			case DISPLAY_ROW_MODELS:   line = options_models_label() ; break ;
			case DISPLAY_ROW_PERF:     line = options_perf_label() ; break ;
			case DISPLAY_ROW_EFFECTS:  line = text_effects ; break ;
			case DISPLAY_ROW_LANGUAGE: line = text_language ; break ;
			default:                   line = text_back_row ; break ;
		}

		COnScreen__SetRowColor(i == s_DisplaySel) ;

		COnScreen__DrawText(line, DISPLAY_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += DISPLAY_ROW_SP ;
	}
}
