// options.c: the options screen; its menus are in menu_*.c.

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "tmove.h"
#include "audio.h"
#include "turok_config.h"
#include "gfx16bit.h"
#include "turok_german.h"
#include "turok_language.h"

/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// Position and dimentions of options screen
#define OPTIONS_WIDTH	(g_cfg_language ? 266 : 208)		/* the labels of the other languages are longer */
#if !defined(PLATFORM_3DS)
/* PC: six sliders (21 px) and seven rows (12 px): resolution, fullscreen, display, controls, gamepad, blood, exit.
 * 8 above + 210 + 6 below; a German game has no blood row. The handedness row is hidden (COptions__SetDefaults). */
#define OPTIONS_HEIGHT	(turokGerman() ? 212 : 224)
#define OPTIONSMENU_Y 			(OPTIONS_Y + 8)
#define OPTIONSBIG_SPACING		21
#define OPTIONSMENU_SPACING	12
#elif defined(PLATFORM_3DS)
/* the 3DS has five more rows, and the last one must stay on the screen */
#define OPTIONS_HEIGHT	(278)
#define OPTIONSMENU_Y 			(OPTIONS_Y + 22)
#ifdef THREEDS_UPDATER
/* 3DS with the self-updater: one more small row ("updates") than the box holds at 24 px. The sliders take
 * 22 px instead, so the rows keep their extent: last row (exit) at 3+6*22+8*12 = 231, as without it. */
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


#define	OPTIONS_BAR_WIDTH				128


typedef	struct s_Option
{
	int	Spacing ;
	char	*String ;
} t_Option;


/////////////////////////////////////////////////////////////////////////////
// Text
/////////////////////////////////////////////////////////////////////////////

// ---------------------- English text ---------------------------
static char	text_control_left[] = {"left handed"};
static char	text_control_right[] = {"right handed"};

static char	text_blood_off[] = {"no blood"};
static char	text_blood_red[] = {"red blood"};
static char	text_blood_green[] = {"green blood"};

static char	text_musicvolume[] = {"music volume"};
static char	text_sfxvolume[] = {"sfx volume"};
static char	text_opacity[] = {"opacity"};
/* one slider per stick: look (control.c) and move (CTMove) */
static char	text_looksens[] = {"look sensitivity"};
static char	text_movesens[] = {"move sensitivity"};
static char	text_exit[] = {"exit"};
static char	text_display[]      = {"display"};			// main-menu row -> the display submenu


#ifdef THREEDS_UPDATER
static char	text_updates[]       = {"updates"};
#endif
static char	text_padcontrols[] = {"gamepad"};
#if !defined(PLATFORM_3DS)
static char	text_controls[] = {"controls"};
#endif
static char	text_drawdist[] = {"draw distance"};	// PC+3DS port slider label
#ifdef PLATFORM_3DS
/* 3DS swap-sticks row: the String is reassigned each Draw to show which stick is the analog MOVE stick
 * (fwd/back + strafe). NB the LARGE_FONT the options menu draws with has NO ':' or '-' glyph (they alias other
 * letters), so the labels use plain words. An Old 3DS has one stick: there it counts with touch aiming on only. */
static char	text_move_cstick[] = {"move c stick"};		// swap_sticks 0 (default): C-stick nub is the analog MOVE stick
static char	text_move_cpad[]   = {"move circle pad"};	// swap_sticks 1: Circle Pad is the MOVE stick (nub = classic)
/* Vertical-look recenter toggle (LARGE_FONT: plain words only, no ':'/'-'). */
static char	text_recenter_on[]  = {"recenter view"};	// recenter_look 1 (default): view auto-returns to horizon on release
static char	text_recenter_off[] = {"hold view"};		// recenter_look 0: pitch stays where you leave it
static char	text_invert_on[]    = {"invert look"};		// invert_look 1 (default): push the look stick up = look down
static char	text_invert_off[]   = {"normal look"};		// invert_look 0: push up = look up
#endif	/* PLATFORM_3DS */

