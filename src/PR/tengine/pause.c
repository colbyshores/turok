// Pause.Cpp

#include "cppu64.h"
#include "tengine.h"
#include "pause.h"
#include "audio.h"
#include "gfx16bit.h"
#include "onscrn.h"      /* ONSCRN_SW16 — the PAUSE heading reads a big-endian C16BitGraphic header field */
#include "tmove.h"
#include "version.h"

/* Todo 9 (GBI-free): matrix/pop emits. DL=1 keeps the GBI word (the walk feeds the
 * native stack); DL=0 feeds the native stack directly at build time and each staged
 * draw snapshots its MP at stage time. Flags are the build's G_MTX_* == native flags
 * (tools/check_gbi_flags.sh). The address argument is the RAW host pointer (the feed
 * decodes the Mtx bytes now); the DL form re-wraps it in RSP_ADDRESS. */
#ifdef PLATFORM_PORT
#define TUROK_MATRIX(pp, a, f)      turok_native_walk_matrix_n64((int)(f), (const void *)(a))
#define TUROK_POP_MATRIX(pp)        turok_native_walk_pop()
#else
#define TUROK_MATRIX(pp, a, f)      gSPMatrix((*(pp))++, RSP_ADDRESS(a), (f))
#define TUROK_POP_MATRIX(pp)        gSPPopMatrix((*(pp))++, G_MTX_MODELVIEW)
#endif


/////////////////////////////////////////////////////////////////////////////
// Temporary pause screen storage
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// Pixel dimentions of pause screen

// Pixel dimentions of arrow graphics

// Position to draw puase screen at

// Position and dimentions of pause screen
#ifdef GERMAN
#define PAUSE_WIDTH	(210)
#else
#define PAUSE_WIDTH	(180)
#endif
#define PAUSE_X		((320/2) - (PAUSE_WIDTH/2))


// Position of menu selection 1!
#define PAUSEMENU_Y				48
#define PAUSEMENU_SPACING		18


// Position and dimentions of title box
#define TITLE_WIDTH	(180)
#define TITLE_X		((320/2) - (TITLE_WIDTH/2))


// Position of menu selection 1!
#define TITLEMENU_Y				4
#define TITLEMENU_SPACING		15


#define	MAX_PAUSE_VTXS		16
Vtx	pause_vtxs[2][MAX_PAUSE_VTXS];		// enough for 6 triangles
Mtx	mtx_pause;


// timers used for flashing hilight bar, set to 0 when reseting selection timer
float		BarTimer = 0 ;

int		RequestorMode ;


/////////////////////////////////////////////////////////////////////////////
// Text
/////////////////////////////////////////////////////////////////////////////

#ifdef ENGLISH
// ---------------------- English text ---------------------------
static char	text_resume[] = {"resume game"} ;
static char	text_options[] = {"options"} ;
static char	text_keys[] = {"keys"} ;

static char	text_load[] = {"load game"} ;

static char	text_entercheat[] = {"enter cheat"} ;
static char	text_cheatmenu[] = {"cheat menu"} ;
static char	text_restart[] = {"restart game"} ;

static char	text_startgame[] = {"start game"};
static char	text_training[] = {"training"};

static char	text_difficulty_easy[] = {"easy skill"};
static char	text_difficulty_normal[] = {"normal skill"};
static char	text_difficulty_hard[] = {"hard skill"};

static char	text_tutorial[] = {"tutorial"};
static char	text_time_challenge[] = {"time challenge"};

static char	text_train1[] = {"how do you"} ;
static char	text_train2[] = {"wish to play"} ;

static char	text_areyousure[] = {"are you sure"} ;
#endif


#ifdef GERMAN
// ---------------------- German text ---------------------------
static char	text_resume[] = {"spiel fortsetzen"} ;
static char	text_options[] = {"optionen"} ;
static char	text_keys[] = {"schl/ssel"} ;

static char	text_load[] = {"spiel laden"} ;
//static char	text_nextlevel[] = {"n<chster level"} ;	//a.
static char	text_entercheat[] = {"cheat eingeben"} ;
static char	text_cheatmenu[] = {"cheat men/"} ;		//u.
static char	text_restart[] = {"spiel neu starten"} ;

static char	text_startgame[] = {"spiel starten"};
static char	text_training[] = {"training"};

static char	text_difficulty_easy[] = {"leicht"};
static char	text_difficulty_normal[] = {"normal"};
static char	text_difficulty_hard[] = {"schwer"};

static char	text_tutorial[] = {"einf/hrung"};			//u.
static char	text_time_challenge[] = {"wettlauf mit der zeit"};

static char	text_train1[] = {"wie m>chtest"} ;		//o. (possible a, not sure)
static char	text_train2[] = {"du spielen"} ;

static char	text_areyousure[] = {"bist du sicher"} ;
#endif


#ifdef KANJI
// ---------------------- Japanese text ---------------------------
static char	text_resume[] = {0x2A, 0x41, 0x1D, 0x60, 0x6B, 0x7B, 0x70, -1};
static char	text_options[] = {0x04, 0x36, 0x0B, 0x3F, 0x27, -1};
static char	text_keys[] = {0x82, 0x83, 0x93, -1};

static char	text_load[] = {0x25, 0x41, 0x2F, -1};
static char	text_entercheat[] = {0x02, 0x21, 0x26, 0x2b, 0x09, 0x41, 0x2f, -1};
static char	text_cheatmenu[] = {0x02, 0x21, 0x26, 0x2B, 0x1E, 0x15, 0x3E, 0x41, -1};
static char	text_restart[] = {0x22, 0x0C, 0x0F, 0x41, 0x13, 0x74, 0x57, 0x5d, -1};

static char	text_startgame[] = {0x0C, 0x0F, 0x41, 0x13, -1};
static char	text_training[] = {0x13, 0x24, 0x41, 0x15, 0x27, 0x29, 0x1F, 0x41, 0x2F, -1};

static char	text_difficulty_easy[] = {0x01, 0x41, 0x2C, 0x41, -1};
static char	text_difficulty_normal[] = {0x17, 0x41, 0x1B, 0x23, -1};
static char	text_difficulty_hard[] = {0x18, 0x41, 0x2F, -1};

static char	text_tutorial[] = {0x13, 0x24, 0x41, 0x15, 0x27, 0x29, -1};
static char	text_time_challenge[] = {0x0A, 0x30, 0x01, 0x30, 0x23, 0x09, 0x41, 0x0C, -1};

static char	text_train1[] = {0x1f, 0x41, 0x2f, 0x74, -1} ;
static char	text_train2[] = {0x4f, 0x6e, 0x75, 0x7a, 0x53, 0x79, 0x56, 0x4d, -1} ;

static char	text_areyousure[] = {0x6D, 0x72, 0x57, 0x4D, 0x7A, 0x57, 0x80, 0x4E, 0x51, -1};
#endif

