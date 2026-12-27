// menu.c: the list menu of the options screen (menu.h).

#include "cppu64.h"
#include "tengine.h"
#include "menu.h"

/* The menus that are open, the last one on top. Not in COptions, which keeps its layout. */
static struct
{
	const Menu	*menu ;
	int			sel ;
} s_Open[2] ;
static int	s_Count = 0 ;

static BOOL	s_StepLatch = FALSE ;		/* left/right has not been let go since the last step */

/* Left/right on the selected row as it is held: the stick (scaled) and the map buttons. */
float MenuSideways(void)
{
	float	delta = (CTControl__IsAnalogRight(pCTControl) - CTControl__IsAnalogLeft(pCTControl)) /4 ;

	delta -= CTControl__IsMapRight(pCTControl) ;
	delta += CTControl__IsMapLeft(pCTControl) ;
	return delta ;
}

/* Left/right as one step a press: -1, 0 or +1. It has to come back to the middle before the next step. */
int MenuStep(float delta)
{
	int	step = (delta > 0.5f) ? 1 : (delta < -0.5f) ? -1 : 0 ;

	if (step && s_StepLatch)
		return 0 ;
	s_StepLatch = (step != 0) ;
	return step ;
}

BOOL MenuRowShown(const MenuRow *pRow)
{
	return !pRow->shown || pRow->shown() ;
}

int MenuRowsTop(int top, int height)
{
	top = min(top, SCREEN_HT - MENU_EDGE - height) ;
	return max(top, MENU_EDGE) ;
}

/* Up and down go round the ends, past the rows that are not shown. */
int MenuMove(const MenuRow *pRows, int count, int sel)
{
	if (CEngineApp__MenuDown(GetApp()))
	{
		BarTimer = 0 ;
		do
			sel = (sel + 1) % count ;
		while (!MenuRowShown(&pRows[sel])) ;
	}
	if (CEngineApp__MenuUp(GetApp()))
	{
		BarTimer = 0 ;
		do
			sel = (sel + count-1) % count ;
		while (!MenuRowShown(&pRows[sel])) ;
	}
	return sel ;
}

void MenuStepRow(const MenuRow *pRow, int row, int dir)
{
	if (pRow->open)
	{
		pRow->open() ;
		return ;
	}

	if (pRow->step)
		pRow->step(row, dir) ;
	else if (pRow->values)
		*pRow->value = (*pRow->value + dir + pRow->values) % pRow->values ;
	else
		return ;

	if (pRow->changed)
		pRow->changed() ;
}

const char *MenuLabel(const MenuRow *pRow, int row)
{
	if (pRow->label)
		return pRow->label(row) ;
	if (pRow->texts)
		return pRow->texts[(unsigned)*pRow->value % pRow->values] ;		/* a damaged save can hold any number */
	return pRow->text ;
}

void MenuOpen(const Menu *pMenu)
{
	s_Open[s_Count].menu = pMenu ;
	s_Open[s_Count].sel = 0 ;
	s_Count++ ;
}

/* TRUE if the menu let the player go */
static BOOL MenuLeave(void)
{
	const Menu	*pMenu = s_Open[s_Count-1].menu ;

	if (pMenu->held && pMenu->held())
		return FALSE ;
	if (pMenu->leave)
		pMenu->leave() ;
	s_Count-- ;
	return TRUE ;
}

void MenuBack(void)
{
	MenuLeave() ;
}

BOOL MenuIsOpen(void)
{
	return s_Count > 0 ;
}

void MenuUpdate(void)
{
	const Menu		*pMenu = s_Open[s_Count-1].menu ;
	const MenuRow	*pRow ;
	int				sel ;
	int				dir = 0 ;

	if (pMenu->waiting && pMenu->waiting())
		return ;

	sel = MenuMove(pMenu->rows, pMenu->count, s_Open[s_Count-1].sel) ;
	s_Open[s_Count-1].sel = sel ;
	pRow = &pMenu->rows[sel] ;

	/* B on the 3DS; no input of the PC sets it */
	if (g_turok_menu_cancel)
	{
		g_turok_menu_cancel = 0 ;
		if (MenuLeave())
			return ;
	}

	if (CTControl__IsUseMenu(pCTControl))
		dir = 1 ;
	else if (pMenu->sideways && !pRow->open)
		dir = MenuStep(MenuSideways()) ;

	if (dir)
		MenuStepRow(pRow, sel, dir) ;
}

/* The cost at the right end of a row, drawn small: "cpu", "gpu" or "cpu+gpu". */
static void MenuDrawCost(int cost, int x, int y, int alpha)
{
	COnScreen__SetFontScale(0.6f, 0.45f) ;
	if (cost == MENU_COST_BOTH)
	{
		/* the large font has no '+' (it would draw a K), so it is the small font's */
		COnScreen__DrawText("cpu", x - 27, y + 2, alpha, FALSE, TRUE) ;
		COnScreen__PrepareSmallFont() ;
		COnScreen__SetFontScale(0.75f, 0.75f) ;
		COnScreen__DrawText("+", x - 6, y + 3, alpha, FALSE, TRUE) ;
		COnScreen__PrepareLargeFont() ;
		COnScreen__SetFontScale(0.6f, 0.45f) ;
	}
	COnScreen__DrawText(cost == MENU_COST_CPU ? "cpu" : "gpu", x, y + 2, alpha, FALSE, TRUE) ;
	COnScreen__SetFontScale(0.8f, 0.6f) ;
}

void MenuSetNoteColor(void)
{
	COnScreen__SetFontColor(160*.9, 160*.9, 120*.9, 70*.9, 60*.9, 40*.9) ;
}

/* how many of the first rows are shown */
static int MenuRowsShown(const Menu *pMenu, int count)
{
	int	i, shown = 0 ;

	for (i=0; i<count; i++)
		shown += MenuRowShown(&pMenu->rows[i]) ;
	return shown ;
}

void MenuDraw(float alpha)
{
	const Menu	*pMenu = s_Open[s_Count-1].menu ;
	int			sel = s_Open[s_Count-1].sel ;
	int			rows = MenuRowsShown(pMenu, pMenu->count) * pMenu->row_height ;
	int			height = pMenu->margin + rows ;
	int			x = 320/2 - pMenu->width/2 ;
	int			y = MenuRowsTop(240/2 - height/2 + 12, rows) - 12 ;
	int			i ;

	if (alpha == 0)
		return ;

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(x, y, x + pMenu->width, y + height, 1, FALSE, 0,0,0, 180 * alpha) ;

	y += 12 ;
	CPause__InitPolygon() ;
	CPause__DrawBar(x+8, y + MenuRowsShown(pMenu, sel) * pMenu->row_height - 1,
					pMenu->width-16, pMenu->row_height, alpha) ;

	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(0.8f, 0.6f) ;
	for (i=0; i<pMenu->count; i++)
	{
		const MenuRow	*pRow = &pMenu->rows[i] ;

		if (!MenuRowShown(pRow))
			continue ;

		COnScreen__SetRowColor(i == sel) ;
		COnScreen__DrawText((char *) MenuLabel(pRow, i), x+12, y, (int)(255 * alpha), FALSE, TRUE) ;
		if (pRow->cost)
			MenuDrawCost(pRow->cost, x + pMenu->width - 12 - 3*8, y, (int)(200 * alpha)) ;
		y += pMenu->row_height ;
	}

	if (pMenu->footer)
		pMenu->footer(x+12, y, alpha) ;
}
