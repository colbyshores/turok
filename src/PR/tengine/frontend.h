// frontend.h

#ifndef _INC_FRONTEND
#define _INC_FRONTEND

#include "defs.h"


/////////////////////////////////////////////////////////////////////////////
// LEGALSCREEN
/////////////////////////////////////////////////////////////////////////////
typedef struct CLegalScreen_t
{
	u32		m_Mode ;
	float		m_Time ;
} CLegalScreen;

void CLegalScreen__Contruct(void) ;
void CLegalScreen__Update(void) ;
void CLegalScreen__Draw(Gfx **ppDLP) ;


/////////////////////////////////////////////////////////////////////////////
// CREDITS
/////////////////////////////////////////////////////////////////////////////
typedef	struct s_Credit
{
	float	xs, ys ;
	char	*string ;
} t_Credit ;


typedef struct CCredits_t
{
	t_Credit	*pData ;
	BOOL		Pause ;
	float		ScrollY ;
	float		OffsetY ;
	float		SizeY ;
} CCredits;

void CCredits__Contruct(void) ;
void CCredits__Update(void) ;
void CCredits__Draw(Gfx **ppDLP) ;



/////////////////////////////////////////////////////////////////////////////
#endif // _INC_FRONTEND