#ifdef PLATFORM_PORT
static char	text_quit[] = {"quit game"} ;		// PC: quit to desktop; 3DS: quit to HOME menu
#endif


char *pause_text[]=
{
	text_resume,
	text_options,
	text_keys,
	text_load,
//	text_prevlevel,
//	text_nextlevel,
	text_entercheat,
	text_cheatmenu,
	text_restart,
#ifdef PLATFORM_PORT
	text_quit,
#endif
} ;

char pause_menu_items[PAUSE_END_SELECTION];

char	difficulty_string[16] ;

char *title_text[]=
{
	text_startgame,
	text_load,
	text_training,
	text_options,
	text_difficulty_easy,
	text_entercheat,
	text_cheatmenu,
} ;

char title_menu_items[TITLE_END_SELECTION];


char *trainingrequestor_text[]=
{
	text_tutorial,
	text_time_challenge,
} ;


void CPause__ResetMenuItems(CPause *pThis);
int CPause__GetPauseOptionAmt(CPause *pThis);
int CPause__GetTitleOptionAmt(CPause *pThis);


/* The pause-menu sound test shipped in the retail game: fire plays sound effect sfx_num, next
 * weapon stops every sound, menu up and down step sfx_num by 1 and sidestep by 5. */
#define SFXTEST        1


/////////////////////////////////////////////////////////////////////////////
// Functions
/////////////////////////////////////////////////////////////////////////////

//
//	// Raster graphic line by line
//		// Write one line
//
//		// Next line


void CPause__Construct(CPause *pThis)
{
	int		e, i ;


	if (pThis->m_Mode == PAUSE_NULL)
		pThis->m_Alpha = 0 ;

	pThis->m_Mode = PAUSE_FADEUP ;

	GetApp()->m_bLoad = FALSE ;
	GetApp()->m_bSave = FALSE ;
	GetApp()->m_bOptions = FALSE ;
	GetApp()->m_bKeys = FALSE ;
	GetApp()->m_bRequestor = FALSE ;
	GetApp()->m_bMessageBox = FALSE ;
	GetApp()->m_bCheatCode = FALSE ;
	GetApp()->m_bGiveCheatCode = FALSE ;
	GetApp()->m_bCheat = FALSE ;
	GetApp()->m_bGInst = FALSE ;

	if (GetApp()->m_Mode == MODE_GAME)
	{
		GetApp()->m_ActualMusicVolume = 0.0;
	}

	RequestorMode = NULL ;

	old_enemy_speed_scaler = enemy_speed_scaler ;
	old_sky_speed_scaler = sky_speed_scaler ;
	old_particle_speed_scaler = particle_speed_scaler ;
	if (GetApp()->m_Mode == MODE_GAME)
	{
		sky_speed_scaler = 0.0 ;
		enemy_speed_scaler = 0.0 ;
		particle_speed_scaler = 0 ;
	}
	CPause__ResetMenuItems(pThis);

	guOrtho(&mtx_pause,
				0, SCREEN_WD-1,
				0, SCREEN_HT-1,
				-200, 200,
				32);		// precision scaler


	for (e=0; e<2; e++)
	{
		for (i=0; i<MAX_PAUSE_VTXS; i++)
		{
			pause_vtxs[e][i].v.ob[0] = 0;
			pause_vtxs[e][i].v.ob[1] = 0;
			pause_vtxs[e][i].v.ob[2] = 0;
			pause_vtxs[e][i].v.flag = 0;
			pause_vtxs[e][i].v.tc[0] = 0;
			pause_vtxs[e][i].v.tc[1] = 0;
			pause_vtxs[e][i].v.cn[0] = 0;
			pause_vtxs[e][i].v.cn[1] = 200;
			pause_vtxs[e][i].v.cn[2] = 0;
			pause_vtxs[e][i].v.cn[3] = 255;
		}
	}


	// Allocate and setup pointer to title screen data
	//pThis->m_pPauseScreen = (UINT16 *)PauseScreen ;		// Pointer to title screen data
	//pThis->m_pPauseScreenArrow = (UINT16 *)Arrow ;		// Pointer to arrow data

}


// reset menu items
//
void CPause__ResetMenuItems(CPause *pThis)
{
	int	cnt;


	// reset menu items
	for (cnt=0; cnt<PAUSE_END_SELECTION; cnt++)
		pause_menu_items[cnt] = 1;

	for (cnt=0; cnt<TITLE_END_SELECTION; cnt++)
		title_menu_items[cnt] = 1;

	// should cheat menu be displayed ?
	if (!GetApp()->m_dwEnabledCheatFlags)
	{
		pause_menu_items[PAUSE_CHEATMENU] = 0;
		title_menu_items[TITLE_CHEATMENU] = 0;
	}

	// Setup default selection
	pThis->m_Selection = PAUSE_RESUME ;
	pThis->m_RealSelection = 0;
}


// return no. of options
//
int CPause__GetPauseOptionAmt(CPause *pThis)
{
	int	nTotal = 0,
			cnt;


	for (cnt=0; cnt<PAUSE_END_SELECTION; cnt++)
		nTotal += pause_menu_items[cnt];


	return nTotal;
}


// return no. of options
//
int CPause__GetTitleOptionAmt(CPause *pThis)
{
	int	nTotal = 0,
			cnt;


	for (cnt=0; cnt<TITLE_END_SELECTION; cnt++)
		nTotal += title_menu_items[cnt];


	return nTotal;
}


