// Options.Cpp

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "tmove.h"
#include "audio.h"
#include "dlists.h"
#include "gfx16bit.h"
#include "turok_german.h"

/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// Position and dimentions of options screen
#define OPTIONS_WIDTH	(turokGerman() ? 266 : 208)		/* the German labels are longer */
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
/* PC: the draw-distance row plus the PC rows (resolution, fullscreen, fps cap, textures, enemies, frame stats, effects,
 * controls, gamepad) overflow the stock 210-tall box beyond the bottom of the 240px screen — grow the box,
 * tighten the header gap and the row spacing (OPTIONSBIG_SPACING 20, OPTIONSMENU_SPACING 10) so every row
 * stays on-screen. PC-only, so 3DS/N64 layout is byte-identical (the #else below). */
#define OPTIONS_HEIGHT	(262)
#define OPTIONSMENU_Y 			(OPTIONS_Y + 13)
/* six slider rows at 20 px + twelve visible small rows at 10 px (resolution, fullscreen, fps cap, textures, enemies,
 * frame stats, crosshair, effects, controls, gamepad, blood, exit): first row y=2, last (exit) y=2+6*20+11*10=232 */
#define OPTIONSBIG_SPACING		20
#define OPTIONSMENU_SPACING	10
#elif defined(PLATFORM_3DS)
/* 3DS: five extra rows vs stock (swap-sticks + recenter + invert + display + gamepad toggles, ~12px each) —
 * grow the box + tighten the header gap so every row stays on-screen (the last row lands ~y=232, within
 * 240). 3DS-only; the N64 build keeps the stock 210 box. */
#define OPTIONS_HEIGHT	(278)
#define OPTIONSMENU_Y 			(OPTIONS_Y + 22)
#ifdef THREEDS_UPDATER
/* 3DS with the self-updater: one more small row ("updates") than the box holds at 24 px. The sliders take the PC's
 * proven 22 px instead, so the rows keep their extent: last row (exit) at 3+6*22+8*12 = 231, as without it. */
#define OPTIONSBIG_SPACING		22
#define OPTIONSMENU_SPACING	12
#endif
#else
#define OPTIONS_HEIGHT	(210)
#define OPTIONSMENU_Y 			(OPTIONS_Y + 40)
#endif

#define OPTIONS_X			((320/2) - (OPTIONS_WIDTH/2))
#define OPTIONS_Y			((240/2) - (OPTIONS_HEIGHT/2))

// Position of menu selection

#ifndef OPTIONSBIG_SPACING		/* the PC layout and the 3DS-with-updater layout above set their own */
#define OPTIONSBIG_SPACING		24
#define OPTIONSMENU_SPACING	12
#endif

#define OPTIONSLIGHT_SPACING		24


#define	OPTIONS_SLIDER_HEIGHT		16
#define	OPTIONS_SLIDER_WIDTH			8
#define	OPTIONS_BAR_HEIGHT			8
#define	OPTIONS_BAR_WIDTH				128


typedef	struct s_Option
{
	int	Spacing ;
	char	*String ;
} t_Option;


/////////////////////////////////////////////////////////////////////////////
// Text
/////////////////////////////////////////////////////////////////////////////

#ifdef ENGLISH
// ---------------------- English text ---------------------------
static char	text_control_left[] = {"left handed"};
static char	text_control_right[] = {"right handed"};

static char	text_blood_off[] = {"no blood"};
static char	text_blood_red[] = {"red blood"};
static char	text_blood_green[] = {"green blood"};

static char	text_musicvolume[] = {"music volume"};
static char	text_sfxvolume[] = {"sfx volume"};
static char	text_opacity[] = {"opacity"};
#ifdef PLATFORM_PORT
/* PORT: the two analog-sensitivity sliders are repurposed as PER-STICK: m_HAnalog scales the whole LOOK/aim
 * stick (turn + look-pitch, control.c), m_VAnalog scales the MOVE stick (g_turok_forward/strafe, tmove.c).
 * (3DS Circle Pad + C-stick / a PC gamepad's two sticks.) N64 keeps the stock per-axis rows (the #else). */
static char	text_hanalog[] = {"look sensitivity"};
static char	text_vanalog[] = {"move sensitivity"};
#else
static char	text_hanalog[] = {"horizontal analog"};
static char	text_vanalog[] = {"vertical analog"};
#endif
static char	text_exit[] = {"exit"};
static char	text_levelicons[] = {"level icons"};
#endif


#ifdef KANJI
// ---------------------- Japanese text ---------------------------
static char	text_control_left[] = {0x24, 0x19, 0x13, 0x18, 0x27, 0x2F, -1};
static char	text_control_right[] = {0x21, 0x01, 0x13, 0x18, 0x27, 0x2F, -1};

static char	text_blood_off[] = {0x32, 0x21, 0x40, 0x2F, 0x04, 0x19, -1};
static char	text_blood_green[] = {0x32, 0x21, 0x40, 0x2F, 0x04, 0x27, -1};

static char	text_musicvolume[] = {0x1C, 0x3E, 0x41, 0x2C, 0x40, 0x07, -1};
static char	text_sfxvolume[] = {0x0A, 0x02, 0x27, 0x2F, -1};
static char	text_opacity[] = {0x13, 0x02, 0x1e, 0x01, 0xab, -1};
static char	text_hanalog[] = {0x00, 0x14, 0x25, 0x29, 0x8D, 0x8F, -1};
static char	text_vanalog[] = {0x00, 0x14, 0x25, 0x29, 0x91, 0x92, -1};
static char	text_exit[] = {0x6B, 0x7B, 0x70, -1};
static char	text_levelicons[] = {0x82, 0x83, 0x93, 0xeb, 0xa0, 0xa1, -1};
#endif

#ifdef PLATFORM_PORT
static char	text_drawdist[] = {"draw distance"};	// PC+3DS port slider label
static char	text_fpscap_on[]  = {"30 fps cap on"};	// framecap30 1: present at most every 2nd display refresh
static char	text_fpscap_off[] = {"30 fps cap off"};	// framecap30 0 (PC default; the 3DS default is on)
static char	text_hdtex_on[]   = {"hd textures"};		// hdtex 1: the HD pack over the n64 set (port/src/common/08_hdtex.inc)
static char	text_hdtex_off[]  = {"n64 textures"};		// hdtex 0 (default): the cart's own textures, baked (n64_textures.pak)
static char	text_hdtex_raw[]  = {"n64 textures raw"};	// the n64 set without the baked pack: the runtime decode
/* The texture row's label (what is actually drawn) and its action (both menus). Without hd_textures.pak the row
 * names the n64 set it shows and does nothing. */
static char *options_hdtex_label(void)
{
	extern int turokHdInstalled(void), turokHdEnabled(void), turokN64PackInstalled(void);
	return (turokHdInstalled() && turokHdEnabled()) ? text_hdtex_on
	     : turokN64PackInstalled() ? text_hdtex_off : text_hdtex_raw;
}
static void options_hdtex_toggle(void)
{
	extern int turokHdInstalled(void), turokHdEnabled(void);
	extern void turokHdSetEnabled(int on);
	if (turokHdInstalled())
		turokHdSetEnabled(!turokHdEnabled());
}
static char	text_models_old[] = {"original models"};	// new_models 0 (default), or no pack
static char	text_models_new[] = {"new models"};		// new_models 1: the model pack's (port/include/turok_models.h)
/* As the texture row: without new_models.pak it names the original set and does nothing. */
static char *options_models_label(void)
{
	extern int turokModelsEnabled(void);
	return turokModelsEnabled() ? text_models_new : text_models_old;
}
static void options_models_toggle(void)
{
	extern int turokModelsInstalled(void), turokModelsEnabled(void);
	extern void turokModelsSetEnabled(int on);
	if (turokModelsInstalled())
		turokModelsSetEnabled(!turokModelsEnabled());
}
static char	text_german_off[] = {"us version"};		// german 0 (default)
static char	text_german_on[]  = {"german version"};	// german 1: text and blood at once, robots and sounds from the next level load
static char *options_german_label(void)
{
	return turokGerman() ? text_german_on : text_german_off;
}
static char	text_effects[] = {"effects"};	/* -> the EFFECTS submenu (graphics effects), defined below */
/* The frame readout (turok.cfg perf_readout, port/include/turok_perfstats.h): off, the corner readout, or the
 * readout plus a line every 5 s to perf.log. The row cycles through the three. */
static char	text_perf_off[] = {"frame stats off"};
static char	text_perf_on[]  = {"frame stats on"};
static char	text_perf_log[] = {"frame stats log"};
extern int	g_cfg_perf_readout;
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
extern int	g_cfg_crosshair;
static INT32 options_fx_update(COptions *pThis) ;
static void  options_fx_draw(COptions *pThis, Gfx **ppDLP) ;
static void  options_fx_open(void) ;
static int   options_fx_active(void) ;
static int	s_DrawDistLatch = 0;	// LEFT/RIGHT step latch: one 0.5x step per press. FILE-SCOPE on purpose —
										// NOT a COptions field (growing CEngineApp = stale-build layout corruption).
#endif

#ifdef PLATFORM_3DS
/* 3DS swap-sticks row: the String is reassigned each Draw to show which stick is the analog MOVE stick
 * (fwd/back + strafe). NB the LARGE_FONT the options menu draws with has NO ':' or '-' glyph (they alias other
 * letters), so the labels use plain words. New 3DS only; on OG 3DS the row is inert (single stick move+turn). */
static char	text_move_cstick[] = {"move c stick"};		// swap_sticks 0 (default): C-stick nub is the analog MOVE stick
static char	text_move_cpad[]   = {"move circle pad"};	// swap_sticks 1: Circle Pad is the MOVE stick (nub = classic)
/* Vertical-look recenter toggle (LARGE_FONT: plain words only, no ':'/'-'). */
static char	text_recenter_on[]  = {"recenter view"};	// recenter_look 1 (default): view auto-returns to horizon on release
static char	text_recenter_off[] = {"hold view"};		// recenter_look 0: pitch stays where you leave it
static char	text_invert_on[]    = {"invert look"};		// invert_look 1 (default): push the look stick up = look down
static char	text_invert_off[]   = {"normal look"};		// invert_look 0: push up = look up

/* ── DISPLAY submenu (3D, HUD, crosshair, 30 fps cap, antialiasing, textures, models, frame stats, effects) ─────────────────────────
 * A sub-mode of the options screen (like the PC CONTROLS submenu): a single main-menu row "display" opens a
 * small box, one row per DISPLAY_ROW_*. State = FILE-SCOPE STATICS ONLY (never COptions/CEngineApp fields — the struct-growth
 * layout-corruption gotcha). They drive turok.cfg values applied LIVE (turok3dsRefreshStereo; the fps cap is read at every present; turokHdSetEnabled re-selects every
 * texture at its next draw), so a toggle takes effect immediately. LARGE_FONT = plain words +
 * digits only (no ':' / '-' / '.'). */