#if !defined(PLATFORM_3DS)
/* ---- resolution and full screen (PC) ----
 * The settings themselves are g_cfg_win_w, g_cfg_win_h and g_cfg_fullscreen; here is only the row's position
 * and label. The font has no ':' and no '-'. */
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

/* Live-apply seam: options sets the cfg + hands the request to gfx_sdl2, which applies it next frame at the
 * top of gfx_sdl_handle_events (the same game-thread/frame boundary Alt-Enter already uses — strictly safe). */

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
	OPTIONSBIG_SPACING, text_looksens,
	OPTIONSBIG_SPACING, text_movesens,
	OPTIONSBIG_SPACING, text_drawdist,
#ifdef PLATFORM_3DS
	OPTIONSMENU_SPACING, text_move_cstick,		// swap-sticks toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_recenter_on,		// recenter-look toggle; String reassigned each Draw
	OPTIONSMENU_SPACING, text_invert_on,		// invert-look toggle; String reassigned each Draw
#else
	OPTIONSMENU_SPACING, s_res_label,			// String reassigned each Draw (multi-state text row)
	OPTIONSMENU_SPACING, text_fullscreen_off,	// String reassigned each Draw
#endif
	OPTIONSMENU_SPACING, text_display,			// -> display submenu
#ifdef THREEDS_UPDATER
	OPTIONSMENU_SPACING, text_updates,			// -> UPDATES submenu (the self-updater)
#endif
#ifndef PLATFORM_3DS
	OPTIONSMENU_SPACING, text_controls,			// key/mouse rebind submenu
#endif
	OPTIONSMENU_SPACING, text_padcontrols,		// -> gamepad button-remap submenu (PC controller + 3DS)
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
		pThis->m_Storage_LookSens  	= pThis->m_LookSens ;
		pThis->m_Storage_MoveSens  	= pThis->m_MoveSens ;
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
		pThis->m_LookSens		= pThis->m_Storage_LookSens ;
		pThis->m_MoveSens		= pThis->m_Storage_MoveSens ;
		GetApp()->m_Difficulty = pThis->m_Storage_Difficulty ;
		CTControl__CTControl(pThis->m_RHControl) ;
	}
}

// Called before playing/recording an attract demo
void COptions__SetAttractDefaults(COptions *pThis)
{
	GetApp()->m_dwCheatFlags = 0 ;
	pThis->m_Opacity = 255 ;
	pThis->m_LookSens = 128 ;
	pThis->m_MoveSens = 128 ;
	pThis->m_RHControl = TRUE;
	pThis->m_Blood = BLOOD_RED ;

	GetApp()->m_Difficulty = MEDIUM ;

	CTControl__CTControl(pThis->m_RHControl) ;
}				

void COptions__SetDefaults(COptions *pThis)
{
	pThis->m_MusicVolume = 180 ;
	pThis->m_SFXVolume = 255;
	pThis->m_Opacity = 255 ;
	pThis->m_LookSens = 100 ;
	pThis->m_MoveSens = 100 ;
#if !defined(PLATFORM_3DS)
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
	}
	/* No right/left-handed row on the PC (Spacing 0 hides it): the keys work with the right-handed layout
	 * only, and they can be bound freely anyway. */
	options[OPTIONS_CONTROL].Spacing = 0;
#endif
	pThis->m_RHControl = TRUE;
	pThis->m_Blood = BLOOD_RED ;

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

	if (options_fx_active())
		return options_fx_update(pThis) ;
#if !defined(PLATFORM_3DS)
	if (options_controls_active())
		return options_controls_update(pThis) ;
#endif
#ifdef THREEDS_UPDATER
	if (options_updates_active())
		return options_updates_update(pThis) ;