//------------------------------------------------------------------------
// Update selection on pause screen
//------------------------------------------------------------------------
INT32 CPause__Update(CPause *pThis)
{
	INT32				ReturnValue = -1 ;


#if SFXTEST
	static int		sfx_num = 0;
#endif

	CTurokMovement.InMenuTimer = .3 ;

	// force the icons to be displayed
	GetApp()->m_OnScreen.m_Lives = -1 ;
	GetApp()->m_OnScreen.m_Tokens = -1 ;
	COnScreen__SetLives(&GetApp()->m_OnScreen, CTurokMovement.Lives);
	COnScreen__SetTokens(&GetApp()->m_OnScreen, CTurokMovement.Tokens);

	// do cheat options
	if (GetApp()->m_Cheat.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		// returns quite a lot of stuff
		ReturnValue = CCheat__Update(&GetApp()->m_Cheat) ;
		if (ReturnValue != -1)
		{
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_Cheat.b_Active = FALSE ;
			CPause__ResetMenuItems(pThis);
		}
		ReturnValue = -1 ;
	}

	// do cheatcode options
	else if (GetApp()->m_CheatCode.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		// returns quite a lot of stuff
		ReturnValue = CCheatCode__Update(&GetApp()->m_CheatCode) ;
		if (ReturnValue != -1)
		{
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_CheatCode.b_Active = FALSE ;
			CPause__ResetMenuItems(pThis);
		}
		ReturnValue = -1 ;
	}

	// do givecheatcode options
	else if (GetApp()->m_GiveCheatCode.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		ReturnValue = CGiveCheatCode__Update(&GetApp()->m_GiveCheatCode) ;
		if (ReturnValue != -1)
		{
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_GiveCheatCode.b_Active = FALSE ;
			CPause__ResetMenuItems(pThis);
		}
		ReturnValue = -1 ;
	}


	// do game options
	else if (GetApp()->m_Options.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		// returns quite a lot of stuff
		ReturnValue = COptions__Update(&GetApp()->m_Options) ;
		if (ReturnValue != -1)
		{
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_Options.b_Active = FALSE ;
			CPause__ResetMenuItems(pThis);
		}
		ReturnValue = -1 ;
	}


	// do key options
	else if (GetApp()->m_Keys.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		ReturnValue = CKeys__Update(&GetApp()->m_Keys) ;
		if (ReturnValue != -1)
		{
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_Keys.b_Active = FALSE ;
			CPause__ResetMenuItems(pThis);
		}
		ReturnValue = -1 ;
	}


	// do load options
	else if (GetApp()->m_Load.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		// will only return -1 or LOAD_EXIT
		ReturnValue = CLoad__Update(&GetApp()->m_Load) ;
		if (ReturnValue != -1)
		{
			CPause__ResetMenuItems(pThis);
			pThis->m_Mode = PAUSE_FADEUP ;
			GetApp()->m_Load.b_Active = FALSE ;
			ReturnValue = -1 ;
			CPause__ResetMenuItems(pThis);
		}
	}

	// do save options - ONLY FROM REQUESTOR (NO LONGER PART OF PAUSE) SO QUIT TO GAME ON EXIT
	else if (GetApp()->m_Save.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		// will only return -1 or SAVE_EXIT
		ReturnValue = CSave__Update(&GetApp()->m_Save) ;
		if (ReturnValue != -1)
		{
			GetApp()->m_Pause.m_Mode = PAUSE_FADEDOWN ;
			GetApp()->m_bPause = FALSE ;

			GetApp()->m_Save.b_Active = FALSE ;
			ReturnValue = -1 ;
		}
	}

	// do you wish to save?
	else if (GetApp()->m_Requestor.b_Active)
	{
		GetApp()->m_ModeTime = 0 ;
		ReturnValue = CRequestor__Update(&GetApp()->m_Requestor) ;
		if (ReturnValue != -1)
		{
			switch (RequestorMode)
			{
				case 0:
					// do save
					if (ReturnValue == REQUESTOR_YES)
					{
						CSave__Construct(&GetApp()->m_Save) ;
						GetApp()->m_bSave = TRUE ;
					}
					// return to game
					else
					{
						GetApp()->m_Pause.m_Mode = PAUSE_FADEDOWN ;
						GetApp()->m_bPause = FALSE ;
					}
					ReturnValue = -1 ;
					break ;

				case PAUSE_RESTART_GAME:
					if (ReturnValue == REQUESTOR_YES)
					{
						ReturnValue = PAUSE_RESTART_GAME ;
						RequestorMode = NULL ;
						GetApp()->m_Pause.m_Mode = PAUSE_FADEDOWN ;
						GetApp()->m_bPause = FALSE ;
					}
					else
						ReturnValue = -1 ;
					break ;

				case TITLE_TRAINING:
					GetApp()->m_bTrainingMode = TRUE ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					if (ReturnValue == REQUESTOR_YES)
						GetApp()->m_TrainingType = 0 ;
					else
						GetApp()->m_TrainingType = 1 ;
					break ;

				// exit from training level
				case -1:
					if (ReturnValue == REQUESTOR_YES)
						ReturnValue = PAUSE_RESTART_GAME ;
					else
						ReturnValue = -1 ;

					RequestorMode = NULL ;
					GetApp()->m_Pause.m_Mode = PAUSE_FADEDOWN ;
					GetApp()->m_bPause = FALSE ;
					break ;
			}
			GetApp()->m_Requestor.m_Mode = REQUESTOR_FADEDOWN ;
			GetApp()->m_Requestor.b_Active = FALSE ;

		}
	}
	// only from titlescreen for DAMAGED CONTROLLER message
	else if (GetApp()->m_MessageBox.b_Active == 2)
	{
		GetApp()->m_ModeTime = 0 ;
		ReturnValue = CMessageBox__Update(&GetApp()->m_MessageBox) ;
		if (ReturnValue != -1)
		{
			ReturnValue = -1 ;
			GetApp()->m_MessageBox.m_Mode = MESSAGEBOX_FADEDOWN ;
			GetApp()->m_MessageBox.b_Active = FALSE ;
		}

	}


	// do pause options
	else
	{
		if (GetApp()->m_Mode == MODE_TITLE)
		{
			// in title mode
			if (CEngineApp__MenuDown(GetApp()))
			{
				BarTimer = 0 ;
				GetApp()->m_ModeTime = 0 ;
				do
				{
					pThis->m_Selection++ ;
					if (pThis->m_Selection >= TITLE_END_SELECTION)
						pThis->m_Selection = 0 ;

				} while (!title_menu_items[pThis->m_Selection]);

				pThis->m_RealSelection++;
				if (pThis->m_RealSelection >= CPause__GetTitleOptionAmt(pThis))
					pThis->m_RealSelection = 0;


	#if SFXTEST
			sfx_num++;
			osSyncPrintf("SFX: %d\n", sfx_num);
	#endif

			}

			if (CEngineApp__MenuUp(GetApp()))
			{
				BarTimer = 0 ;
				GetApp()->m_ModeTime = 0 ;
				do
				{
					pThis->m_Selection-- ;
					if (pThis->m_Selection < 0)
						pThis->m_Selection = TITLE_END_SELECTION-1 ;

				} while (!title_menu_items[pThis->m_Selection]);

				pThis->m_RealSelection--;
				if (pThis->m_RealSelection < 0)
					pThis->m_RealSelection = CPause__GetTitleOptionAmt(pThis)-1;

	#if SFXTEST
			sfx_num--;
			if(sfx_num < 0)
				sfx_num = 0;
			osSyncPrintf("SFX: %d\n", sfx_num);
	#endif

			}
		}
		else
		{
			// in pause mode
			if (CEngineApp__MenuDown(GetApp()))
			{
				BarTimer = 0 ;
				do
				{
					pThis->m_Selection++ ;
					if (pThis->m_Selection >= PAUSE_END_SELECTION)
						pThis->m_Selection = 0 ;

				} while (!pause_menu_items[pThis->m_Selection]);

				pThis->m_RealSelection++;
				if (pThis->m_RealSelection >= CPause__GetPauseOptionAmt(pThis))
					pThis->m_RealSelection = 0;

	#if SFXTEST
			sfx_num++;
			osSyncPrintf("SFX: %d\n", sfx_num);
	#endif

			}

			if (CEngineApp__MenuUp(GetApp()))
			{
				BarTimer = 0 ;
				do
				{
					pThis->m_Selection-- ;
					if (pThis->m_Selection < 0)
						pThis->m_Selection = PAUSE_END_SELECTION-1 ;

				} while (!pause_menu_items[pThis->m_Selection]);

				pThis->m_RealSelection--;
				if (pThis->m_RealSelection < 0)
					pThis->m_RealSelection = CPause__GetPauseOptionAmt(pThis)-1;

	#if SFXTEST
			sfx_num--;
			if(sfx_num < 0)
				sfx_num = 0;
			osSyncPrintf("SFX: %d\n", sfx_num);
	#endif

			}
		}

	#if SFXTEST

		if(CTControl__IsPrimaryFire(pCTControl))
		{
			CScene__DoSoundEffect(&GetApp()->m_Scene, sfx_num, 0, NULL, &AW.Ears.vPos, 0);
		}

		if(CTControl__IsSelectWeaponNext(pCTControl))
			killAllSFX();

	#endif

	#if SFXTEST

		if(CTControl__IsSideStepRight(pCTControl))
		{
			sfx_num += 5;
			osSyncPrintf("sfxnum: %d\n", sfx_num);
		}

		if(CTControl__IsSideStepLeft(pCTControl))
		{
			sfx_num -= 5;
			if(sfx_num < 0)
				sfx_num = 0;
			osSyncPrintf("sfxnum: %d\n", sfx_num);
		}

	#endif


		// Exit if start pressed
		if (CTControl__IsUseMenu(pCTControl))
			ReturnValue = pThis->m_Selection ;

#ifdef PLATFORM_3DS
		/* 3DS: B (cancel) from the in-game pause menu backs out = resume the game. Ignored on the title
		 * screen (no "back" from title). */
		{	extern int g_turok_menu_cancel;
			if (g_turok_menu_cancel && GetApp()->m_Mode != MODE_TITLE)
			{
				g_turok_menu_cancel = 0;
				pThis->m_Mode = PAUSE_FADEDOWN ;
			}
		}
#endif

		// do corresponding action TITLE SCREEN
		if (GetApp()->m_Mode == MODE_TITLE)
		{
			switch (ReturnValue)
			{
				case TITLE_LOAD:
					ReturnValue = -1 ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					CLoad__Construct(&GetApp()->m_Load) ;
					GetApp()->m_bLoad = TRUE ;
					break ;

				case TITLE_OPTIONS:
					ReturnValue = -1 ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					COptions__Construct(&GetApp()->m_Options) ;
					GetApp()->m_bOptions = TRUE ;
					break ;

				case TITLE_DIFFICULTY:
					GetApp()->m_ModeTime = 0 ;
					ReturnValue = -1 ;
					GetApp()->m_Difficulty++ ;
					if (GetApp()->m_Difficulty > 2)
						GetApp()->m_Difficulty=0 ;
					break ;


				case TITLE_START:
					pThis->m_Mode = PAUSE_FADEDOWN ;
					break ;

				case TITLE_TRAINING:
					CRequestor__Construct(&GetApp()->m_Requestor,
									text_train1, text_train2) ;
					GetApp()->m_Requestor.Selections = trainingrequestor_text ;
					GetApp()->m_bRequestor = TRUE ;
					RequestorMode = TITLE_TRAINING ;
					ReturnValue = -1 ;

					break ;


				case TITLE_CHEATMENU:
					ReturnValue = -1 ;

					pThis->m_Mode = PAUSE_FADEDOWN ;

					CCheat__Construct(&GetApp()->m_Cheat) ;
					GetApp()->m_bCheat = TRUE ;
					break;

				case TITLE_ENTERCHEAT:
					ReturnValue = -1 ;

					pThis->m_Mode = PAUSE_FADEDOWN ;

					CCheatCode__Construct(&GetApp()->m_CheatCode) ;
					GetApp()->m_bCheatCode = TRUE ;
					break ;

			}
		}
		// do corresponding action GAME PAUSED
		else
		{
			switch (ReturnValue)
			{
				case PAUSE_ENTERCHEAT:
					ReturnValue = -1 ;

					pThis->m_Mode = PAUSE_FADEDOWN ;

					CCheatCode__Construct(&GetApp()->m_CheatCode) ;
					GetApp()->m_bCheatCode = TRUE ;
					break ;

				case PAUSE_CHEATMENU:
					ReturnValue = -1 ;

					pThis->m_Mode = PAUSE_FADEDOWN ;

					CCheat__Construct(&GetApp()->m_Cheat) ;
					GetApp()->m_bCheat = TRUE ;
					break ;

				case PAUSE_LOAD:
					ReturnValue = -1 ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					CLoad__Construct(&GetApp()->m_Load) ;
					GetApp()->m_bLoad = TRUE ;
					break ;

				case PAUSE_OPTIONS:
					ReturnValue = -1 ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					COptions__Construct(&GetApp()->m_Options) ;
					GetApp()->m_bOptions = TRUE ;
					break ;

				case PAUSE_KEYS:
					ReturnValue = -1 ;
					pThis->m_Mode = PAUSE_FADEDOWN ;

					CKeys__Construct(&GetApp()->m_Keys) ;
					GetApp()->m_bKeys = TRUE ;
					break ;


				case PAUSE_RESUME:
					pThis->m_Mode = PAUSE_FADEDOWN ;
					break ;

				case PAUSE_RESTART_GAME:
					CRequestor__Construct(&GetApp()->m_Requestor,
									text_restart, text_areyousure) ;
					GetApp()->m_bRequestor = TRUE ;
					GetApp()->m_Requestor.m_Selection = REQUESTOR_NO ;
					RequestorMode = PAUSE_RESTART_GAME ;
					ReturnValue = -1 ;
					break ;

#ifdef PLATFORM_PORT
				case PAUSE_QUIT:
#if defined(PLATFORM_3DS)
					/* 3DS: request a clean quit to the HOME menu. gfx_3ds does the GSP + audio-thread
					 * teardown before exiting (a bare exit() would fault the still-running GSP event
					 * thread — the documented quit-crash). Caught next frame in gfx_3ds_handle_events. */
					{ extern int g_turok_quit_requested; g_turok_quit_requested = 1; }
#else
					/* PC: quit to desktop (matches the SDL window-close path). */
					{ extern void exit(int); exit(0); }
#endif
					break ;
#endif

			}
		}
	}

	return ReturnValue ;
}


