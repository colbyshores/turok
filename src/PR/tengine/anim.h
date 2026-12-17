// anim.h

#ifndef _INC_ANIM
#define _INC_ANIM

#include "cart.h"

#include "graphu64.h"

/////////////////////////////////////////////////////////////////////////////

typedef struct CGameAnimateState_t
{
	CCacheEntry    *m_pceAnim;
	DWORD				m_nAnim,
						m_nDesiredAnim,
						m_nFrames;
	float				m_cFrame;
	BOOL				m_CycleCompleted;
#ifdef PLATFORM_PORT
	float				m_fStep;			/* #07: the frame increment the LAST Advance actually applied (0 = frozen/skipped or wrapped: nothing to interpolate from) */
#endif
} CGameAnimateState;

// CGameAnimateState operations
/////////////////////////////////////////////////////////////////////////////

void		CGameAnimateState__Construct(CGameAnimateState *pThis);
#define	CGameAnimateState__SetDesiredAnim(pThis, nAnim) (pThis)->m_nDesiredAnim = nAnim
int 		CGameAnimateState__GetTransitionAnim(CGameAnimateState *pThis);
int 		CGameAnimateState__GetNextFrame(CGameAnimateState *pThis);
void 		CGameAnimateState__Advance(CGameAnimateState *pThis);
#define	CGameAnimateState__IsCycleCompleted(pThis) ((pThis)->m_CycleCompleted)

/////////////////////////////////////////////////////////////////////////////

typedef struct CROMTransition_t
{
	WORD		m_BlendFromLength,
				m_nExitToFrame,
				m_BlendStart,
				m_BlendFinish;
} CROMTransition;

// CROMTransition operations
/////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////

typedef struct CROMTransitionEntry_t
{
	DWORD		m_nRequestedAnim,
				m_nWaitForFrame,
				m_nDeliveredAnim;
} CROMTransitionEntry;

// CROMTransitionEntry operations
/////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////

typedef struct CROMEventEntry_t
{
   unsigned short	m_nFrame,
						m_nEvent;

	float				m_Value;
	CVector3			m_vOffset;

} CROMEventEntry;

// CROMEvent operations
/////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////
#endif // _INC_ANIM
