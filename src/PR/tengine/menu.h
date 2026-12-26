// menu.h: the options screen's menus. Each is a part of the options screen while it is active.

#ifndef _INC_MENU
#define _INC_MENU

#include "options.h"

float	options_delta(void) ;			/* left/right as it is held */
int	options_step(float delta) ;		/* left/right as one step a press: -1, 0, +1 */

void	options_display_open(void) ;
int	options_display_active(void) ;
INT32	options_display_update(COptions *pThis) ;
void	options_display_draw(COptions *pThis) ;

void	options_fx_open(void) ;
int	options_fx_active(void) ;
INT32	options_fx_update(COptions *pThis) ;
void	options_fx_draw(COptions *pThis) ;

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