//------------------------------------------------------------------------
// Draw pause screen information
//------------------------------------------------------------------------
int		polyvertex ;

void CPause__InitPolygon(Gfx **ppDLP)
{
	static Mtx	mPause ;
	CMtxF	 		mfPause ;

	/* ★ DECISIONS, kept in both arms: CPause__DrawBar's native material copies this combine id, and
	 * the direct gDPSetRenderMode above sets the XLU_SURF render mode the material names literally
	 * (it never goes through CGeometry__SetRenderMode, so `current_render_mode` is NOT the bar's
	 * mode — a native bar material must name XLU_SURF literally). */
	CGeometry__SetCombineMode(ppDLP, G_CC_SHADE__G_CC_SHADE) ;
	/* ★ STATE HALF: e718ccc removed the bar's direct gDPSetRenderMode(XLU_SURF) and its
	 * ClearGeometryMode(LIGHTING|CULL_BACK|TEXTURE_GEN|FOG)+Set(SHADE|SMOOTH) with the =1
	 * branches. The material still names XLU_SURF literally; the bar's explicit draw state
	 * is built from these same ops, and the walk calls keep the inherited funnel mirrors
	 * exact (S7 pattern, 36b1d65). */
	turok_native_walk_render_mode((uint32_t) (G_RM_XLU_SURF | G_RM_XLU_SURF2));
	turok_native_walk_geometry_mode((uint32_t) (G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN | G_FOG), 0u);
	turok_native_walk_geometry_mode(0u, (uint32_t) (G_SHADE | G_SHADING_SMOOTH));

	// create a model matrix, with proper 2d coordinates (0,0 topleft)
	CMtxF__Scale(mfPause, 1, -1, 1);
	CMtxF__PostMultTranslate(mfPause, 0, SCREEN_HT, 0);

	CMtxF__ToMtx(mfPause, mPause);
	/* ★ NOT GATED (both arms, `TUROK_GBI_DL=0` too): the two matrix loads are the bar's MVP
	 * AUTHORITY, not an emit — any future native bar replays under the interpreter's LIVE MP, so
	 * gating these would put every bar under whatever projection the world left behind. Same
	 * hazard as map.c's PROJECTION load and particle.c's orientation matrix
	 * (findings/p5-the-gbi-delete-is-a-compile-time-gate-and-one-file-proves-the-method.md §7/§6). */
	TUROK_MATRIX(ppDLP, &mtx_pause, G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH);
	TUROK_MATRIX(ppDLP, &mPause, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);

	polyvertex = 0 ;
}

