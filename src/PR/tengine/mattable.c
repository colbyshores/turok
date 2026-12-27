/////////////////////////////////////////////////////////////////////////////
//
// Simple matrix allocation functions by S.Broumley
//
/////////////////////////////////////////////////////////////////////////////



#include "stdafx.h"
#include "mattable.h"
#include "tengine.h"
#include "turok_log.h"




/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////
// Variables
/////////////////////////////////////////////////////////////////////////////
Mtx				MtxPool[MATTABLE_MATRICES * 2] ;
CAnimationMtxs	AnimationMtxs ;


/*****************************************************************************
*
*	Function:		CAnimationMtxs__Construct()
*
******************************************************************************
*
*	Description:	Initailizes vars ready for allocation
*
*	Inputs:			None
*
*	Outputs:			None
*
*****************************************************************************/
void CAnimationMtxs__Construct(void)
{
	int	i ;

	// Set all matrices to identity matrix, just to be valid
	// incase something is pointing to them!!!
	for (i = 0 ; i < (MATTABLE_MATRICES * 2) ; i++)
		guMtxIdent(&MtxPool[i]) ;

	AnimationMtxs.m_MtxsFree = MATTABLE_MATRICES ;
	AnimationMtxs.m_pmFreeMtx = MtxPool ;
	AnimationMtxs.m_MtxsRequested = 0 ;

}




/*****************************************************************************
*
*	Function:		CAnimationMtxs__Update()
*
******************************************************************************
*
*	Description:	Initailizes vars ready for allocating next frames matrices
*						NOTE: Call this function once per frame
*
*	Inputs:			None
*
*	Outputs:			None
*
*****************************************************************************/
void CAnimationMtxs__Update(void)
{
	// Goto next matrix pool
	AnimationMtxs.m_MtxsFree = MATTABLE_MATRICES ;

	// Set free mtx to start of pool
	AnimationMtxs.m_pmFreeMtx = &MtxPool[MATTABLE_MATRICES * even_odd] ;

	AnimationMtxs.m_MtxsRequested = 0 ;


}




/*****************************************************************************
*
*	Function:		CAnimationMtxs__RequestMtxTable()
*
******************************************************************************
*
*	Description:	Allocates, if possible, an array of mtxs ready for use.
*
*	Inputs:			Size		- Total number of matrices to allocate
*
*	Outputs:			None
*
*****************************************************************************/
Mtx *CAnimationMtxs__RequestMtxTable(INT32 Size)
{
	Mtx *pMtx = NULL ;

	// Update requested count
	AnimationMtxs.m_MtxsRequested += Size ;

	// Enough space?
	if (AnimationMtxs.m_MtxsFree >= Size)
	{
		pMtx = AnimationMtxs.m_pmFreeMtx ;

		// Update mtx vars
		AnimationMtxs.m_pmFreeMtx += Size ;
		AnimationMtxs.m_MtxsFree -= Size ;

	}
	else
	{
		static BOOL said ;

		if (!said)
			turokLog("[mtx] no matrices left: %d asked in this frame, %d there; an actor is not drawn",
						(int) AnimationMtxs.m_MtxsRequested, MATTABLE_MATRICES) ;
		said = TRUE ;
	}

	return pMtx ;
}




