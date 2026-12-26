// menu_controls.c: OPTIONS > CONTROLS (PC) and OPTIONS > GAMEPAD.

#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "turok_config.h"
#include "turok_language.h"
#include "turok_gfx.h"

/* A row of the controls and gamepad menus: an action and what it is bound to, in the player's language. */
static void options_bind_line(char *line, const char *label, const char *value)
{
	sprintf(line, "%-10s ", turokText(label, 1)) ;
	strcat(line, turokText(value, 1)) ;
}
#include "turok_padbinds.h"
/* ---- the gamepad menu ----
 * One row per action with the button bound to it. Activating a row takes the next button pressed as its
 * binding; two more rows are "defaults" and "back". While it waits, the two touch buttons of the bottom
 * screen (3DS) or ESC and DEL (PC) cancel and clear. The bindings live in config.c (turok_padbinds.h). The
 * font has lower case letters, digits and the space only. */
#if !defined(PLATFORM_3DS)
/* PC rebind meta-key hint (footer under the rows; fits the box). On the 3DS this moves to the BOTTOM screen as
 * two touch buttons (see options_pad_draw_bottom) so the top box stays uncluttered. LARGE_FONT-safe. */
static char	text_pad_hint[] = {"esc cancel  del clear"};
#endif
static int	s_PadActive = 0;	/* 1 = the gamepad submenu is showing. */
static int	s_PadSel    = 0;	/* selected row 0..PAD_ROWS-1. */
#define PAD_WIDTH			(232)
#ifdef PLATFORM_3DS
#define PAD_AIM_ROWS		(4)				/* touch aim off / on, aim speed 1 .. 10, the same for the gyro */
#define PAD_ROW_SP			(12)
#define PAD_FOOTER			(0)				/* cancel/clear are bottom-screen touch buttons */
#else
#define PAD_AIM_ROWS		(0)
#define PAD_ROW_SP			(14)
#define PAD_FOOTER			(24)			/* a footer hint line (esc cancel / del clear) */
#endif
#define PAD_ROW_TOUCHAIM	(PADACT_MAX)
#define PAD_ROW_AIMSPEED	(PADACT_MAX + 1)
#define PAD_ROW_GYROAIM		(PADACT_MAX + 2)
#define PAD_ROW_GYROSPEED	(PADACT_MAX + 3)
#define PAD_ROW_DEFAULTS	(PADACT_MAX + PAD_AIM_ROWS)
#define PAD_ROW_BACK		(PAD_ROW_DEFAULTS + 1)
#define PAD_ROWS			(PAD_ROW_DEFAULTS + 2)	/* the actions, the aiming rows, "defaults" and "back" */
#define PAD_HEIGHT			(24 + PAD_ROWS * PAD_ROW_SP + PAD_FOOTER)
#define PAD_X				((320/2) - (PAD_WIDTH/2))
#define PAD_Y				((240/2) - (PAD_HEIGHT/2))
#define PAD_MENU_Y			(PAD_Y + 12)
/* The two touch buttons while a button is awaited: left half cancel, right half clear, as input_3ds.c reads
 * them. */
#ifdef PLATFORM_3DS
#define PADBTM_Y0			(78)
#define PADBTM_Y1			(162)
#define PADBTM_LX0			(14)
#define PADBTM_LX1			(150)
#define PADBTM_RX0			(170)
#define PADBTM_RX1			(306)
static char	text_btm_cancel[] = {"cancel"};
static char	text_btm_clear[]  = {"clear"};
static void  options_pad_draw_bottom(COptions *pThis) ;
#endif

void options_pad_open(void) { s_PadActive = 1 ; s_PadSel = 0 ; }
int  options_pad_active(void) { return s_PadActive ; }

