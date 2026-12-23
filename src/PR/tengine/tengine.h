// tengine.h
/////////////////////////////////////////////////////////////////////////////

#ifndef _INC_TENGINE
#define _INC_TENGINE

#include <stddef.h>
#include "spec.h"
#include "defs.h"
#include "scene.h"
#include "graphu64.h"
#include "romstruc.h"
#include "onscrn.h"
#include "volume.h"
#include "pause.h"
#include "boss.h"
#include "fx.h"
#include "options.h"
#include <sched.h>
#include "camera.h"
#include "sun.h"
#include "train.h"

#define THREAD_IDLE				1
#define THREAD_AUDIO				3
#define THREAD_SCHED				4
#define THREAD_MAIN				6

#define PRIORITY_IDLEINIT		10
#define PRIORITY_IDLE			OS_PRIORITY_IDLE
#define PRIORITY_MAIN			10
#define PRIORITY_AUDIO			12
#define PRIORITY_AUDIOLOCK		13
#define PRIORITY_SCHEDULER		14
#define PRIORITY_SCHEDLOCK		15

#define LOG_SCHEDULE_GFX_TASK	101
#define LOG_RDP_DONE				102
#define LOG_RETRACE				103
#define LOG_INTR					104

// water states
#define	PLAYER_NOT_NEAR_WATER		0
#define	PLAYER_BELOW_WATERSURFACE	1
#define	PLAYER_ABOVE_WATERSURFACE	2
#define	PLAYER_ON_WATERSURFACE		3

// climbing states
#define	PLAYER_NOT_NEAR_CLIMBING_SURFACE		0
#define	PLAYER_AT_CLIMBING_SURFACE				1

// ducking states
#define	PLAYER_NOT_DUCKING				0
#define	PLAYER_DUCKING						1
#define	PLAYER_DUCKING_ENTRANCE_EXIT	2


#define CONTROLLER_MSG			(OS_SC_LAST_MSG + 1)

#define DMA_QUEUE_SIZE			200
#define MAX_MESGS					64

#define NUM_FIELDS				1

typedef union
{
	struct
	{
		short	type;
	} gen;
	struct
	{
		short	type;
	} done;
	OSScMsg	app;
} GFXMsg;

typedef struct CFrameData_t
{
	Mtx					m_mProjection;
	LookAt				m_LookAt;
	CSunFrameData		m_SunFrame;
	OSScTask				m_Task,
							m_LineTask;
	GFXMsg				m_Msg;
	void					*m_pFrameBuffer;
	Gfx					*m_pDisplayList,
							*m_pLineList;
	DWORD					m_DisplayListSize,
							m_LineListSize,
							m_nPredictFields;
	BOOL					m_DrawMap;
} CFrameData;

enum CodeSections { FRONTEND_CODE_SECTION, GAME_CODE_SECTION, END_OF_CODE_SECTIONS };

enum MainModes
{
	MODE_RESETGAME,
	MODE_LEGALSCREEN,

	MODE_INTRO,
	MODE_TITLE,

//	MODE_FRONTEND_START,
//	MODE_FRONTEND_START2,
//	MODE_FRONTEND_TITLE,

//	MODE_GAME_START,
	MODE_GAME,
	MODE_GAMEOVER,

	MODE_RESETLEVEL,

	MODE_WAITFORDISPLAY,

	MODE_CREDITS,

	MODE_GAMEPAK,


	MODE_GALLERY
};


// Special warp id's
#define	INTRO_ACCLAIM_LOGO_WARP_ID			32000
#define	INTRO_IGGY_WARP_ID					32001
#define	INTRO_TUROK_DRAWING_BOW_WARP_ID	32002
#define	INTRO_ZOOM_TO_LOGO_WARP_ID			32003
#define	LEGALSCREEN_WARP_ID					32004

#define	GAME_INTRO_WARP_ID					32100
#define	GAME_INTRO_KEY_WARP_ID				32101

#define	CHEAT_GALLERY_WARP_ID				32200

#define	END_SEQUENCE_WARP_ID					32300

#define	CREDITS_WARP_ID						32400