static char	text_display[]      = {"display"};			// main-menu row -> the display submenu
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
static char	text_back_row[]     = {"back"};
static int	s_DisplayActive = 0;	/* 1 = the display submenu is showing */
static int	s_DisplaySel    = 0;	/* selected row 0..DISPLAY_ROWS-1 */
#define DISPLAY_ROW_3DSTYLE		(0)
#define DISPLAY_ROW_STRENGTH	(1)
#define DISPLAY_ROW_HUD			(2)		/* health, lives and ammo: top / bottom screen */
#define DISPLAY_ROW_CROSSHAIR	(3)
#define DISPLAY_ROW_FPSCAP		(4)
#define DISPLAY_ROW_AA			(5)		/* 2x antialiasing */
#define DISPLAY_ROW_HDTEX		(6)
#define DISPLAY_ROW_MODELS		(7)		/* original / new models */
#define DISPLAY_ROW_PERF		(8)		/* frame stats off / on / log */
#define DISPLAY_ROW_EFFECTS		(9)		/* -> the EFFECTS submenu (graphics effects) */
#define DISPLAY_ROW_GERMAN		(10)		/* US / German version; skipped without german.pak */
#define DISPLAY_ROW_BACK		(11)
#define DISPLAY_ROWS			(12)
#define DISPLAY_WIDTH			(216)
#define DISPLAY_HEIGHT			(196 + (turokGermanInstalled() ? DISPLAY_ROW_SP : 0))		/* 12 top + 11 or 12 rows x 16 + 8 bottom */
#define DISPLAY_X				((320/2) - (DISPLAY_WIDTH/2))
#define DISPLAY_Y				((240/2) - (DISPLAY_HEIGHT/2))
#define DISPLAY_ROW_SP			(16)
#define DISPLAY_MENU_Y			(DISPLAY_Y + 12)
static INT32 options_display_update(COptions *pThis) ;
static void  options_display_draw(COptions *pThis, Gfx **ppDLP) ;
static const float s_str_levels[4] = { 1.0f, 1.5f, 2.0f, 3.0f };	/* stereo_strength cycler values */
static int display_strength_index(void)
{
	extern float g_cfg_stereo_strength; int i, best = 0; float bd = 1e9f;
	for (i = 0; i < 4; i++) { float d = g_cfg_stereo_strength - s_str_levels[i]; if (d < 0) d = -d; if (d < bd) { bd = d; best = i; } }
	return best;
}

#ifdef THREEDS_UPDATER	/* (inside the PLATFORM_3DS block above: THREEDS_UPDATER exists only in a 3DS build) */
/* ── UPDATES submenu (the 3DS self-updater, port/include/turok_updater.h) ─────────────────────────────────
 * Three rows: the action (check / install / the download's progress / restart), the network switch (updater.cfg
 * `checked`), and back. Checking and installing only work on the title screen: the updater must never hold its
 * memory into a level. While an accepted update downloads, installs or waits for the restart the screen does
 * not let the player leave (B cancels a download), so nothing can start a level under it; the title cannot time
 * out into the attract demo either, because the options screen holds m_ModeTime at 0. State = file-scope
 * statics only (the struct-growth gotcha above). Text is LARGE_FONT: words, digits and '.'. */
static char	text_updates[]       = {"updates"};
static char	text_upd_check[]     = {"check for updates"};
static char	text_upd_checking[]  = {"checking"};
static char	text_upd_install[]   = {"install update"};
static char	text_upd_download[]  = {"downloading"};
static char	text_upd_installing[]= {"installing"};
static char	text_upd_restart[]   = {"restart now"};
static char	text_upd_off[]       = {"updates are off"};
static char	text_upd_title[]     = {"check on the title screen"};
static char	text_upd_on_row[]    = {"update check on"};
static char	text_upd_off_row[]   = {"update check off"};
static char	text_upd_cancel[]    = {"cancel download"};
static char	text_upd_wait[]      = {"please wait"};
static char	text_upd_uptodate[]  = {"up to date"};
static char	text_upd_failed[]    = {"could not check"};
static char	text_upd_cancelled[] = {"cancelled"};
static char	text_upd_ready[]     = {"installed"};
static int	s_UpdActive = 0;
static int	s_UpdSel    = 0;
#define UPD_ROW_ACTION			(0)
#define UPD_ROW_TOGGLE			(1)
#define UPD_ROW_BACK			(2)
#define UPD_ROWS				(3)
#define UPD_WIDTH				(232)
#define UPD_HEIGHT				(108)		/* 12 top + 3 rows x 16 + 2 info lines x 16 + 16 bottom */
#define UPD_X					((320/2) - (UPD_WIDTH/2))
#define UPD_Y					((240/2) - (UPD_HEIGHT/2))
#define UPD_ROW_SP				(16)
#define UPD_MENU_Y				(UPD_Y + 12)
static INT32 options_updates_update(COptions *pThis) ;
static void  options_updates_draw(COptions *pThis, Gfx **ppDLP) ;
#endif	/* THREEDS_UPDATER */
#endif	/* PLATFORM_3DS */

#ifdef PLATFORM_PORT
#include "turok_padbinds.h"
/* ── GAMEPAD button-remap submenu (PC controller + 3DS) ─────────────────────────────────────────────────────
 * Shared across both ports: a "gamepad" main-menu row opens a box listing each remappable ACTION + its bound
 * BUTTON; UP/DOWN select, activate (A / Enter) arms capture (the NEXT controller/HID button becomes the
 * binding), plus "defaults" and "back" rows. To CANCEL or CLEAR a capture: 3DS = the two BOTTOM-screen touch
 * buttons (left cancel / right clear), PC = keyboard ESC / DEL. State = FILE-SCOPE STATICS ONLY (never COptions
 * fields — the struct-growth layout-corruption gotcha). The binding table + capture seam live in config.c
 * (turok_padbinds.h); this menu never touches SDL/HID. LARGE_FONT = lowercase + digits + space only. */
static char	text_padcontrols[] = {"gamepad"};
extern int	g_cfg_touch_aim, g_cfg_touch_sensitivity;	/* 3DS: the touch rows (input_3ds.c) */
#if !defined(PLATFORM_3DS)
/* PC rebind meta-key hint (footer under the rows; fits the box). On the 3DS this moves to the BOTTOM screen as
 * two touch buttons (see options_pad_draw_bottom) so the top box stays uncluttered. LARGE_FONT-safe. */
static char	text_pad_hint[] = {"esc cancel  del clear"};
#endif
static int	s_PadActive = 0;	/* 1 = the gamepad submenu is showing. */
static int	s_PadSel    = 0;	/* selected row 0..PAD_ROWS-1. */
#define PAD_WIDTH			(232)
#ifdef PLATFORM_3DS
#define PAD_TOUCH_ROWS		(2)				/* touch aim off / on, aim speed 1 .. 10 */
#define PAD_FOOTER			(0)				/* cancel/clear are bottom-screen touch buttons */
#else
#define PAD_TOUCH_ROWS		(0)
#define PAD_FOOTER			(24)			/* a footer hint line (esc cancel / del clear) */
#endif
#define PAD_ROW_TOUCHAIM	(PADACT_MAX)
#define PAD_ROW_AIMSPEED	(PADACT_MAX + 1)
#define PAD_ROW_DEFAULTS	(PADACT_MAX + PAD_TOUCH_ROWS)
#define PAD_ROW_BACK		(PAD_ROW_DEFAULTS + 1)
#define PAD_ROWS			(PAD_ROW_DEFAULTS + 2)	/* the actions, the touch rows, "defaults" and "back" */
#define PAD_HEIGHT			(24 + PAD_ROWS * PAD_ROW_SP + PAD_FOOTER)
#define PAD_X				((320/2) - (PAD_WIDTH/2))
#define PAD_Y				((240/2) - (PAD_HEIGHT/2))
#define PAD_ROW_SP			(14)
#define PAD_MENU_Y			(PAD_Y + 12)
/* ★ 3DS bottom-screen rebind touch buttons (N64 320x240 coords; the marker routes them to sBottom). Two halves
 * split at x=160: LEFT = cancel, RIGHT = clear. Matches the touch hit-test in input_3ds.c (touch.px < 160). */
#ifdef PLATFORM_3DS
#define PADBTM_Y0			(78)
#define PADBTM_Y1			(162)
#define PADBTM_LX0			(14)
#define PADBTM_LX1			(150)
#define PADBTM_RX0			(170)
#define PADBTM_RX1			(306)
static char	text_btm_cancel[] = {"cancel"};
static char	text_btm_clear[]  = {"clear"};
static void  options_pad_draw_bottom(COptions *pThis, Gfx **ppDLP) ;
#endif
static INT32 options_pad_update(COptions *pThis) ;
static void  options_pad_draw(COptions *pThis, Gfx **ppDLP) ;
#endif

#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
#include "turok_binds.h"
/* ── PC CONTROLS (key/mouse rebind) submenu ─────────────────────────────────────────────────────────────────
 * A sub-mode of the options screen (like EDIT_FOG), branched at the top of COptions__Update/Draw. State =
 * FILE-SCOPE STATICS ONLY (never COptions/CEngineApp fields — the struct-growth layout-corruption gotcha,
 * options.h:114-118). The rows list each rebindable action + its current PRIMARY binding; UP/DOWN select,
 * activate (Enter) arms capture (the NEXT key/mouse press becomes the binding; ESC in gfx_sdl2 cancels).
 * The binding tokens + capture seam live in config.c (turok_binds.h); this menu never touches SDL. */
static char	text_controls[] = {"controls"};
static int	s_ControlsActive = 0;	/* 1 = the CONTROLS submenu is showing. */
static int	s_ControlsSel    = 0;	/* selected row 0..CONTROLS_ROWS-1. */
#define CONTROLS_ROWS			(BIND_MAX + 2)	/* 14 actions + "defaults" + "back" */
#define CONTROLS_ROW_DEFAULTS	(BIND_MAX)
#define CONTROLS_ROW_BACK		(BIND_MAX + 1)
#define CONTROLS_WIDTH			(252)
#define CONTROLS_HEIGHT			(232)
#define CONTROLS_X				((320/2) - (CONTROLS_WIDTH/2))
#define CONTROLS_Y				((240/2) - (CONTROLS_HEIGHT/2))
#define CONTROLS_ROW_SP			(13)
#define CONTROLS_MENU_Y			(CONTROLS_Y + 12)
extern void turokConfigSave(void);
static INT32 options_controls_update(COptions *pThis) ;
static void  options_controls_draw(COptions *pThis, Gfx **ppDLP) ;

/* ── PC screen-resolution + fullscreen rows ─────────────────────────────────────────────────────────────────
 * State = FILE-SCOPE STATICS ONLY (never COptions/CEngineApp fields — struct growth shifts every member after
 * m_Options and a stale build links mismatched layouts → corrupted cache/texture pointers, the documented
 * options.h:114-118 gotcha). The SOURCE OF TRUTH is g_cfg_win_w/h + g_cfg_fullscreen (persisted in turok.cfg);
 * these statics only hold the selector position + the display label. LARGE_FONT has digits + 'x' + space, so
 * "1920 x 1080" renders — but NEVER ':' or '-' (they alias to the Z/M glyphs). */
