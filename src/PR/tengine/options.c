// options.c: the options screen: the sliders, the settings that are not in a menu of their own, and the rows
// that open a menu (menu_*.c).

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "gfx16bit.h"
#include "turok_config.h"
#include "turok_german.h"
#include "turok_language.h"

static const char *const	text_blood[] = {"no blood", "red blood", "green blood"} ;	/* by BloodStyles */
static const char *const	text_hand[] = {"left handed", "right handed"} ;

/////////////////////////////////////////////////////////////////////////////
// Sliders: the knob goes from 0 to 118
/////////////////////////////////////////////////////////////////////////////

/* Music, sound, opacity and the two sticks (look: control.c, move: CTMove): 0 to 255, moving while left/right
 * is held. */
static void level_slide(int *value, float delta)
{
	*value += delta ;
	if (*value < 0)
		*value = 0 ;
	if (*value > 255)
		*value = 255 ;
}

static int level_knob(const int *value)
{
	return *value * 118 / 255 ;
}

static void music_changed(void)
{
	GetApp()->m_ActualMusicVolume = (float)GetApp()->m_Options.m_MusicVolume / 255.0f ;
}

static void sfx_changed(void)
{
	GetApp()->m_ActualSFXVolume = (float)GetApp()->m_Options.m_SFXVolume / 255.0f ;
}

/* The draw distance goes from 1x to turok_drawdist_max() in steps of 0.5x, one a press. The fog is measured in
 * far planes, so it moves back with the far plane. */
static void drawdist_slide(int *value, float delta)
{
	int	step = MenuStep(delta) ;

	if (step)
		g_cfg_drawdist = turok_drawdist_sanitize(g_cfg_drawdist + 0.5f * (float)step) ;
}

static int drawdist_knob(const int *value)
{
	return (int)((g_cfg_drawdist - 1.0f) / (turok_drawdist_max() - 1.0f) * 118.0f + 0.5f) ;
}

/////////////////////////////////////////////////////////////////////////////
// The rows of one platform, and its layout
/////////////////////////////////////////////////////////////////////////////

#ifdef PLATFORM_3DS

/* which of the two is the analog move stick (an Old 3DS has one: there it counts with touch aiming only) */
static const char *const	text_move[] = {"move c stick", "move circle pad"} ;
/* what the view does when the look stick is let go */
static const char *const	text_recenter[] = {"hold view", "recenter view"} ;
/* inverted: up on the look stick looks down */
static const char *const	text_invert[] = {"normal look", "invert look"} ;

static BOOL hand_shown(void)		{ return TRUE ; }
static void window_init(void)		{}

#define SLIDER_HEIGHT		(24)
#define OPTIONS_HEIGHT	(278)							/* the box is taller than the screen; the rows are not */
#define OPTIONS_TOP		((OPTIONS_HEIGHT - rows_height(OPTIONS_ROWS))/2)

#else

/* The window's size is one of these, or the desktop's own. A change is a request, which the window layer takes at
 * the start of the next frame (gfx_sdl2.cpp); it writes the desktop's size back to the settings. */
static const short	Resolutions[][2] =
{
	{960,720}, {1280,720}, {1280,960}, {1600,900}, {1600,1200}, {1920,1080}, {2560,1440}, {3840,2160}
} ;
#define RES_DESKTOP		((int)(sizeof(Resolutions) / sizeof(Resolutions[0])))

static int	s_Resolution ;		/* 0 .. RES_DESKTOP */

/* The row starts at the saved size, or at the one of the nearest width if turok.cfg has a size of its own. */
static void window_init(void)
{
	int	i ;

	s_Resolution = 0 ;
	for (i=0; i<RES_DESKTOP; i++)
	{
		if (Resolutions[i][0] == g_cfg_win_w && Resolutions[i][1] == g_cfg_win_h)
		{
			s_Resolution = i ;
			return ;
		}
		if (abs(g_cfg_win_w - Resolutions[i][0]) < abs(g_cfg_win_w - Resolutions[s_Resolution][0]))
			s_Resolution = i ;
	}
}

static const char *resolution_label(int row)
{
	static char	line[24] ;

	if (s_Resolution == RES_DESKTOP)
		return "desktop" ;
	sprintf(line, "%d x %d", Resolutions[s_Resolution][0], Resolutions[s_Resolution][1]) ;
	return line ;
}

static void resolution_step(int row, int dir)
{
	s_Resolution = (s_Resolution + dir + RES_DESKTOP+1) % (RES_DESKTOP+1) ;
	if (s_Resolution == RES_DESKTOP)
	{
		g_turok_req_win_w = -1 ;
		g_turok_req_win_h = -1 ;
	}
	else
	{
		g_turok_req_win_w = g_cfg_win_w = Resolutions[s_Resolution][0] ;
		g_turok_req_win_h = g_cfg_win_h = Resolutions[s_Resolution][1] ;
	}
	g_turok_req_dirty = 1 ;
}