enum FadeModes
{
	FADE_NULL,
	FADE_UP,
	FADE_DOWN
} ;

enum LevelStatuses
{
	LEVEL_RESET,
	LEVEL_CHANGE
} ;

/////////////////////////////////////////////////////////////////////////////

typedef struct CPersistantData_t
{
	BOOL	SemiAutomaticPistolFlag,	// weapons owned flags
			RiotShotgunFlag,
			AutomaticShotgunFlag,
			AssaultRifleFlag,
			MachineGunFlag,
			MiniGunFlag,
			GrenadeLauncherFlag,
			TechWeapon1Flag,
			RocketFlag,
			ShockwaveFlag,
			TechWeapon2Flag,
			ChronoSceptorFlag ;

	BOOL	ArmorFlag,						// miscellaneous inventory flags
			BackPackFlag ;

	int	BulletPool,						// weapons ammo
			ShotgunPool,
			EnergyPool,
			ExpTekBowAmmo,
			ExpShotgunPool,
			TekBowAmmo,
			MiniGunAmmo,
			GrenadeLauncherAmmo,
			RocketAmmo,
			TechWeapon2Ammo,
			ChronoSceptorAmmo;

	int	ArmorAmount ;

	int	WeaponUsing ;

	int	Level2Keys,
			Level3Keys,
			Level4Keys,
			Level5Keys,
			Level6Keys,
			Level7Keys,
			Level8Keys ;
	int	Level2Access,
			Level3Access,
			Level4Access,
			Level5Access,
			Level6Access,
			Level7Access,
			Level8Access ;
	int	ChronoSceptorPieces ;

	int	Difficulty ;


	BOOL	RunWalk ;						// TRUE for RUN
	BOOL	ControlSide ;					// TRUE for right handed
	BOOL	Blood ;							// TRUE for blood is on
	BOOL	Stereo ;							// TRUE for stereo
	u32	MusicVolume ;
	u32	SFXVolume ;
	u32	Opacity ;
	u32	HAnalog ;
	u32	VAnalog ;
	u32	CheatFlags ;
	u32	EnabledCheatFlags ;

	int	Health,
			MaxHealth,
			Tokens,
			Lives ;

	u16	Checkpoint ;

	float	BestTrainTime ;

	INT32	BossFlags ;

	u32	Crash ;

} CPersistantData;

/////////////////////////////////////////////////////////////////////////////

