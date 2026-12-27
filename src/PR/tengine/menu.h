// menu.h: the rows of the options screen, and its menus: rows in a box, a bar on the selected one.

#ifndef _INC_MENU
#define _INC_MENU

#include "options.h"

/* The processor an effect costs most, beside its row. */
enum { MENU_COST_NONE, MENU_COST_CPU, MENU_COST_GPU, MENU_COST_BOTH } ;

/* A row. Its texts are for the large font: lower case letters, digits, spaces; ':' and '-' would be drawn as
 * other letters. turok_language.c translates them by the English text. */
typedef struct MenuRow
{
	/* what it says: a text, one text for each value of its setting, or a function's answer */
	const char			*text ;
	const char *const	*texts ;
	const char			*(*label)(int row) ;

	/* what it does: goes to its setting's next value, or its own step, or opens something */
	int	*value ;
	int	values ;							/* the setting is 0 .. values-1 */
	void	(*step)(int row, int dir) ;
	void	(*changed)(void) ;			/* after a step */
	void	(*open)(void) ;

	BOOL	(*shown)(void) ;				/* FALSE: not in the menu now. NULL: always */
	int	cost ;

	/* the options screen only: left/right step it too; or what they do as they are held, and a slider's knob
	 * (0 .. 118) */
	BOOL	sideways ;
	void	(*slide)(int *value, float delta) ;
	int	(*knob)(const int *value) ;
} MenuRow ;

/* A row with a setting of the player's and an array with a text for each value. */
#define MENU_SETTING(setting, names) \
	.texts = names, .value = &setting, .values = sizeof(names) / sizeof(names[0])
#define MENU_BACK			{.text = "back", .open = MenuBack}
#define MENU_ROWS(array)	.rows = array, .count = sizeof(array) / sizeof(array[0])

typedef struct Menu
{
	const MenuRow	*rows ;
	int				count ;
	int				width, row_height ;
	int				margin ;				/* the box is this much higher than its rows, 12 of it above them */
	BOOL				sideways ;			/* left/right step a setting too */
	BOOL				(*waiting)(void) ;	/* asked first: TRUE leaves the player's input alone for now */
	void				(*footer)(int x, int y, float alpha) ;	/* draws below the rows */
	BOOL				(*held)(void) ;	/* asked when the player goes back: TRUE keeps the menu open */
	void				(*leave)(void) ;	/* the menu closes */
} Menu ;

void	MenuOpen(const Menu *pMenu) ;	/* over the one that is open, if any */
void	MenuBack(void) ;					/* to the one below */
BOOL	MenuIsOpen(void) ;
void	MenuUpdate(void) ;
void	MenuDraw(float alpha) ;
void	MenuSetNoteColor(void) ;		/* for a footer: dimmer than a row */

/* What the options screen shares with its menus. */
int	MenuMove(const MenuRow *pRows, int count, int sel) ;	/* up/down: the row selected now */
float	MenuSideways(void) ;												/* left/right as it is held */
int	MenuStep(float delta) ;											/* and as one step a press: -1, 0, +1 */
void	MenuStepRow(const MenuRow *pRow, int row, int dir) ;	/* what the row does; selecting it is dir 1 */
BOOL	MenuRowShown(const MenuRow *pRow) ;
/* No row comes closer to the top or the bottom of the picture. */
#define MENU_EDGE			(3)
int	MenuRowsTop(int top, int height) ;		/* where rows of this height begin: at top, if that is inside */
const char *MenuLabel(const MenuRow *pRow, int row) ;

void	MenuDisplay_Open(void) ;
void	MenuEffects_Open(void) ;
void	MenuControls_Open(void) ;
void	MenuPad_Open(void) ;
void	MenuUpdates_Open(void) ;

#endif // _INC_MENU
