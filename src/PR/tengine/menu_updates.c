// menu_updates.c: OPTIONS > UPDATES.

#ifdef THREEDS_UPDATER
#include "cppu64.h"
#include "tengine.h"
#include "options.h"
#include "menu.h"
#include "turok_language.h"
#include "turok_updater.h"

static char	text_back_row[]     = {"back"};
/* ── UPDATES submenu (the 3DS self-updater, port/include/turok_updater.h) ─────────────────────────────────
 * Three rows: the action (check / install / the download's progress / restart), the network switch (updater.cfg
 * `checked`), and back. Checking and installing only work on the title screen: the updater must never hold its
 * memory into a level. While an accepted update downloads, installs or waits for the restart the screen does
 * not let the player leave (B cancels a download), so nothing can start a level under it; the title cannot time
 * out into the attract demo either, because the options screen holds m_ModeTime at 0. State = file-scope
 * statics only (the struct-growth gotcha above). Text is LARGE_FONT: words, digits and '.'. */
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

void options_updates_open(void) { s_UpdActive = 1 ; s_UpdSel = 0 ; }
int  options_updates_active(void) { return s_UpdActive ; }

//------------------------------------------------------------------------
// UPDATES submenu (the 3DS self-updater) — a sub-mode of the options screen, like DISPLAY. A on the first row
// checks, installs an offered update, or restarts into an installed one; the second row is the network switch;
// back saves nothing (the switch is written to updater.cfg when it flips). B backs out, or cancels a download.
//------------------------------------------------------------------------
INT32 options_updates_update(COptions *pThis)
{
	int	back = 0 ;
	int	st = turokUpdaterState() ;
	int	busy = turokUpdaterBusy() ;
	int	title = (GetApp()->m_Mode == MODE_TITLE) ;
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

void options_updates_draw(COptions *pThis)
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

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(UPD_X, UPD_Y, UPD_X+UPD_WIDTH, UPD_Y+UPD_HEIGHT,
							  1, FALSE, 0,0,0, 180 * pThis->m_Alpha) ;

	y = UPD_MENU_Y + s_UpdSel * UPD_ROW_SP ;
	CPause__InitPolygon() ;
	CPause__DrawBar(UPD_X+8, y-1, UPD_WIDTH-16, UPD_ROW_SP, pThis->m_Alpha) ;

	COnScreen__InitFontDraw() ;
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
						sprintf(s_row, "%s %d", turokText(text_upd_download, 1), turokUpdaterPercent()) ;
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

		COnScreen__SetRowColor(i == s_UpdSel) ;
		COnScreen__DrawText(line, UPD_X+12, y, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		y += UPD_ROW_SP ;
	}

	/* two dim information lines: this build, and what the last check said */
	sprintf(s_info0, "%s %s", turokText("this version", 1), turokUpdaterLocalVersion()) ;
	s_info1[0] = 0 ;
	if ((st == TUROK_UPD_AVAILABLE || st == TUROK_UPD_DOWNLOADING || st == TUROK_UPD_INSTALLING) && remote[0])
		sprintf(s_info1, "%s %s", turokText("new version", 1), remote) ;
	else if (st == TUROK_UPD_READY)
		sprintf(s_info1, "%s %s", turokText(text_upd_ready, 1), remote) ;
	else if (st == TUROK_UPD_UPTODATE)
		strcpy(s_info1, text_upd_uptodate) ;
	else if (st == TUROK_UPD_FAILED)
		strcpy(s_info1, text_upd_failed) ;
	else if (st == TUROK_UPD_CANCELLED)
		strcpy(s_info1, text_upd_cancelled) ;

	COnScreen__SetFontColor(160*.9, 160*.9, 120*.9, 70*.9, 60*.9, 40*.9) ;
	COnScreen__DrawText(s_info0, UPD_X+12, y+2, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
	if (s_info1[0])
		COnScreen__DrawText(s_info1, UPD_X+12, y+2+UPD_ROW_SP, (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
}
#endif	/* THREEDS_UPDATER */
