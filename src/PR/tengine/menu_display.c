// menu_display.c: OPTIONS > DISPLAY. Every setting applies at once.

#include "cppu64.h"
#include "tengine.h"
#include "menu.h"
#include "turok_config.h"
#include "turok_hdtex.h"
#include "turok_models.h"
#include "turok_german.h"
#include "turok_language.h"
#include "plat_3ds.h"                   /* plat3dsWideSupported (self-guarded: the 3DS block is inside) */

static const char *const	text_crosshair[] = {"crosshair off", "crosshair on", "crosshair dot"} ;
static const char *const	text_fpscap[] = {"30 fps cap off", "30 fps cap on"} ;
static const char *const	text_hdtex[] = {"n64 textures raw", "n64 textures", "hd textures"} ;
static const char *const	text_models[] = {"original models", "new models"} ;
/* the frame readout (turok_perfstats.h); log: and a line to perf.log every 5 s */
static const char *const	text_perf[] = {"frame stats off", "frame stats on", "frame stats log"} ;

/* The row names the textures that are drawn: without hd_textures.pak it stays on the n64 set and does nothing.
 * "raw" is that set decoded as the game runs, without the baked n64_textures.pak. */
static const char *hdtex_label(int row)
{
	return text_hdtex[turokHdInstalled() && turokHdEnabled() ? 2 : turokN64PackInstalled() ? 1 : 0] ;
}

static void hdtex_step(int row, int dir)
{
	if (turokHdInstalled())
		turokHdSetEnabled(!turokHdEnabled()) ;
}

/* The same without new_models.pak. */
static const char *models_label(int row)
{
	return text_models[turokModelsEnabled() ? 1 : 0] ;
}

static void models_step(int row, int dir)
{
	if (turokModelsInstalled())
		turokModelsSetEnabled(!turokModelsEnabled()) ;
}

#ifdef PLATFORM_3DS
#define SIDEWAYS		FALSE			/* left/right do nothing here */

/* classic: the shallow 3D of the first releases, which the title and the cutscenes always have */
static const char *const	text_3dstyle[] = {"3d style classic", "3d style deep"} ;
static const char *const	text_strength[] = {"3d depth low", "3d depth med", "3d depth high", "3d depth max"} ;
/* health, lives and ammo */
static const char *const	text_hud[] = {"hud on top screen", "hud on bottom screen"} ;
static const char *const	text_aa[] = {"2x antialiasing off", "2x antialiasing on"} ;
/* the 800px top-screen mode, switched by the 3D slider (issue #8). Hidden where the panel cannot drive it. */
static const char *const	text_wide[] = {"800px mode off", "800px mode on"} ;
static BOOL wide_shown(void)
{
	return plat3dsWideSupported() ? TRUE : FALSE ;
}

/* The 3D depth is any number in turok.cfg; the row goes through four of them, from the nearest. */
static const float	StrengthLevels[4] = {1.0f, 1.5f, 2.0f, 3.0f} ;

static int strength_level(void)
{
	int	i, best = 0 ;

	for (i=1; i<4; i++)
		if (abs(g_cfg_stereo_strength - StrengthLevels[i]) < abs(g_cfg_stereo_strength - StrengthLevels[best]))
			best = i ;
	return best ;
}

static const char *strength_label(int row)
{
	return text_strength[strength_level()] ;
}

static void strength_step(int row, int dir)
{
	g_cfg_stereo_strength = StrengthLevels[(strength_level() + 1) % 4] ;
}
#else
#define SIDEWAYS		TRUE
#endif

static const MenuRow	s_Rows[] =
{
#ifdef PLATFORM_3DS
	{MENU_SETTING(g_cfg_stereo_deep, text_3dstyle), .changed = turok3dsRefreshStereo},
	{.label = strength_label, .step = strength_step, .changed = turok3dsRefreshStereo},
	{MENU_SETTING(g_cfg_hud_bottom, text_hud)},
#endif
	{MENU_SETTING(g_cfg_crosshair, text_crosshair)},
	{MENU_SETTING(g_cfg_framecap30, text_fpscap)},
#ifdef PLATFORM_3DS
	{MENU_SETTING(g_cfg_antialias, text_aa)},
	{MENU_SETTING(g_cfg_wide, text_wide), .shown = wide_shown},
#endif
	{.label = hdtex_label, .step = hdtex_step},
	{.label = models_label, .step = models_step},
	{MENU_SETTING(g_cfg_perf_readout, text_perf)},
	{.text = "effects", .open = MenuEffects_Open},
	/* one text: its translations are the languages' own names */
	{.text = "language english", .value = &g_cfg_language, .values = TUROK_LANGUAGES, .changed = turokGermanPrepare},
	MENU_BACK
} ;

#define DISPLAY_WIDTH		(216)

static const Menu	s_Menu =
{
	MENU_ROWS(s_Rows), .width = DISPLAY_WIDTH, .row_height = 16, .margin = 20,
	.sideways = SIDEWAYS, .leave = turokConfigSave
} ;

void MenuDisplay_Open(void)
{
	MenuOpen(&s_Menu) ;
}
