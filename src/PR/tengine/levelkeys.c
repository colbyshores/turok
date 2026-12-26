// levelkeys.c: the level key panel of the pause menu (levelkeys.h).

#include "cppu64.h"
#include "tengine.h"
#include "tmove.h"
#include "gfx16bit.h"

static char	text_exit[] = {"exit"};
static char	text_levelicons[] = {"level icons"};

/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// Position and dimentions of keys screen
#define KEYS_WIDTH	(220)
#define KEYS_HEIGHT	(210)
#define KEYS_X			((320/2) - (KEYS_WIDTH/2))
#define KEYS_Y			((240/2) - (KEYS_HEIGHT/2))


// Position of menu selection
#define KEYSMENU_Y 			(KEYS_Y + KEYS_HEIGHT - 20)

char *keyoptions[]=
{
	text_exit
} ;

/////////////////////////////////////////////////////////////////////////////
// Functions
/////////////////////////////////////////////////////////////////////////////

void CKeys__Construct(CKeys *pThis)
{
	if (pThis->m_Mode == KEYS_NULL)
		pThis->m_Alpha = 0 ;

	pThis->m_Mode = KEYS_FADEUP ;

	pThis->b_Active = TRUE ;
}


//------------------------------------------------------------------------
// Update selection on keys screen
//------------------------------------------------------------------------
s32 CKeys__Update(CKeys *pThis)
{
	INT32				ReturnValue = -1 ;

	// check for start button on current item
	if (CTControl__IsUseMenu(pCTControl))
	{
		pThis->m_Mode = KEYS_FADEDOWN ;
		ReturnValue = 0 ;
	}

	return ReturnValue ;
}


//------------------------------------------------------------------------
// Draw keys screen information
//------------------------------------------------------------------------

typedef	struct	s_LevelKey
{
	C16BitGraphic	*Graphic ;
	int				*Variable ;
	int				Bit ;
} t_LevelKey ;


t_LevelKey	Level1Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		0},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			0},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			1},
	{(C16BitGraphic *)Key2Overlay,			&CTurokMovement.Level2Keys,			2},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			0},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			1},
	{(C16BitGraphic *)Key3Overlay,			&CTurokMovement.Level3Keys,			2},
	{0}
} ;

t_LevelKey	Level2Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		1},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			0},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			1},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			2},
	{0}
} ;

t_LevelKey	Level3Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		2},
	{(C16BitGraphic *)Key4Overlay,			&CTurokMovement.Level4Keys,			2},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			0},
	{(C16BitGraphic *)Key5Overlay,			&CTurokMovement.Level5Keys,			1},
	{0}
} ;

t_LevelKey	Level4Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		3},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			0},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			1},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			0},
	{0}
} ;

t_LevelKey	Level5Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		4},
	{(C16BitGraphic *)Key6Overlay,			&CTurokMovement.Level6Keys,			2},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			1},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			2},
	{0}
} ;

t_LevelKey	Level6Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		5},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			0},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			1},
	{(C16BitGraphic *)Key7Overlay,			&CTurokMovement.Level7Keys,			2},
	{0}
} ;

t_LevelKey	Level7Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		6},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			3},
	{(C16BitGraphic *)Key8Overlay,			&CTurokMovement.Level8Keys,			4},
	{0}
} ;

t_LevelKey	Level8Keys[] =
{
	{(C16BitGraphic *)ChronoOverlay,			&CTurokMovement.ChronoSceptorPieces,		7},
	{0}
} ;


void DrawLevelKeys(CKeys *pThis, t_LevelKey *Array, int y)
{
	float		x ;
	int		i ;

	COnScreen__Init16BitDraw(255 * pThis->m_Alpha) ;

	i = 0 ; 
	while (Array->Graphic != 0)
	{
		if (i==0)
			x = KEYS_X + 60 ;
		else
			x = KEYS_X + 68 + (i*20) ;

		/* locked or unlocked: the icon's tint */
		if (*Array->Variable & (1<<Array->Bit))
			COnScreen__Set16BitEnv(255, 255, 255, (int) (255*pThis->m_Alpha)) ;
		else
			COnScreen__Set16BitEnv(55, 55, 255, (int) (200*pThis->m_Alpha)) ;

		COnScreen__Draw16BitGraphic(Array->Graphic,
											x, y) ;

		i++ ;
		Array++ ;
	}
}


void CKeys__Draw(CKeys *pThis)
{
	int		i, y ;
	char		buffer[8] ;

	// update fade status
	switch (pThis->m_Mode)
	{
		case KEYS_FADEUP:
			pThis->m_Alpha += .2 * frame_increment ;
			if (pThis->m_Alpha >= 1.0)
			{
				pThis->m_Alpha = 1.0 ;
				pThis->m_Mode = KEYS_NORMAL ;
			}
			break ;

		case KEYS_FADEDOWN:
			pThis->m_Alpha -= .2 * frame_increment ;
			if (pThis->m_Alpha <= 0.0)
			{
				pThis->m_Alpha = 0.0 ;
				pThis->m_Mode = KEYS_NULL ;
				if (pThis->b_Active == FALSE)
					GetApp()->m_bKeys = FALSE ;
			}
			break ;
	}

	if (pThis->m_Alpha)
	{
		// prepare to draw boxes
		COnScreen__InitBoxDraw() ;

		COnScreen__DrawHilightBox(KEYS_X, KEYS_Y,
						 KEYS_X+KEYS_WIDTH, KEYS_Y+KEYS_HEIGHT,
						 1, FALSE,
						 0,0,0, 150 * pThis->m_Alpha) ;


		// draw polygon selection bar
		y = KEYSMENU_Y ;
		CPause__InitPolygon() ;
		CPause__DrawBar(KEYS_X+8, y-1,
					KEYS_WIDTH-16, 18, pThis->m_Alpha) ;


		// draw icons
		DrawLevelKeys(pThis, Level1Keys, KEYS_Y+24+(20*0)) ;
		DrawLevelKeys(pThis, Level2Keys, KEYS_Y+24+(20*1)) ;
		DrawLevelKeys(pThis, Level3Keys, KEYS_Y+24+(20*2)) ;
		DrawLevelKeys(pThis, Level4Keys, KEYS_Y+24+(20*3)) ;
		DrawLevelKeys(pThis, Level5Keys, KEYS_Y+24+(20*4)) ;
		DrawLevelKeys(pThis, Level6Keys, KEYS_Y+24+(20*5)) ;
		DrawLevelKeys(pThis, Level7Keys, KEYS_Y+24+(20*6)) ;
		DrawLevelKeys(pThis, Level8Keys, KEYS_Y+24+(20*7)) ;
		
		//-----------------------------------------------
		// draw text
		//-----------------------------------------------
		COnScreen__InitFontDraw() ;

		// write headings
		COnScreen__SetFontColor(50,255,50, 255,255,50) ;
		COnScreen__DrawText(text_levelicons,
								  320/2, KEYS_Y+4,
								  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

		// write level numbers
		COnScreen__PrepareLargeFont() ;
		for (i=0; i<8; i++)
		{
			sprintf(buffer, "%d", i+1) ;
			COnScreen__DrawText(buffer,
									  KEYS_X+32, KEYS_Y+24+(i*20),
									  (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		}


		// draw each option
		COnScreen__SetRowColor(TRUE) ;
		y = KEYSMENU_Y ;
		for (i=0; i<KEYS_END_SELECTION; i++)
		{
			COnScreen__DrawText(keyoptions[i],
									  320/2, KEYSMENU_Y,
									  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;

		}

	}
}