static char	s_res_label[24]        = {"resolution"};	// rewritten each Draw: "1920 x 1080" preset, or "desktop"
static char	text_fullscreen_on[]   = {"fullscreen"};
static char	text_fullscreen_off[]  = {"windowed"};
/* Curated windowed presets (4:3 + 16:9 + 4:3-hi + 4K). DESKTOP (native) is the extra slot at index == COUNT.
 * 3840x2160 (4K) is included explicitly so a 4K-desktop user sees a "3840 x 2160" number in the list rather
 * than only the DESKTOP entry — while fullscreen it renders at that internal resolution (matches native on a
 * 4K panel = pixel-perfect; supersamples down on a smaller panel). LARGE_FONT has digits + 'x' + space, so
 * "3840 x 2160" renders; NEVER add ':' or '-' (they alias to the Z/M glyphs). */
static const int s_res_presets[][2] =
{
	{960,720}, {1280,720}, {1280,960}, {1600,900}, {1600,1200}, {1920,1080}, {2560,1440}, {3840,2160}
};
#define OPTIONS_RES_COUNT	((int)(sizeof(s_res_presets)/sizeof(s_res_presets[0])))
static int	s_ResIndex = -1;	// 0..COUNT-1 = a preset; COUNT = DESKTOP (native). -1 = unseeded (seeded in SetDefaults).
static int	s_ResLatch = 0;		// LEFT/RIGHT step latch — one step per press (delta must re-center before it steps again).

/* Live-apply seam: options sets the cfg + hands the request to gfx_sdl2, which applies it next frame at the
 * top of gfx_sdl_handle_events (the same game-thread/frame boundary Alt-Enter already uses — strictly safe). */
extern int g_cfg_win_w, g_cfg_win_h, g_cfg_fullscreen, g_cfg_framecap30;
extern int g_turok_req_win_w, g_turok_req_win_h, g_turok_req_fullscreen, g_turok_req_dirty;

static void options_apply_resolution(void)
{
	if (s_ResIndex >= OPTIONS_RES_COUNT) {
		/* DESKTOP: gfx_sdl2 resolves the native desktop mode and writes g_cfg_win_w/h back for persistence. */
		g_turok_req_win_w = -1 ;
		g_turok_req_win_h = -1 ;
	} else {
		g_cfg_win_w = s_res_presets[s_ResIndex][0] ;
		g_cfg_win_h = s_res_presets[s_ResIndex][1] ;
		g_turok_req_win_w = g_cfg_win_w ;
		g_turok_req_win_h = g_cfg_win_h ;
	}
	g_turok_req_dirty = 1 ;
}

static void options_toggle_fullscreen(void)
{
	g_cfg_fullscreen = g_cfg_fullscreen ? 0 : 1 ;
	g_turok_req_fullscreen = g_cfg_fullscreen ;
	g_turok_req_dirty = 1 ;
}
#endif

t_Option options[]=
{
	OPTIONSBIG_SPACING, text_musicvolume,
	OPTIONSBIG_SPACING, text_sfxvolume,
	OPTIONSBIG_SPACING, text_opacity,
	OPTIONSBIG_SPACING, text_hanalog,
	OPTIONSBIG_SPACING, text_vanalog,
#ifdef PLATFORM_PORT
	OPTIONSBIG_SPACING, text_drawdist,
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
	OPTIONSMENU_SPACING, s_res_label,			// String reassigned each Draw (multi-state text row)
	OPTIONSMENU_SPACING, text_fullscreen_off,	// String reassigned each Draw
	OPTIONSMENU_SPACING, text_fpscap_off,		// 30 fps cap toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_hdtex_off,		// N64 / HD texture toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_models_old,		// original / new models; String reassigned each Draw
	OPTIONSMENU_SPACING, text_perf_off,		// frame stats off / on / log; String reassigned each Draw
	OPTIONSMENU_SPACING, text_crosshair_off,	// crosshair toggle; String reassigned each Draw
	0, text_german_off,							// US / German version; String and Spacing reassigned each Draw
	OPTIONSMENU_SPACING, text_effects,			// -> the EFFECTS submenu (graphics effects)
	OPTIONSMENU_SPACING, text_controls,			// key/mouse rebind submenu
#endif
#ifdef PLATFORM_3DS
	OPTIONSMENU_SPACING, text_move_cstick,		// swap-sticks toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_recenter_on,		// recenter-look toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_invert_on,		// invert-look toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_display,			// -> display submenu
#ifdef THREEDS_UPDATER
	OPTIONSMENU_SPACING, text_updates,			// -> UPDATES submenu (the self-updater)
#endif
#endif
#ifdef PLATFORM_PORT
	OPTIONSMENU_SPACING, text_padcontrols,		// -> gamepad button-remap submenu (PC controller + 3DS)
#endif
	OPTIONSMENU_SPACING, text_control_left,
	OPTIONSMENU_SPACING, text_blood_off,
	OPTIONSMENU_SPACING, text_exit,
} ;

/////////////////////////////////////////////////////////////////////////////
// Functions
/////////////////////////////////////////////////////////////////////////////

// Store current options (used before running an attract demo)
void COptions__Store(COptions *pThis)
{
	// Only store if not already stored
	if (!pThis->m_OptionsStored)
	{
		pThis->m_OptionsStored = TRUE ;
		pThis->m_Storage_CheatFlags = GetApp()->m_dwCheatFlags ;
		pThis->m_Storage_RHControl = pThis->m_RHControl ;
		pThis->m_Storage_Blood		= pThis->m_Blood ;
		pThis->m_Storage_Opacity	= pThis->m_Opacity ;
		pThis->m_Storage_HAnalog  	= pThis->m_HAnalog ;
		pThis->m_Storage_VAnalog  	= pThis->m_VAnalog ;
		pThis->m_Storage_Difficulty = GetApp()->m_Difficulty ;
	}
}

// Restore current options (used after running an attract demo)
void COptions__Restore(COptions *pThis)
{
	// Only restore if it was stored
	if (pThis->m_OptionsStored)
	{
		pThis->m_OptionsStored = FALSE ;
		GetApp()->m_dwCheatFlags = pThis->m_Storage_CheatFlags ;
		pThis->m_RHControl	= pThis->m_Storage_RHControl ;
		pThis->m_Blood			= pThis->m_Storage_Blood ;
		pThis->m_Opacity		= pThis->m_Storage_Opacity ;
		pThis->m_HAnalog		= pThis->m_Storage_HAnalog ;
		pThis->m_VAnalog		= pThis->m_Storage_VAnalog ;
		GetApp()->m_Difficulty = pThis->m_Storage_Difficulty ;
		CTControl__CTControl(pThis->m_RHControl) ;
	}
}

// Called before playing/recording an attract demo
void COptions__SetAttractDefaults(COptions *pThis)
{
	GetApp()->m_dwCheatFlags = 0 ;
	pThis->m_Opacity = 255 ;
	pThis->m_HAnalog = 128 ;
	pThis->m_VAnalog = 128 ;
	pThis->m_RHControl = TRUE;
#ifdef KANJI
	pThis->m_Blood = BLOOD_GREEN ;
#endif
#ifdef ENGLISH
	pThis->m_Blood = BLOOD_RED ;
#endif

	GetApp()->m_Difficulty = MEDIUM ;

	CTControl__CTControl(pThis->m_RHControl) ;
}				

void COptions__SetDefaults(COptions *pThis)
{
	pThis->m_MusicVolume = 180 ;
	pThis->m_SFXVolume = 255;
	pThis->m_Opacity = 255 ;
	pThis->m_HAnalog = 100 ;
	pThis->m_VAnalog = 100 ;
#ifdef PLATFORM_PORT
	s_DrawDistLatch = 0;
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
	/* Seed the resolution selector from the saved window size: exact preset match, else the nearest preset by
	 * width (a hand-edited custom size shows the nearest preset label until the user cycles). */
	{	int i, best = 0, bestd = 0x7fffffff;
		s_ResIndex = -1;
		for (i = 0; i < OPTIONS_RES_COUNT; i++) {
			if (s_res_presets[i][0] == g_cfg_win_w && s_res_presets[i][1] == g_cfg_win_h) { s_ResIndex = i; break; }
			{ int d = g_cfg_win_w - s_res_presets[i][0]; if (d < 0) d = -d;
			  if (d < bestd) { bestd = d; best = i; } }
		}
		if (s_ResIndex < 0) s_ResIndex = best;
		s_ResLatch = 0;
	}
	/* HIDE the right/left-handed toggle on PC (Spacing=0 collapses it out of the bar/text/nav). The whole PC
	 * scheme (WASD on the C-buttons) is only correct with m_RHControl=TRUE; left-handed moves movement to the
	 * D-pad and makes the C-buttons fire the run/walk toggle, so every WASD press would toggle run/walk. With
	 * SDL-side remapping hand-ness is meaningless, so lock it. */
	options[OPTIONS_CONTROL].Spacing = 0;
#endif
	pThis->m_RHControl = TRUE;
#ifdef KANJI
	pThis->m_Blood = BLOOD_GREEN ;
#endif
#ifdef ENGLISH
	pThis->m_Blood = BLOOD_RED ;
#endif

	GetApp()->m_ActualMusicVolume = ((float)pThis->m_MusicVolume / 255.0);
	GetApp()->m_ActualSFXVolume = ((float)pThis->m_SFXVolume / 255.0);

	pThis->m_OptionsStored = FALSE ;
}


void COptions__Construct(COptions *pThis)
{
	CROMRegionSet			*pRegionSet;

	// Setup default selection
	pThis->m_Selection = 0 ;

		pThis->m_Alpha = 0 ;

	pThis->m_Mode = OPTIONS_FADEUP ;

	pThis->b_Active = TRUE ;
}


