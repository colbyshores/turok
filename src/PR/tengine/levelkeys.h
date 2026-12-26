// levelkeys.h: the panel that shows which level keys and Chronoscepter pieces the player has.

#ifndef _INC_LEVELKEYS
#define _INC_LEVELKEYS

#include "defs.h"

/////////////////////////////////////////////////////////////////////////////
// Keys structure
/////////////////////////////////////////////////////////////////////////////
enum KeySelections
{
	KEYS_EXIT,
	KEYS_END_SELECTION
} ;

enum KeysModes
{
	KEYS_NULL,
	KEYS_FADEUP,
	KEYS_NORMAL,
	KEYS_FADEDOWN
} ;



typedef struct CKeys_t
{
	// Mode vars
	INT32				m_Mode ;					// state of fade
	float				m_Alpha ;				// 0..1

	BOOL				b_Active ;

} CKeys ;


/////////////////////////////////////////////////////////////////////////////
// CKeys operations
/////////////////////////////////////////////////////////////////////////////

void CKeys__Construct(CKeys *pThis) ;
s32 CKeys__Update(CKeys *pThis) ;
void CKeys__Draw(CKeys *pThis);

#endif // _INC_LEVELKEYS