typedef struct CEngineApp_t
{
	// Frame buffer vars
	CFrameData			m_FrameData[3];
	CFrameData			*m_pCurrentFrameData;

	CPersistantData	*m_pPersistant;

	CScene				m_Scene;
	COnScreen			m_OnScreen;

	CBossesStatus			m_BossesStatus ;	// Used to save bosses status for cinema's etc
	INT32						m_BossFlags ;		// Keeps track of all boss status's
	CGameObjectInstance	*m_pBossActive ;	// (used to be a BOOL), now knows which boss is active
	CBossVars				m_BossVars ;

	CCamera				m_Camera;
	CFxSystem			m_FxSystem ;
	CPause				m_Pause;
	COptions				m_Options;
	CKeys					m_Keys;
	CLoad					m_Load;
	CSave					m_Save;
	CRequestor			m_Requestor;
	CMessageBox			m_MessageBox;
	CCheatCode 			m_CheatCode;
	CGiveCheatCode 	m_GiveCheatCode;
	CCheat				m_Cheat;
	CGInst				m_GInst;
	CGamePak				m_GamePak;
	DWORD					m_Mode, m_NextMode ;

	DWORD					m_dwCheatFlags,						// cheat flags
							m_dwEnabledCheatFlags;				// cheat flags
	int					m_Level ;
	int					m_BossLevel ;
	INT32					m_hMusic;

	u8						m_FadeFast, m_FadeStatus, unused1, unused2;
	BYTE					m_PortraitNameMode;

	float					m_FadeAlpha ;

	float  				m_RotY,
							m_RotXOffset, m_RotYOffset, m_RotZOffset,
							m_XPos, m_YPos, m_ZPos,
							m_YPosOffset,
							m_TranslateHorizontal,
							m_TranslateVertical;
	CQuatern				m_qGround,
							m_qViewAlign,
							m_qViewAlignNoZ;
	CMtxF					m_mfViewOrient,
							m_mfProjection;
	CVector3				m_vTCorners[5];
	CVector3				m_vTCornersVisual[5];
	CViewVolume				visual_view_volume;
	CBoundsRect				visual_view_bounds_rect;

	Gfx					*m_pDLP;						// display list position
	void					*m_pStaticSegment;
	BOOL					m_DebugMode,
							m_DoIdle,
							m_SloMo,
							m_LegalBypass,
							m_GamePakCheck,
							m_FirstRun,
							m_JustLoadedGame,
							m_MapMode ;

	int					m_LegalTimer ;

	float					m_MapAlpha ;
	u16					m_MapStatus ;

	float					m_GameOverAlpha ,
							m_GameOverMode,
							m_GameOverTime ;

	float					m_TitleAlpha ;


	float					m_LevelTime ;
	float					m_BestTrainTime ;

	FLOAT					m_ModeTime ;

	BOOL					m_bTrainingMode ;					// TRUE if in Training mode...
	BOOL					m_bTraining ;					// text overlay
	int					m_TrainingType ;				// (0)Normal (1)Timed
	CTraining			m_Training ;


#define			EASY					0
#define			MEDIUM				1
#define			HARD					2
	int					m_Difficulty ;

	BOOL					m_bGameOver,
							m_bReset,
							m_bPause,
							m_bOptions,
							m_bKeys,
							m_bLoad,
							m_bSave,
							m_bRequestor,
							m_bMessageBox,
							m_bCheatCode,
							m_bGiveCheatCode,
							m_bCheat,
							m_bGInst,
							m_bGamePak,
							m_bDebug,
							m_UnderWater;
	u8						m_Flash,
							m_FlashDec,
							m_Alpha,
							m_AlphaDec;

	DWORD					m_nCurrentRegionSet;
	float					m_cRegionSetBlend;
	BYTE					m_FogColor[4],
							m_LastFogColor[4],
							m_FlashColor[4];
	float					m_FarClip,
							m_LastFarClip,
							m_VisualFarClip,
							m_FieldOfView,
							m_LastFieldOfView,
							m_SkySpeed,
							m_SkyElevation,
							m_LastSkySpeed,
							m_LastSkyElevation;
	DWORD					m_FogStart,
							m_LastFogStart;

#define RETURN_WARP_ID	-1
#define CINEMA_WARP_ID	-2

#define WARP_NOT_WARPING		0
#define WARP_WARPING_OUT		1
#define WARP_WARPING_IN			2
	int					m_Warp,
							m_WarpID,
							m_CurrentWarpID,
							m_WarpSound;
	int					m_WarpBase ;
	BOOL					m_PlayedSound;
	float					m_uWarp,
							m_WarpLength;
	BYTE					m_WarpColors[4];

#define DEATH_NOT_DIEING	0
#define DEATH_DIEING			1
#define DEATH_WAITING		2
	int					m_Death;
	float					m_uDeath;

	BOOL					m_ReturnWarpSaved;
	CROMWarpPoint		m_ReturnWarp;

#define CINEMA_FLAG_PLAY_DEATH			(1<<0)
#define CINEMA_FLAG_PLAY_WATER_DEATH	(1<<1)
#define CINEMA_FLAG_PLAY_FALL_DEATH		(1<<2)
#define CINEMA_FLAG_PLAY_RESURRECT		(1<<3)
#define CINEMA_FLAG_PLAY_LONGHUNTER		(1<<4)
#define CINEMA_FLAG_PLAY_FINAL_HUMVEE	(1<<5)
#define CINEMA_FLAG_TUROK_KILL_MANTIS	(1<<6)
#define CINEMA_FLAG_MANTIS_KILL_TUROK	(1<<7)
#define CINEMA_FLAG_TUROK_KILL_TREX	 	(1<<8)
#define CINEMA_FLAG_TREX_KILL_TUROK	 	(1<<9)
#define CINEMA_FLAG_TUROK_KILL_LONGHUNTER	 	(1<<10)
#define CINEMA_FLAG_TUROK_KILL_CAMPAIGNER	 	(1<<11)
#define CINEMA_FLAG_CAMPAIGNER_KILL_TUROK	 	(1<<12)
#define CINEMA_FLAG_TUROK_PICKUP_KEY		 	(1<<13)
#define CINEMA_FLAG_END_SEQUENCE			 		(1<<14)
#define CINEMA_FLAG_END_SEQUENCE2		 		(1<<15)
#define CINEMA_FLAG_CREDIT					 		(1<<16)
#define CINEMA_FLAG_TUROK_VICTORY		 		(1<<17)

	INT32					m_CinemaFlags ;
	CROMWarpPoint		m_CinemaWarp ;
	BOOL					m_UseCinemaWarp ;

	float						m_PortraitZoom,
								m_ActualPortraitZoom,
								m_ActualPortraitRotXSpd,
								m_ActualPortraitRotYSpd,
								m_ActualPortraitRotZSpd,
								m_PortraitRotXSpd,
								m_PortraitRotYSpd,
								m_PortraitRotZSpd,
								m_PortraitAlpha,
								m_PortraitTimer;
	CVector3					m_vPortrait;
	int						m_Portrait,
								m_PortraitName;
	CQuatern					m_qPortraitOrientation;
	BOOL						m_PortraitExit;

	int						m_LastSaveMapLevel;
	float						m_MenuUpChangeCount,
								m_MenuDownChangeCount,
								m_MenuLeftChangeCount,
								m_MenuRightChangeCount;

	float						m_ActualMusicVolume,
								m_ActualSFXVolume,
								m_MusicVolume,
								m_SFXVolume;

	// Attract mode vars
	BOOL					m_RecordMode ;				// Record joy pad?
	BOOL					m_AttractMode ;			// Use recorded values

	UINT8					*m_pAttractData ;			// Ptr to current pad data
	INT32					m_AttractCurrentBit ; 	// Current record bit

	UINT8					m_AttractPadFrames ;		// Pad attract frame count
	OSContPad			m_AttractPad ;				// Current attract pad values


} CEngineApp;