//------------------------------------------------------------------------
// Update selection on options (+ load and save) screen
//------------------------------------------------------------------------
INT32 COptions__Update(COptions *pThis)
{
	float				delta ;
	INT32				ReturnValue = -1 ;

#ifdef PLATFORM_PORT
	if (options_fx_active())
		return options_fx_update(pThis) ;
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
	if (s_ControlsActive)
		return options_controls_update(pThis) ;
#endif
#ifdef PLATFORM_3DS
	if (s_DisplayActive)
		return options_display_update(pThis) ;
#ifdef THREEDS_UPDATER
	if (s_UpdActive)
		return options_updates_update(pThis) ;
#endif
#endif
#ifdef PLATFORM_PORT
	if (s_PadActive)
		return options_pad_update(pThis) ;
#endif

	{
		// Goto next selection?
		if (CEngineApp__MenuDown(GetApp()))
		{
			BarTimer = 0 ;
			pThis->m_Selection++ ;
			if (pThis->m_Selection >= OPTIONS_END_SELECTION)
				pThis->m_Selection = 0 ;
#ifdef PLATFORM_PORT
			/* skip any HIDDEN row (Spacing==0): the PC-hidden control row. */
			{	int guard = 0 ;
				while (options[pThis->m_Selection].Spacing == 0 && guard++ < OPTIONS_END_SELECTION) {
					pThis->m_Selection++ ;
					if (pThis->m_Selection >= OPTIONS_END_SELECTION) pThis->m_Selection = 0 ;
				}
			}
#endif
		}

		// Goto previous selection?
		if (CEngineApp__MenuUp(GetApp()))
		{
			BarTimer = 0 ;
			pThis->m_Selection-- ;
			if (pThis->m_Selection < 0)
				pThis->m_Selection = OPTIONS_END_SELECTION-1 ;
#ifdef PLATFORM_PORT
			{	int guard = 0 ;
				while (options[pThis->m_Selection].Spacing == 0 && guard++ < OPTIONS_END_SELECTION) {
					pThis->m_Selection-- ;
					if (pThis->m_Selection < 0) pThis->m_Selection = OPTIONS_END_SELECTION-1 ;
				}
			}
#endif
		}


		// check movement on sliders
		delta = (CTControl__IsAnalogRight(pCTControl) - CTControl__IsAnalogLeft(pCTControl)) /4 ;
		delta -= CTControl__IsMapRight(pCTControl) ;
		delta += CTControl__IsMapLeft(pCTControl) ;

		switch (pThis->m_Selection)
		{
			case OPTIONS_MUSIC_VOLUME:
				pThis->m_MusicVolume += delta ;

				if(pThis->m_MusicVolume < 0)
					pThis->m_MusicVolume = 0;

				if(pThis->m_MusicVolume > 255)
					pThis->m_MusicVolume = 255;

				GetApp()->m_ActualMusicVolume = ((float)pThis->m_MusicVolume / 255.0);

				// update music vol

			break ;

			case OPTIONS_SFX_VOLUME:
				pThis->m_SFXVolume += delta ;

				if(pThis->m_SFXVolume < 0)
					pThis->m_SFXVolume = 0;

				if(pThis->m_SFXVolume > 255)
					pThis->m_SFXVolume = 255;

				GetApp()->m_ActualSFXVolume = ((float)pThis->m_SFXVolume / 255.0);

				// update sfx vol
			break ;

			case OPTIONS_OPACITY:
				pThis->m_Opacity += delta ;

				if (pThis->m_Opacity < 0)
					pThis->m_Opacity = 0;
				if (pThis->m_Opacity >255)
					pThis->m_Opacity = 255;
				break ;

			case OPTIONS_HANALOG:
				pThis->m_HAnalog += delta ;

				if (pThis->m_HAnalog < 0)
					pThis->m_HAnalog = 0;
				if (pThis->m_HAnalog >255)
					pThis->m_HAnalog = 255;
				break ;
			case OPTIONS_VANALOG:
				pThis->m_VAnalog += delta ;

				if (pThis->m_VAnalog < 0)
					pThis->m_VAnalog = 0;
				if (pThis->m_VAnalog >255)
					pThis->m_VAnalog = 255;
				break ;
#ifdef PLATFORM_PORT
			case OPTIONS_DRAWDIST:
			{	extern float g_cfg_drawdist; extern float turok_drawdist_sanitize(float v);
				/* ONE slider: far-clip multiplier 1x..max (3x PC, 2x Old 3DS, 4x New 3DS) in 0.5x steps, one step
				 * per press. The engine's fog is normalized to the far plane, so pushing the plane out makes the
				 * fog RECEDE and THIN on its own (the gradient just stretches over more distance). */
				int step = (delta > 0.5f) ? 1 : (delta < -0.5f) ? -1 : 0;
				if (step && !s_DrawDistLatch) {
					s_DrawDistLatch = 1;
					g_cfg_drawdist = turok_drawdist_sanitize(g_cfg_drawdist + 0.5f * (float)step) ;
				} else if (!step) {
					s_DrawDistLatch = 0;
				}
				break ;
			}
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
			case OPTIONS_RESOLUTION:
			{	int step = (delta > 0.5f) ? 1 : (delta < -0.5f) ? -1 : 0;	/* prev/next preset, one per press */
				if (step && !s_ResLatch) {
					s_ResLatch = 1;
					s_ResIndex += step;
					if (s_ResIndex < 0)                 s_ResIndex = OPTIONS_RES_COUNT;	/* wrap to DESKTOP */
					if (s_ResIndex > OPTIONS_RES_COUNT) s_ResIndex = 0;
					options_apply_resolution();
				} else if (!step) {
					s_ResLatch = 0;
				}
				break ;
			}
			case OPTIONS_FULLSCREEN:
			case OPTIONS_FPSCAP:
			case OPTIONS_HDTEX:
			case OPTIONS_MODELS:
			case OPTIONS_PERF:
			case OPTIONS_CROSSHAIR:
			case OPTIONS_GERMAN:
			{	int step = (delta > 0.5f) ? 1 : (delta < -0.5f) ? -1 : 0;
				if (step && !s_ResLatch) {
					s_ResLatch = 1;
					if (pThis->m_Selection == OPTIONS_FPSCAP)
						g_cfg_framecap30 ^= 1;
					else if (pThis->m_Selection == OPTIONS_HDTEX)
						options_hdtex_toggle();
					else if (pThis->m_Selection == OPTIONS_MODELS)
						options_models_toggle();
					else if (pThis->m_Selection == OPTIONS_PERF)
						options_perf_step(step);
					else if (pThis->m_Selection == OPTIONS_CROSSHAIR)
						g_cfg_crosshair ^= 1;
					else if (pThis->m_Selection == OPTIONS_GERMAN)
						turokGermanSetEnabled(!turokGerman());
					else
						options_toggle_fullscreen();
				} else if (!step) {
					s_ResLatch = 0;
				}
				break ;
			}
#endif
		}

		// check for start button on current item
		if (CTControl__IsUseMenu(pCTControl))
			ReturnValue = pThis->m_Selection ;

#ifdef PLATFORM_3DS
		/* 3DS: B (cancel) backs out of the options screen = the EXIT action (saves cfg + returns to pause). */
		{	extern int g_turok_menu_cancel;
			if (g_turok_menu_cancel) { g_turok_menu_cancel = 0; ReturnValue = OPTIONS_EXIT; }
		}
#endif

#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
		if (ReturnValue == OPTIONS_RESOLUTION)		/* activate cycles forward through the presets + DESKTOP */
		{
			s_ResIndex++ ;
			if (s_ResIndex > OPTIONS_RES_COUNT) s_ResIndex = 0 ;
			options_apply_resolution() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_FULLSCREEN)	/* activate toggles fullscreen */
		{
			options_toggle_fullscreen() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_FPSCAP)		/* activate toggles the 30 fps cap (applies at the next present) */
		{
			g_cfg_framecap30 ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_HDTEX)		/* activate toggles N64 / HD textures (applies at the next draw) */
		{
			options_hdtex_toggle() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_MODELS)		/* activate toggles the new models (applies at the next draw) */
		{
			options_models_toggle() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_PERF)		/* activate cycles the frame stats: off, on, log */
		{
			options_perf_step(1) ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_CROSSHAIR)	/* activate toggles the crosshair */
		{
			g_cfg_crosshair ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_GERMAN)		/* activate toggles the US / German version */
		{
			turokGermanSetEnabled(!turokGerman()) ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_EFFECTS)	/* activate enters the EFFECTS submenu */
		{
			options_fx_open() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_CONTROLS)	/* activate enters the key/mouse rebind submenu */
		{
			s_ControlsActive = 1 ;
			s_ControlsSel = 0 ;
			ReturnValue = -1 ;
		}
		else
#endif
		if (ReturnValue == OPTIONS_CONTROL)
		{
			pThis->m_RHControl ^= TRUE ;
			CTControl__CTControl(pThis->m_RHControl) ;
			ReturnValue = -1 ;
		}
#ifdef PLATFORM_PORT
		else if (ReturnValue == OPTIONS_PADCONTROLS)	/* activate enters the gamepad button-remap submenu */
		{
			s_PadActive = 1 ;
			s_PadSel = 0 ;
			ReturnValue = -1 ;
		}
#endif
#ifdef PLATFORM_3DS
		else if (ReturnValue == OPTIONS_SWAPSTICKS)	/* activate toggles which stick moves vs looks */
		{
			extern int g_cfg_swap_sticks;
			g_cfg_swap_sticks ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_RECENTER)	/* activate toggles vertical-look auto-recenter vs hold */
		{
			extern int g_cfg_recenter_look;
			g_cfg_recenter_look ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_INVERTLOOK)	/* activate toggles vertical-look invert vs normal */
		{
			extern int g_cfg_invert_look;
			g_cfg_invert_look ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_DISPLAY)	/* activate enters the display submenu */
		{
			s_DisplayActive = 1 ;
			s_DisplaySel = 0 ;
			ReturnValue = -1 ;
		}
#ifdef THREEDS_UPDATER
		else if (ReturnValue == OPTIONS_UPDATES)	/* activate enters the UPDATES (self-updater) submenu */
		{
			s_UpdActive = 1 ;
			s_UpdSel = 0 ;
			ReturnValue = -1 ;
		}
#endif
#endif
		else if (ReturnValue == OPTIONS_BLOOD)
		{
			pThis->m_Blood++ ;
			if (pThis->m_Blood >= BLOOD_END)
				pThis->m_Blood = BLOOD_OFF ;

#ifdef KANJI
			if (pThis->m_Blood == BLOOD_RED)
				pThis->m_Blood = BLOOD_GREEN ;
#endif
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_EXIT)
		{
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
			/* persist the g_cfg-backed settings (resolution, fullscreen, draw distance, …) once on menu close.
			 * A pending DESKTOP request has been applied by now, so g_cfg_win_w/h holds the resolved dims. */
			{ extern void turokConfigSave(void); turokConfigSave(); }
#elif defined(PLATFORM_3DS)
			/* 3DS: persist the swap-sticks toggle (and the rest of turok.cfg) to sdmc so it survives a reboot. */
			{ extern void turokConfigSave(void); turokConfigSave(); }
#endif
			pThis->m_Mode = OPTIONS_FADEDOWN ;
		}
		else
			ReturnValue = -1 ;

		// do corresponding action

	}

	return ReturnValue ;
}

