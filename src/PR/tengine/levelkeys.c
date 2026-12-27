// levelkeys.c: the level key panel of the pause menu (levelkeys.h).

#include "cppu64.h"
#include "tengine.h"
#include "tmove.h"
#include "gfx16bit.h"

static char	text_exit[] = {"exit"};
static char	text_levelicons[] = {"level icons"};

// Position and dimensions of keys screen
#define KEYS_WIDTH	(220)
#define KEYS_HEIGHT	(210)
#define KEYS_X			((320/2) - (KEYS_WIDTH/2))
#define KEYS_Y			((240/2) - (KEYS_HEIGHT/2))


#define KEYS_LEVELS		(8)
#define KEYS_ROW_Y(level)	(KEYS_Y + 24 + (level)*20)

// Position of menu selection
#define KEYSMENU_Y 			(KEYS_Y + KEYS_HEIGHT - 20)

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

typedef struct s_LevelKey
{
	void	*Graphic ;		/* the icon; NULL ends a row */
	int	*Variable ;		/* held if this bit of the variable is set */
	int	Bit ;
} t_LevelKey ;

#define CHRONO(bit)		{ChronoOverlay, &CTurokMovement.ChronoSceptorPieces, bit}
#define KEY(level, bit)	{Key##level##Overlay, &CTurokMovement.Level##level##Keys, bit}

/* What is hidden in each level: a piece of the Chronoscepter, and keys to other levels. */
static const t_LevelKey	LevelKeys[KEYS_LEVELS][8] =
{
	{CHRONO(0), KEY(2, 0), KEY(2, 1), KEY(2, 2), KEY(3, 0), KEY(3, 1), KEY(3, 2)},
	{CHRONO(1), KEY(4, 0), KEY(4, 1), KEY(5, 2)},
	{CHRONO(2), KEY(4, 2), KEY(5, 0), KEY(5, 1)},
	{CHRONO(3), KEY(6, 0), KEY(6, 1), KEY(8, 0)},
	{CHRONO(4), KEY(6, 2), KEY(8, 1), KEY(8, 2)},
	{CHRONO(5), KEY(7, 0), KEY(7, 1), KEY(7, 2)},
	{CHRONO(6), KEY(8, 3), KEY(8, 4)},
	{CHRONO(7)}
} ;

static void DrawLevelKeys(CKeys *pThis, const t_LevelKey *pKey, int y)
{
	int	x = KEYS_X + 60 ;
	int	i ;

	COnScreen__Init16BitDraw(255 * pThis->m_Alpha) ;

	for (i=0; pKey[i].Graphic; i++)
	{
		/* held or not: the icon's tint */
		if (*pKey[i].Variable & (1<<pKey[i].Bit))
			COnScreen__Set16BitEnv(255, 255, 255, (int) (255*pThis->m_Alpha)) ;
		else
			COnScreen__Set16BitEnv(55, 55, 255, (int) (200*pThis->m_Alpha)) ;

		COnScreen__Draw16BitGraphic((C16BitGraphic *)pKey[i].Graphic, x, y) ;
		x = KEYS_X + 68 + (i+1)*20 ;		/* the keys stand a little apart from the Chronoscepter's piece */
	}
}


void CKeys__Draw(CKeys *pThis)
{
	int		i ;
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
		CPause__InitPolygon() ;
		CPause__DrawBar(KEYS_X+8, KEYSMENU_Y-1,
					KEYS_WIDTH-16, 18, pThis->m_Alpha) ;


		// draw icons
		for (i=0; i<KEYS_LEVELS; i++)
			DrawLevelKeys(pThis, LevelKeys[i], KEYS_ROW_Y(i)) ;
		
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
		for (i=0; i<KEYS_LEVELS; i++)
		{
			sprintf(buffer, "%d", i+1) ;
			COnScreen__DrawText(buffer,
									  KEYS_X+32, KEYS_ROW_Y(i),
									  (int)(255 * pThis->m_Alpha), FALSE, TRUE) ;
		}


		COnScreen__SetRowColor(TRUE) ;
		COnScreen__DrawText(text_exit,
								  320/2, KEYSMENU_Y,
								  (int)(255 * pThis->m_Alpha), TRUE, TRUE) ;
	}
}