// CEngineApp operations
/////////////////////////////////////////////////////////////////////////////

// thread entry points
void 			CEngineApp__Boot(CEngineApp *pThis);
void 			CEngineApp__Idle(CEngineApp *pThis, void *pArg);
void 			CEngineApp__Main(CEngineApp *pThis);
void			CEngineApp__ClearFrameBuffer(CEngineApp *pThis) ;

void 			CEngineApp__Construct(CEngineApp *pThis);

#define		CEngineApp__GetFrameData(pThis) ((pThis)->m_pCurrentFrameData)
#define		CEngineApp__GetSunFrameData(pThis) (&(pThis)->m_pCurrentFrameData->m_SunFrame)
#define		CEngineApp__GetStaticAddress(pThis) ((pThis)->m_pStaticSegment)
void			CEngineApp__ClearZBuffer(CEngineApp *pThis, int sx, int ex, int sy, int ey);


void			CEngineApp__DrawWater(CEngineApp *pThis);

void			CEngineApp__DoFlash(CEngineApp *pThis, u8 Flash, u8 FlashDec);
void			CEngineApp__DoColorFlash(CEngineApp *pThis, u8 Flash, u8 FlashDec, int r, int g, int b);
void			CEngineApp__DrawTint(CEngineApp *pThis, BYTE Color[4]);

#define		CEngineApp__GetInstance(pThis, nInst) ((pThis)->m_Scene.m_pInstances[nInst])
#define		CEngineApp__GetAllInstanceCount(pThis) ((pThis)->m_Scene.m_nInstances)

#define		CEngineApp__GetPlayer(pThis) ((pThis)->m_Scene.m_pPlayer)

#define		CEngineApp__GetAnimInstance(pThis, nInst) ((pThis)->m_Scene.m_pActiveAnimInstances[nInst])
#define		CEngineApp__GetAnimInstanceCount(pThis) ((pThis)->m_Scene.m_nActiveAnimInstances)