#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
//------------------------------------------------------------------------
// CONTROLS submenu (key/mouse rebinding) — a sub-mode of the options screen.
//------------------------------------------------------------------------
static INT32 options_controls_update(COptions *pThis)
{
	// A capture just finished (gfx_sdl2 set done, action back to -1): store the token into the selected
	// action's PRIMARY slot (the alt slot is preserved), flag gfx_sdl2 to re-resolve, and persist.
	if (g_bind_capture_done)
	{
		if (!g_bind_capture_cancel && s_ControlsSel >= 0 && s_ControlsSel < BIND_MAX)
		{
			strncpy(g_cfg_bind[s_ControlsSel][0], g_bind_capture_result, TUROK_BIND_TOKLEN-1) ;
			g_cfg_bind[s_ControlsSel][0][TUROK_BIND_TOKLEN-1] = 0 ;
			g_cfg_bind_dirty = 1 ;
			turokConfigSave() ;
		}
		g_bind_capture_done = 0 ;
		g_bind_capture_cancel = 0 ;
		return -1 ;
	}
	// Capture still armed: waiting for a raw press; suppress navigation (the pad is held neutral meanwhile).
	if (g_bind_capture_action >= 0)
		return -1 ;

	if (CEngineApp__MenuDown(GetApp()))
	{
		BarTimer = 0 ;
		s_ControlsSel++ ;
		if (s_ControlsSel >= CONTROLS_ROWS) s_ControlsSel = 0 ;
	}
	if (CEngineApp__MenuUp(GetApp()))
	{
		BarTimer = 0 ;
		s_ControlsSel-- ;
		if (s_ControlsSel < 0) s_ControlsSel = CONTROLS_ROWS-1 ;
	}

	if (CTControl__IsUseMenu(pCTControl))
	{
		if (s_ControlsSel < BIND_MAX)
		{
			// arm capture for this action's PRIMARY slot; gfx_sdl2 fills it on the next raw press.
			g_bind_capture_done = 0 ;
			g_bind_capture_cancel = 0 ;
			g_bind_capture_action = s_ControlsSel ;
		}
		else if (s_ControlsSel == CONTROLS_ROW_DEFAULTS)
		{
			turokBindsSetDefaults() ;
			g_cfg_bind_dirty = 1 ;
			turokConfigSave() ;
		}
		else	// CONTROLS_ROW_BACK
		{
			turokConfigSave() ;
			s_ControlsActive = 0 ;
			s_ControlsSel = 0 ;
		}
	}

	return -1 ;
}