static const char *const	text_fullscreen[] = {"windowed", "fullscreen"} ;

static void fullscreen_step(int row, int dir)
{
	g_cfg_fullscreen = !g_cfg_fullscreen ;
	g_turok_req_fullscreen = g_cfg_fullscreen ;
	g_turok_req_dirty = 1 ;
}

/* The keys work with the right-handed layout only, and can be bound freely. */
static BOOL hand_shown(void)		{ return FALSE ; }

#define SLIDER_HEIGHT		(21)
#define OPTIONS_HEIGHT	(rows_height(OPTIONS_ROWS) + 14)
#define OPTIONS_TOP		(8)

#endif

/////////////////////////////////////////////////////////////////////////////
// The rows
/////////////////////////////////////////////////////////////////////////////

static BOOL blood_shown(void)
{
	return !turokGerman() ;
}

static void hand_changed(void)
{
	CTControl__CTControl(GetApp()->m_Options.m_RHControl) ;
}

#define OPTION(field)			((int *) &GetApp()->m_Options.field)
#define LEVEL(name, field)	.text = name, .value = OPTION(field), .slide = level_slide, .knob = level_knob

static const MenuRow	s_Rows[] =
{
	{LEVEL("music volume", m_MusicVolume), .changed = music_changed},
	{LEVEL("sfx volume", m_SFXVolume), .changed = sfx_changed},
	{LEVEL("opacity", m_Opacity)},
	{LEVEL("look sensitivity", m_LookSens)},
	{LEVEL("move sensitivity", m_MoveSens)},
	{.text = "draw distance", .slide = drawdist_slide, .knob = drawdist_knob},
#ifdef PLATFORM_3DS
	{MENU_SETTING(g_cfg_swap_sticks, text_move)},
	{MENU_SETTING(g_cfg_recenter_look, text_recenter)},
	{MENU_SETTING(g_cfg_invert_look, text_invert)},
#else
	{.label = resolution_label, .step = resolution_step, .sideways = TRUE},
	{MENU_SETTING(g_cfg_fullscreen, text_fullscreen), .step = fullscreen_step, .sideways = TRUE},
#endif
	{.text = "display", .open = MenuDisplay_Open},
#ifdef THREEDS_UPDATER
	{.text = "updates", .open = MenuUpdates_Open},
#endif
#ifndef PLATFORM_3DS
	{.text = "controls", .open = MenuControls_Open},
#endif
	{.text = "gamepad", .open = MenuPad_Open},
	{MENU_SETTING(*OPTION(m_RHControl), text_hand), .changed = hand_changed, .shown = hand_shown},
	{MENU_SETTING(*OPTION(m_Blood), text_blood), .shown = blood_shown},
	{.text = "exit"}
} ;

#define OPTIONS_ROWS		((int)(sizeof(s_Rows) / sizeof(s_Rows[0])))
#define ROW_EXIT			(OPTIONS_ROWS - 1)

/////////////////////////////////////////////////////////////////////////////
// Layout
/////////////////////////////////////////////////////////////////////////////

#define OPTIONS_WIDTH	(g_cfg_language ? 266 : 208)		/* the labels of the other languages are longer */
#define ROW_HEIGHT		(12)
#define SLIDER_X			(320/2 - 128/2)

/* SLIDER_HEIGHT, or as much less as the rows that are shown need to fit the screen */
static int slider_height(void)
{
	int	i, sliders = 0, room = SCREEN_HT - 2*MENU_EDGE ;

	for (i=0; i<OPTIONS_ROWS; i++)
	{
		if (s_Rows[i].knob)
			sliders++ ;
		else if (MenuRowShown(&s_Rows[i]))
			room -= ROW_HEIGHT ;
	}
	return min(SLIDER_HEIGHT, room / sliders) ;
}

static int row_height(const MenuRow *pRow)
{
	return pRow->knob ? slider_height() : ROW_HEIGHT ;
}

/* the height of the first rows, those that are shown */
static int rows_height(int count)
{
	int	i, height = 0 ;

	for (i=0; i<count; i++)
		if (MenuRowShown(&s_Rows[i]))
			height += row_height(&s_Rows[i]) ;
	return height ;
}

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
	pThis->m_MusicVolume = g_cfg_music_volume ;
	pThis->m_SFXVolume = g_cfg_sfx_volume ;
	pThis->m_Opacity = g_cfg_hud_opacity ;
	pThis->m_LookSens = g_cfg_look_sensitivity ;
	pThis->m_MoveSens = g_cfg_move_sensitivity ;
	pThis->m_RHControl = g_cfg_right_handed ;
	pThis->m_Blood = g_cfg_blood ;
	pThis->m_OptionsStored = FALSE ;

	window_init() ;
	music_changed() ;
	sfx_changed() ;
}


