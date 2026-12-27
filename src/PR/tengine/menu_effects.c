// menu_effects.c: OPTIONS > DISPLAY > EFFECTS, the graphics effects (port/include/turok_fx.h). Each applies at the
// next frame.

#include "cppu64.h"
#include "tengine.h"
#include "menu.h"
#include "turok_fx.h"

static const char *const	text_fx_preset[] =
	{"preset off", "preset low", "preset medium", "preset high", "preset custom"} ;
/* by TURFX_WATER_*: off, the sky, the live mirror, the baked surroundings; the row steps from low to high (turok_fx_water_next) */
static const char *const	text_fx_water[] =
	{"water mirror off", "water mirror low", "water mirror high", "water mirror medium"} ;
static const char *const	text_fx_ripple[] = {"water ripple off", "water ripple on", "water ripple glints"} ;
static const char *const	text_fx_glow[] = {"glow off", "glow halos", "glow halos wide"} ;
static const char *const	text_fx_light[] = {"flame light off", "flame light on"} ;
static const char *const	text_fx_rays[] = {"sun rays off", "sun rays on"} ;
static const char *const	text_fx_shadows[] = {"sun shadows off", "sun shadows on", "sun shadows shaped"} ;
/* baked when a level loads: it costs nothing in a frame, and a change shows from the next level on */
static const char *const	text_fx_sunlight[] =
	{"sunlight stock", "sunlight low at load", "sunlight mid at load", "sunlight high at load"} ;
static const char *const	text_fx_heat[] =
	{"heat warp off", "heat warp low", "heat warp medium", "heat warp high"} ;
static const char *const	text_fx_grass[] = {"ground detail off", "ground detail on"} ;

/* The preset is not a setting: it is what the rows below match. */
static const char *preset_label(int row)
{
	return text_fx_preset[turok_fx_preset_get()] ;
}

static void preset_step(int row, int dir)
{
	turok_fx_preset_next() ;
}

static void water_step(int row, int dir)
{
	g_cfg_fx_water = turok_fx_water_next() ;
}

static const MenuRow	s_Rows[] =
{
	{.label = preset_label, .step = preset_step},
	{MENU_SETTING(g_cfg_fx_water, text_fx_water), .step = water_step, .cost = MENU_COST_GPU},
	/* the 3DS has no glints */
	{.texts = text_fx_ripple, .value = &g_cfg_fx_water_warp, .values = TURFX_WARP_MAX + 1, .cost = MENU_COST_GPU},
	{MENU_SETTING(g_cfg_fx_glow, text_fx_glow), .cost = MENU_COST_CPU},
	{MENU_SETTING(g_cfg_fx_lights, text_fx_light), .cost = MENU_COST_CPU},	/* with the glow on */
	{MENU_SETTING(g_cfg_fx_rays, text_fx_rays), .cost = MENU_COST_GPU},
	{MENU_SETTING(g_cfg_fx_shadows, text_fx_shadows), .cost = MENU_COST_CPU},
	{MENU_SETTING(g_cfg_fx_sunlight, text_fx_sunlight)},
	{MENU_SETTING(g_cfg_fx_heat, text_fx_heat), .cost = MENU_COST_GPU},
	{MENU_SETTING(g_cfg_fx_grass, text_fx_grass), .cost = MENU_COST_BOTH},
	MENU_BACK
} ;

#define FX_WIDTH		(280)		/* the longest label (21 large glyphs at 0.8) and the cost */

static const Menu	s_Menu =
{
	MENU_ROWS(s_Rows), .width = FX_WIDTH, .row_height = 16, .margin = 20, .leave = turokConfigSave
} ;

void MenuEffects_Open(void)
{
	MenuOpen(&s_Menu) ;
}