static void options_controls_draw(COptions *pThis, Gfx **ppDLP)
{
	int		i, y ;
	char	line[48], bindname[24] ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP,
							  CONTROLS_X, CONTROLS_Y,
							  CONTROLS_X+CONTROLS_WIDTH, CONTROLS_Y+CONTROLS_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = CONTROLS_MENU_Y + s_ControlsSel * CONTROLS_ROW_SP ;
	CPause__InitPolygon(ppDLP) ;
	CPause__DrawBar(ppDLP, CONTROLS_X+8, y-1, CONTROLS_WIDTH-16, CONTROLS_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT is lowercase letters + digits + space; no ':' / '-')
	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = CONTROLS_MENU_Y ;
	for (i = 0; i < CONTROLS_ROWS; i++)
	{
		if (i < BIND_MAX)
		{
			if (g_bind_capture_action == i)
				strcpy(bindname, "press a key") ;
			else
				turokBindDisplayName(g_cfg_bind[i][0], bindname, sizeof bindname) ;
			sprintf(line, "%-11s%s", turokBindActionLabel(i), bindname) ;
		}
		else if (i == CONTROLS_ROW_DEFAULTS)
			strcpy(line, "defaults") ;
		else
			strcpy(line, "back") ;

		if (i == s_ControlsSel)
			COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		else
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;

		COnScreen__DrawText(ppDLP, line, CONTROLS_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += CONTROLS_ROW_SP ;
	}
}
#endif	/* PLATFORM_PORT && !PLATFORM_3DS */

#ifdef PLATFORM_3DS
//------------------------------------------------------------------------
// DISPLAY submenu — a sub-mode of the options screen. Every row activates (A): it toggles, cycles or opens a submenu;
// back saves + returns. All applied LIVE. B (cancel) also backs out. Stereo is only visible on real HW.
//------------------------------------------------------------------------
static INT32 options_display_update(COptions *pThis)
{
	(void)pThis ;

	if (CEngineApp__MenuDown(GetApp()))
	{
		BarTimer = 0 ;
		if (++s_DisplaySel == DISPLAY_ROW_GERMAN && !turokGermanInstalled()) s_DisplaySel++ ;
		if (s_DisplaySel >= DISPLAY_ROWS) s_DisplaySel = 0 ;
	}
	if (CEngineApp__MenuUp(GetApp()))
	{
		BarTimer = 0 ;
		if (--s_DisplaySel < 0) s_DisplaySel = DISPLAY_ROWS-1 ;
		if (s_DisplaySel == DISPLAY_ROW_GERMAN && !turokGermanInstalled()) s_DisplaySel-- ;
	}

	{	int back = 0 ;
		extern int g_turok_menu_cancel ;
		if (g_turok_menu_cancel) { g_turok_menu_cancel = 0 ; back = 1 ; }	/* B = back out of the submenu */

		if (!back && CTControl__IsUseMenu(pCTControl))
		{
			extern int g_cfg_stereo_deep, g_cfg_hud_bottom, g_cfg_framecap30, g_cfg_antialias ;
			extern float g_cfg_stereo_strength ;
			extern void turok3dsRefreshStereo(void) ;
			switch (s_DisplaySel)
			{
				case DISPLAY_ROW_3DSTYLE:
					g_cfg_stereo_deep ^= 1 ; turok3dsRefreshStereo() ; break ;
				case DISPLAY_ROW_STRENGTH:
					g_cfg_stereo_strength = s_str_levels[(display_strength_index() + 1) & 3] ;
					turok3dsRefreshStereo() ; break ;
				case DISPLAY_ROW_HUD:
					g_cfg_hud_bottom ^= 1 ; break ;
				case DISPLAY_ROW_CROSSHAIR:
					g_cfg_crosshair ^= 1 ; break ;
				case DISPLAY_ROW_FPSCAP:
					g_cfg_framecap30 ^= 1 ; break ;
				case DISPLAY_ROW_AA:
					g_cfg_antialias ^= 1 ; break ;	/* the next frame's targets (gfx_3ds.c) */
				case DISPLAY_ROW_HDTEX:
					options_hdtex_toggle() ; break ;
				case DISPLAY_ROW_MODELS:
					options_models_toggle() ; break ;
				case DISPLAY_ROW_PERF:
					options_perf_step(1) ; break ;
				case DISPLAY_ROW_EFFECTS:
					options_fx_open() ; return -1 ;
				case DISPLAY_ROW_GERMAN:
					turokGermanSetEnabled(!turokGerman()) ; break ;
				default: /* DISPLAY_ROW_BACK */
					back = 1 ; break ;
			}
		}

		if (back)
		{
			extern void turokConfigSave(void) ;
			turokConfigSave() ;			/* persist the choices */
			s_DisplayActive = 0 ;
			s_DisplaySel = 0 ;
		}
	}

	return -1 ;
}

static void options_display_draw(COptions *pThis, Gfx **ppDLP)
{
	int   i, y ;
	char *line ;
	extern int g_cfg_stereo_deep, g_cfg_hud_bottom, g_cfg_framecap30, g_cfg_antialias ;
	static char *str_lbl[4] = { text_str_low, text_str_med, text_str_high, text_str_max } ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP,
							  DISPLAY_X, DISPLAY_Y,
							  DISPLAY_X+DISPLAY_WIDTH, DISPLAY_Y+DISPLAY_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = DISPLAY_MENU_Y + s_DisplaySel * DISPLAY_ROW_SP ;
	if (s_DisplaySel > DISPLAY_ROW_GERMAN && !turokGermanInstalled())
		y -= DISPLAY_ROW_SP ;
	CPause__InitPolygon(ppDLP) ;
	CPause__DrawBar(ppDLP, DISPLAY_X+8, y-1, DISPLAY_WIDTH-16, DISPLAY_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT: plain words + digits, no ':' / '-' / '.')
	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = DISPLAY_MENU_Y ;
	for (i = 0; i < DISPLAY_ROWS; i++)
	{
		if (i == DISPLAY_ROW_GERMAN && !turokGermanInstalled())
			continue ;
		switch (i)
		{
			case DISPLAY_ROW_3DSTYLE:  line = g_cfg_stereo_deep ? text_3d_deep : text_3d_classic ; break ;
			case DISPLAY_ROW_STRENGTH: line = str_lbl[display_strength_index()] ; break ;
			case DISPLAY_ROW_HUD:      line = g_cfg_hud_bottom ? text_hud_bottom : text_hud_top ; break ;
			case DISPLAY_ROW_CROSSHAIR: line = g_cfg_crosshair ? text_crosshair_on : text_crosshair_off ; break ;
			case DISPLAY_ROW_FPSCAP:   line = g_cfg_framecap30 ? text_fpscap_on : text_fpscap_off ; break ;
			case DISPLAY_ROW_AA:       line = g_cfg_antialias ? text_aa_on : text_aa_off ; break ;
			case DISPLAY_ROW_HDTEX:    line = options_hdtex_label() ; break ;
			case DISPLAY_ROW_MODELS:   line = options_models_label() ; break ;
			case DISPLAY_ROW_PERF:     line = options_perf_label() ; break ;
			case DISPLAY_ROW_EFFECTS:  line = text_effects ; break ;
			case DISPLAY_ROW_GERMAN:   line = options_german_label() ; break ;
			default:                   line = text_back_row ; break ;
		}

		if (i == s_DisplaySel)
			COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		else
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;

		COnScreen__DrawText(ppDLP, line, DISPLAY_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += DISPLAY_ROW_SP ;
	}
}

#ifdef THREEDS_UPDATER	/* (inside the PLATFORM_3DS block: THREEDS_UPDATER exists only in a 3DS build) */
#include "turok_updater.h"
//------------------------------------------------------------------------
// UPDATES submenu (the 3DS self-updater) — a sub-mode of the options screen, like DISPLAY. A on the first row
// checks, installs an offered update, or restarts into an installed one; the second row is the network switch;
// back saves nothing (the switch is written to updater.cfg when it flips). B backs out, or cancels a download.
//------------------------------------------------------------------------
static INT32 options_updates_update(COptions *pThis)
{
	int	back = 0 ;
	int	st = turokUpdaterState() ;
	int	busy = turokUpdaterBusy() ;
	int	title = (GetApp()->m_Mode == MODE_TITLE) ;
	extern int g_turok_menu_cancel ;
	(void)pThis ;

	if (CEngineApp__MenuDown(GetApp())) { BarTimer = 0 ; if (++s_UpdSel >= UPD_ROWS) s_UpdSel = 0 ; }
	if (CEngineApp__MenuUp(GetApp()))   { BarTimer = 0 ; if (--s_UpdSel < 0) s_UpdSel = UPD_ROWS-1 ; }

	if (g_turok_menu_cancel)
	{
		g_turok_menu_cancel = 0 ;
		if (st == TUROK_UPD_DOWNLOADING)
			turokUpdaterCancel() ;			/* B stops a download; the screen stays until it has */
		else if (!busy)
			back = 1 ;						/* an install, or the restart prompt, holds the player here */
	}

	if (!back && CTControl__IsUseMenu(pCTControl))
	{
		switch (s_UpdSel)
		{
			case UPD_ROW_ACTION:
				if (st == TUROK_UPD_READY)
					turokUpdaterRelaunch() ;		/* sets the chainloader; the game quits and the new build starts */
				else if (!turokUpdaterEnabled() || !title)
					;								/* off, or in a level: nothing to do here */
				else if (st == TUROK_UPD_AVAILABLE)
					turokUpdaterInstall() ;
				else if (!busy && st != TUROK_UPD_CHECKING)
					turokUpdaterCheckNow() ;
				break ;
			case UPD_ROW_TOGGLE:
				if (!busy)
					turokUpdaterSetEnabled(!turokUpdaterEnabled()) ;
				break ;
			default: /* UPD_ROW_BACK */
				if (st == TUROK_UPD_DOWNLOADING)
					turokUpdaterCancel() ;
				else if (!busy)
					back = 1 ;
				break ;
		}
	}

	if (back)
	{
		s_UpdActive = 0 ;
		s_UpdSel = 0 ;
	}
	return -1 ;
}

static void options_updates_draw(COptions *pThis, Gfx **ppDLP)
{
	static char	s_row[40], s_info0[40], s_info1[48] ;
	int			i, y ;
	char		*line ;
	int			st = turokUpdaterState() ;
	int			busy = turokUpdaterBusy() ;
	int			title = (GetApp()->m_Mode == MODE_TITLE) ;
	const char	*remote = turokUpdaterRemoteVersion() ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP, UPD_X, UPD_Y, UPD_X+UPD_WIDTH, UPD_Y+UPD_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	y = UPD_MENU_Y + s_UpdSel * UPD_ROW_SP ;
	CPause__InitPolygon(ppDLP) ;
	CPause__DrawBar(ppDLP, UPD_X+8, y-1, UPD_WIDTH-16, UPD_ROW_SP, pThis->m_Alpha) ;

	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = UPD_MENU_Y ;
	for (i = 0; i < UPD_ROWS; i++)
	{
		switch (i)
		{
			case UPD_ROW_ACTION:
				if (st == TUROK_UPD_READY)				line = text_upd_restart ;
				else if (!turokUpdaterEnabled())		line = text_upd_off ;
				else if (st == TUROK_UPD_CHECKING)		line = text_upd_checking ;
				else if (st == TUROK_UPD_AVAILABLE)		line = text_upd_install ;
				else if (st == TUROK_UPD_INSTALLING)	line = text_upd_installing ;
				else if (st == TUROK_UPD_DOWNLOADING)
				{
					if (turokUpdaterPercent() >= 0)
					{
						sprintf(s_row, "%s %d", text_upd_download, turokUpdaterPercent()) ;
						line = s_row ;
					}
					else
						line = text_upd_download ;
				}
				else									line = title ? text_upd_check : text_upd_title ;
				break ;
			case UPD_ROW_TOGGLE:
				line = turokUpdaterEnabled() ? text_upd_on_row : text_upd_off_row ;
				break ;
			default:
				line = (st == TUROK_UPD_DOWNLOADING) ? text_upd_cancel : busy ? text_upd_wait : text_back_row ;
				break ;
		}

		if (i == s_UpdSel)
			COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		else
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
		COnScreen__DrawText(ppDLP, line, UPD_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += UPD_ROW_SP ;
	}

	/* two dim information lines: this build, and what the last check said */
	sprintf(s_info0, "this version %s", turokUpdaterLocalVersion()) ;
	s_info1[0] = 0 ;
	if ((st == TUROK_UPD_AVAILABLE || st == TUROK_UPD_DOWNLOADING || st == TUROK_UPD_INSTALLING) && remote[0])
		sprintf(s_info1, "new version %s", remote) ;
	else if (st == TUROK_UPD_READY)
		sprintf(s_info1, "%s %s", text_upd_ready, remote) ;
	else if (st == TUROK_UPD_UPTODATE)
		strcpy(s_info1, text_upd_uptodate) ;
	else if (st == TUROK_UPD_FAILED)
		strcpy(s_info1, text_upd_failed) ;
	else if (st == TUROK_UPD_CANCELLED)
		strcpy(s_info1, text_upd_cancelled) ;

	COnScreen__SetFontColor(ppDLP, 160*.9, 160*.9, 120*.9, 70*.9, 60*.9, 40*.9) ;
	COnScreen__DrawText(ppDLP, s_info0, UPD_X+12, y+2, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
	if (s_info1[0])
		COnScreen__DrawText(ppDLP, s_info1, UPD_X+12, y+2+UPD_ROW_SP, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
}
#endif	/* THREEDS_UPDATER */
#endif	/* PLATFORM_3DS */

#ifdef PLATFORM_PORT
//------------------------------------------------------------------------
// EFFECTS submenu (graphics effects, port/include/turok_fx.h) — a sub-mode of the options screen, entered
// from the main list on PC and from the DISPLAY submenu on the 3DS. One row per effect; activate (A / Enter)
// cycles its setting, back (or B) saves turok.cfg and returns. Every setting applies at the next frame.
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
#define FX_ROW_BACK		(10)
#define FX_ROWS			(11)
#define FX_WIDTH		(280)		/* the longest label (21 large glyphs at 0.8) + the cost column */
#define FX_HEIGHT		(196)		/* 12 top + FX_ROWS x FX_ROW_SP + 8 */
#define FX_COST_X		(FX_X + FX_WIDTH - 12 - 3*8)	/* three glyphs at the cost column's 0.6 scale (7.2 px) */
#define FX_X			((320/2) - (FX_WIDTH/2))
#define FX_Y			((240/2) - (FX_HEIGHT/2))
#define FX_ROW_SP		(16)
#define FX_MENU_Y		(FX_Y + 12)

static void options_fx_open(void) { s_FxActive = 1 ; s_FxSel = 0 ; }
static int  options_fx_active(void) { return s_FxActive ; }

static INT32 options_fx_update(COptions *pThis)
{
	int back = 0 ;
	extern int g_turok_menu_cancel ;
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
			case FX_ROW_WWARP:   g_cfg_fx_water_warp = (g_cfg_fx_water_warp + 1) % (turok_fx_water_warp_max() + 1) ; break ;
			case FX_ROW_GLOW:    g_cfg_fx_glow    = (g_cfg_fx_glow + 1) % 3 ; break ;
			case FX_ROW_LIGHT:   g_cfg_fx_lights  = !g_cfg_fx_lights ; break ;
			case FX_ROW_RAYS:    g_cfg_fx_rays    = !g_cfg_fx_rays ; break ;
			case FX_ROW_SHADOWS: g_cfg_fx_shadows = (g_cfg_fx_shadows + 1) % 3 ; break ;
			case FX_ROW_SUNLIGHT: g_cfg_fx_sunlight = (g_cfg_fx_sunlight + 1) % (TURFX_SUNLIGHT_MAX + 1) ; break ;
			case FX_ROW_HEAT:    g_cfg_fx_heat    = (g_cfg_fx_heat + 1) % 4 ; break ;
			case FX_ROW_GRASS:   g_cfg_fx_grass   = !g_cfg_fx_grass ; break ;
			default:             back = 1 ; break ;
		}
		turok_fx_sanitize() ;
	}
	if (back)
	{
		extern void turokConfigSave(void) ;
		turokConfigSave() ;
		s_FxActive = 0 ;
		s_FxSel = 0 ;
	}
	return -1 ;
}

static void options_fx_draw(COptions *pThis, Gfx **ppDLP)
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
	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP, FX_X, FX_Y, FX_X+FX_WIDTH, FX_Y+FX_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;
	y = FX_MENU_Y + s_FxSel * FX_ROW_SP ;
	CPause__InitPolygon(ppDLP) ;
	CPause__DrawBar(ppDLP, FX_X+8, y-1, FX_WIDTH-16, FX_ROW_SP, pThis->m_Alpha) ;
	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = FX_MENU_Y ;
	for (i = 0; i < FX_ROWS; i++)
	{
		cost = NULL ;
		switch (i)
		{
			case FX_ROW_PRESET:  line = pre_lbl[turok_fx_preset_get() % 5] ; break ;
			case FX_ROW_WATER:   line = water_lbl[g_cfg_fx_water & 3] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_WWARP:   line = wwarp_lbl[g_cfg_fx_water_warp % (turok_fx_water_warp_max() + 1)] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_GLOW:    line = glow_lbl[g_cfg_fx_glow % 3] ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_LIGHT:   line = g_cfg_fx_lights ? text_fx_light_on : text_fx_light_off ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_RAYS:    line = g_cfg_fx_rays ? text_fx_rays_on : text_fx_rays_off ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_SHADOWS: line = shad_lbl[g_cfg_fx_shadows % 3] ; cost = text_fx_cost_cpu ; break ;
			case FX_ROW_SUNLIGHT: line = sunl_lbl[g_cfg_fx_sunlight % (TURFX_SUNLIGHT_MAX + 1)] ; break ;
			case FX_ROW_HEAT:    line = heat_lbl[g_cfg_fx_heat % 4] ; cost = text_fx_cost_gpu ; break ;
			case FX_ROW_GRASS:   line = g_cfg_fx_grass ? text_fx_grass_on : text_fx_grass_off ; cost = text_fx_cost_cpu ; break ;
			default:             line = text_fx_back ; break ;
		}
		if (i == s_FxSel)
			COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		else
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
		COnScreen__DrawText(ppDLP, line, FX_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		if (cost && i == FX_ROW_GRASS)
		{	/* "cpu+gpu": cpu, the small font's plus, gpu, ending where the other rows' hint ends */
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(ppDLP, text_fx_cost_cpu, FX_COST_X - 27, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__PrepareSmallFont(ppDLP) ;
			COnScreen__SetFontScale(0.75, 0.75) ;
			COnScreen__DrawText(ppDLP, text_fx_cost_plus, FX_COST_X - 6, y + 3, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__PrepareLargeFont(ppDLP) ;
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(ppDLP, text_fx_cost_gpu, FX_COST_X, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__SetFontScale(0.8, 0.6) ;
		}
		else if (cost)
		{
			COnScreen__SetFontScale(0.6, 0.45) ;
			COnScreen__DrawText(ppDLP, cost, FX_COST_X, y + 2, (int)(200 * pThis->m_Alpha), FALSE, TRUE) ;
			COnScreen__SetFontScale(0.8, 0.6) ;
		}
		y += FX_ROW_SP ;
	}
}
#endif	/* PLATFORM_PORT: EFFECTS submenu */

#ifdef PLATFORM_PORT
//------------------------------------------------------------------------
// GAMEPAD button-remap submenu (PC controller + 3DS) — a sub-mode of the options screen. Mirrors the PC
// CONTROLS (key/mouse) submenu, but rebinds abstract PAD buttons and works on both ports. The backend
// (input_3ds.c / gfx_sdl2.cpp) fills the capture seam on the next pad-button press.
//------------------------------------------------------------------------
static INT32 options_pad_update(COptions *pThis)
{
	extern void turokConfigSave(void) ;

	// A capture just finished (backend set done, action back to -1): store the captured button into the
	// selected action's binding, flag the backend to re-read, and persist. (cancel -> leave it unchanged.)
	if (g_padbind_capture_done)
	{
		if (!g_padbind_capture_cancel && s_PadSel >= 0 && s_PadSel < PADACT_MAX)
		{
			g_cfg_padbind[s_PadSel] = g_padbind_capture_result ;
			g_cfg_padbind_dirty = 1 ;
			turokConfigSave() ;
		}
		g_padbind_capture_done = 0 ;
		g_padbind_capture_cancel = 0 ;
		return -1 ;
	}
	// Capture still armed: waiting for a pad press; suppress navigation.
	if (g_padbind_capture_action >= 0)
		return -1 ;

	if (CEngineApp__MenuDown(GetApp()))
	{
		BarTimer = 0 ;
		s_PadSel++ ;
		if (s_PadSel >= PAD_ROWS) s_PadSel = 0 ;
	}
	if (CEngineApp__MenuUp(GetApp()))
	{
		BarTimer = 0 ;
		s_PadSel-- ;
		if (s_PadSel < 0) s_PadSel = PAD_ROWS-1 ;
	}

	{	extern int g_turok_menu_cancel ;
		if (g_turok_menu_cancel) { g_turok_menu_cancel = 0 ;	/* B = back out of the submenu (3DS) */
			turokConfigSave() ; s_PadActive = 0 ; s_PadSel = 0 ; return -1 ; }
	}

	if (CTControl__IsUseMenu(pCTControl))
	{
		if (s_PadSel < PADACT_MAX)
		{
			// arm capture for this action; the backend fills it on the next pad-button press.
			g_padbind_capture_done = 0 ;
			g_padbind_capture_cancel = 0 ;
			g_padbind_capture_result = PADBTN_NONE ;
			g_padbind_capture_action = s_PadSel ;
		}
		else if (PAD_TOUCH_ROWS && s_PadSel == PAD_ROW_TOUCHAIM)
			g_cfg_touch_aim ^= 1 ;
		else if (PAD_TOUCH_ROWS && s_PadSel == PAD_ROW_AIMSPEED)
			g_cfg_touch_sensitivity = g_cfg_touch_sensitivity % 10 + 1 ;
		else if (s_PadSel == PAD_ROW_DEFAULTS)
		{
			turokPadSetDefaults() ;
			g_cfg_padbind_dirty = 1 ;
			turokConfigSave() ;
		}
		else	// PAD_ROW_BACK
		{
			turokConfigSave() ;
			s_PadActive = 0 ;
			s_PadSel = 0 ;
		}
	}

	return -1 ;
}

static void options_pad_draw(COptions *pThis, Gfx **ppDLP)
{
	int		i, y ;
	char	line[48] ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP,
							  PAD_X, PAD_Y,
							  PAD_X+PAD_WIDTH, PAD_Y+PAD_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = PAD_MENU_Y + s_PadSel * PAD_ROW_SP ;
	CPause__InitPolygon(ppDLP) ;
	CPause__DrawBar(ppDLP, PAD_X+8, y-1, PAD_WIDTH-16, PAD_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT is lowercase letters + digits + space; no ':' / '-')
	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(0.8, 0.6) ;
	y = PAD_MENU_Y ;
	for (i = 0; i < PAD_ROWS; i++)
	{
		if (i < PADACT_MAX)
		{
			const char *bn ;
			if (g_padbind_capture_action == i)
				bn = "press button" ;
			else
				bn = turokPadButtonName(g_cfg_padbind[i]) ;
			sprintf(line, "%-11s%s", turokPadActionLabel(i), bn) ;
		}
		else if (PAD_TOUCH_ROWS && i == PAD_ROW_TOUCHAIM)
			sprintf(line, "%-11s%s", "touch aim", g_cfg_touch_aim ? "on" : "off") ;
		else if (PAD_TOUCH_ROWS && i == PAD_ROW_AIMSPEED)
			sprintf(line, "%-11s%d", "aim speed", g_cfg_touch_sensitivity) ;
		else if (i == PAD_ROW_DEFAULTS)
			strcpy(line, "defaults") ;
		else
			strcpy(line, "back") ;

		if (i == s_PadSel)
			COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		else
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;

		COnScreen__DrawText(ppDLP, line, PAD_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += PAD_ROW_SP ;
	}

#if !defined(PLATFORM_3DS)
	/* PC footer hint: how to cancel / clear a binding while capturing (fits the box). On 3DS this is on the
	 * bottom screen as two touch buttons instead (options_pad_draw_bottom). */
	COnScreen__SetFontColor(ppDLP, 160*.9, 160*.9, 120*.9, 70*.9, 60*.9, 40*.9) ;
	COnScreen__DrawText(ppDLP, text_pad_hint, PAD_X+12, y+2, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
#endif

#ifdef PLATFORM_3DS
	/* 3DS: while a capture is armed, draw the two touch buttons (cancel / clear) on the BOTTOM screen. The
	 * bottom backlight is lit for the capture window by gfx_3ds.c; here we just emit the marked draws. */
	if (g_padbind_capture_action >= 0)
		options_pad_draw_bottom(pThis, ppDLP) ;
#endif
}

#ifdef PLATFORM_3DS
/* Draw the two bottom-screen rebind touch buttons, staged for the second screen (turok_gfx.h tgfx_stage_screen):
 * the backend replays them into the bottom target, not the top screen. Content is in N64 320x240 coords, which the
 * bottom panel shows 1:1. LEFT half = cancel, RIGHT half = clear — matched to the touch hit-test in input_3ds.c
 * (touch.px < 160 = cancel). Reuses Turok's box + font drawing. */
static void options_pad_draw_bottom(COptions *pThis, Gfx **ppDLP)
{
	int a = (int)(255 * pThis->m_Alpha) ;

	tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_PADBIND);	/* begin bottom-screen content */

	COnScreen__InitBoxDraw(ppDLP) ;
	COnScreen__DrawHilightBox(ppDLP, PADBTM_LX0, PADBTM_Y0, PADBTM_LX1, PADBTM_Y1, 1, FALSE, 24, 40, 72, 220 * pThis->m_Alpha) ;
	COnScreen__DrawHilightBox(ppDLP, PADBTM_RX0, PADBTM_Y0, PADBTM_RX1, PADBTM_Y1, 1, FALSE, 72, 32, 24, 220 * pThis->m_Alpha) ;

	COnScreen__InitFontDraw(ppDLP) ;
	COnScreen__SetFontScale(1.0, 0.8) ;
	COnScreen__SetFontColor(ppDLP, 230, 230, 200, 120, 110, 80) ;
	/* labels roughly centred in each half (6 chars "cancel" ~ 72px, 5 chars "clear" ~ 60px at this scale). */
	COnScreen__DrawText(ppDLP, text_btm_cancel, PADBTM_LX0 + 30, PADBTM_Y0 + 34, a, FALSE, TRUE) ;
	COnScreen__DrawText(ppDLP, text_btm_clear,  PADBTM_RX0 + 34, PADBTM_Y0 + 34, a, FALSE, TRUE) ;

	tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_PADBIND);		/* end bottom-screen content */
}
#endif
#endif	/* PLATFORM_PORT */


//------------------------------------------------------------------------
// Draw options screen information
//------------------------------------------------------------------------
void COptions__Draw(COptions *pThis, Gfx **ppDLP)
{
	int		i, y ;
	int		slidex, slidey ;
	int		x1 ;

	// update fade status
	switch (pThis->m_Mode)
	{
		case OPTIONS_FADEUP:
			pThis->m_Alpha += .2 * frame_increment ;
			if (pThis->m_Alpha >= 1.0)
			{
				pThis->m_Alpha = 1.0 ;
				pThis->m_Mode = OPTIONS_NORMAL ;
			}
			break ;

		case OPTIONS_FADEDOWN:
			pThis->m_Alpha -= .2 * frame_increment ;
			if (pThis->m_Alpha <= 0.0)
			{
				pThis->m_Alpha = 0.0 ;
				pThis->m_Mode = OPTIONS_NULL ;
				if (pThis->b_Active == FALSE)
					GetApp()->m_bOptions = FALSE ;
			}
			break ;
	}

#ifdef PLATFORM_PORT
	if (options_fx_active()) { options_fx_draw(pThis, ppDLP) ; return ; }
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
	if (s_ControlsActive) { options_controls_draw(pThis, ppDLP) ; return ; }
#endif
#ifdef PLATFORM_3DS
	if (s_DisplayActive) { options_display_draw(pThis, ppDLP) ; return ; }
#ifdef THREEDS_UPDATER
	if (s_UpdActive) { options_updates_draw(pThis, ppDLP) ; return ; }
#endif
#endif
#ifdef PLATFORM_PORT
	if (s_PadActive) { options_pad_draw(pThis, ppDLP) ; return ; }
#endif

	{
		if (pThis->m_Alpha)
		{
			// prepare to draw boxes
			COnScreen__InitBoxDraw(ppDLP) ;

			COnScreen__DrawHilightBox(ppDLP,
							 OPTIONS_X, OPTIONS_Y,
							 OPTIONS_X+OPTIONS_WIDTH, OPTIONS_Y+OPTIONS_HEIGHT,
							 1, FALSE,
							 0,0,0, 180 * pThis->m_Alpha) ;


			// draw polygon selection bar
			y = OPTIONSMENU_Y ;
			i = 0;
			while (i!=pThis->m_Selection)
				y += options[i++].Spacing ;
			CPause__InitPolygon(ppDLP) ;
			CPause__DrawBar(ppDLP, OPTIONS_X+8, y-1,
						OPTIONS_WIDTH-16, OPTIONSMENU_SPACING, pThis->m_Alpha) ;


			//-----------------------------------------------
			// draw text
			//-----------------------------------------------
			COnScreen__InitFontDraw(ppDLP) ;


			if (pThis->m_RHControl)
				options[OPTIONS_CONTROL].String = text_control_right ;
			else
				options[OPTIONS_CONTROL].String = text_control_left ;

#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
			/* resolution: "1920 x 1080" (preset) or "desktop" (native). fullscreen: "fullscreen"/"windowed". */
			if (s_ResIndex >= 0 && s_ResIndex < OPTIONS_RES_COUNT)
				sprintf(s_res_label, "%d x %d", s_res_presets[s_ResIndex][0], s_res_presets[s_ResIndex][1]) ;
			else
				strcpy(s_res_label, "desktop") ;
			options[OPTIONS_RESOLUTION].String = s_res_label ;
			options[OPTIONS_FULLSCREEN].String = g_cfg_fullscreen ? text_fullscreen_on : text_fullscreen_off ;
			options[OPTIONS_FPSCAP].String = g_cfg_framecap30 ? text_fpscap_on : text_fpscap_off ;
			options[OPTIONS_HDTEX].String = options_hdtex_label() ;
			options[OPTIONS_MODELS].String = options_models_label() ;
			options[OPTIONS_PERF].String = options_perf_label() ;
			options[OPTIONS_CROSSHAIR].String = g_cfg_crosshair ? text_crosshair_on : text_crosshair_off ;
			/* Without german.pak there is no version row. With it the list is a row longer, so the sliders move closer
			 * together to keep the last row on the screen. */
			options[OPTIONS_GERMAN].String = options_german_label() ;
			options[OPTIONS_GERMAN].Spacing = turokGermanInstalled() ? OPTIONSMENU_SPACING : 0 ;
			for (i=0; i<=OPTIONS_DRAWDIST; i++)
				options[i].Spacing = turokGermanInstalled() ? OPTIONSBIG_SPACING-2 : OPTIONSBIG_SPACING ;
#endif

#ifdef PLATFORM_3DS
			{	extern int g_cfg_swap_sticks;	/* row shows which stick is the analog MOVE stick: swap 0 = C-stick (default), swap 1 = Circle Pad */
				options[OPTIONS_SWAPSTICKS].String = (g_cfg_swap_sticks || g_cfg_touch_aim) ? text_move_cpad : text_move_cstick ; }
			{	extern int g_cfg_recenter_look;	/* row shows the vertical-look mode: 1 = auto-recenter (default), 0 = hold */
				options[OPTIONS_RECENTER].String = g_cfg_recenter_look ? text_recenter_on : text_recenter_off ; }
			{	extern int g_cfg_invert_look;	/* row shows the vertical-look invert: 1 = inverted (default), 0 = normal */
				options[OPTIONS_INVERTLOOK].String = g_cfg_invert_look ? text_invert_on : text_invert_off ; }
#endif

			if (pThis->m_Blood == BLOOD_OFF)
				options[OPTIONS_BLOOD].String = text_blood_off ;
#ifndef KANJI
			else if (pThis->m_Blood == BLOOD_RED)
				options[OPTIONS_BLOOD].String = text_blood_red ;
#endif
			else
				options[OPTIONS_BLOOD].String = text_blood_green ;
			options[OPTIONS_BLOOD].Spacing = turokGerman() ? 0 : OPTIONSMENU_SPACING ;	/* a German game has no blood row */

			// draw each option
			COnScreen__SetFontScale(1.0, 0.6) ;
			y = OPTIONSMENU_Y ;
			for (i=0; i<OPTIONS_END_SELECTION; i++)
			{
#ifdef PLATFORM_PORT
				if (options[i].Spacing == 0) continue;  /* hidden row: PC control toggle */
#endif
				if (options[i].Spacing > OPTIONSMENU_SPACING)	/* a slider */
				{
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 200*1.25, 100*1.25, 100*1.25, 100*1.25) ;
					else
						COnScreen__SetFontColor(ppDLP, 200*.7, 200*.7, 200*.7, 100*.7, 100*.7, 100*.7) ;
				}
				else
				{
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
					else
						COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
				}

				COnScreen__DrawText(ppDLP,
										  options[i].String,
										  320/2, y,
										  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

				y += options[i].Spacing ;

			}


			//-----------------------------------------------
			// draw sliders
			//-----------------------------------------------
			COnScreen__Init16BitDraw(ppDLP, 255 * pThis->m_Alpha) ;

			// MUSIC
			// bar
			slidex = pThis->m_MusicVolume *118 / 255;
			slidey = OPTIONSMENU_Y + 6 ;
			x1 = (320/2)-(OPTIONS_BAR_WIDTH/2) ;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


			// SFX
			// bar
			slidex = pThis->m_SFXVolume *118 / 255;
			slidey += options[1].Spacing ;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;

			// OPACITY
			// bar
			slidex = pThis->m_Opacity *118 / 255;
			slidey += options[2].Spacing ;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;

			
			// H ANALOG
			// bar
			slidex = pThis->m_HAnalog *118 / 255;
			slidey += options[3].Spacing ;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


			// V ANALOG
			// bar
			slidex = pThis->m_VAnalog *118 / 255;
			slidey += options[4].Spacing ;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


#ifdef PLATFORM_PORT
			// DRAW DISTANCE (PC+3DS port slider): the knob sits on the 0.5x step, 1x at the left end
			{	extern float g_cfg_drawdist; extern float turok_drawdist_max(void);
				slidex = (int)((g_cfg_drawdist - 1.0f) / (turok_drawdist_max() - 1.0f) * 118.0f + 0.5f);
				slidey += options[OPTIONS_DRAWDIST].Spacing ;
				COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)BarOverlay, x1, slidey+5) ;
				COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)SliderOverlay, x1+slidex+2, slidey-3) ;
			}
#endif

#ifndef PLATFORM_PORT	/* the port's longer list has no room for it */
			// draw heading
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)OptionsOverlay,
												320/2 - (ONSCRN_SW16(((C16BitGraphic *)OptionsOverlay)->m_Width)/2), OPTIONS_Y+6) ;
#endif


		}
	}
}