#endif
	if (options_display_active())
		return options_display_update(pThis) ;
	if (options_pad_active())
		return options_pad_update(pThis) ;

	{
		// Goto next selection?
		if (CEngineApp__MenuDown(GetApp()))
		{
			BarTimer = 0 ;
			pThis->m_Selection++ ;
			if (pThis->m_Selection >= OPTIONS_END_SELECTION)
				pThis->m_Selection = 0 ;
			/* skip any HIDDEN row (Spacing==0): the PC-hidden control row. */
			{	int guard = 0 ;
				while (options[pThis->m_Selection].Spacing == 0 && guard++ < OPTIONS_END_SELECTION) {
					pThis->m_Selection++ ;
					if (pThis->m_Selection >= OPTIONS_END_SELECTION) pThis->m_Selection = 0 ;
				}
			}
		}

		// Goto previous selection?
		if (CEngineApp__MenuUp(GetApp()))
		{
			BarTimer = 0 ;
			pThis->m_Selection-- ;
			if (pThis->m_Selection < 0)
				pThis->m_Selection = OPTIONS_END_SELECTION-1 ;
			{	int guard = 0 ;
				while (options[pThis->m_Selection].Spacing == 0 && guard++ < OPTIONS_END_SELECTION) {
					pThis->m_Selection-- ;
					if (pThis->m_Selection < 0) pThis->m_Selection = OPTIONS_END_SELECTION-1 ;
				}
			}
		}


		// check movement on sliders
		delta = options_delta() ;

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
				pThis->m_LookSens += delta ;

				if (pThis->m_LookSens < 0)
					pThis->m_LookSens = 0;
				if (pThis->m_LookSens >255)
					pThis->m_LookSens = 255;
				break ;
			case OPTIONS_VANALOG:
				pThis->m_MoveSens += delta ;

				if (pThis->m_MoveSens < 0)
					pThis->m_MoveSens = 0;
				if (pThis->m_MoveSens >255)
					pThis->m_MoveSens = 255;
				break ;
			case OPTIONS_DRAWDIST:
			{
				/* ONE slider: far-clip multiplier 1x..max (4x PC, 2x Old 3DS, 4x New 3DS) in 0.5x steps, one step
				 * per press. The engine's fog is normalized to the far plane, so pushing the plane out makes the
				 * fog RECEDE and THIN on its own (the gradient just stretches over more distance). */
				int step = options_step(delta);
				if (step)
					g_cfg_drawdist = turok_drawdist_sanitize(g_cfg_drawdist + 0.5f * (float)step) ;
				break ;
			}
#if !defined(PLATFORM_3DS)
			case OPTIONS_RESOLUTION:
			{	int step = options_step(delta);		/* prev/next preset */
				if (step) {
					s_ResIndex += step;
					if (s_ResIndex < 0)                 s_ResIndex = OPTIONS_RES_COUNT;	/* wrap to DESKTOP */
					if (s_ResIndex > OPTIONS_RES_COUNT) s_ResIndex = 0;
					options_apply_resolution();
				}
				break ;
			}
			case OPTIONS_FULLSCREEN:
				if (options_step(delta))
					options_toggle_fullscreen();
				break ;
#endif
		}

		// check for start button on current item
		if (CTControl__IsUseMenu(pCTControl))
			ReturnValue = pThis->m_Selection ;

#ifdef PLATFORM_3DS
		/* 3DS: B (cancel) backs out of the options screen = the EXIT action (saves cfg + returns to pause). */
		if (g_turok_menu_cancel) { g_turok_menu_cancel = 0; ReturnValue = OPTIONS_EXIT; }
#endif