int			CEngineApp__GetPlayerWaterStatus(CEngineApp *pThis);
float			CEngineApp__GetPlayerWaterDepth(CEngineApp *pThis);
BOOL			CEngineApp__PlayerInShallowWater(CEngineApp *pThis);
float			CEngineApp__GetWaterDepthWherePlayerIs(CEngineApp *pThis);
float			CEngineApp__GetGroundHeightWherePlayerIs(CEngineApp *pThis);
#define		CEngineApp__GetEyePos(pThis) ((pThis)->m_vTCorners[0])
int			CEngineApp__GetPlayerClimbStatus(CEngineApp *pThis);
float			CEngineApp__GetPlayerHeightFromBottomOfCliff(CEngineApp *pThis);
float			CEngineApp__GetPlayerHeightFromTopOfCliff(CEngineApp *pThis);
int			CEngineApp__GetPlayerDuckStatus(CEngineApp *pThis);
void			CEngineApp__DoDeath(CEngineApp *pThis);
void			CEngineApp__GetScreenCoordinates(CEngineApp *pThis, CVector3 *pvIn, float *pX, float *pY);

#define WARP_WITHINLEVEL		0
#define WARP_BETWEENLEVELS		1
void			CEngineApp__Warp(CEngineApp *pThis, int WarpID, int nType, BOOL StoreWarpReturn);
void			CEngineApp__WarpReturn(CEngineApp *pThis);

BOOL			CEngineApp__MenuDown(CEngineApp *pThis);
BOOL			CEngineApp__MenuUp(CEngineApp *pThis);
BOOL			CEngineApp__MenuLeft(CEngineApp *pThis);
BOOL			CEngineApp__MenuRight(CEngineApp *pThis);

float			CEngineApp__GetEnemySpeedScaler(CEngineApp *pThis);
float			CEngineApp__GetBossHitPointScaler(CEngineApp *pThis) ;

void			CEngineApp__ResetBossVars(CEngineApp *pThis);

// global matrices
/////////////////////////////////////////////////////////////////////////////

// floating point matrices
extern CMtxF	mf_3dstudio_to_u64;

// fixed point matrices
extern Mtx		mtx_identity;

// for shadows
extern Vtx		shadow_vtxs[4];

// global vars
extern BOOL			cntrlReadInProg, cntrlReadYet,
						cntrlStart;
extern GFXMsg		*pMsg;
extern int			wait, joyReadCount, nWaitBlack;
extern CFrameData	*pFrameData;
extern int			nDisplayLists,
						nNextFields;


// Functions with global scope
/////////////////////////////////////////////////////////////////////////////

#define GetApp() (&engine_app)
#define GetCache() (&engine_app.m_Scene.m_Cache)

// Framebuffers
/////////////////////////////////////////////////////////////////////////////
// RSP address for the color frame buffer
extern unsigned short 	cfb_16_a[];
extern unsigned short 	cfb_16_b[];
extern unsigned short 	cfb_16_c[];
extern unsigned short 	zbuffer[];
extern Gfx					display_list_a[];
extern Gfx					display_list_b[];
extern Gfx					line_list_a[];
extern Gfx					line_list_b[];

extern u64					fifo_buffer[];
extern u64					gfx_yield_buf[];

extern u64					dram_stack[];
extern u64					boot_stack[];
extern u64					schedule_stack[];
extern u64					idle_thread_stack[];

extern u64					main_thread_stack[];
extern u64					audio_stack[];


// Memory pool for dynamic allocations
/////////////////////////////////////////////////////////////////////////////

