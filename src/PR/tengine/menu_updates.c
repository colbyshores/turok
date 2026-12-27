// menu_updates.c: OPTIONS > UPDATES, the 3DS's self-updater (port/include/turok_updater.h).

#ifdef THREEDS_UPDATER
#include "cppu64.h"
#include "tengine.h"
#include "menu.h"
#include "turok_language.h"
#include "turok_updater.h"

static char			text_upd_check[] = {"check for updates"} ;
static char			text_upd_checking[] = {"checking"} ;
static char			text_upd_install[] = {"install update"} ;
static char			text_upd_download[] = {"downloading"} ;
static char			text_upd_installing[] = {"installing"} ;
static char			text_upd_restart[] = {"restart now"} ;
static char			text_upd_off[] = {"updates are off"} ;
static char			text_upd_title[] = {"check on the title screen"} ;
static const char *const	text_upd_switch[] = {"update check off", "update check on"} ;
static char			text_upd_cancel[] = {"cancel download"} ;
static char			text_upd_wait[] = {"please wait"} ;
static char			text_upd_uptodate[] = {"up to date"} ;
static char			text_upd_failed[] = {"could not check"} ;
static char			text_upd_cancelled[] = {"cancelled"} ;
static char			text_upd_ready[] = {"installed"} ;

/* A check or an install starts on the title screen only: the updater must not hold its memory into a level. */
static BOOL on_title(void)
{
	return GetApp()->m_Mode == MODE_TITLE ;
}

/* The first row: check, install what was found, restart into it. */
static const char *action_label(int row)
{
	static char	line[40] ;
	int			state = turokUpdaterState() ;

	if (state == TUROK_UPD_READY)
		return text_upd_restart ;
	if (!turokUpdaterEnabled())
		return text_upd_off ;

	switch (state)
	{
		case TUROK_UPD_CHECKING:	return text_upd_checking ;
		case TUROK_UPD_AVAILABLE:	return text_upd_install ;
		case TUROK_UPD_INSTALLING:	return text_upd_installing ;
		case TUROK_UPD_DOWNLOADING:
			if (turokUpdaterPercent() < 0)
				return text_upd_download ;
			sprintf(line, "%s %d", turokText(text_upd_download, 1), turokUpdaterPercent()) ;
			return line ;
	}
	return on_title() ? text_upd_check : text_upd_title ;
}

static void action_step(int row, int dir)
{
	int	state = turokUpdaterState() ;

	if (state == TUROK_UPD_READY)
		turokUpdaterRelaunch() ;		/* the game quits and the new build starts */
	else if (!turokUpdaterEnabled() || !on_title())
		return ;
	else if (state == TUROK_UPD_AVAILABLE)
		turokUpdaterInstall() ;
	else if (!turokUpdaterBusy() && state != TUROK_UPD_CHECKING)
		turokUpdaterCheckNow() ;
}

/* The network switch; the updater keeps it in its own updater.cfg. */
static const char *switch_label(int row)
{
	return text_upd_switch[turokUpdaterEnabled() ? 1 : 0] ;
}

static void switch_step(int row, int dir)
{
	if (!turokUpdaterBusy())
		turokUpdaterSetEnabled(!turokUpdaterEnabled()) ;
}

static const char *back_label(int row)
{
	return turokUpdaterState() == TUROK_UPD_DOWNLOADING ? text_upd_cancel
		 : turokUpdaterBusy() ? text_upd_wait : "back" ;
}

/* From the download to the restart the player stays here, so no level can start under the updater. Going back
 * stops a download; once it has stopped, going back closes the menu. */
static BOOL updates_held(void)
{
	if (turokUpdaterState() == TUROK_UPD_DOWNLOADING)
	{
		turokUpdaterCancel() ;
		return TRUE ;
	}
	return turokUpdaterBusy() ;
}

/* Two lines below the rows: this build, and what the last check found. */
static void updates_footer(int x, int y, float alpha)
{
	char			line[48] ;
	const char	*remote = turokUpdaterRemoteVersion() ;

	MenuSetNoteColor() ;
	sprintf(line, "%s %s", turokText("this version", 1), turokUpdaterLocalVersion()) ;
	COnScreen__DrawText(line, x, y+2, (int)(255 * alpha), FALSE, TRUE) ;

	line[0] = 0 ;
	switch (turokUpdaterState())
	{
		case TUROK_UPD_AVAILABLE:
		case TUROK_UPD_DOWNLOADING:
		case TUROK_UPD_INSTALLING:
			if (remote[0])
				sprintf(line, "%s %s", turokText("new version", 1), remote) ;
			break ;
		case TUROK_UPD_READY:		sprintf(line, "%s %s", turokText(text_upd_ready, 1), remote) ; break ;
		case TUROK_UPD_UPTODATE:	strcpy(line, text_upd_uptodate) ; break ;
		case TUROK_UPD_FAILED:		strcpy(line, text_upd_failed) ; break ;
		case TUROK_UPD_CANCELLED:	strcpy(line, text_upd_cancelled) ; break ;
	}
	if (line[0])
		COnScreen__DrawText(line, x, y+18, (int)(255 * alpha), FALSE, TRUE) ;
}

static const MenuRow	s_Rows[] =
{
	{.label = action_label, .step = action_step},
	{.label = switch_label, .step = switch_step},
	{.label = back_label, .open = MenuBack}
} ;

#define UPD_WIDTH		(272)		/* "check on the title screen", the longest line */

static const Menu	s_Menu =
{
	MENU_ROWS(s_Rows), .width = UPD_WIDTH, .row_height = 16, .margin = 60,
	.footer = updates_footer, .held = updates_held
} ;

void MenuUpdates_Open(void)
{
	MenuOpen(&s_Menu) ;
}
#endif	/* THREEDS_UPDATER */
