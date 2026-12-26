// menu.h: the list menu of the options screen: rows in a box, a bar on the selected one.

#ifndef _INC_MENU
#define _INC_MENU

#include "options.h"

/* The processor an effect costs most, beside its row. */
enum { MENU_COST_NONE, MENU_COST_CPU, MENU_COST_GPU, MENU_COST_BOTH } ;

/* A row. Its texts are for the large font: lower case letters, digits, spaces; ':' and '-' would be drawn as other
 * letters. turok_language.c translates them by the English text. */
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

	int	cost ;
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
	void				(*leave)(void) ;	/* the menu closes */
} Menu ;

void	MenuOpen(const Menu *pMenu) ;	/* over the one that is open, if any */
void	MenuBack(void) ;					/* to the one below */
BOOL	MenuIsOpen(void) ;
void	MenuUpdate(void) ;
void	MenuDraw(float alpha) ;

float	options_delta(void) ;			/* left/right as it is held */
int	options_step(float delta) ;	/* left/right as one step a press: -1, 0, +1 */

void	options_display_open(void) ;
int	options_display_active(void) ;
INT32	options_display_update(COptions *pThis) ;
void	options_display_draw(COptions *pThis) ;

void	MenuEffects_Open(void) ;

void	options_controls_open(void) ;
int	options_controls_active(void) ;
INT32	options_controls_update(COptions *pThis) ;
void	options_controls_draw(COptions *pThis) ;

void	options_pad_open(void) ;
int	options_pad_active(void) ;
INT32	options_pad_update(COptions *pThis) ;
void	options_pad_draw(COptions *pThis) ;

void	options_updates_open(void) ;
int	options_updates_active(void) ;
INT32	options_updates_update(COptions *pThis) ;
void	options_updates_draw(COptions *pThis) ;

#endif // _INC_MENU