/* ★★ P5 (iter 312, superseding the iter-292 note that stood here) — THE BLOCKER WAS THE GOLDEN
 * SCENE, NOT THE TRANSPORT. `CPause__DrawBar` emits 3 columns x 6 `gSP2Triangles` of `G_CC_SHADE`
 * under the pause ortho and stays on the GBI path in BOTH arms, so gating its emit under
 * `TUROK_GBI_DL` would delete visible pixels if the bar owns any — the one mistake the P5 series
 * exists to prevent (findings/p5-the-gbi-delete-is-a-compile-time-gate-and-one-file-proves-the-
 * method.md §8).
 *
 * MEASURED THIS TURN, and it retracts the iter-292 INFERENCE (not its observation): the `pause`
 * golden scene captured frame 90 with `TUROK_FAKEINPUT=9`, and that frame is BYTE-IDENTICAL
 * (mae 0.0000, 0 differing pixels) to the same frame with NO fake input at all — i.e. the pause
 * overlay was not up yet, so the scene has been a plain world frame wearing a pause label. Both
 * arms therefore agreed about a frame with no bar in it, which is why a staged-then-deleted bar
 * "changed nothing": nothing could have changed. Capture frame 200 instead and the menu IS there
 * (mae 15.83 / 42.2 % of pixels differ from the no-input frame), and on THAT frame the bar owns
 * real pixels: forcing its vertex alpha from 0 to 255 (`TUROK_BARALPHA`) moves mae 0.81 /
 * bad_pct 2.33 %.
 *
 * ⇒ the iter-292 stage (TGFX_PRIM_TRIS, pixel-space verts, replay under the interpreter's live MP)
 * was never falsified; the question "does the marker replay" is still OPEN and now measurable on a
 * scene that contains the draw. Do that before gating: `TUROK_BARLOG=1` prints the bar's rect per
 * emit, `TUROK_BARALPHA=255` is the "does this draw own pixels" lever, and the scene table's
 * `pause` row is now frame 200 / max 300 (tools/golden_capture.sh).
 * (vault: 30-architecture/patterns/a-byte-identical-pair-falsifies-nothing-unless-the-arms-render-
 * differently.md + docs/gbi-free/findings/the-golden-map-scene-does-not-contain-the-map.md) */