// 1448k on the N64 (0x16A000). ★ PORT: this cart-cache streaming pool is the SAME size the N64 shipped,
// but the port's true per-frame working set already EXCEEDS it on some levels even at spawn (measured:
// level 3 needs ~1.77MB at spawn vs the 1.45MB pool), and dense combat pushes it far higher. When the pool
// can't fit a frame's pinned working set, CCartCache__RequestBlock SILENTLY DROPS the block load
// (CCartCache__Alloc returns NULL) -> the enemy's GEOMETRY never loads, so its AI runs (it fires at you)
// but its model is invisible ("soldiers invisible but firing", worst on the biggest levels like level 2/3).
// We have RAM to spare on the host, so enlarge the pool well past any single level's working set. The pool
// is a real free-list allocator (i3D_mallocPool, coalescing) over this static array, so enlarging is safe.
#if defined(PLATFORM_3DS)
#define MEMORY_POOL_SIZE 	0x400000    /* 4MB — fits OG 3DS 64MB budget; ~2x the measured 1.77MB working set */
#elif defined(PLATFORM_PORT)
#define MEMORY_POOL_SIZE 	0x2000000   /* 32MB — PC, trivially available */
#else
#define MEMORY_POOL_SIZE 	0x16A000    /* N64: unchanged (real hardware budget) */
#endif
extern u32 dynamic_memory_pool[];

// message queue
/////////////////////////////////////////////////////////////////////////////

extern OSMesgQueue	dmaMessageQ;
extern OSIoMesg		dmaIOMessageBuf;
extern OSMesgQueue	romMessageQ;
extern OSMesg			romMessageBuf;
extern OSIoMesg		romIOMessageBuf;
extern OSMesgQueue	gfxFrameMsgQ;
extern OSMesg			gfxFrameMsgBuf[MAX_MESGS];

// frame info
/////////////////////////////////////////////////////////////////////////////

extern DWORD			frame_number;
extern DWORD			game_frame_number;
extern DWORD			even_odd;

#define MICROCODE_HIGH_PRECISION		0
#define MICROCODE_LOW_PRECISION		1
extern DWORD			microcode_version;

extern DWORD			c_field;
extern DWORD			n_fields;
extern DWORD			n_l_fields;
extern DWORD			n_ll_fields;
extern DWORD			n_lll_fields;
extern DWORD			c_waiting;
extern DWORD			n_waiting;
extern DWORD			c_finished;
extern DWORD			n_pending;
extern CFrameData		*p_waiting_frames[3];
extern BOOL				allow_task_sends;
extern void				*p_current_fb;
extern void				*p_pending_fb;

extern float			frame_increment;
extern float			enemy_speed_scaler;
extern float			particle_speed_scaler;
extern float			sky_speed_scaler;
extern float			old_enemy_speed_scaler;
extern float			old_particle_speed_scaler;
extern float			old_sky_speed_scaler;

extern float			weapon_z_rotation;

extern float			rsp_total_time;
extern float			rsp_audio_time;
extern float			rsp_graphics_time;
extern float			rdp_time;
extern float			cpu_time;

extern float			refresh_rate;

#define RENDERMODE_CLEAR			0
#define RENDERMODE_INTER			1
#define RENDERMODE_CUTOUT			2
#define RENDERMODE_CLOUD			3
#define RENDERMODE_CLOUD_NO_Z		4
#define RENDERMODE_CLOUD_SPARKLE	5
#define RENDERMODE_XLU				6
#define RENDERMODE_XLU_ZUPD		7
#define RENDERMODE_SURF				8
#define RENDERMODE_DECAL			9

extern BOOL				player_is_moving;
extern BOOL				cache_is_valid;

extern CViewVolume	view_volume;
extern CBoundsRect	view_bounds_rect,
							anim_bounds_rect,
							actor_bounds_rect;	/* actors, their shots and particles live inside this one: anim_bounds_rect grown to the visual far clip (camera.c) */

extern BYTE				*scratch_area;
extern int				scratch_area_size;

extern	int			Controller;		// lowest numbered controller connected to system
extern	CTControl	*pCTControl;	// pointer to turok controller data

extern	CEngineApp	engine_app;

// dummy new and delete operators so linker will be happy
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////
// Fuunctions for external code
/////////////////////////////////////////////////////////////////////////////
void			CEngineApp__SetupFadeTo(CEngineApp *pThis, DWORD Mode) ;
void			CEngineApp__Reset(CEngineApp *pThis, DWORD NewMode);
void			CEngineApp__NewLife(CEngineApp *pThis) ;


void			scSendCommand(OSSched *sc, OSScTask *pTask);