#if !defined(PLATFORM_3DS)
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
		else if (ReturnValue == OPTIONS_CONTROLS)	/* activate enters the key/mouse rebind submenu */
		{
			options_controls_open() ;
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
		else if (ReturnValue == OPTIONS_DISPLAY)	/* activate enters the display submenu */
		{
			options_display_open() ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_PADCONTROLS)	/* activate enters the gamepad button-remap submenu */
		{
			options_pad_open() ;
			ReturnValue = -1 ;
		}
#ifdef PLATFORM_3DS
		else if (ReturnValue == OPTIONS_SWAPSTICKS)	/* activate toggles which stick moves vs looks */
		{
			g_cfg_swap_sticks ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_RECENTER)	/* activate toggles vertical-look auto-recenter vs hold */
		{
			g_cfg_recenter_look ^= 1 ;
			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_INVERTLOOK)	/* activate toggles vertical-look invert vs normal */
		{
			g_cfg_invert_look ^= 1 ;
			ReturnValue = -1 ;
		}
#ifdef THREEDS_UPDATER
		else if (ReturnValue == OPTIONS_UPDATES)	/* activate enters the UPDATES (self-updater) submenu */
		{
			options_updates_open() ;
			ReturnValue = -1 ;
		}
#endif
#endif
		else if (ReturnValue == OPTIONS_BLOOD)
		{
			pThis->m_Blood++ ;
			if (pThis->m_Blood >= BLOOD_END)
				pThis->m_Blood = BLOOD_OFF ;

			ReturnValue = -1 ;
		}
		else if (ReturnValue == OPTIONS_EXIT)
		{
			/* persist the g_cfg-backed settings (turok.cfg) once on menu close. On PC a pending DESKTOP request has
			 * been applied by now, so g_cfg_win_w/h holds the resolved dims. */
			turokConfigSave();
			pThis->m_Mode = OPTIONS_FADEDOWN ;
		}
		else
			ReturnValue = -1 ;

		// do corresponding action

	}

	return ReturnValue ;
}

//------------------------------------------------------------------------
// Draw options screen information
//------------------------------------------------------------------------
void COptions__Draw(COptions *pThis)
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

	if (options_fx_active()) { options_fx_draw(pThis) ; return ; }
#if !defined(PLATFORM_3DS)
	if (options_controls_active()) { options_controls_draw(pThis) ; return ; }
#endif
#ifdef THREEDS_UPDATER
	if (options_updates_active()) { options_updates_draw(pThis) ; return ; }