void CPause__DrawBar(Gfx **ppDLP, float x, float y, float w, float h, float a)
{
	Vtx 			*vtxs ;
	float			fade ;
	float			h1, h2 ;
	float			r1, g1, b1 ;
	float			r2, g2, b2 ;
	float			r1a, g1a, b1a ;
	float			r1b, g1b, b1b ;
	int			vertex,
					i;
	float			blend, t1, t2 ;

	vtxs = pause_vtxs[even_odd];
	vertex = polyvertex ;

	fade = w/3 ;			// xoffset for fading alpha

	h1 = (h/3) ;			// yoffsets for fading alphas
	h2 = h-(h/3) ;

	BarTimer += .06 * frame_increment ;
	if (BarTimer >2)
		BarTimer -= 2 ;

	if (BarTimer >1)
		blend = 2-BarTimer ;
	else
		blend = BarTimer ;

	r1 = BlendFLOAT(blend, 128, 128/2) ;
	g1 = BlendFLOAT(blend, 80, 80/2) ;
	b1 = BlendFLOAT(blend, 80, 80/2) ;
	r2 = BlendFLOAT(blend, 128, 128/2) ;
	g2 = BlendFLOAT(blend, 128, 128/2) ;
	b2 = BlendFLOAT(blend, 60, 60/2) ;

	t1 = h1/h ;
	t2 = h2/h ;
	r1a = BlendFLOAT(t1, r1, r2) ;
	g1a = BlendFLOAT(t1, g1, g2) ;
	b1a = BlendFLOAT(t1, b1, b2) ;
	r1b = BlendFLOAT(t2, r1, r2) ;
	g1b = BlendFLOAT(t2, g1, g2) ;
	b1b = BlendFLOAT(t2, b1, b2) ;


	// top left
	vtxs[polyvertex].v.ob[0] = x ;
	vtxs[polyvertex].v.ob[1] = y ;
	vtxs[polyvertex].v.cn[0] = r1 ;
	vtxs[polyvertex].v.cn[1] = g1 ;
	vtxs[polyvertex].v.cn[2] = b1 ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// top mid left
	vtxs[polyvertex].v.ob[0] = x+fade ;
	vtxs[polyvertex].v.ob[1] = y ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT(fade/w, r1, r2) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT(fade/w, g1, g2) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT(fade/w, b1, b2) ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// top mid right
	vtxs[polyvertex].v.ob[0] = x+w-fade ;
	vtxs[polyvertex].v.ob[1] = y ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT((w-fade)/w, r1, r2) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT((w-fade)/w, g1, g2) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT((w-fade)/w, b1, b2) ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// top right
	vtxs[polyvertex].v.ob[0] = x+w ;
	vtxs[polyvertex].v.ob[1] = y ;
	vtxs[polyvertex].v.cn[0] = r2 ;
	vtxs[polyvertex].v.cn[1] = b2 ;
	vtxs[polyvertex].v.cn[2] = g2 ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 


	
	// top2 left
	vtxs[polyvertex].v.ob[0] = x ;
	vtxs[polyvertex].v.ob[1] = y+h1 ;
	vtxs[polyvertex].v.cn[0] = r1a ;
	vtxs[polyvertex].v.cn[1] = g1a ;
	vtxs[polyvertex].v.cn[2] = b1a ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// top2 mid left
	vtxs[polyvertex].v.ob[0] = x+fade ;
	vtxs[polyvertex].v.ob[1] = y+h1 ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT(fade/w, r1a, r1b) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT(fade/w, g1a, g1b) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT(fade/w, b1a, b1b) ;
	vtxs[polyvertex].v.cn[3] = 255 *a;
	polyvertex++ ; 

	// top2 mid right
	vtxs[polyvertex].v.ob[0] = x+w-fade ;
	vtxs[polyvertex].v.ob[1] = y+h1 ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT((w-fade)/w, r1a, r1b) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT((w-fade)/w, g1a, g1b) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT((w-fade)/w, b1a, b1b) ;
	vtxs[polyvertex].v.cn[3] = 255 *a;
	polyvertex++ ; 

	// top2 right
	vtxs[polyvertex].v.ob[0] = x+w ;
	vtxs[polyvertex].v.ob[1] = y+h1 ;
	vtxs[polyvertex].v.cn[0] = r1b ;
	vtxs[polyvertex].v.cn[1] = b1b ;
	vtxs[polyvertex].v.cn[2] = g1b ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 


	// top3 left
	vtxs[polyvertex].v.ob[0] = x ;
	vtxs[polyvertex].v.ob[1] = y+h2 ;
	vtxs[polyvertex].v.cn[0] = r1b ;
	vtxs[polyvertex].v.cn[1] = g1b ;
	vtxs[polyvertex].v.cn[2] = b1b ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// top3 mid left
	vtxs[polyvertex].v.ob[0] = x+fade ;
	vtxs[polyvertex].v.ob[1] = y+h2 ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT(fade/w, r1b, r1a) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT(fade/w, g1b, g1a) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT(fade/w, b1b, b1a) ;
	vtxs[polyvertex].v.cn[3] = 255 *a;
	polyvertex++ ; 

	// top3 mid right
	vtxs[polyvertex].v.ob[0] = x+w-fade ;
	vtxs[polyvertex].v.ob[1] = y+h2 ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT((w-fade)/w, r1b, r1a) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT((w-fade)/w, g1b, g1a) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT((w-fade)/w, b1b, b1a) ;
	vtxs[polyvertex].v.cn[3] = 255 *a;
	polyvertex++ ; 

	// top3 right
	vtxs[polyvertex].v.ob[0] = x+w ;
	vtxs[polyvertex].v.ob[1] = y+h2 ;
	vtxs[polyvertex].v.cn[0] = r1a ;
	vtxs[polyvertex].v.cn[1] = b1a ;
	vtxs[polyvertex].v.cn[2] = g1a ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 


	// bottom left
	vtxs[polyvertex].v.ob[0] = x ;
	vtxs[polyvertex].v.ob[1] = y+h ;
	vtxs[polyvertex].v.cn[0] = r2 ;
	vtxs[polyvertex].v.cn[1] = g2 ;
	vtxs[polyvertex].v.cn[2] = b2 ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// bottom mid left
	vtxs[polyvertex].v.ob[0] = x+fade ;
	vtxs[polyvertex].v.ob[1] = y+h ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT(fade/w, r2, r1) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT(fade/w, g2, b1) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT(fade/w, b2, g1) ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// bottom mid right
	vtxs[polyvertex].v.ob[0] = x+w-fade ;
	vtxs[polyvertex].v.ob[1] = y+h ;
	vtxs[polyvertex].v.cn[0] = BlendFLOAT((w-fade)/w, r2, r1) ;
	vtxs[polyvertex].v.cn[1] = BlendFLOAT((w-fade)/w, g2, g1) ;
	vtxs[polyvertex].v.cn[2] = BlendFLOAT((w-fade)/w, b2, b1) ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

	// bottom right
	vtxs[polyvertex].v.ob[0] = x+w ;
	vtxs[polyvertex].v.ob[1] = y+h ;
	vtxs[polyvertex].v.cn[0] = r1 ;
	vtxs[polyvertex].v.cn[1] = g1 ;
	vtxs[polyvertex].v.cn[2] = b1 ;
	vtxs[polyvertex].v.cn[3] = 0 ;
	polyvertex++ ; 

#ifdef PLATFORM_PORT
	/* ★ P5 SCENE-OWNERSHIP PROBES (iter 312) — both default OFF, capture-only.
	 * `TUROK_BARALPHA=<0..255>` overwrites the bar's vertex alpha. Every vertex written above sets
	 * `cn[3] = 0` and the bar's render mode (G_RM_XLU_SURF, set by a DIRECT gDPSetRenderMode in
	 * CPause__InitPolygon) blends with the input alpha, so alpha 0 should paint nothing. Forcing it
	 * to 255 is the one-line answer to "does this draw own any pixels in this scene"
	 * (vault: 30-architecture/patterns/a-byte-identical-pair-falsifies-nothing-unless-the-arms-render-
	 * differently.md). MEASURED at capture frame 200 (the pose the `pause` golden scene now uses):
	 * mae 0.81 / bad_pct 2.33 % vs the alpha-0 frame — the bar is real and owns pixels. At the old
	 * frame 90 the same lever is byte-identical — because that frame contains no pause overlay at
	 * all (findings/the-pause-golden-scene-was-a-world-frame.md).
	 * `TUROK_BARLOG=1` prints the bar's rect + vertex alpha per emit, and — the datum iter 292 could
	 * not get on a bar-less frame — how many emits there are. */
	{
		extern char *getenv(const char *) ;
		extern int atoi(const char *) ;
		extern int fprintf(void *, const char *, ...) ;
		extern void *stderr ;
		static int s_pb = -1 ;
		if (s_pb < 0) s_pb = getenv("TUROK_BARLOG") ? 1 : 0 ;
		{
			const char *ba = getenv("TUROK_BARALPHA") ;
			if (ba)
			{
				int av = atoi(ba) ;
				int k ;
				for (k = 0; k < polyvertex; k++)
					vtxs[k].v.cn[3] = av ;
			}
		}
		if (s_pb)
			fprintf(stderr, "[pausebar] poly=%d v0=(%.1f,%.1f) v7=(%.1f,%.1f) rect=(%.1f,%.1f %.1fx%.1f) a=%.2f\n",
				(int) polyvertex, (double) vtxs[0].v.ob[0], (double) vtxs[0].v.ob[1],
				(double) vtxs[7].v.ob[0], (double) vtxs[7].v.ob[1],
				(double) x, (double) y, (double) w, (double) h, (double) a) ;
	}
#endif
	/* ★ P5 (iter 313) — the bar's native transport: stage the SAME 18 triangles through
	 * TGFX_PRIM_TRIS (the S8/S9 particle transport) and replay them at a NOOP marker emitted in
	 * the gSPVertex slot. Positions ride the pause MODEL matrix (mPause, loaded ungated by
	 * CPause__InitPolygon) and are replayed under the interpreter's LIVE MP — which at this point
	 * in the DL IS the pause ortho — so no new HAL primitive is needed. The material NAMES its
	 * state literally (`TGFX_CC_SHADE`: rgb+a from the per-vertex cn; `TGFX_RM_XLU_SURF`: the exact
	 * mode CPause__InitPolygon sets with a DIRECT gDPSetRenderMode, which never goes through
	 * CGeometry__SetRenderMode, so `current_render_mode` is stale here and must not be copied).
	 * The gate is S10 (2-D / menus). If the stage declines (no native backend) the GBI emit below
	 * is the fallback, exactly as every other converted file does. */
#ifdef PLATFORM_PORT
	{
		static const unsigned char barTris[18][3] =
		{
			{0,1,4},{1,5,4}, {1,2,5},{2,6,5}, {2,3,6},{3,7,6},
			{4,5,8},{5,9,8}, {5,6,9},{6,10,9}, {6,7,10},{7,11,10},
			{8,9,12},{9,13,12}, {9,10,13},{10,14,13}, {10,11,14},{11,15,14}
		} ;
		static int s_pb_nat = -1 ;
		uint32_t pidx = 0 ;

		if (s_pb_nat < 0)
			s_pb_nat = 1 ;
		/* Capture-only control for the A/B (the vault's "a byte-identical pair falsifies nothing"
		 * rule): force the bar back onto its GBI emit on the SAME native arm, so `all` vs
		 * `all + TUROK_PAUSEBAR_GBI=1` isolates exactly this draw's contribution. Default off. */
		{
			extern char *getenv(const char *) ;
			if (getenv("TUROK_PAUSEBAR_GBI")) s_pb_nat = 0 ;
		}

		if (s_pb_nat)
		{
			TGfxVtxDyn		dv[54] ;
			TGfxMaterial	pmat ;
			int				t, k ;

			for (t = 0; t < 18; t++)
				for (k = 0; k < 3; k++)
				{
					Vtx			*vs = &vtxs[vertex + barTris[t][k]] ;
					TGfxVtxDyn	*pd = &dv[t*3 + k] ;

					pd->x = (float) vs->v.ob[0] ;
					pd->y = (float) vs->v.ob[1] ;
					pd->z = (float) vs->v.ob[2] ;
					pd->u = 0.0f ;
					pd->v = 0.0f ;
					pd->rgba[0] = vs->v.cn[0] ;
					pd->rgba[1] = vs->v.cn[1] ;
					pd->rgba[2] = vs->v.cn[2] ;
					pd->rgba[3] = vs->v.cn[3] ;
				}

			pmat.key.combine = (uint16_t) TGFX_CC_SHADE ;
			pmat.key.render  = (uint16_t) TGFX_RM_XLU_SURF ;
			pmat.key.flags   = 0 ;
			pmat.tex         = TGFX_NULL ;
			pmat.tex1        = TGFX_NULL ;
			pmat.prim[0] = pmat.prim[1] = pmat.prim[2] = pmat.prim[3] = 255 ;
			pmat.env[0]  = pmat.env[1]  = pmat.env[2]  = pmat.env[3]  = 255 ;
			pmat.prim_lod    = 128 ;
			pmat.tex_scale_s = 1.0f ;
			pmat.tex_scale_t = 1.0f ;
			pmat.tex_q_s     = 0.0f ;
			pmat.tex_q_t     = 0.0f ;

			/* T5: the bar OWNS its draw state. The frame base supplies only the mirrored
			 * fields (fog colour/mul/offset, aspect triple, depth source); everything else
			 * comes from CPause__InitPolygon's own state ops (:1641-1644), decoded here. */
			TGfxDrawState	ds = *tgfx_drawstate_get_frame();

			/* df/du/dc/zm: the render mode InitPolygon emitted at :1642 — a RAW walk feed of
			 * G_RM_XLU_SURF|G_RM_XLU_SURF2. Nothing between it and this stage emits a render
			 * mode (DrawBar's body is vertex math + env probes) and both call sites pair
			 * InitPolygon/DrawBar adjacently (:2101-2102, :2168-2169), so that word is live
			 * here. XLU_SURF: no fog blend, no Z compare, no Z update, ZMODE_OPA. */
			tgfx_drawstate_apply_rendermode(&ds, (uint32_t) (G_RM_XLU_SURF | G_RM_XLU_SURF2));
			/* cy2: InitPolygon's own cycle feed (:1641) is G_CYC_1CYCLE (raw index 0) -> 0. */
			ds.cy2 = 0;
			/* dt: gfx_compute_depth_state at cycle 0 (gate passes) with the live G_ZBUFFER bit
			 * and the frame's depth source — the bar emits neither. */
			ds.dt = (tgfx_drawstate_last_zbuf() || ds.dsp) ? 1 : 0;
			/* gf: InitPolygon CLEARS G_FOG (:1643) and re-sets only SHADE|SHADING_SMOOTH
			 * (:1644), so the bar never fogs — gf=0, NOT the frame base's fog-gate value. */
			ds.gf = 0;

			pidx = tgfx_native_stage_dyn_state(dv, 54, &pmat, TGFX_PRIM_TRIS, &ds) ;
			{
				extern char *getenv(const char *) ;
				if (getenv("TUROK_PAUSEBARLOG"))
				{
					extern int fprintf(void *, const char *, ...) ;
					extern void *stderr ;
					fprintf(stderr, "[pausebar] native stage idx=%u nv=54 rect=(%.1f,%.1f %.1fx%.1f)\n",
					        (unsigned) pidx, (double) x, (double) y, (double) w, (double) h) ;
				}
			}
		}
		if (pidx != 0)
		{
		}
		else
#endif
	{
	}
#ifdef PLATFORM_PORT
	}
#endif
}