#ifdef PLATFORM_PORT
/* THE FAR VISIBILITY POLICY (tengine.c CEngineApp__FarBand): the band, the visual frustum, the fog-out and the far
 * budgets, read by every render-only far draw. Each budget keeps its candidates nearest first
 * (CEngineApp__FarListSlot), so what a full one leaves out is always its farthest, most fogged candidate. Every far
 * draw added after the stock band runs cache neutral (g_cartPeekOnly + the far store), so game state does not see it. */
#define FARVIS_STILL_MAX			8		/* opaque far still actors and devices drawn a frame (skeletal draws) */
#define FARVIS_STILL_CANDIDATES		24		/* their candidates; the spares stand in for ones whose data is not at hand */
/* The far translucent scenery budget (scene.c CScene__FarTranspAdmit: statics first, then simples, each nearest first).
 * Measured 2026-12-18 (Old 3DS Q1 runs, 2x, 30 fps cap, against host per-class CPU on the same walks): device game time
 * ~= host far-path CPU x 37..49. A far river tile (morph simple) costs ~4 us host (~0.16 ms device), a far static ~2-3 us
 * with its retain slot. Vertices hardly cost game time (the device fit gives no vertex term); they are GPU time, ~0.5 us a
 * vertex (warp 2000: +3010 vertices with +1.6 ms gpu). 4 draws and 1500 vertices hold the far scenery near 0.5 ms game and
 * under 0.75 ms gpu a frame on the Old 3DS. */
#define FARVIS_FAR_CANDIDATES		32		/* far translucent statics, and simples, considered a frame, nearest first */
#define FARVIS_FAR_DRAWS_MAX		4		/* ... of which drawn at most */
#define FARVIS_FAR_VERTS_MAX		1500	/* ... within this many mesh vertices a frame */
#define FARVIS_EMITTERS_MAX			12		/* far emitters (static events beyond the anim rect) */
#define FARVIS_EMITTER_SPRITES_MAX	16		/* their billboards a frame */
#define FARVIS_STORE_SLOTS			24		/* far store (cart.c): blocks built outside the cart cache for the far draws */
#define FARVIS_STORE_BYTES			(512*1024)
#define FARVIS_STOCK_TRANSP_ROOM	40		/* far translucent statics the gameplay transparent list takes, as before (64 less
										 * 24 kept for actors). That list orders the translucent actors' AI and its draws
										 * touch the cart cache, so it stays as it was: this picks the path, not whether */
#define FARVIS_FOG_OUT				252.0f	/* fog factor (of 255) from which an object is not drawn: 98.8% fogged */
BOOL			CEngineApp__FarBand(void);
BOOL		CEngineApp__ActorInViewRect(CBoundsRect *pRect);
BOOL		CEngineApp__ActorInView(CVector3 *pCorners);
BOOL			CEngineApp__FarVisibleBounds(CROMBounds *pBounds);
BOOL			CEngineApp__FarVisibleCorners(CBoundsRect *pRect, int nPts, CVector3 *pCorners);
BOOL			CEngineApp__FarFoggedOut(CROMBounds *pBounds);
BOOL			CEngineApp__FarFoggedOutCorners(int nPts, CVector3 *pCorners);
int			CEngineApp__FarListSlot(void *pEntries, int size, int d2Offset, int *pn, int cap, float d2);
#endif
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
void			CScene__FarVisMark(const void *pInst, int how);	/* the TUROK_FARVIS_CENSUS record: 1 drew, 2 waiting for its data (scene.c) */
extern float	g_fvFarStillCut;	/* census: the d2 past which the far still budget left actors out this frame, -1 none */
#define		FARVIS_MARK(pInst)	CScene__FarVisMark(pInst, 1)
#define		FARVIS_PENDING(pInst)	CScene__FarVisMark(pInst, 2)	/* a far draw whose blocks are not at hand yet (far store) */
#define		FARVIS_DIAG(stmt)	do { stmt; } while (0)
#else
#define		FARVIS_MARK(pInst)	((void) 0)
#define		FARVIS_PENDING(pInst)	((void) 0)
#define		FARVIS_DIAG(stmt)	do { } while (0)
#endif

/////////////////////////////////////////////////////////////////////////////
#endif // _INC_TENGINE