/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// Position and dimentions of keys screen
#define KEYS_WIDTH	(220)
#define KEYS_HEIGHT	(210)
#define KEYS_X			((320/2) - (KEYS_WIDTH/2))
#define KEYS_Y			((240/2) - (KEYS_HEIGHT/2))


// Position of menu selection
#define KEYSMENU_Y 			(KEYS_Y + KEYS_HEIGHT - 20)

char *keyoptions[]=
{
	text_exit
} ;

/////////////////////////////////////////////////////////////////////////////
// Functions
/////////////////////////////////////////////////////////////////////////////

void CKeys__Construct(CKeys *pThis)
{
	if (pThis->m_Mode == KEYS_NULL)
		pThis->m_Alpha = 0 ;

	pThis->m_Mode = KEYS_FADEUP ;

	pThis->b_Active = TRUE ;
}


//------------------------------------------------------------------------
// Update selection on keys screen
//------------------------------------------------------------------------
s32 CKeys__Update(CKeys *pThis)
{
	INT32				ReturnValue = -1 ;

	// check for start button on current item
	if (CTControl__IsUseMenu(pCTControl))
	{
		pThis->m_Mode = KEYS_FADEDOWN ;
		ReturnValue = 0 ;
	}

	return ReturnValue ;
}


//------------------------------------------------------------------------
// Draw keys screen information
//------------------------------------------------------------------------