//------------------------------------------------------------------------
// GAMEPAD button-remap submenu (PC controller + 3DS) — a sub-mode of the options screen. Mirrors the PC
// CONTROLS (key/mouse) submenu, but rebinds abstract PAD buttons and works on both ports. The backend
// (input_3ds.c / gfx_sdl2.cpp) fills the capture seam on the next pad-button press.
//------------------------------------------------------------------------
INT32 options_pad_update(COptions *pThis)
{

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

	if (g_turok_menu_cancel) { g_turok_menu_cancel = 0 ;	/* B = back out of the submenu (3DS) */
		turokConfigSave() ; s_PadActive = 0 ; s_PadSel = 0 ; return -1 ; }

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
		else if (PAD_AIM_ROWS && s_PadSel == PAD_ROW_TOUCHAIM)
			g_cfg_touch_aim ^= 1 ;
		else if (PAD_AIM_ROWS && s_PadSel == PAD_ROW_AIMSPEED)
			g_cfg_touch_sensitivity = g_cfg_touch_sensitivity % 10 + 1 ;
		else if (PAD_AIM_ROWS && s_PadSel == PAD_ROW_GYROAIM)
			g_cfg_gyro_aim ^= 1 ;
		else if (PAD_AIM_ROWS && s_PadSel == PAD_ROW_GYROSPEED)
			g_cfg_gyro_sensitivity = g_cfg_gyro_sensitivity % 10 + 1 ;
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

void options_pad_draw(COptions *pThis)
{
	int		i, y ;
	char	line[48] ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(PAD_X, PAD_Y,
							  PAD_X+PAD_WIDTH, PAD_Y+PAD_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = PAD_MENU_Y + s_PadSel * PAD_ROW_SP ;
	CPause__InitPolygon() ;
	CPause__DrawBar(PAD_X+8, y-1, PAD_WIDTH-16, PAD_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT is lowercase letters + digits + space; no ':' / '-')
	COnScreen__InitFontDraw() ;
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
			options_bind_line(line, turokPadActionLabel(i), bn) ;
		}
		else if (PAD_AIM_ROWS && i == PAD_ROW_TOUCHAIM)
			options_bind_line(line, "touch aim", g_cfg_touch_aim ? "on" : "off") ;
		else if (PAD_AIM_ROWS && i == PAD_ROW_GYROAIM)
			options_bind_line(line, "gyro aim", g_cfg_gyro_aim ? "on" : "off") ;
		else if (PAD_AIM_ROWS && (i == PAD_ROW_AIMSPEED || i == PAD_ROW_GYROSPEED))
		{
			char	speed[4] ;
			sprintf(speed, "%d", i == PAD_ROW_AIMSPEED ? g_cfg_touch_sensitivity : g_cfg_gyro_sensitivity) ;
			options_bind_line(line, i == PAD_ROW_AIMSPEED ? "aim speed" : "gyro speed", speed) ;
		}
		else if (i == PAD_ROW_DEFAULTS)
			strcpy(line, "defaults") ;
		else
			strcpy(line, "back") ;

		COnScreen__SetRowColor(i == s_PadSel) ;

		COnScreen__DrawText(line, PAD_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += PAD_ROW_SP ;
	}

#if !defined(PLATFORM_3DS)
	/* PC footer hint: how to cancel / clear a binding while capturing (fits the box). On 3DS this is on the
	 * bottom screen as two touch buttons instead (options_pad_draw_bottom). */
	COnScreen__SetFontColor(160*.9, 160*.9, 120*.9, 70*.9, 60*.9, 40*.9) ;
	COnScreen__DrawText(text_pad_hint, PAD_X+12, y+2, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
#endif

#ifdef PLATFORM_3DS
	/* 3DS: while a capture is armed, draw the two touch buttons (cancel / clear) on the BOTTOM screen. The
	 * bottom backlight is lit for the capture window by gfx_3ds.c; here we just emit the marked draws. */
	if (g_padbind_capture_action >= 0)
		options_pad_draw_bottom(pThis) ;
#endif
}

#ifdef PLATFORM_3DS
/* Draw the two bottom-screen rebind touch buttons, staged for the second screen (turok_gfx.h tgfx_stage_screen):
 * the backend replays them into the bottom target, not the top screen. Content is in N64 320x240 coords, which the
 * bottom panel shows 1:1. LEFT half = cancel, RIGHT half = clear — matched to the touch hit-test in input_3ds.c
 * (touch.px < 160 = cancel). Reuses Turok's box + font drawing. */
static void options_pad_draw_bottom(COptions *pThis)
{
	int a = (int)(255 * pThis->m_Alpha) ;

	tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_PADBIND);	/* begin bottom-screen content */

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(PADBTM_LX0, PADBTM_Y0, PADBTM_LX1, PADBTM_Y1, 1, FALSE, 24, 40, 72, 220 * pThis->m_Alpha) ;
	COnScreen__DrawHilightBox(PADBTM_RX0, PADBTM_Y0, PADBTM_RX1, PADBTM_Y1, 1, FALSE, 72, 32, 24, 220 * pThis->m_Alpha) ;

	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(1.0, 0.8) ;
	COnScreen__SetFontColor(230, 230, 200, 120, 110, 80) ;
	/* labels roughly centred in each half (6 chars "cancel" ~ 72px, 5 chars "clear" ~ 60px at this scale). */
	COnScreen__DrawText(text_btm_cancel, PADBTM_LX0 + 30, PADBTM_Y0 + 34, a, FALSE, TRUE) ;
	COnScreen__DrawText(text_btm_clear,  PADBTM_RX0 + 34, PADBTM_Y0 + 34, a, FALSE, TRUE) ;

	tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_PADBIND);		/* end bottom-screen content */
}
#endif


#ifndef PLATFORM_3DS
#include "turok_binds.h"
/* ---- the keyboard and mouse menu (PC) ----
 * As the gamepad menu: activating a row takes the next key or mouse button, ESC cancels. The bindings live in
 * config.c (turok_binds.h). */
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

void options_controls_open(void) { s_ControlsActive = 1 ; s_ControlsSel = 0 ; }
int  options_controls_active(void) { return s_ControlsActive ; }

//------------------------------------------------------------------------
// CONTROLS submenu (key/mouse rebinding) — a sub-mode of the options screen.
//------------------------------------------------------------------------
INT32 options_controls_update(COptions *pThis)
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

void options_controls_draw(COptions *pThis)
{
	int		i, y ;
	char	line[48], bindname[24] ;

	if (pThis->m_Alpha == 0)
		return ;

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(CONTROLS_X, CONTROLS_Y,
							  CONTROLS_X+CONTROLS_WIDTH, CONTROLS_Y+CONTROLS_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	// selection bar
	y = CONTROLS_MENU_Y + s_ControlsSel * CONTROLS_ROW_SP ;
	CPause__InitPolygon() ;
	CPause__DrawBar(CONTROLS_X+8, y-1, CONTROLS_WIDTH-16, CONTROLS_ROW_SP, pThis->m_Alpha) ;

	// rows (LARGE_FONT is lowercase letters + digits + space; no ':' / '-')
	COnScreen__InitFontDraw() ;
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
			options_bind_line(line, turokBindActionLabel(i), bindname) ;
		}
		else if (i == CONTROLS_ROW_DEFAULTS)
			strcpy(line, "defaults") ;
		else
			strcpy(line, "back") ;

		COnScreen__SetRowColor(i == s_ControlsSel) ;

		COnScreen__DrawText(line, CONTROLS_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += CONTROLS_ROW_SP ;
	}
}
#endif
