// options.h
/////////////////////////////////////////////////////////////////////////////

#ifndef _INC_OPTIONS
#define _INC_OPTIONS

#include "tcontrol.h"
#include "loadsave.h"

/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

enum OptionSelections
{
	OPTIONS_MUSIC_VOLUME,
	OPTIONS_SFX_VOLUME,
	OPTIONS_OPACITY,
	OPTIONS_HANALOG,
	OPTIONS_VANALOG,
#ifdef PLATFORM_PORT
	OPTIONS_DRAWDIST,			// PC+3DS port: draw-distance slider
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
	OPTIONS_RESOLUTION,			// PC only: screen-resolution selector row
	OPTIONS_FULLSCREEN,			// PC only: fullscreen toggle row
	OPTIONS_FPSCAP,				// PC only: 30 fps cap toggle row (the 3DS has it in the display submenu)
	OPTIONS_HDTEX,				// PC only: N64 / HD texture toggle row (the 3DS has it in the display submenu)
	OPTIONS_MODELS,				// PC only: original / new models (the 3DS has it in the display submenu)
	OPTIONS_PERF,				// PC only: frame stats off / on / log (the 3DS has it in the display submenu)
	OPTIONS_CROSSHAIR,			// PC only: crosshair toggle row (the 3DS has it in the display submenu)
	OPTIONS_GERMAN,				// PC only: US / German version (the 3DS has it in the display submenu)
	OPTIONS_EFFECTS,			// PC only: enters the EFFECTS submenu (the 3DS reaches it from the display submenu)
	OPTIONS_CONTROLS,			// PC only: key/mouse rebinding submenu row
#endif
#ifdef PLATFORM_3DS
	OPTIONS_SWAPSTICKS,			// 3DS only: swap Circle Pad <-> C-stick (which stick moves vs looks)
	OPTIONS_RECENTER,			// 3DS only: toggle vertical-look auto-recenter (ON=view returns to horizon; OFF=holds)
	OPTIONS_INVERTLOOK,			// 3DS only: toggle vertical-look invert (ON=push up looks down; OFF=normal)
	OPTIONS_DISPLAY,			// 3DS only: enters the display submenu (3D depth, bottom-screen backlight, 30 fps cap)
#ifdef THREEDS_UPDATER
	OPTIONS_UPDATES,			// 3DS self-updater only: enters the UPDATES submenu (port/include/turok_updater.h)
#endif
#endif
#ifdef PLATFORM_PORT
	OPTIONS_PADCONTROLS,		// PC + 3DS port: enters the gamepad button-remap submenu
#endif
	OPTIONS_CONTROL,
	OPTIONS_BLOOD,				// no row in the German version
	OPTIONS_EXIT,
	OPTIONS_END_SELECTION
} ;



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
	INT32				m_HAnalog ;
	INT32				m_VAnalog ;
	/* ★ PORT: the draw-distance slider's state lives in a FILE-SCOPE static in options.c (s_DrawDistLatch),
	 * NOT a struct field — growing COptions shifts every CEngineApp field after m_Options, and a stale
	 * incremental build then links mismatched layouts → corrupted cache/texture pointers (the 3DS Luma crash
	 * + the PC "wrong textures" both came from exactly this). The slider's source of truth is g_cfg_drawdist
	 * (persisted in turok.cfg); the static only holds the step latch. */

	// Options storage (used during attract mode)
	BOOL				m_OptionsStored ;
	INT32				m_Storage_CheatFlags ;
	BOOL				m_Storage_RHControl ;
	BOOL				m_Storage_Blood ;
	INT32				m_Storage_Opacity ;
	INT32				m_Storage_HAnalog ;
	INT32				m_Storage_VAnalog ;
	INT32				m_Storage_Difficulty ;
} COptions ;


/////////////////////////////////////////////////////////////////////////////
// COptions operations
/////////////////////////////////////////////////////////////////////////////

void COptions__Store(COptions *pThis) ;
void COptions__Restore(COptions *pThis) ;
void COptions__SetAttractDefaults(COptions *pThis) ;

void COptions__SetDefaults(COptions *pThis) ;
void COptions__Construct(COptions *pThis) ;
INT32 COptions__Update(COptions *pThis) ;
void COptions__Draw(COptions *pThis, Gfx **ppDLP);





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
void CKeys__Draw(CKeys *pThis, Gfx **ppDLP);


/////////////////////////////////////////////////////////////////////////////
#endif // _INC_OPTIONS