#endif
	if (options_display_active()) { options_display_draw(pThis) ; return ; }
	if (options_pad_active()) { options_pad_draw(pThis) ; return ; }

	{
		if (pThis->m_Alpha)
		{
			// prepare to draw boxes
			COnScreen__InitBoxDraw() ;

			COnScreen__DrawHilightBox(OPTIONS_X, OPTIONS_Y,
							 OPTIONS_X+OPTIONS_WIDTH, OPTIONS_Y+OPTIONS_HEIGHT,
							 1, FALSE,
							 0,0,0, 180 * pThis->m_Alpha) ;


			// draw polygon selection bar
			y = OPTIONSMENU_Y ;
			i = 0;
			while (i!=pThis->m_Selection)
				y += options[i++].Spacing ;
			CPause__InitPolygon() ;
			CPause__DrawBar(OPTIONS_X+8, y-1,
						OPTIONS_WIDTH-16, OPTIONSMENU_SPACING, pThis->m_Alpha) ;


			//-----------------------------------------------
			// draw text
			//-----------------------------------------------
			COnScreen__InitFontDraw() ;


			if (pThis->m_RHControl)
				options[OPTIONS_CONTROL].String = text_control_right ;
			else
				options[OPTIONS_CONTROL].String = text_control_left ;

#if !defined(PLATFORM_3DS)
			/* resolution: "1920 x 1080" (preset) or "desktop" (native). fullscreen: "fullscreen"/"windowed". */
			if (s_ResIndex >= 0 && s_ResIndex < OPTIONS_RES_COUNT)
				sprintf(s_res_label, "%d x %d", s_res_presets[s_ResIndex][0], s_res_presets[s_ResIndex][1]) ;
			else
				strcpy(s_res_label, "desktop") ;
			options[OPTIONS_RESOLUTION].String = s_res_label ;
			options[OPTIONS_FULLSCREEN].String = g_cfg_fullscreen ? text_fullscreen_on : text_fullscreen_off ;
#endif

#ifdef PLATFORM_3DS
			{	/* row shows which stick is the analog MOVE stick: swap 0 = C-stick (default), swap 1 = Circle Pad */
				options[OPTIONS_SWAPSTICKS].String = g_cfg_swap_sticks ? text_move_cpad : text_move_cstick ; }
			{	/* row shows the vertical-look mode: 1 = auto-recenter (default), 0 = hold */
				options[OPTIONS_RECENTER].String = g_cfg_recenter_look ? text_recenter_on : text_recenter_off ; }
			{	/* row shows the vertical-look invert: 1 = inverted (default), 0 = normal */
				options[OPTIONS_INVERTLOOK].String = g_cfg_invert_look ? text_invert_on : text_invert_off ; }
#endif

			if (pThis->m_Blood == BLOOD_OFF)
				options[OPTIONS_BLOOD].String = text_blood_off ;
			else if (pThis->m_Blood == BLOOD_RED)
				options[OPTIONS_BLOOD].String = text_blood_red ;
			else
				options[OPTIONS_BLOOD].String = text_blood_green ;
			options[OPTIONS_BLOOD].Spacing = turokGerman() ? 0 : OPTIONSMENU_SPACING ;	/* a German game has no blood row */

			// draw each option
			COnScreen__SetFontScale(1.0, 0.6) ;
			y = OPTIONSMENU_Y ;
			for (i=0; i<OPTIONS_END_SELECTION; i++)
			{
				if (options[i].Spacing == 0) continue;  /* hidden row: PC control toggle */
				if (options[i].Spacing > OPTIONSMENU_SPACING)	/* a slider */
				{
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(200*1.25, 200*1.25, 200*1.25, 100*1.25, 100*1.25, 100*1.25) ;
					else
						COnScreen__SetFontColor(200*.7, 200*.7, 200*.7, 100*.7, 100*.7, 100*.7) ;
				}
				else
				{
					COnScreen__SetRowColor(i == pThis->m_Selection) ;
				}

				COnScreen__DrawText(options[i].String,
										  320/2, y,
										  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

				y += options[i].Spacing ;

			}


			//-----------------------------------------------
			// draw sliders
			//-----------------------------------------------
			COnScreen__Init16BitDraw(255 * pThis->m_Alpha) ;

			// MUSIC
			// bar
			slidex = pThis->m_MusicVolume *118 / 255;
			slidey = OPTIONSMENU_Y + 6 ;
			x1 = (320/2)-(OPTIONS_BAR_WIDTH/2) ;

			COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


			// SFX
			// bar
			slidex = pThis->m_SFXVolume *118 / 255;
			slidey += options[1].Spacing ;

			COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;

			// OPACITY
			// bar
			slidex = pThis->m_Opacity *118 / 255;
			slidey += options[2].Spacing ;

			COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;

			
			// H ANALOG
			// bar
			slidex = pThis->m_LookSens *118 / 255;
			slidey += options[3].Spacing ;

			COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


			// V ANALOG
			// bar
			slidex = pThis->m_MoveSens *118 / 255;
			slidey += options[4].Spacing ;

			COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay,
												x1, slidey+5) ;
			// slider
			COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay,
												x1+slidex+2, slidey-3) ;


			// DRAW DISTANCE (PC+3DS port slider): the knob sits on the 0.5x step, 1x at the left end
			{
				slidex = (int)((g_cfg_drawdist - 1.0f) / (turok_drawdist_max() - 1.0f) * 118.0f + 0.5f);
				slidey += options[OPTIONS_DRAWDIST].Spacing ;
				COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay, x1, slidey+5) ;
				COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay, x1+slidex+2, slidey-3) ;
			}


		}
	}
}