void COptions__Construct(COptions *pThis)
{
	pThis->m_Selection = 0 ;
	pThis->m_Alpha = 0 ;
	pThis->m_Mode = OPTIONS_FADEUP ;
	pThis->b_Active = TRUE ;
}


/* The rows above are the game's working copies, which a demo sets to its own. What the player chose is in turok.cfg:
 * the screen writes it as it closes, or as the program ends with it open. */
void COptions__Save(COptions *pThis)
{
	g_cfg_music_volume = pThis->m_MusicVolume ;
	g_cfg_sfx_volume = pThis->m_SFXVolume ;
	g_cfg_hud_opacity = pThis->m_Opacity ;
	g_cfg_look_sensitivity = pThis->m_LookSens ;
	g_cfg_move_sensitivity = pThis->m_MoveSens ;
	g_cfg_right_handed = pThis->m_RHControl ;
	g_cfg_blood = pThis->m_Blood ;
	turokConfigSave() ;
}

void turokOptionsQuit(void)
{
	if (GetApp()->m_bOptions)
		COptions__Save(&GetApp()->m_Options) ;
}

/* Returns -1 as long as the player stays in the options. */
INT32 COptions__Update(COptions *pThis)
{
	const MenuRow	*pRow ;
	float				delta ;
	int				step ;
	BOOL				use ;

	if (MenuIsOpen())
	{
		MenuUpdate() ;
		return -1 ;
	}

	pThis->m_Selection = MenuMove(s_Rows, OPTIONS_ROWS, pThis->m_Selection) ;
	pRow = &s_Rows[pThis->m_Selection] ;

	delta = MenuSideways() ;
	if (pRow->slide)
	{
		pRow->slide(pRow->value, delta) ;
		if (pRow->changed)
			pRow->changed() ;
	}
	else if (pRow->sideways && (step = MenuStep(delta)))
		MenuStepRow(pRow, pThis->m_Selection, step) ;

	use = CTControl__IsUseMenu(pCTControl) != 0 ;
	if (g_turok_menu_cancel || (use && pThis->m_Selection == ROW_EXIT))		/* B on the 3DS, or "exit" */
	{
		g_turok_menu_cancel = 0 ;
		COptions__Save(pThis) ;
		pThis->m_Mode = OPTIONS_FADEDOWN ;
		return ROW_EXIT ;
	}
	if (use)
		MenuStepRow(pRow, pThis->m_Selection, 1) ;

	return -1 ;
}


void COptions__Draw(COptions *pThis)
{
	int		i, x, y ;
	int		opacity ;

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

	if (pThis->m_Alpha == 0)
		return ;

	if (MenuIsOpen())
	{
		MenuDraw(pThis->m_Alpha) ;
		return ;
	}

	opacity = 255 * pThis->m_Alpha ;
	x = 320/2 - OPTIONS_WIDTH/2 ;
	y = 240/2 - OPTIONS_HEIGHT/2 ;
	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(x, y, x+OPTIONS_WIDTH, y+OPTIONS_HEIGHT, 1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	y = MenuRowsTop(y + OPTIONS_TOP, rows_height(OPTIONS_ROWS)) ;
	CPause__InitPolygon() ;
	CPause__DrawBar(x+8, y + rows_height(pThis->m_Selection) - 1, OPTIONS_WIDTH-16, ROW_HEIGHT, pThis->m_Alpha) ;

	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(1.0f, 0.6f) ;
	for (i=0; i<OPTIONS_ROWS; i++)
	{
		BOOL	selected = (i == pThis->m_Selection) ;

		if (!MenuRowShown(&s_Rows[i]))
			continue ;

		if (!s_Rows[i].knob)
			COnScreen__SetRowColor(selected) ;
		else if (selected)
			COnScreen__SetFontColor(250, 250, 250, 125, 125, 125) ;
		else
			COnScreen__SetFontColor(140, 140, 140, 70, 70, 70) ;

		COnScreen__DrawText((char *) MenuLabel(&s_Rows[i], i), 320/2, y + rows_height(i), opacity, TRUE, TRUE) ;
	}

	COnScreen__Init16BitDraw(opacity) ;
	for (i=0; i<OPTIONS_ROWS; i++)
	{
		const MenuRow	*pRow = &s_Rows[i] ;
		int				top = y + rows_height(i) ;

		if (!pRow->knob)
			continue ;
		COnScreen__Draw16BitGraphic((C16BitGraphic *)BarOverlay, SLIDER_X, top+11) ;
		COnScreen__Draw16BitGraphic((C16BitGraphic *)SliderOverlay, SLIDER_X+2 + pRow->knob(pRow->value), top+3) ;
	}
}
