// options.h
/////////////////////////////////////////////////////////////////////////////

#ifndef _INC_OPTIONS
#define _INC_OPTIONS

#include "tcontrol.h"
#include "loadsave.h"

/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

enum OptionsModes
{
	OPTIONS_NULL,
	OPTIONS_FADEUP,
	OPTIONS_NORMAL,
	OPTIONS_FADEDOWN
} ;


enum BloodStyles
{
	BLOOD_OFF,
	BLOOD_RED,
	BLOOD_GREEN,

	BLOOD_END
} ;




/////////////////////////////////////////////////////////////////////////////
// Options structure
/////////////////////////////////////////////////////////////////////////////

typedef struct COption_t
{
	// Mode vars
	INT32				m_Mode ;					// state of fade
	float				m_Alpha ;				// 0..1

	BOOL				b_Active ;
	BOOL				m_RHControl;
	BOOL				m_Blood;					// 0, 1 or 2

	// Selection vars
	INT32				m_Selection ;		// Current selection

	// levels
	INT32				m_MusicVolume ;
	INT32				m_SFXVolume ;
	INT32				m_Opacity ;
	INT32				m_LookSens ;
	INT32				m_MoveSens ;
	/* the settings of the port's own rows are in turok_config.h */

	// Options storage (used during attract mode)
	BOOL				m_OptionsStored ;
	INT32				m_Storage_CheatFlags ;
	BOOL				m_Storage_RHControl ;
	BOOL				m_Storage_Blood ;
	INT32				m_Storage_Opacity ;
	INT32				m_Storage_LookSens ;
	INT32				m_Storage_MoveSens ;
	INT32				m_Storage_Difficulty ;
} COptions ;


/////////////////////////////////////////////////////////////////////////////
// COptions operations
/////////////////////////////////////////////////////////////////////////////

void COptions__Store(COptions *pThis) ;
void COptions__Restore(COptions *pThis) ;
void COptions__SetAttractDefaults(COptions *pThis) ;

void COptions__SetDefaults(COptions *pThis) ;		/* what turok.cfg says */
void COptions__Save(COptions *pThis) ;
void COptions__Construct(COptions *pThis) ;
INT32 COptions__Update(COptions *pThis) ;
void COptions__Draw(COptions *pThis);


/////////////////////////////////////////////////////////////////////////////
#endif // _INC_OPTIONS