void CPause__Draw(CPause *pThis, Gfx **ppDLP)
{
	int			i,
					yStart,
					PAUSE_HEIGHT,
					PAUSE_Y,
					TITLE_HEIGHT,
					TITLE_Y;

	// update fade status
	switch (pThis->m_Mode)
	{
		case PAUSE_FADEUP:
			pThis->m_Alpha += .2 * frame_increment ;
			if (pThis->m_Alpha >= 1.0)
			{
				pThis->m_Alpha = 1.0 ;
				pThis->m_Mode = PAUSE_NORMAL ;
			}
			break ;

		case PAUSE_FADEDOWN:
			pThis->m_Alpha -= .2 * frame_increment ;
			if (pThis->m_Alpha <= 0.0)
			{
				pThis->m_Alpha = 0.0 ;
				if (GetApp()->m_bPause == FALSE)
				{
					if ((GetApp()->m_bRequestor == FALSE) && (GetApp()->m_bSave == FALSE))
						pThis->m_Mode = PAUSE_NULL ;
				}
				else
					pThis->m_Mode = PAUSE_NORMAL ;
			}
			break ;
	}


	if (pThis->m_Alpha != 0.0)
	{
		// TITLE OPTIONS
		if (GetApp()->m_Mode == MODE_TITLE)
		{
			TITLE_HEIGHT = CPause__GetTitleOptionAmt(pThis);
			TITLE_HEIGHT *= TITLEMENU_SPACING ;
			TITLE_HEIGHT += TITLEMENU_Y*2;
			TITLE_Y = (178 - (TITLE_HEIGHT/2));

			// prepare to draw boxes
			COnScreen__InitBoxDraw(ppDLP) ;
			COnScreen__DrawHilightBox(ppDLP,
									 TITLE_X, TITLE_Y,
									 TITLE_X+TITLE_WIDTH, TITLE_Y+TITLE_HEIGHT,
									 1, FALSE,
									 0,0,0, 150 * pThis->m_Alpha) ;


			// draw polygon selection bar
			CPause__InitPolygon(ppDLP) ;
			CPause__DrawBar(ppDLP, TITLE_X+8, TITLE_Y+TITLEMENU_Y+(pThis->m_RealSelection*TITLEMENU_SPACING),
								TITLE_WIDTH-16, TITLEMENU_SPACING, pThis->m_Alpha) ;


			switch (GetApp()->m_Difficulty)
			{
				case EASY:
					title_text[TITLE_DIFFICULTY] = text_difficulty_easy ;
					break ;
				case MEDIUM:
					title_text[TITLE_DIFFICULTY] = text_difficulty_normal ;
					break ;
				case HARD:
					title_text[TITLE_DIFFICULTY] = text_difficulty_hard ;
					break ;
			}


			// draw each option
			COnScreen__InitFontDraw(ppDLP) ;
			COnScreen__SetFontScale(1.0, 0.8) ;
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;

			// display version number

			yStart = TITLE_Y + TITLEMENU_Y;

			for (i=0; i<TITLE_END_SELECTION; i++)
			{
				if (title_menu_items[i])
				{
					// set selected item brighter
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25,47*1.25) ;

					COnScreen__DrawText(ppDLP, title_text[i], 320/2, yStart, (int)(255 * pThis->m_Alpha), TRUE, TRUE);
					yStart += TITLEMENU_SPACING;

					// set back to normal color
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
				}
			}
		}
		// GAME PAUSE
		else
		{
			PAUSE_HEIGHT = CPause__GetPauseOptionAmt(pThis) ;
			PAUSE_HEIGHT *= PAUSEMENU_SPACING ;
			PAUSE_HEIGHT += PAUSEMENU_Y ;
			PAUSE_HEIGHT += 6 ;
			PAUSE_Y = ((240/2) - (PAUSE_HEIGHT/2)) ;

			// prepare to draw boxes
			COnScreen__InitBoxDraw(ppDLP) ;
			COnScreen__DrawHilightBox(ppDLP,
									 PAUSE_X, PAUSE_Y,
									 PAUSE_X+PAUSE_WIDTH, PAUSE_Y+PAUSE_HEIGHT,
									 1, FALSE,
									 0,0,0, 150 * pThis->m_Alpha) ;

			// draw polygon selection bar
			CPause__InitPolygon(ppDLP) ;
			CPause__DrawBar(ppDLP, PAUSE_X+8, PAUSE_Y+PAUSEMENU_Y+(pThis->m_RealSelection*PAUSEMENU_SPACING),
						PAUSE_WIDTH-16, PAUSEMENU_SPACING, pThis->m_Alpha) ;


			// draw heading
			COnScreen__Init16BitDraw(ppDLP, (int)(255 * pThis->m_Alpha)) ;
			// ★ m_Width is a BIG-ENDIAN C16BitGraphic header field — read RAW here it byte-swaps to garbage on
			// the LE host, so the heading centred way off the box (PC + 3DS). Swap it like onscrn.c's own reads.
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)PauseOverlay,
												320/2 - (ONSCRN_SW16(((C16BitGraphic *)PauseOverlay)->m_Width)/2), PAUSE_Y+8) ;


			// draw each option
			COnScreen__InitFontDraw(ppDLP) ;
			COnScreen__SetFontScale(1.0, 1.0) ;
			COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
			yStart = PAUSE_Y + PAUSEMENU_Y;

			for (i=0; i<PAUSE_END_SELECTION; i++)
			{
				if (pause_menu_items[i])
				{
					// set selected item brighter
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25,47*1.25) ; // default colors (from onscrn.cpp)

					COnScreen__DrawText(ppDLP, pause_text[i], 320/2, yStart, (int)(255 * pThis->m_Alpha), TRUE, TRUE);
					yStart += PAUSEMENU_SPACING;

					// set back to normal color
					if (i == pThis->m_Selection)
						COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
				}
			}
		}
	}
	// only draw other screens when this has faded away...
		if (GetApp()->m_bLoad)
			CLoad__Draw(&GetApp()->m_Load, ppDLP) ;

		if (GetApp()->m_bSave)
			CSave__Draw(&GetApp()->m_Save, ppDLP) ;

		if (GetApp()->m_bOptions)
			COptions__Draw(&GetApp()->m_Options, ppDLP) ;

		if (GetApp()->m_bKeys)
			CKeys__Draw(&GetApp()->m_Keys, ppDLP) ;

		if (GetApp()->m_bCheat)
			CCheat__Draw(&GetApp()->m_Cheat, ppDLP) ;

		if (GetApp()->m_bCheatCode)
			CCheatCode__Draw(&GetApp()->m_CheatCode, ppDLP) ;

		if (GetApp()->m_bGiveCheatCode)
			CGiveCheatCode__Draw(&GetApp()->m_GiveCheatCode, ppDLP) ;

		if (GetApp()->m_bGInst)
			CGInst__Draw(&GetApp()->m_GInst, ppDLP) ;

	if (GetApp()->m_bRequestor)
		CRequestor__Draw(&GetApp()->m_Requestor, ppDLP) ;

	if (GetApp()->m_bMessageBox)
		CMessageBox__Draw(&GetApp()->m_MessageBox, ppDLP) ;


}