typedef	struct	s_LevelKey
{
	C16BitGraphic	*Graphic ;
	int				*Variable ;
	int				Bit ;
} t_LevelKey ;


t_LevelKey	Level1Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		0},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			0},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			1},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			2},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			0},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			1},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			2},
	{0}
} ;

t_LevelKey	Level2Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		1},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			0},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			1},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			2},
	{0}
} ;

t_LevelKey	Level3Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		2},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			2},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			0},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			1},
	{0}
} ;

t_LevelKey	Level4Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		3},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			0},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			1},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			0},
	{0}
} ;

t_LevelKey	Level5Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		4},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			2},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			1},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			2},
	{0}
} ;

t_LevelKey	Level6Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		5},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			0},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			1},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			2},
	{0}
} ;

t_LevelKey	Level7Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		6},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			3},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			4},
	{0}
} ;

t_LevelKey	Level8Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		7},
	{0}
} ;


void DrawLevelKeys(CKeys *pThis, Gfx **ppDLP, t_LevelKey *Array, int y)
{
	float		x ;
	int		i ;

	COnScreen__Init16BitDraw(ppDLP, 255 * pThis->m_Alpha) ;

	i = 0 ; 
	while (Array->Graphic != 0)
	{
		if (i==0)
			x = KEYS_X + 60 ;
		else
			x = KEYS_X + 68 + (i*20) ;

		/* ★ P5 (options.c, S10): the tint is DL STATE, not a draw argument. This is the one
		 * `gDPSetEnvColor` in the game that lives outside onscrn.c, so it had no paired
		 * `on16_env()` and the native arm drew every level-key icon untinted (white) — the
		 * locked ones included. Publish the state UNGATED (that is what the native draw reads
		 * back at its marker) and gate only the emit. */
#ifdef PLATFORM_PORT
		if (*Array->Variable & (1<<Array->Bit))
			COnScreen__Set16BitEnv(255, 255, 255, (int) (255*pThis->m_Alpha)) ;
		else
			COnScreen__Set16BitEnv(55, 55, 255, (int) (200*pThis->m_Alpha)) ;
#endif

		COnScreen__Draw16BitGraphic(ppDLP,
											Array->Graphic,
											x, y) ;

		i++ ;
		Array++ ;
	}
}


void CKeys__Draw(CKeys *pThis, Gfx **ppDLP)
{
	int		i, y ;
	char		buffer[8] ;

	// update fade status
	switch (pThis->m_Mode)
	{
		case KEYS_FADEUP:
			pThis->m_Alpha += .2 * frame_increment ;
			if (pThis->m_Alpha >= 1.0)
			{
				pThis->m_Alpha = 1.0 ;
				pThis->m_Mode = KEYS_NORMAL ;
			}
			break ;

		case KEYS_FADEDOWN:
			pThis->m_Alpha -= .2 * frame_increment ;
			if (pThis->m_Alpha <= 0.0)
			{
				pThis->m_Alpha = 0.0 ;
				pThis->m_Mode = KEYS_NULL ;
				if (pThis->b_Active == FALSE)
					GetApp()->m_bKeys = FALSE ;
			}
			break ;
	}

	if (pThis->m_Alpha)
	{
		// prepare to draw boxes
		COnScreen__InitBoxDraw(ppDLP) ;

		COnScreen__DrawHilightBox(ppDLP,
						 KEYS_X, KEYS_Y,
						 KEYS_X+KEYS_WIDTH, KEYS_Y+KEYS_HEIGHT,
						 1, FALSE,
						 0,0,0, 150 * pThis->m_Alpha) ;


		// draw polygon selection bar
		y = KEYSMENU_Y ;
		CPause__InitPolygon(ppDLP) ;
		CPause__DrawBar(ppDLP, KEYS_X+8, y-1,
					KEYS_WIDTH-16, 18, pThis->m_Alpha) ;


		// draw icons
		DrawLevelKeys(pThis, ppDLP, Level1Keys, KEYS_Y+24+(20*0)) ;
		DrawLevelKeys(pThis, ppDLP, Level2Keys, KEYS_Y+24+(20*1)) ;
		DrawLevelKeys(pThis, ppDLP, Level3Keys, KEYS_Y+24+(20*2)) ;
		DrawLevelKeys(pThis, ppDLP, Level4Keys, KEYS_Y+24+(20*3)) ;
		DrawLevelKeys(pThis, ppDLP, Level5Keys, KEYS_Y+24+(20*4)) ;
		DrawLevelKeys(pThis, ppDLP, Level6Keys, KEYS_Y+24+(20*5)) ;
		DrawLevelKeys(pThis, ppDLP, Level7Keys, KEYS_Y+24+(20*6)) ;
		DrawLevelKeys(pThis, ppDLP, Level8Keys, KEYS_Y+24+(20*7)) ;
		
		//-----------------------------------------------
		// draw text
		//-----------------------------------------------
		COnScreen__InitFontDraw(ppDLP) ;

		// write headings
		COnScreen__SetFontColor(ppDLP, 50,255,50, 255,255,50) ;
		COnScreen__DrawText(ppDLP,
								  text_levelicons,
								  320/2, KEYS_Y+4,
								  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

		// write level numbers
		COnScreen__PrepareLargeFont(ppDLP) ;
		for (i=0; i<8; i++)
		{
			sprintf(buffer, "%d", i+1) ;
			COnScreen__DrawText(ppDLP,
									  buffer,
									  KEYS_X+32, KEYS_Y+24+(i*20),
									  (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		}


		// draw each option
		COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
		y = KEYSMENU_Y ;
#ifdef KANJI
		COnScreen__PrepareKanjiFont(ppDLP);
#endif
		for (i=0; i<KEYS_END_SELECTION; i++)
		{
			COnScreen__DrawText(ppDLP,
									  keyoptions[i],
									  320/2, KEYSMENU_Y,
									  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

		}

	}
}

