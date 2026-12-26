// onscrn.cpp
#include "cppu64.h"
#include "tengine.h"
#include "onscrn.h"
#include "tmove.h"
#include "textload.h"
#include "romstruc.h"
#include "boss.h"
#include "pickup.h"
#include "cartdir.h"
#include "sun.h"

#include "gfx16bit.h"
#include "turok_language.h"
#include "turok_fx.h"	/* turok_crosshair_stage */
#include "turok_perf.h"	/* the frame readout's text (COnScreen__DrawPerfReadout) */
#include "turok_hwinstr.h"
#ifdef THREEDS_UPDATER
#include "turok_updater.h"
#endif


/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////

// health position defines
#define	HEALTH_XPOS								(16+32)
#define	HEALTH_YPOS								212
#define	HEALTH_START_YPOS						300

#define	LOWHEALTH_ALERT						15
#define	LOWARMOR_ALERT							5

// lives position defines
#define	LIVES_XPOS								(16)
#define	LIVES_START_XPOS						(LIVES_XPOS-64)
#define	LIVES_YPOS								16
#define	LIVES_TIMER								96

// tokens position defines
#define	TOKENS_XPOS								(320-40)
#define	TOKENS_START_XPOS						(TOKENS_XPOS+64)
#define	TOKENS_YPOS								16
#define	TOKENS_TIMER							96


// air meter position defines  (PORT: m_Width is big-endian in the static blob -> swap)
#define	AIR_XPOS							((320/2)- (ONSCRN_SW16(((C16BitGraphic *)AirBarOverlay)->m_Width)/2))
#define	AIR_YPOS							16

#define	BOSS_XPOS				 		((320/2)- (ONSCRN_SW16(((C16BitGraphic *)BossBarOverlay)->m_Width)/2))
#define	BOSS_YPOS				 		16


// compass position defines


// world position defines

//  on screen weapon defines
#define	ONSCRN_WEAPONSELECTION_TIMER		40		// weapon selection timer before dropping off
#define	ONSCRN_WEAPONICON_SEL_X				29
#define	ONSCRN_WEAPONICON_SEL_Y				32
#define	ONSCRN_WEAPONICON_XOFF				-1//2
#define	ONSCRN_WEAPONICON_YOFF				72


// on screen run / walk defines
#define	RUNWALK_XPOS							240
#define	RUNWALK_YPOS							16
#define	RUNWALK_START_YPOS					-96
#define	ONSCRN_RUNWALKSELECTION_TIMER		30		// run / walk selection timer before dropping off


// numeral size & spacing
#define	ONSCRN_NUMERAL_WIDTH		12
#define	ONSCRN_NUMERAL_SPACER	-3


#if (ONSCRN_NUMERAL_WIDTH & 0x3)
#define ONSCRN_ALIGNEDWIDTH ((ONSCRN_NUMERAL_WIDTH/4*4) + 4)
#else
#define ONSCRN_ALIGNEDWIDTH ONSCRN_NUMERAL_WIDTH
#endif


/////////////////////////////////////////////////////////////////////////////
// Text
/////////////////////////////////////////////////////////////////////////////
// ---------------------- English text ---------------------------
static char	text_low_health[] = {"low health"} ;
static char	text_low_armor[] = {"low armor"} ;


/////////////////////////////////////////////////////////////////////////////
// Data
/////////////////////////////////////////////////////////////////////////////
typedef struct s_WeaponInfo
{
	int	XOff, YOff ;
	void *Icon ;
} t_WeaponInfo ;

// regular ammo icons
static t_WeaponInfo pAmmoIcons[] =
{
	0, 0,  NULL,						// 1 Knife
	0, 0,  NULL,						// 2 Tomahawk
	0, -1, AmmoArrowOverlay,		// 3 TekBow
	4, 0,  AmmoBulletOverlay,		// 4 SemiAutomaticPistol
	0, 0,  AmmoShellOverlay,		// 5 RiotShotgun
	0, 0,  AmmoShellOverlay,		// 6 AutomaticShotgun
	4, 0,  AmmoBulletOverlay,		// 7 AssaultRifle
	0, 0,  AmmoEnergyOverlay,		// 8 MachinGun
	4, -2, AmmoMinigunOverlay,		// 9 MiniGun
	0, 0,  AmmoGrenadeOverlay,		// 10 GrenadeLauncher
	0, 0,  AmmoEnergyOverlay,		// 11 TechWeapon1
	0, -1, AmmoRocketOverlay,		// 12	Rocket Launcher
	0, 0,  AmmoEnergyOverlay,		// 13 Shockwave
	4, 0,  AmmoKamfOverlay,			// 14 TechWeapon2
	0, 0,  AmmoEnergyOverlay,		// 15 Chronoscepter
} ;

// explosive ammo icons
static t_WeaponInfo pExplosiveAmmoIcons[] =
{
	0, 0,  NULL,						// 1 Knife
	0, 0,  NULL,						// 2 Tomahawk
	0, -1, AmmoExpArrowOverlay,	// 3 TekBow
	4, 0,  AmmoBulletOverlay,		// 4 SemiAutomaticPistol
	0, 0,  AmmoExpShellOverlay,	// 5 RiotShotgun
	0, 0,  AmmoExpShellOverlay,  	// 6 AutomaticShotgun
	4, 0,  AmmoBulletOverlay,		// 7 AssaultRifle
	0, 0,  AmmoEnergyOverlay,		// 8 MachinGun
	4, -2, AmmoMinigunOverlay,		// 9 MiniGun
	0, 0,  AmmoGrenadeOverlay,		// 10 GrenadeLauncher
	0, 0,  AmmoEnergyOverlay,		// 11 TechWeapon1
	0, -1, AmmoRocketOverlay,		// 12	Rocket Launcher
	0, 0,	 AmmoEnergyOverlay,		// 13 Shockwave
	4, 0,	 AmmoKamfOverlay,			// 14 TechWeapon2
	0, 0,  AmmoEnergyOverlay,		// 15 Chronoscepter
} ;


static t_WeaponInfo pWeaponIcons[] =
{
	10, 6, KnifeWeapon,			// 1 Knife
	0, 0, KnifeWeapon,			// 2 Tomahawk
	0, 2, TekBowWeapon,			// 3 TekBow
	16, 4, PistolWeapon,			// 4 SemiAutomaticPistol
	0, 4, ShotgunWeapon,			// 5 RiotShotgun
	0, 4, AutoShotgunWeapon,	// 6 AutomaticShotgun
	0, 2, RifleWeapon,			// 7 AssaultRifle
	0, 1, LongHunterWeapon,		// 8 MachinGun
	0, 0, MinigunWeapon,			// 9 MiniGun
	0, 0, GrenadeWeapon,			// 10 GrenadeLauncher
	0, 2, InfantryWeapon,		// 11 TechWeapon1
	0, 1, RocketWeapon,			// 12 Rocket Launcher
	0, 0, ShockWeapon,			// 13 Shockwave
	0, 3, FusionWeapon,			// 14 TechWeapon2
	0, 2, CronosceptorWeapon,		// 15 Chronoscepter
};


// Pointers to digit data
/* 1 = a staged 2-D block samples the nearest texel (the HUD's graphics), 0 = bilinear (text, sun, flares).
 * Whatever the last Init*Draw left behind, as on the N64. */
static int			s_on16_tex_point = 1;

/* The environment colour of the 2-D draws, set by whoever draws next: the tint and the opacity of a 16-bit
 * block (its quad's vertex colour, on16_stage_block), or the top colour of the text. */
static int			s_on16_env[4] = { 255, 255, 255, 255 };

static void on16_env(int r, int g, int b, int a)
{
	s_on16_env[0] = r & 0xff;
	s_on16_env[1] = g & 0xff;
	s_on16_env[2] = b & 0xff;
	s_on16_env[3] = a & 0xff;
}

/* for the level key icons (options.c) */
void COnScreen__Set16BitEnv(int r, int g, int b, int a)
{
	on16_env(r, g, b, a);
}

/* The bottom colour of the text and of the bars: the ramp texture blends from it to the environment colour.
 */
static int			s_on16_prim[3] = { 255, 255, 255 };

static void on16_prim(int r, int g, int b)
{
	s_on16_prim[0] = r & 0xff;
	s_on16_prim[1] = g & 0xff;
	s_on16_prim[2] = b & 0xff;
}

/* The 2-D quad stagers are defined further down, beside the 16-bit block code. */
static int onbox_stage(Gfx **ppDLP, INT32 x1, INT32 y1, INT32 x2, INT32 y2,
							int r, int g, int b, int a);
static int on16_stage(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h);
static int on16_stage_uv(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h, float u1);
static int on16_stage_texrect(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h);
/* The second texture (the ramp) of the next on16_stage_uv, which takes it and clears it. */
static TGfxTex s_on16_tex1 = TGFX_NULL;
static int onfont_tex2(void *tile0, void *tile1, int gw, int gh, TGfxTex *o0, TGfxTex *o1);
/* 16-bit blocks are tinted at draw time: `on16_stage_block` sets this vertex colour
 * immediately before on16_stage and clears it right after; on16_stage_uv puts it on the quad's four
 * verts (white otherwise). See on16_stage_block. */
static int s_on16_shade_on = 0;
static uint8_t s_on16_shade[4];
static int on16_stage_block(Gfx **ppDLP, void *image, void *opacity, int w, int h,
							float x, float y, float sw, float sh);

static void *pNumbers[10]=
{
	Font0,
	Font1,
	Font2,
	Font3,
	Font4,
	Font5,
	Font6,
	Font7,
	Font8,
	Font9,
};

// Pointers to digit data 4bit
static void *pNumbers4Bit[10]=
{
	Font0_4,
	Font1_4,
	Font2_4,
	Font3_4,
	Font4_4,
	Font5_4,
	Font6_4,
	Font7_4,
	Font8_4,
	Font9_4,
};

// Pointers to font data (4bit)
void *pFont[26]=
{
	FontA,
	FontB,
	FontC,
	FontD,
	FontE,
	FontF,
	FontG,
	FontH,
	FontI,
	FontJ,
	FontK,
	FontL,
	FontM,
	FontN,
	FontO,
	FontP,
	FontQ,
	FontR,
	FontS,
	FontT,
	FontU,
	FontV,
	FontW,
	FontX,
	FontY,
	FontZ,
};


int	FontType ;

// Pointers to walk & run mode icons
static void *pRunWalkIcons[2]=
{
	// 0 = walk mode icon
	// 1 = run mode icon
	WalkOverlay,
	RunOverlay
};


// Ammo overlay scripts
DEFINE_OVERLAY_SCRIPT(AmmoInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_SET_POS(20+32+68,240+96)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(AmmoOnOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(20+32+68,192+20,2)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(AmmoDropOffOverlayScript)
	OVERLAY_SCRIPT_ENTRY_DROP_OFF(6)
END_OVERLAY_SCRIPT


// Health overlay scripts
DEFINE_OVERLAY_SCRIPT(HealthInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(HEALTH_XPOS, HEALTH_YPOS, 2)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(SwitchHealthArmourOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(HEALTH_XPOS, HEALTH_YPOS+32, 2)
END_OVERLAY_SCRIPT


// Lives overlay scripts
DEFINE_OVERLAY_SCRIPT(LivesInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_SET_POS(LIVES_START_XPOS, LIVES_YPOS)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(LivesChangeOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(LIVES_XPOS, LIVES_YPOS,2)
	OVERLAY_SCRIPT_ENTRY_WAIT(LIVES_TIMER)
	OVERLAY_SCRIPT_ENTRY_HORZDROP_OFF(-4)
END_OVERLAY_SCRIPT

// Tokens overlay scripts
DEFINE_OVERLAY_SCRIPT(TokensInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_SET_POS(TOKENS_START_XPOS, TOKENS_YPOS)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(TokensChangeOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(TOKENS_XPOS, TOKENS_YPOS,2)
	OVERLAY_SCRIPT_ENTRY_WAIT(TOKENS_TIMER)
	OVERLAY_SCRIPT_ENTRY_HORZDROP_OFF(4)
END_OVERLAY_SCRIPT


// Weapon Selection overlay scripts
DEFINE_OVERLAY_SCRIPT(WeaponInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_SET_POS(ONSCRN_WEAPONICON_SEL_X - 90,24)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(WeaponOnOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(ONSCRN_WEAPONICON_SEL_X,ONSCRN_WEAPONICON_SEL_Y,2)
	OVERLAY_SCRIPT_ENTRY_WAIT(ONSCRN_WEAPONSELECTION_TIMER)
	OVERLAY_SCRIPT_ENTRY_HORZDROP_OFF(-4)
END_OVERLAY_SCRIPT

// Run / Walk Toggle overlay scripts
DEFINE_OVERLAY_SCRIPT(RunWalkInitOverlayScript)
	OVERLAY_SCRIPT_ENTRY_SET_POS(RUNWALK_XPOS, RUNWALK_START_YPOS)
END_OVERLAY_SCRIPT

DEFINE_OVERLAY_SCRIPT(RunWalkOnOverlayScript)
	OVERLAY_SCRIPT_ENTRY_ZOOM(RUNWALK_XPOS, RUNWALK_YPOS, 2)
	OVERLAY_SCRIPT_ENTRY_WAIT(ONSCRN_RUNWALKSELECTION_TIMER)
	OVERLAY_SCRIPT_ENTRY_DROP_OFF(-4)
END_OVERLAY_SCRIPT


CBarrel		WeaponSelectBarrel ;


/////////////////////////////////////////////////////////////////////////////
// Internal Prototypes
/////////////////////////////////////////////////////////////////////////////
void COnScreen__DrawBarGraphic(Gfx **ppDLP, s16 X, s16 Y, float pos, float opacity) ;




void COnScreen__InitFontDraw(Gfx **ppDLP) ;
void COnScreen__DrawFontTexture(Gfx **ppDLP,
										void *pTexture,
										float XPos, float YPos,
										float XScale, float YScale) ;
void COnScreen__WriteText(Gfx **ppDLP, char *String, float nX, float nY, float XScale, float YScale);

/////////////////////////////////////////////////////////////////////////////
// Functions
/////////////////////////////////////////////////////////////////////////////

void COnScreen__Construct(COnScreen *pThis)
{
	// reset vars
	pThis->m_Ammo = 0 ;

	pThis->m_Lives = 0 ;
	pThis->m_Tokens = 0 ;

	pThis->m_Health = 0;
	pThis->m_Armor = 0;
	pThis->m_HealthArmourIcon = ONSCRN_HEALTH_ICON;

	pThis->m_HealthAlert = FALSE ;
	pThis->m_ArmorAlert = FALSE ;

	pThis->m_SelectPosition = 0;
	pThis->m_BarrelDirection = 0;

	pThis->m_WalkRunIcon = ONSCRN_RUN_ICON ;

	pThis->m_FlashDraw = -1;
	pThis->m_FlashTimer = 0.0;


	COverlay__Construct(&pThis->m_AmmoOverlay, 24, 240+96) ;
	COverlay__RunScript(&pThis->m_AmmoOverlay, AmmoInitOverlayScript) ;

	COverlay__Construct(&pThis->m_HealthOverlay, HEALTH_XPOS, HEALTH_START_YPOS) ;
	COverlay__RunScript(&pThis->m_HealthOverlay, HealthInitOverlayScript) ;

	COverlay__Construct(&pThis->m_LivesOverlay, LIVES_START_XPOS, LIVES_YPOS) ;
	COverlay__RunScript(&pThis->m_LivesOverlay, LivesInitOverlayScript) ;
	COverlay__Construct(&pThis->m_TokensOverlay, TOKENS_START_XPOS, TOKENS_YPOS) ;
	COverlay__RunScript(&pThis->m_TokensOverlay, TokensInitOverlayScript) ;


	COverlay__Construct(&pThis->m_WeaponOverlay, -60, 24) ;
	COverlay__RunScript(&pThis->m_WeaponOverlay, WeaponInitOverlayScript) ;
	CBarrel__Construct(&WeaponSelectBarrel, 1,
							0, 0, 0, 48,
							4, 8) ;

	COverlay__Construct(&pThis->m_RunWalkOverlay, RUNWALK_XPOS, RUNWALK_START_YPOS) ;
	COverlay__RunScript(&pThis->m_RunWalkOverlay, RunWalkInitOverlayScript) ;

	COnScreen__Reset(pThis);
}

void COnScreen__Reset(COnScreen *pThis)
{
	pThis->m_AirMode = AIRMODE_NULL ;
	pThis->m_AirOpacity = 0 ;

	// Only reset boss bar if there isn't a boss
	if ((!GetApp()->m_BossLevel) || (!GetApp()->m_pBossActive))
	{
		pThis->m_BossBarMode = BOSSBARMODE_NULL ;
		pThis->m_BossBarOpacity = 0 ;
		pThis->m_pBoss = NULL ;
	}

	COnScreen__InitializeGameText() ;
}

void COnScreen__Update(COnScreen *pThis)
{
	// Update ammo icons movement
	COverlay__Update(&pThis->m_AmmoOverlay) ;

	// Update health icons movement
	COverlay__Update(&pThis->m_HealthOverlay) ;

	// Update lives and tokens icons movement
	COverlay__Update(&pThis->m_LivesOverlay) ;
	COverlay__Update(&pThis->m_TokensOverlay) ;

	// Update weapon icons movement
	COverlay__Update(&pThis->m_WeaponOverlay) ;

	// Update run / walk icon movement
	COverlay__Update(&pThis->m_RunWalkOverlay);
}


//--------------------------------------------------------------------------------------
// The counters: ammo, health or armour, lives. X, Y as the overlays carry them.
//--------------------------------------------------------------------------------------
static void COnScreen__DrawAmmo(COnScreen *pThis, Gfx **ppDLP, float X, float Y)
{
	C16BitGraphic	*Grid ;
	INT32				Offset ;
	int				xoff, yoff ;

	// Calculate 1/2 of pixel width
	if (pThis->m_ExplosiveAmmo)
	{
		Grid = (C16BitGraphic *)(pExplosiveAmmoIcons[pThis->m_SelectPosition].Icon) ;
		xoff = pExplosiveAmmoIcons[pThis->m_SelectPosition].XOff ;
		yoff = pExplosiveAmmoIcons[pThis->m_SelectPosition].YOff ;
	}
	else
	{
		Grid = (C16BitGraphic *)(pAmmoIcons[pThis->m_SelectPosition].Icon) ;
		xoff = pAmmoIcons[pThis->m_SelectPosition].XOff ;

		yoff = pAmmoIcons[pThis->m_SelectPosition].YOff ;
	}

	if (Grid)
	{
		Offset = 32 ;

		// Draw ammo overlay
		COnScreen__Draw16BitGraphic(ppDLP,
											Grid,
											X-Offset+xoff,
											Y-8+yoff) ;

		// display rock piece for numbers
		COnScreen__Draw16BitGraphic(ppDLP,
											(C16BitGraphic *)RokOverlay,
											X-Offset+18,
											Y-8) ;


			// Display ammo numbers
		COnScreen__DrawDigits(ppDLP,
									 pThis->m_Ammo,
									 (int)X-12,
									 (int)Y-4);
	}
}

static void COnScreen__DrawHealth(COnScreen *pThis, Gfx **ppDLP, float X, float Y, BOOL Digits)
{
	const BOOL		bHealth = (pThis->m_HealthArmourIcon == ONSCRN_HEALTH_ICON) ;
	const INT32		Offset = 30 ;

	// Draw health overlay
	COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)(bHealth ? HealthOverlay : ArmourOverlay), X-Offset, Y-8) ;
	// draw rock
	COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)RokOverlay, X-Offset+21, Y-8) ;
	if (Digits)
		COnScreen__DrawDigits(ppDLP, bHealth ? pThis->m_Health : pThis->m_Armor, (int)X-6, (int)Y-4) ;
}

static void COnScreen__DrawLives(COnScreen *pThis, Gfx **ppDLP, float X, float Y)
{
	const int	xoff = X, yoff = Y ;

	// draw icon overlay
	COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)TurokHeadOverlay, xoff, yoff) ;
	// display numbers
	COnScreen__DrawDigits(ppDLP, pThis->m_Lives, xoff+30, yoff+32) ;
}

static BOOL	s_FlashRuns ;		/* COnScreen__Draw ran the low health flash this frame */

/* The counters on the bottom screen (options > display), always up there: one row of 24 pixels along the top, left of the
 * map's buttons, health, lives and ammo each as an icon and a number on the rock, so the map below stays free. Drawn by
 * map.c CEngineApp__DrawBottomScreen when COnScreen__BelowChanged says so. */
#define	BELOW_HEALTH_X	(8+30)
#define	BELOW_LIVES_X	(101)
#define	BELOW_AMMO_X	(190+32)
#define	BELOW_Y			(2+8)
#define	BELOW_HEAD		(0.53f)		/* Turok's head is 28 x 43: as tall as the other icons */
static BOOL	s_BelowDigits ;
static int	s_PerfBelow, s_PerfShown ;	/* the frame stats go there too: this frame's text (0 = none), the picture's */
static void COnScreen__DrawPerfBelow(Gfx **ppDLP) ;

BOOL COnScreen__HudBelow(void)
{
	return g_cfg_hud_bottom && turok_map_bottom() ;
}

BOOL COnScreen__BelowChanged(COnScreen *pThis)
{
	static int	was[7] = { -1 } ;
	int			now[7], i ;
	BOOL			changed = FALSE ;

	/* the flash stands still while the top screen draws no HUD (a cutscene): the number shows then */
	s_BelowDigits = !s_FlashRuns || pThis->m_FlashDraw ;
	s_FlashRuns = FALSE ;
	now[0] = pThis->m_HealthArmourIcon ;
	now[1] = (pThis->m_HealthArmourIcon == ONSCRN_HEALTH_ICON) ? pThis->m_Health : pThis->m_Armor ;
	now[2] = s_BelowDigits ;
	now[3] = pThis->m_Lives ;
	now[4] = pThis->m_Ammo ;
	now[5] = (pThis->m_SelectPosition << 1) | (pThis->m_ExplosiveAmmo ? 1 : 0) ;
	now[6] = s_PerfShown = s_PerfBelow ;
	s_PerfBelow = 0 ;
	for (i = 0; i < 7; i++)
	{
		changed |= (now[i] != was[i]) ;
		was[i] = now[i] ;
	}
	return changed ;
}

void COnScreen__DrawBelow(COnScreen *pThis, Gfx **ppDLP)
{
	COnScreen__Init16BitDraw(ppDLP, 255) ;
	COnScreen__DrawHealth(pThis, ppDLP, BELOW_HEALTH_X, BELOW_Y, s_BelowDigits) ;
	COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)RokOverlay, BELOW_LIVES_X+16, BELOW_Y-8) ;
	COnScreen__Draw16BitScaledGraphic(ppDLP, (C16BitGraphic *)TurokHeadOverlay, BELOW_LIVES_X, BELOW_Y-9, BELOW_HEAD, BELOW_HEAD) ;
	COnScreen__DrawDigits(ppDLP, pThis->m_Lives, BELOW_LIVES_X+22, BELOW_Y-4) ;
	if (pThis->m_SelectPosition != (u8) -1)
		COnScreen__DrawAmmo(pThis, ppDLP, BELOW_AMMO_X, BELOW_Y) ;
	if (s_PerfShown)
		COnScreen__DrawPerfBelow(ppDLP) ;
}

/* The crosshair (options > display, on the PC options): while the player walks about with a weapon that shoots. The knife
 * and the tomahawk have nothing to aim. No cutscene (the caller's test), demo, menu or fade, and not under the classic map. */
void COnScreen__StageCrosshair(void)
{
	CEngineApp				*pApp = GetApp() ;
	CGameObjectInstance	*pPlayer = CEngineApp__GetPlayer(pApp) ;

	if (!g_cfg_crosshair || (pApp->m_Mode != MODE_GAME) || CAttractDemo__Active() || !pPlayer || !pPlayer->m_AI.m_Health)
		return ;
	if (		pApp->m_bPause || (pApp->m_Pause.m_Mode != PAUSE_NULL) || pApp->m_bGameOver
			|| (pApp->m_Warp != WARP_NOT_WARPING) || (pApp->m_Death != DEATH_NOT_DIEING)
			|| CCamera__InLetterBoxMode(&pApp->m_Camera) || (pApp->m_MapMode && !turok_map_bottom()) )
		return ;
	if ((CTurokMovement.WeaponCurrent < AI_OBJECT_WEAPON_TEKBOW) || (CTurokMovement.WeaponCurrent > AI_OBJECT_WEAPON_CHRONOSCEPTER))
		return ;
	if (CTurokMovement.WeaponMode >= TWEAPONMODE_GOINGTOSTAYOFF)		/* put away, not between two weapons */
		return ;
	turok_crosshair_stage(g_cfg_crosshair == 2) ;
}


//--------------------------------------------------------------------------------------
// Draw ONSCREEN grafix
//--------------------------------------------------------------------------------------
char	textbuffer[8] ;

void COnScreen__Draw(COnScreen *pThis, Gfx **ppDLP)
{
	INT16				nRunWalkMode;
	INT32				Offset ;
	int				xoff, yoff ;
	u32				time ;
	static float 	oxygen,
						health = 0.0;
	const BOOL		bBelow = COnScreen__HudBelow() ;	/* the counters are on the bottom screen */


	//--------------------------------------------------------------------------------------
	// display enemy modify stuff


	// Prepare for drawing texture graphics
	COnScreen__Init16BitDraw(ppDLP, GetApp()->m_Options.m_Opacity) ;


	if (GetApp()->m_Options.m_Opacity)
	{

		//--------------------------------------------------------------------------------------
		// Display ammo info
		if (!bBelow && (pThis->m_SelectPosition != (u8) -1) && COverlay__OnScreen(&pThis->m_AmmoOverlay))
			COnScreen__DrawAmmo(pThis, ppDLP, pThis->m_AmmoOverlay.m_X, pThis->m_AmmoOverlay.m_Y) ;

		//--------------------------------------------------------------------------------------
		// Display health info
		// Display numbers - do we need to flash them ?
		#define	ONSCRN_FLASH_TIMER_HEALTH		0.3
		#define	ONSCRN_FLASH_TIMER_ARMOUR		0.3

		if (pThis->m_HealthArmourIcon == ONSCRN_HEALTH_ICON)
		{
			if ((pThis->m_Health <= LOWHEALTH_ALERT) && (pThis->m_HealthAlert))
			{
				COnScreen__AddGameText(text_low_health) ;
				pThis->m_HealthAlert = FALSE ;
			}

			// flash health if <=10
			if (pThis->m_Health > 10)
			{
				pThis->m_FlashDraw = -1;
				pThis->m_FlashTimer = 0.0;
			}
			else
			{
				pThis->m_FlashTimer += frame_increment*(1.0/FRAME_FPS);
				if (pThis->m_FlashTimer >= ONSCRN_FLASH_TIMER_HEALTH)
				{
					pThis->m_FlashTimer -= ONSCRN_FLASH_TIMER_HEALTH;
					pThis->m_FlashDraw = ~pThis->m_FlashDraw;
				}
			}
		}
		else
		{
			if ((pThis->m_Armor <= LOWARMOR_ALERT) && (pThis->m_ArmorAlert))
			{
				COnScreen__AddGameText(text_low_armor) ;
				pThis->m_ArmorAlert = FALSE ;
			}

			//flash armor if <=5
			if (pThis->m_Armor > 5)
			{
				pThis->m_FlashDraw = -1;
				pThis->m_FlashTimer = 0.0;
			}
			else
			{
				pThis->m_FlashTimer += frame_increment*(1.0/FRAME_FPS);
				if (pThis->m_FlashTimer >= ONSCRN_FLASH_TIMER_ARMOUR)
				{
					pThis->m_FlashTimer -= ONSCRN_FLASH_TIMER_ARMOUR;
					pThis->m_FlashDraw = ~pThis->m_FlashDraw;
				}
			}
		}

		s_FlashRuns = TRUE ;
		if (!bBelow)
			COnScreen__DrawHealth(pThis, ppDLP, pThis->m_HealthOverlay.m_X, pThis->m_HealthOverlay.m_Y, pThis->m_FlashDraw) ;

		//--------------------------------------------------------------------------------------
		// display tokens info
		if (COverlay__OnScreen(&pThis->m_TokensOverlay))
		{
			xoff = pThis->m_TokensOverlay.m_X ;
			yoff = pThis->m_TokensOverlay.m_Y ;

			// draw icon overlay
			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)LifeForceOverlay,
												xoff,
												yoff);

			// display numbers
			Offset = (pThis->m_Tokens<10) ? -8 : -8-(ONSCRN_ALIGNEDWIDTH+ONSCRN_NUMERAL_SPACER);
			COnScreen__DrawDigits(ppDLP,
										 pThis->m_Tokens,
										 xoff + Offset,
										 yoff + 8);
		}

		//--------------------------------------------------------------------------------------
		// display lives info
		if (!bBelow && COverlay__OnScreen(&pThis->m_LivesOverlay))
			COnScreen__DrawLives(pThis, ppDLP, pThis->m_LivesOverlay.m_X, pThis->m_LivesOverlay.m_Y) ;


		//--------------------------------------------------------------------------------------
		// Draw compass graphics


		//--------------------------------------------------------------------------------------
		// Display run / walk icon
		if (COverlay__OnScreen(&pThis->m_RunWalkOverlay))
		{
			if (pThis->m_WalkRunIcon==ONSCRN_WALK_ICON)
				nRunWalkMode = 0;
			else
				nRunWalkMode = 1;

			COnScreen__Draw16BitGraphic(ppDLP,
												(C16BitGraphic *)pRunWalkIcons[nRunWalkMode],
												pThis->m_RunWalkOverlay.m_X,
												pThis->m_RunWalkOverlay.m_Y) ;
		}

	}

	//--------------------------------------------------------------------------------------
	// Draw weapon selection
	COnScreen__DrawWeaponSelection(pThis, ppDLP) ;


	//--------------------------------------------------------------------------------------
	// display bossbar last coz it changes opacity
	if (pThis->m_BossBarMode)
	{
		// Make boss bar vanish?
		if ((pThis->m_pBoss) && (pThis->m_pBoss->m_PercentageHealth <= 0))
		{
			pThis->m_pBoss = NULL ;
			COnScreen__SetBossBarMode(pThis, BOSSBARMODE_FADEOUT) ;
		}

		health = 0 ;	// Default
		switch(pThis->m_BossBarMode)
		{
			// fade up
			case BOSSBARMODE_FADEON:
				if (pThis->m_pBoss)
					health = ((float)(pThis->m_pBoss->m_PercentageHealth)) / 100.0 ;

				pThis->m_BossBarOpacity += GetApp()->m_Options.m_Opacity / BOSSBAR_TIMEIN ;
				if (pThis->m_BossBarOpacity >= GetApp()->m_Options.m_Opacity)
				{
					pThis->m_BossBarOpacity = GetApp()->m_Options.m_Opacity ;
					pThis->m_BossBarMode = BOSSBARMODE_WAIT ;
				}
				break ;

			case BOSSBARMODE_FADEOUT:
				pThis->m_BossBarOpacity -= GetApp()->m_Options.m_Opacity / BOSSBAR_TIMEOUT ;
				if (pThis->m_BossBarOpacity <= 0)
				{
					pThis->m_BossBarOpacity = 0 ;
					pThis->m_BossBarMode = BOSSBARMODE_NULL ;
				}
				break ;

			default:
				if (pThis->m_pBoss)
					health = ((float)(pThis->m_pBoss->m_PercentageHealth)) / 100.0;
				break ;
		}

		COnScreen__Init16BitDraw(ppDLP, pThis->m_BossBarOpacity) ;
		COnScreen__Draw16BitGraphic(ppDLP,
											(C16BitGraphic *)BossBarOverlay,
											BOSS_XPOS, BOSS_YPOS) ;
		COnScreen__DrawBarGraphic(ppDLP,
											BOSS_XPOS+11, BOSS_YPOS+15,
											health, pThis->m_BossBarOpacity) ;
	}


	//--------------------------------------------------------------------------------------
	// display airbar last coz it changes opacity
	if (pThis->m_AirMode)
	{
		switch(pThis->m_AirMode)
		{
			// fade up
			case AIRMODE_FADEON:
				oxygen = CTMove__GetOxygenStatus(&CTurokMovement) ;
				pThis->m_AirOpacity += GetApp()->m_Options.m_Opacity / AIR_TIMEIN ;
				if (pThis->m_AirOpacity >= GetApp()->m_Options.m_Opacity)
				{
					pThis->m_AirOpacity = GetApp()->m_Options.m_Opacity ;
					pThis->m_AirMode = AIRMODE_WAIT ;
				}
				break ;
			case AIRMODE_FADEOUT:
				pThis->m_AirOpacity -= GetApp()->m_Options.m_Opacity / AIR_TIMEOUT ;
				if (pThis->m_AirOpacity <= 0)
				{
					pThis->m_AirOpacity = 0 ;
					pThis->m_AirMode = AIRMODE_NULL ;
				}
				break ;
			default:
				oxygen = CTMove__GetOxygenStatus(&CTurokMovement) ;
				break ;
		}
		COnScreen__Init16BitDraw(ppDLP, pThis->m_AirOpacity) ;
		COnScreen__Draw16BitGraphic(ppDLP,
											(C16BitGraphic *)AirBarOverlay,
											AIR_XPOS, AIR_YPOS) ;
		COnScreen__DrawBarGraphic(ppDLP,
											AIR_XPOS+11, AIR_YPOS+15,
											oxygen, pThis->m_AirOpacity) ;
	}


	// draw all lens flares for all particles
	COnScreen__DrawParticleLensFlares(pThis, ppDLP);

	// draw lens flare for sun


	//--------------------------------------------------------------------------------------
}


// draw sun flare
//
void COnScreen__DrawSunLensFlare(COnScreen *pThis, Gfx **ppDLP)
{
	float				x, y, opacity;
	BOOL				visible;


	CSun__GetSunData(&sun, &visible, &x, &y, &opacity);

	if (visible)
		COnScreen__DrawLensFlare(pThis, ppDLP, x, y, opacity, TRUE, FALSE);
}


// draw all particle lens flares
//
void COnScreen__DrawParticleLensFlares(COnScreen *pThis, Gfx **ppDLP)
{
	CParticle		*pParticle;
	CROMBounds		bounds;
	float				diag, diagD2,
						ScreenX,
						ScreenY;


	// go through all particles looking for particle that has a lens flare
	COnScreen__Init16BitDraw(ppDLP, 100) ;		// not neccessarily alpha

	CGeometry__SetRenderMode(ppDLP, G_RM_PASS__G_RM_CLD_SURF2);

	pParticle = GetApp()->m_Scene.m_ParticleSystem.m_pDrawHead;
	while (pParticle)
	{
		if (pParticle->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_HASLENSFLARE)
		{
			diag =  1.414213562373*pParticle->m_Size;
			diagD2 = 0.5*diag;

			bounds.m_vMin.x = pParticle->ah.ih.m_vPos.x - diagD2;
			bounds.m_vMax.x = pParticle->ah.ih.m_vPos.x + diagD2;
			bounds.m_vMin.y = pParticle->ah.ih.m_vPos.y - diagD2;
			bounds.m_vMax.y = pParticle->ah.ih.m_vPos.y + diag;
			bounds.m_vMin.z = pParticle->ah.ih.m_vPos.z - diagD2;
			bounds.m_vMax.z = pParticle->ah.ih.m_vPos.z + diagD2;

			if (CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &bounds))
			{
				if (CViewVolume__IsOverlappingBounds(&view_volume, &bounds))
				{
					CEngineApp__GetScreenCoordinates(GetApp(), &pParticle->ah.ih.m_vPos, &ScreenX, &ScreenY);
					COnScreen__DrawLensFlare(pThis, ppDLP, ScreenX, ScreenY, 1, FALSE, FALSE);
				}
			}
		}

		pParticle = pParticle->m_pDrawNext;
	}
}

void COnScreen__DrawSun(Gfx **ppDLP)
{
	float				x, y, opacity,
						size, scaler;
	BOOL				visible;

	CSun__GetSunData(&sun, &visible, &x, &y, &opacity);
	if (!visible)
		return;

	COnScreen__Init16BitDraw(ppDLP, 255*(1 - opacity));

	CGeometry__SetRenderMode(ppDLP, G_RM_PASS__G_RM_CLD_SURF2);

	scaler = 2;

	scaler *= 1.1;

	size = 32*scaler/2;

	if (		(x > (          - size))
			&& (x < (SCREEN_WD + size))
			&&	(y > (          - size))
			&& (y < (SCREEN_HT + size)) )
	{

		COnScreen__Draw16BitScaledGraphic(ppDLP,
													(C16BitGraphic *)SunFlareOverlay,
													x-size, y-size, scaler, scaler) ;

	}

}

// draw a single lens flare
//
void COnScreen__DrawLensFlare(COnScreen *pThis, Gfx **ppDLP, float sx, float sy, float Opacity, BOOL Sun, BOOL Blocked)
{
	float				dx,
						dy,
						xstep,
						ystep,
						distance,
						size,
						scaler;
	int				cnt;

	float				lens[]	=	{16, 16, 24, 32, 16, 32, 48};
	int				alpha[]	=	{24, 24, 24, 24, 24, 24, 24};
	int				color[]	=	{255,150,150,
										 255,255,150,
										 150,255,150,
										 150,255,255,
										 150,150,255,
										 200,150,255,
										 255,150,255};

#define	MAXLENS		7


	if (Opacity == 0)
		return;

	dx = SCREEN_WD/2 - sx;
	dy = SCREEN_HT/2 - sy;

	distance = sqrt(dx*dx + dy*dy) * 0.4;

	if (fabs(dx) > fabs(dy))
	{
		if (dx>0)
			xstep = 1;
		else
			xstep = -1;

		ystep = dy/fabs(dx);
	}
	else
	{
		xstep = dx/fabs(dy);

		if (dy>0)
			ystep = 1;
		else
			ystep = -1;
	}

	if (Sun)
	{
		scaler = 2*1.1;				// size scaler for sun
		size = 32*scaler/2;

		Opacity *=

		max(0,
		min(size,
		min(sx + size,
		min(sy + size,
		min(SCREEN_WD + size - sx,
			 SCREEN_HT + size - sy))))) / size;

		Opacity = max(0, min(1, Opacity));
	}

	for (cnt=0; cnt<MAXLENS; cnt++)
	{
		if (Sun && !cnt)
			scaler = 2;				// size scaler for sun
		else
			scaler = lens[cnt]/32;	// lens flare graphic is 32x32 pixels

		scaler *= 1.1;
		size = 32*scaler/2;

		if (		(sx > (          - size))
				&& (sx < (SCREEN_WD + size))
				&&	(sy > (          - size))
				&& (sy < (SCREEN_HT + size)) )
		{
			// draw lens artifact centered around the point
			if (Sun && !cnt)
			{
				on16_env(255, 255, 255, (int) (BYTE) (255*Opacity));
				s_on16_tex_point = 0;

				COnScreen__Draw16BitScaledGraphic(ppDLP,
															(C16BitGraphic *)SunFlareOverlay,
															sx-size, sy-size, scaler, scaler) ;
			}
			else
			{
				if (		(Blocked)
						|| (		(CTurokMovement.WaterFlag == PLAYER_BELOW_WATERSURFACE)
								&&	(!CTurokMovement.InAntiGrav) ) )
				{
					break;
				}

				on16_env(color[cnt*3+0], color[cnt*3+1], color[cnt*3+2],
						 (int) (BYTE) (alpha[cnt]*Opacity));
				s_on16_tex_point = 0;

				COnScreen__Draw16BitScaledGraphic(ppDLP,
															(C16BitGraphic *)LensFlareOverlay,
															sx-size, sy-size, scaler, scaler) ;
			}
		}
		else
		{
			break;
		}

		sx += xstep*distance;
		sy += ystep*distance;
	}
}


//------------------------------------------------------------------------------------
//
// New Improved weapon selection, using the CBarrel class(structure!)
//
//------------------------------------------------------------------------------------

int	WeaponBuffer[TWEAPON_TOTAL] ;

void InitWeaponSelectDraw(Gfx **ppDLP)
{
	COnScreen__Init16BitDraw(ppDLP, 0) ;
	CGeometry__SetRenderMode(ppDLP, G_RM_CLD_SURF__G_RM_CLD_SURF2);
}
void DrawWeaponSelectItem(Gfx **ppDLP, int index, float x, float y, float xscale, float yscale, int alpha)
{
	C16BitGraphic	*ppIcon ;
	int xoff, yoff ;
	float	mod ;

	mod = 64.0*cos((FLOAT)frame_number/2.0) ;
	if (WeaponSelectBarrel.m_Selected == index)
	{
		on16_env((int) (192+mod), (int) (192+mod), (int) (192+mod), alpha);
	}
	else
	{
		on16_env(alpha/2, alpha/2, alpha/2, alpha);
	}

	ppIcon = (C16BitGraphic *)pWeaponIcons[WeaponBuffer[index]].Icon ;
		xoff = pWeaponIcons[WeaponBuffer[index]].XOff ;
		yoff = pWeaponIcons[WeaponBuffer[index]].YOff ;

		COnScreen__Draw16BitScaledGraphic(ppDLP,
												ppIcon,
												x+xoff, y+yoff,
												xscale, yscale) ;
}


void COnScreen__DrawWeaponSelection(COnScreen *pThis, Gfx **ppDLP)
{
	BOOL	*pWeaponFlag ;
	int	i ;
	int	newweapon, maxweapons;

	// Display weapon selection info
	newweapon = 0 ;
	if (pThis->m_WeaponOverlay.m_OnScreen)
	{
		// create a list of currently owned weapons
		pWeaponFlag = &CTurokMovement.KnifeFlag ;
		maxweapons = 0;
		for (i= 0; i< TWEAPON_TOTAL; i++)
		{
			// weapon is owned, add to buffer
			if (*pWeaponFlag)
			{
				WeaponBuffer[maxweapons] = i ;
				if (i == pThis->m_SelectPosition)
					newweapon = maxweapons ;

				maxweapons++ ;
			}
			pWeaponFlag++ ;
		}


		WeaponSelectBarrel.InitGraphics = &InitWeaponSelectDraw ;
		WeaponSelectBarrel.DrawItem = &DrawWeaponSelectItem ;

		WeaponSelectBarrel.m_X = pThis->m_WeaponOverlay.m_X + ONSCRN_WEAPONICON_XOFF ;
		WeaponSelectBarrel.m_Y = pThis->m_WeaponOverlay.m_Y + ONSCRN_WEAPONICON_YOFF ;
		WeaponSelectBarrel.m_Selected = newweapon ;
		WeaponSelectBarrel.m_Buffersize = maxweapons ;
		CBarrel__Update(&WeaponSelectBarrel) ;

		CBarrel__Draw(&WeaponSelectBarrel, ppDLP) ;
	}
}


//----------------------------------------------------------------------------------------
// set on screen health
//
void COnScreen__SetHealth(COnScreen *pThis, int nHealth)
{
	if (CTurokMovement.ArmorFlag)
	{
		if (pThis->m_HealthArmourIcon == ONSCRN_HEALTH_ICON)
		{
			COverlay__RunScript(&pThis->m_HealthOverlay, SwitchHealthArmourOverlayScript) ;
			if (pThis->m_HealthOverlay.m_Y == pThis->m_HealthOverlay.m_FinalY)
			{
				pThis->m_HealthArmourIcon = ONSCRN_ARMOUR_ICON;
				COverlay__RunScript(&pThis->m_HealthOverlay, HealthInitOverlayScript) ;
			}
		}
		else
		{
			pThis->m_Armor = CTurokMovement.ArmorAmount /3;
			if (pThis->m_Armor > LOWARMOR_ALERT)
				pThis->m_ArmorAlert = TRUE ;
		}
	}
	else
	{
		if (pThis->m_HealthArmourIcon == ONSCRN_ARMOUR_ICON)
		{
			COverlay__RunScript(&pThis->m_HealthOverlay, SwitchHealthArmourOverlayScript) ;
			if (pThis->m_HealthOverlay.m_Y == pThis->m_HealthOverlay.m_FinalY)
			{
				pThis->m_HealthArmourIcon = ONSCRN_HEALTH_ICON;
				COverlay__RunScript(&pThis->m_HealthOverlay, HealthInitOverlayScript) ;
			}
		}
		else
		{
			pThis->m_Health = nHealth;
			if (nHealth > LOWHEALTH_ALERT)
				pThis->m_HealthAlert = TRUE ;
		}
	}
}


//----------------------------------------------------------------------------------------
// set on screen lives
//

void COnScreen__SetLives(COnScreen *pThis, int nLives)
{
	if (CCamera__InCinemaMode(&GetApp()->m_Camera))
		return ;

	if (pThis->m_Lives != nLives)
	{
		COverlay__RunScript(&pThis->m_LivesOverlay, LivesChangeOverlayScript) ;
		pThis->m_Lives = nLives;

	}
}

//----------------------------------------------------------------------------------------
// set on screen tokens
//
void COnScreen__SetTokens(COnScreen *pThis, int nTokens)
{
	if (pThis->m_Tokens != nTokens)
	{
		COverlay__RunScript(&pThis->m_TokensOverlay, TokensChangeOverlayScript) ;
		pThis->m_Tokens = nTokens ;
	}
}


//----------------------------------------------------------------------------------------
// set on screen ammo count
//
void COnScreen__SetAmmo(COnScreen *pThis, int nAmmo, BOOL explosive)
{
	// Bring Ammo overlay onto screen?
	if ((nAmmo >= 0) && (pThis->m_Health > 0))
	{
		// Only bring on if ammo number is different!
		if ((!COverlay__OnScreen(&pThis->m_AmmoOverlay)) && (pThis->m_Ammo != nAmmo))
			COverlay__RunScript(&pThis->m_AmmoOverlay, AmmoOnOverlayScript) ;
	}
	else if ((COverlay__OnScreen(&pThis->m_AmmoOverlay)) &&
				(!COverlay__Active(&pThis->m_AmmoOverlay)))
	{
		// Make ammo drop off
		COverlay__RunScript(&pThis->m_AmmoOverlay, AmmoDropOffOverlayScript) ;
	}

	pThis->m_Ammo = nAmmo ;

	pThis->m_ExplosiveAmmo = explosive ;
}


//----------------------------------------------------------------------------------------
// set on screen boss bar mode
//


void COnScreen__SetBossBarMode(COnScreen *pThis, int mode)
{
	if (pThis->m_BossBarMode != mode)
	{
		switch(mode)
		{
			case BOSSBARMODE_FADEOUT:
				if (pThis->m_BossBarMode != BOSSBARMODE_NULL)
					pThis->m_BossBarMode = mode ;
				break ;

			default:
				pThis->m_BossBarMode = mode ;
		}
	}
}
BOOL COnScreen__BossHasBar(COnScreen *pThis, CBoss *pBoss)
{
	return (pThis->m_pBoss == pBoss) ;
}

void COnScreen__AddBossBar(COnScreen *pThis, CBoss *pBoss)
{
	pThis->m_pBoss = pBoss ;
	COnScreen__SetBossBarMode(pThis, BOSSBARMODE_FADEON) ;
}


//----------------------------------------------------------------------------------------
// set on screen air mode
//
void COnScreen__SetAirMode(COnScreen *pThis, int mode)
{
	if (pThis->m_AirMode != mode)
	{
		switch(mode)
		{
			case AIRMODE_FADEOUT:
				if (pThis->m_AirMode != AIRMODE_NULL)
					pThis->m_AirMode = mode ;
				break ;

			default:
				pThis->m_AirMode = mode ;
		}
	}
}


//----------------------------------------------------------------------------------------
// Set walk or run icon
//
void COnScreen__SetWalkRunIcon(COnScreen *pThis, INT32 nIcon)
{
	// Alive?
	if (pThis->m_Health > 0)
	{
		// bring run / walk selection icon on screen
		COverlay__RunScript(&pThis->m_RunWalkOverlay, RunWalkOnOverlayScript) ;
		pThis->m_WalkRunIcon = nIcon ;
	}
}


//----------------------------------------------------------------------------------------
// bring on weapon icons for weapon selection
//
void COnScreen__DisplayWeaponChoice(COnScreen *pThis, int SelectPosition, BOOL Direction)
{
	// Alive?
	if (pThis->m_Health > 0)
	{
		// bring weapon selection icons on screen
		COverlay__RunScript(&pThis->m_WeaponOverlay, WeaponOnOverlayScript) ;
		pThis->m_SelectPosition = SelectPosition;
		pThis->m_SelectionTimer = 0 ;

		pThis->m_BarrelDirection = Direction ;
		WeaponSelectBarrel.m_Direction = Direction ;
	}
}

void COnScreen__QuickWeaponChange(COnScreen *pThis, int SelectPosition)
{
	pThis->m_SelectPosition = SelectPosition;
	pThis->m_BarrelDirection = 1 ;

	// force the current weapon selection to be setup...
	// make start at 0 and spin down to correct weapon
	if (COnScreen__IsWeaponOverlayOn(pThis) == FALSE)
	{
		WeaponSelectBarrel.m_Selected = 0 ;
		WeaponSelectBarrel.m_SelectedAngle = 0 ;
		WeaponSelectBarrel.m_Current = WeaponSelectBarrel.m_Selected ;
		WeaponSelectBarrel.m_CurrentAngle = WeaponSelectBarrel.m_SelectedAngle ;
	}


	if (pThis->m_Ammo > 0)
	{
		if (!COverlay__OnScreen(&pThis->m_AmmoOverlay))
			COverlay__RunScript(&pThis->m_AmmoOverlay, AmmoOnOverlayScript) ;

	}
}

// is weapon overlay on screen ?
//
BOOL COnScreen__IsWeaponOverlayOn(COnScreen *pThis)
{
	return COverlay__OnScreen(&pThis->m_WeaponOverlay);
}


/////////////////////////////////////////////////////////////////////////////
// Overlay code
/////////////////////////////////////////////////////////////////////////////

void COverlay__Construct(COverlay *pThis, INT16 nScreenX, INT16 nScreenY)
{
	// reset vars
	pThis->m_OnScreen = FALSE ;
	pThis->m_Mode = OVERLAY_INACTIVE_MODE,
	pThis->m_X = (FLOAT)nScreenX ;
	pThis->m_Y = (FLOAT)nScreenY ;
}


// Start script into action
//
void COverlay__RunScript(COverlay *pThis, INT32 *pScript)
{
	pThis->m_pScript = pScript ;
	pThis->m_Mode = OVERLAY_READ_SCRIPT_MODE ;
	COverlay__Update(pThis) ;
}


// Update overlay movement
//
void COverlay__Update(COverlay *pThis)
{
	BOOL	DoNextCommand ;
	FLOAT	XVel, YVel ;

	// Update movement
	do
	{
		DoNextCommand = FALSE ;
		switch(pThis->m_Mode)
		{
			case OVERLAY_INACTIVE_MODE:
				break ;

			case OVERLAY_READ_SCRIPT_MODE:

				// Script active?
				if (pThis->m_pScript)
				{
					// Process new script command
					switch(*pThis->m_pScript++)
					{
						case OVERLAY_SCRIPT_SET_POS:
							pThis->m_X = (FLOAT)*pThis->m_pScript++ ;
							pThis->m_Y = (FLOAT)*pThis->m_pScript++ ;
							DoNextCommand = TRUE ;
							break ;

						case OVERLAY_SCRIPT_WAIT:
							pThis->m_Mode = OVERLAY_WAIT_MODE ;
							pThis->m_Time = *pThis->m_pScript++ ;
							break ;

						case OVERLAY_SCRIPT_ZOOM:
							pThis->m_OnScreen = TRUE ;
							pThis->m_Mode = OVERLAY_ZOOM_MODE ;
							pThis->m_FinalX = (FLOAT)*pThis->m_pScript++ ;
							pThis->m_FinalY = (FLOAT)*pThis->m_pScript++ ;
							pThis->m_ZoomFactor = 1.0 / (FLOAT)*pThis->m_pScript++ ;
							break ;

						case OVERLAY_SCRIPT_DROP_OFF:
							pThis->m_OnScreen = TRUE ;
							pThis->m_Mode = OVERLAY_DROP_OFF_MODE ;
							pThis->m_YVel = 0.0 ;
							pThis->m_YAccel = ((FLOAT)*pThis->m_pScript++) / 65536.0 ;
							break ;

						case OVERLAY_SCRIPT_HORZDROP_OFF:
							pThis->m_OnScreen = TRUE ;
							pThis->m_Mode = OVERLAY_HORZDROP_OFF_MODE ;
							pThis->m_XVel = 0.0 ;
							pThis->m_XAccel = ((FLOAT)*pThis->m_pScript++) / 65536.0 ;
							break ;

						default:
							pThis->m_Mode = OVERLAY_INACTIVE_MODE ;
							pThis->m_pScript = NULL ;
							break ;
					}
				}
				else
					pThis->m_Mode = OVERLAY_INACTIVE_MODE ;

				break ;

			case OVERLAY_WAIT_MODE:

				// Timer ran out?
				if (pThis->m_Time-- <= 0)
					DoNextCommand = TRUE ;

				break ;

			case OVERLAY_ZOOM_MODE:

				// Calculate zoom vels
				XVel = (pThis->m_FinalX - pThis->m_X) * pThis->m_ZoomFactor ;
				YVel = (pThis->m_FinalY - pThis->m_Y) * pThis->m_ZoomFactor ;

				// Move overlay
				pThis->m_X += XVel ;
				pThis->m_Y += YVel ;

				// Snap to final target
				if ((abs(XVel) < 0.25) && (abs(YVel) < 0.25))
				{
					pThis->m_X = pThis->m_FinalX ;
					pThis->m_Y = pThis->m_FinalY ;
					DoNextCommand = TRUE ;
				}
			  	break ;

			case OVERLAY_DROP_OFF_MODE:

				// Move
				pThis->m_Y += pThis->m_YVel ;
				pThis->m_YVel += pThis->m_YAccel ;

				// Off bottom of screen?
				if ((pThis->m_Y > (240+96)) || (pThis->m_Y<-90))
				{
					pThis->m_OnScreen = FALSE ;
					DoNextCommand = TRUE ;
				}

				break ;

			case OVERLAY_HORZDROP_OFF_MODE:

				// Move
				pThis->m_X += pThis->m_XVel ;
				pThis->m_XVel += pThis->m_XAccel ;

				// Off left / right of screen?
				if ((pThis->m_X > (320+96)) || (pThis->m_X<-90))
				{
					pThis->m_OnScreen = FALSE ;
					DoNextCommand = TRUE ;
				}

				break ;
		}

		// Process next command?
		if (DoNextCommand)
			pThis->m_Mode = OVERLAY_READ_SCRIPT_MODE ;

	}
	while(DoNextCommand) ;
}


/////////////////////////////////////////////////////////////////////////////
// Texture draw functions
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////
// Box draw functions
/////////////////////////////////////////////////////////////////////////////

// Prepare for box draw
//
void COnScreen__InitBoxDraw(Gfx **ppDLP)
{

	CGeometry__SetRenderMode(ppDLP, G_RM_XLU_SURF__G_RM_XLU_SURF2);

	CGeometry__SetCombineMode(ppDLP, G_CC_PRIMITIVE__G_CC_PRIMITIVE);
}


// Draw box
//
void COnScreen__DrawBox(Gfx **ppDLP, INT32 X1, INT32 Y1, INT32 X2, INT32 Y2,
								UINT8 Red, UINT8 Green, UINT8 Blue, UINT8 Alpha)
{
	onbox_stage(ppDLP, X1, Y1, X2, Y2, Red, Green, Blue, Alpha) ;
}


void COnScreen__DrawHilightBox(Gfx **ppDLP, INT32 x1, INT32 y1, INT32 x2, INT32 y2, INT32 thick, BOOL invert,
										 UINT8 red, UINT8 green, UINT8 blue, UINT8 alpha)
{
	int	lr, lg, lb ;
	int	dr, dg, db ;

	lr = (invert) ? red/2 : red*2 ;
	lg = (invert) ? green/2 : green*2 ;
	lb = (invert) ? blue/2 : blue*2 ;
	dr = (invert) ? red*2 : red/2 ;
	dg = (invert) ? green*2 : green/2 ;
	db = (invert) ? blue*2 : blue/2 ;
	// draw main box
	COnScreen__DrawBox(ppDLP,
							 x1, y1,
							 x2, y2,
							 red, green, blue, alpha) ;

	// draw lines around boxes
	COnScreen__DrawBox(ppDLP,
							 x1, y1,
							 x2, y1+thick,
							 lr,lg,lb, alpha) ;
	COnScreen__DrawBox(ppDLP,
							 x2-thick, y1,
							 x2, y2,
							 lr,lg,lb, alpha) ;
	COnScreen__DrawBox(ppDLP,
							 x1, y2-thick,
							 x2, y2,
							 dr,dg,db, alpha) ;
	COnScreen__DrawBox(ppDLP,
							 x1, y1,
							 x1+thick, y2,
							 dr,dg,db, alpha) ;
}


/////////////////////////////////////////////////////////////////////////////
// Misc draw functions
/////////////////////////////////////////////////////////////////////////////



// --------------------------------------------------------------------------
// --------------------------------------------------------------------------
// --------------------------------------------------------------------------
// draw a bar for health etc..
#define	ACTUALBAR_WIDTH		108
#define	BAR_WIDTH		112
#define	BAR_HEIGHT		9

void COnScreen__DrawBarGraphic(Gfx **ppDLP, s16 X, s16 Y, float pos, float opacity)
{
	s16		width = ACTUALBAR_WIDTH * pos ;
	TGfxTex	t0, t1;

	// make sure something is drawn...
	if ((width == 0) && (pos !=0.0))
		width = 1 ;

	/* The bar is drawn as a big glyph: GradientOverlay is its shape, BarGradient its colour ramp. Only the
	 * left width / BAR_WIDTH of the picture shows. */
	on16_prim(139, 78, 59);
	on16_env(193, 172, 106, (int) opacity);
	if (onfont_tex2(RDP_ADDRESS(GradientOverlay), RDP_ADDRESS(BarGradient),
	                BAR_WIDTH, BAR_HEIGHT, &t0, &t1))
	{
		s_on16_tex1 = t1;
		on16_stage_uv(ppDLP, t0, (float) X, (float) Y,
		              (float) width, (float) BAR_HEIGHT,
		              (float) width / (float) BAR_WIDTH);
	}
}


// --------------------------------------------------------------------------
// draw digits
//
void COnScreen__DrawDigits(Gfx **ppDLP,
									int nNumber,
									int nX,
									int nY)
{
	// declare vars
	int	num1000,
			num100,
		   num10,
			num1,
			num,
			negative ;

	int	cnt,
		   maxcnt;


	// make sure correct sign
	negative = FALSE ;
	if (nNumber < 0)
	{
		nNumber = -nNumber ;
		negative = TRUE ;
	}

	// valid number count ?
	if (nNumber >= 0)
	{
		// calculate digits for number
		num1000 =  nNumber * 0.001;
		num100  = (nNumber - (num1000*1000)) * 0.01;
		num10   = (nNumber - (num1000*1000) - (num100*100)) * 0.1;
		num1    =  nNumber - (num1000*1000) - (num100*100) - (num10*10);

		// how many digits to draw (remove leading zeros)
// made left justified by carl, on the basis of it looking nicer!
// I just took out all this nx +- stuff here...
		maxcnt = 4-1;
		if (num1000==0)
		{
			maxcnt--;
			if (num100==0)
			{
				maxcnt--;
				if (num10==0)
				{
					maxcnt--;
				}
			}
		}

		// draw negative sign if needed
		if (negative)
	  	{
			COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)FontMinus, nX, nY) ;
	  		nX += (ONSCRN_ALIGNEDWIDTH+ONSCRN_NUMERAL_SPACER);
	  	}
		// draw number digits
		for (cnt=maxcnt; cnt>=0; cnt--)
		{
			switch (cnt)
			{
				case 3:
					num = num1000;
					break;

				case 2:
					num = num100;
					break;

				case 1:
					num = num10;
					break;

				case 0:
					num = num1;
					break;
			}

			if (num>=0 && num<=9)
				COnScreen__Draw16BitGraphic(ppDLP, (C16BitGraphic *)pNumbers[num], nX, nY) ;

	  		nX += (ONSCRN_ALIGNEDWIDTH+ONSCRN_NUMERAL_SPACER);
		}
	}
}


// -------------------------------------------------------------------------------------------------------------
//
// Prepare for a font draw
//
// -------------------------------------------------------------------------------------------------------------
void COnScreen__InitFontDraw(Gfx **ppDLP)
{

	CGeometry__SetCombineMode(ppDLP, G_CC_MULTIBIT_ALPHA__G_CC_PASS2);
	CGeometry__SetRenderMode(ppDLP, G_RM_XLU_SURF__G_RM_XLU_SURF2);

	s_on16_tex_point = 0;          /* the font path samples bilinear (the line above) */

	FontType = LARGE_FONT ;


	// set the default color
	COnScreen__SetFontColor(ppDLP, 200, 200, 138,
									86, 71,47) ;
	// set the default scale
	COnScreen__SetFontScale(1.0, 1.0) ;

	GetApp()->m_OnScreen.m_ShadowXOff = 2 ;
	GetApp()->m_OnScreen.m_ShadowYOff = 2 ;

}

void COnScreen__SetFontColor(Gfx **ppDLP, int tr, int tg, int tb, int br, int bg, int bb)
{
	GetApp()->m_OnScreen.m_TopR = tr ;
	GetApp()->m_OnScreen.m_TopG = tg ;
	GetApp()->m_OnScreen.m_TopB = tb ;
	GetApp()->m_OnScreen.m_BottomR = br ;
	GetApp()->m_OnScreen.m_BottomG = bg ;
	GetApp()->m_OnScreen.m_BottomB = bb ;
}

void COnScreen__SetRowColor(Gfx **ppDLP, BOOL selected)
{
	if (selected)
		COnScreen__SetFontColor(ppDLP, 200*1.25, 200*1.25, 138*1.25, 86*1.25, 71*1.25, 47*1.25) ;
	else
		COnScreen__SetFontColor(ppDLP, 200*.9, 200*.9, 138*.9, 86*.9, 71*.9, 47*.9) ;
}

void COnScreen__SetFontScale(float XScale, float YScale)
{
	GetApp()->m_OnScreen.m_FontXScale = XScale ;
	GetApp()->m_OnScreen.m_FontYScale = YScale ;
}

void COnScreen__PrepareLargeFont(Gfx **ppDLP)
{
	FontType = LARGE_FONT ;
	(void)ppDLP;
}


void COnScreen__PrepareSmallFont(Gfx **ppDLP)
{
	FontType = SMALL_FONT ;
	(void)ppDLP;
}

void COnScreen__PrepareNintendoFont(Gfx **ppDLP)
{
	COnScreen__PrepareSmallFont(ppDLP) ;
	FontType = NINTENDO_FONT ;
}


// --------------------------------------------------------------------------
// Draw 4bit texture combined with 4bit opacity for font
// --------------------------------------------------------------------------

void COnScreen__DrawFontTexture(Gfx **ppDLP,
										void *pTexture,
										float XPos, float YPos,
										float XScale, float YScale)
{
	TGfxTex	glyph, ramp;

	if (onfont_tex2(pTexture, FontRamp, 16, 16, &glyph, &ramp))
	{
		s_on16_tex1 = ramp;
		on16_stage_texrect(ppDLP, glyph, XPos, YPos, 16.0f * XScale, 16.0f * YScale);
	}
}

void COnScreen__DrawSmallFontTexture(Gfx **ppDLP,
										void *pTexture,
										float XPos, float YPos,
										float XScale, float YScale)
{
	TGfxTex	glyph, ramp;

	if (onfont_tex2(pTexture, FontRamp, 16, 8, &glyph, &ramp))
	{
		s_on16_tex1 = ramp;
		on16_stage_texrect(ppDLP, glyph, XPos, YPos, 16.0f * XScale, 8.0f * YScale);
	}
}


// --------------------------------------------------------------------------
// write string in current format
// --------------------------------------------------------------------------
void COnScreen__WriteText(Gfx **ppDLP, char *String, float nX, float nY, float XScale, float YScale)
{
	int	c ;
	CGridGraphic	*font ;

	while (*String)
	{
		c = (u8)*String ;

		if (c>=0x30 && c<=0x39)
			COnScreen__DrawFontTexture(ppDLP, (CGridGraphic *)pNumbers4Bit[c-0x30], nX, nY, XScale, YScale) ;
		else
		{
			font = NULL ;

			if (c == '.')
				font = (CGridGraphic *)FontPeriod ;
			else if (c == ',')
				font = (CGridGraphic *)FontComma ;
			else if (c == '(')
				font = (CGridGraphic *)FontQuoteL ;
			else if (c == ')')
				font = (CGridGraphic *)FontQuoteR ;
			else if (c == '@')
				font = (CGridGraphic *)FontCopyRight ;
			else if (c == '^')
				font = (CGridGraphic *)FontLittleC ;
			else if (c == '#')
				font = (CGridGraphic *)FontTrademark ;
			else if (c == '\'' || c >= 0xc0)
				font = (CGridGraphic *)turokAccentGlyph(c) ;
			else
			{
				c &= 0x1f ;
				if (c)
					font = (CGridGraphic *)pFont[c-1] ;
			}

			if (font)
				COnScreen__DrawFontTexture(ppDLP, font, nX, nY, XScale, YScale) ;
		}
  		nX += (12 *XScale);

		String++ ;
	}
}

void COnScreen__WriteKanjiText(Gfx **ppDLP, u8 *String, float nX, float nY, float XScale, float YScale)
{
}


void COnScreen__WriteSmallText(Gfx **ppDLP, char *String, float nX, float nY, float XScale, float YScale)
{
	int	c ;

	while (*String)
	{
		c = *String ;

		if (FontType == SMALL_FONT)
		{
			if (c==' ')
				c = 0;
			else if (c>=0x30 && c<=0x39)
				c -= 0x20 ;
			else if ((c>='a' && c<='z') || (c>='A' && c<='Z'))
				c = (c &0x1f) + 0x19 ;
			else
			{
				switch (c)
				{
					case '!':	c = 0x34 ; break ;
					case '"':	c = 0x35 ; break ;
					case '#':	c = 0x36 ; break ;
					case 0x27:	c = 0x37 ; break ;	// '
					case '*':	c = 0x38 ; break ;
					case '+':	c = 0x39 ; break ;
					case ',':	c = 0x3a ; break ;
					case '-':	c = 0x3b ; break ;
					case '.':	c = 0x3c ; break ;
					case '/':	c = 0x3d ; break ;
					case ':':	c = 0x3e ; break ;
					case '=':	c = 0x3f ; break ;
					case '?':	c = 0x40 ; break ;
					case '@':	c = 0x41 ; break ;
					case '(':	c = 0x0d ; break ;
					case ')':	c = 0x0e ; break ;
					case '{':	c = 0x0b ; break ;
					case '}':	c = 0x0c ; break ;
					case '&':	c = 0x0a ; break ;


					default:		c = 0 ;

				}
			}
			if (c)
				COnScreen__DrawSmallFontTexture(ppDLP, &SmallFont[c*64], nX, nY, XScale, YScale) ;
		}
		// nintendo format
		else
		{
			if ((c > 0x09) && (c!=15))
				COnScreen__DrawSmallFontTexture(ppDLP, &SmallFont[c*64], nX, nY, XScale, YScale) ;
		}

  		nX += (8 *XScale);

		String++ ;
	}
}


// --------------------------------------------------------------------------
// Draw a string with drop shadow, in the desired colors
// --------------------------------------------------------------------------
void COnScreen__DrawText(Gfx **ppDLP,
								 char *String,
								 int nX, int nY,
								 int Opacity, BOOL centre, BOOL shadow)
{
	float	x, y ;
	float	len ;
	char	*Source ;

	u8	*string ;

	COnScreen	*pThis = &GetApp()->m_OnScreen ;

	if (FontType != KANJI_FONT)
		String = turokText(String, FontType == LARGE_FONT) ;

	if (centre)
	{
		if (FontType == LARGE_FONT)
			/* Centre on the 12px advance width — this is CORRECT (measured), and identical on N64 and PC.
			 * NOTE: a prior PC-only "fix" (5a8d602) added a 4*scale overhang here on the theory that LARGE_FONT
			 * glyphs draw into a 16px cell but advance 12px, so the ink overhangs the advance by 4px. That is
			 * FALSE: decoding the I4 glyph atlas (overlay/font/*.h, 16x16 4bpp) shows the ink of every glyph
			 * lives in cell columns 0..12 — the rightmost ~4 columns (12..15) are always blank padding, so the
			 * ink never spills past the 12px advance. The correct centring addend beyond strlen*12 is the first
			 * glyph's left-ink column + the last glyph's right-ink edge - 12, which across the option strings is
			 * 0 +/- 1 px (mean +0.2). So strlen*12 already centres to sub-pixel accuracy; the +4 overcorrected,
			 * shifting every centred string 2*scale (~2 N64px, ~10 screen px at 1600w) LEFT of the box centre. */
			len = strlen(String) *(12*pThis->m_FontXScale) ;
		else if (FontType == KANJI_FONT)
		{
			string = String ;
			len = 0 ;
			while (*string++ != 255)
				len++ ;
			len *= (16*pThis->m_FontXScale) ;
		}
		else
			len = strlen(String) *(8*pThis->m_FontXScale) ;
		nX -= len /2 ;
	}

	x = nX ;
	y = nY ;
	Source = String ;

	if (shadow)
	{
		// ---------------------- draw shadow
		// top color
		on16_env(pThis->m_TopR/4, pThis->m_TopG/4, pThis->m_TopB/4, Opacity);

		// bottom
		on16_prim(pThis->m_BottomR/4, pThis->m_BottomG/4, pThis->m_BottomB/4);

		nX += GetApp()->m_OnScreen.m_ShadowXOff ;
		nY += GetApp()->m_OnScreen.m_ShadowYOff ;
		if (FontType == LARGE_FONT)
			COnScreen__WriteText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
		else if (FontType == KANJI_FONT)
			COnScreen__WriteKanjiText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
		else
			COnScreen__WriteSmallText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
	}

	// ---------------------- draw normal text
	// top color
		on16_env(pThis->m_TopR, pThis->m_TopG, pThis->m_TopB, Opacity);

	// bottom
	on16_prim(pThis->m_BottomR, pThis->m_BottomG, pThis->m_BottomB);

	String = Source ;
	nX = x ;
	nY = y ;
	if (FontType == LARGE_FONT)
		COnScreen__WriteText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
	else if (FontType == KANJI_FONT)
		COnScreen__WriteKanjiText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
	else
		COnScreen__WriteSmallText(ppDLP, String, nX, nY, pThis->m_FontXScale, pThis->m_FontYScale) ;
}

// -------------------------------------------------------------------------------------------------------------
//
// Prepare for 16bit texture 4bit opacity draw
//
// --------------------------------------------------------------------------------------------------------------
/* The HUD's 16-bit graphics are an RGBA16 image and a 4-bit opacity block that the N64 combined while
 * drawing. Here the two become one RGBA32 texture, made once per block and kept. The quad is in screen space:
 * tgfx_hud_ndc places it, for any aspect and with the pillars. */
#define	ONSCRN_NATIVE_TEXES		96
#define	ONSCRN_NATIVE_MAXPIX	(320*128)          /* texels; the widest HUD block is a bar row */

static TGfxTex	s_on16_tex[ONSCRN_NATIVE_TEXES];
static uint64_t	s_on16_hash[ONSCRN_NATIVE_TEXES];
static int			s_on16_ntex;
static uint8_t	s_on16_pix[ONSCRN_NATIVE_MAXPIX * 4];

/* Content hash over BOTH source blocks + the block dims + the live ENV.a: the HUD re-draws the
 * same overlays every frame, so this makes the precombine a one-time cost per distinct block. */
static uint64_t on16_hash(const void *img, const void *op, int w, int h, const int *env)
{
	uint64_t x = 1469598103934665603ULL;
	const uint8_t *p = (const uint8_t *) img;
	int i, n;

	for (i = 0, n = w * h * 2; i < n; i++) x = (x ^ p[i]) * 1099511628211ULL;
	p = (const uint8_t *) op;
	for (i = 0, n = (w * h) / 2; i < n; i++) x = (x ^ p[i]) * 1099511628211ULL;
	x = (x ^ (uint64_t) w)     * 1099511628211ULL;
	x = (x ^ (uint64_t) h)     * 1099511628211ULL;
	for (i = 0; i < 4; i++) x = (x ^ (uint64_t) env[i]) * 1099511628211ULL;
	return x ? x : 1ULL;
}

/* Image RGBA16 (big-endian, 5/5/5/1) + 4bpp `I` opacity -> one RGBA32 texel per pixel: RGB is the
 * image expanded to 8 bits then scaled by ENV.rgb, A is `nibble*17 * ENV.a / 255` — what the RDP's
 * `(TEXEL0-0)*ENV+0` / `(TEXEL1-0)*ENV+0` rows produce once the live ENV is folded in. */
/* Remembers what on16_tex_full answered, so that a block drawn every frame is not hashed every frame. The
 * pictures are compiled in and never change, so their address, size and colour name them. Only textures the
 * registry below owns are remembered. */
#define	ON16_FC_SIZE	128		/* power of two; 128 * 40 B = 5 KB (32-bit) */
typedef struct {
	const void	*image, *opacity;
	int			w, h, env[4];
	TGfxTex		tex;
	int			valid;
} On16FC;
static On16FC	s_on16_fc[ON16_FC_SIZE];

static TGfxTex on16_tex_full(void *image, void *opacity, int w, int h, const int *env, int *owned)
{
	uint64_t hash;
	int i, k;
	TGfxTex t;

	*owned = 0;
	if (w <= 0 || h <= 0 || (w * h) > ONSCRN_NATIVE_MAXPIX)
		return TGFX_NULL;
	hash = on16_hash(image, opacity, w, h, env);
	for (i = 0; i < s_on16_ntex; i++)
		if (s_on16_hash[i] == hash)
		{
			*owned = 1;
			return s_on16_tex[i];
		}
	{
		const uint8_t *img = (const uint8_t *) image;
		const uint8_t *op  = (const uint8_t *) opacity;
		const uint32_t er = (uint32_t) env[0], eg = (uint32_t) env[1];
		const uint32_t eb = (uint32_t) env[2], ea = (uint32_t) env[3];
		for (k = 0; k < w * h; k++)
		{
			uint32_t hi = img[k * 2 + 0], lo = img[k * 2 + 1];
			uint32_t r5 = hi >> 3;
			uint32_t g5 = ((hi & 0x07u) << 2) | (lo >> 6);
			/* 5/5/5/1: the top two bits of the low byte belong to green */
			uint32_t b5 = (lo >> 1) & 0x1fu;
			uint32_t n4 = (uint32_t) ((k & 1) ? (op[k >> 1] & 0x0fu) : (op[k >> 1] >> 4));
			/* image times colour, opacity times alpha */
			uint32_t r8 = (r5 << 3) | (r5 >> 2);
			uint32_t g8 = (g5 << 3) | (g5 >> 2);
			uint32_t b8 = (b5 << 3) | (b5 >> 2);
			uint8_t *d = &s_on16_pix[k * 4];
			d[0] = (uint8_t) ((r8 * er) / 255u);
			d[1] = (uint8_t) ((g8 * eg) / 255u);
			d[2] = (uint8_t) ((b8 * eb) / 255u);
			d[3] = (uint8_t) ((n4 * 17u * ea) / 255u);
		}
	}
	/* Each slot owns its texture under the slot's address, so that a full registry can reuse the oldest one.
	 * The old texture is freed at the end of the frame: draws already staged still name it. */
	{
		static unsigned s_on16_next;
		int slot = s_on16_ntex < ONSCRN_NATIVE_TEXES ? s_on16_ntex : (int) (s_on16_next++ % ONSCRN_NATIVE_TEXES);

		if (slot < s_on16_ntex)
		{
			const TGfxTex old = s_on16_tex[slot];

			tgfx_owner_release(&s_on16_tex[slot]);	/* before the create: the token is reused */
			for (k = 0; k < ON16_FC_SIZE; k++)
				if (s_on16_fc[k].valid && s_on16_fc[k].tex == old)
					s_on16_fc[k].valid = 0;
		}
		tgfx_owner_begin(&s_on16_tex[slot]);
		HWI_COUNT(on16miss, 1);	/* a HUD block texture create (the weapon-barrel churn) */
		t = tgfx_tex_create(w, h, TGFX_TF_RGBA32, s_on16_pix, hash);
		tgfx_owner_end();
		if (t == TGFX_NULL)
		{
			if (slot < s_on16_ntex)
			{
				s_on16_hash[slot] = 0;	/* slot was emptied above */
				if (s_on16_ntex == ONSCRN_NATIVE_TEXES)
					s_on16_next--;	/* recycle path: retry this emptied slot, do not destroy another live texture */
			}
			return TGFX_NULL;
		}
		if (slot >= s_on16_ntex)
			s_on16_ntex++;
		s_on16_tex[slot]  = t;
		s_on16_hash[slot] = hash;
		*owned = 1;
	}
	return t;
}

static TGfxTex on16_tex(void *image, void *opacity, int w, int h, const int *env)
{
	On16FC *e;
	int owned;
	TGfxTex t;
	unsigned ix = (unsigned) (((uintptr_t) image >> 2) * 2654435761u + ((uintptr_t) opacity >> 3) * 40503u
				+ (unsigned) env[3] * 31u + (unsigned) env[0] * 7u + (unsigned) env[1] * 3u + (unsigned) env[2]);

	e = &s_on16_fc[(ix >> 7) & (ON16_FC_SIZE - 1)];
	if (e->valid && e->image == image && e->opacity == opacity && e->w == w && e->h == h
		&& e->env[0] == env[0] && e->env[1] == env[1] && e->env[2] == env[2] && e->env[3] == env[3])
	{
		return e->tex;
	}
	t = on16_tex_full(image, opacity, w, h, env, &owned);
	if (owned)
	{
		e->image = image; e->opacity = opacity; e->w = w; e->h = h;
		e->env[0] = env[0]; e->env[1] = env[1]; e->env[2] = env[2]; e->env[3] = env[3];
		e->tex = t; e->valid = 1;
	}
	return t;
}

/* ---- text and bars ----
 * Two 4-bit pictures, sampled at the same place: the glyph is the opacity, FontRamp (16x16) blends the colour
 * from the bottom one (on16_prim) to the top one (on16_env). */
#define	ONSCRN_NATIVE_FONT_TEXES	2048
#define	ONSCRN_NATIVE_FONT_MAXPIX	(112*16)

/* Glyph and ramp as two textures, kept by their content: the colours are not in them. */
static TGfxTex	s_onfont2_tex0[ONSCRN_NATIVE_FONT_TEXES];
static TGfxTex	s_onfont2_tex1[ONSCRN_NATIVE_FONT_TEXES];
static uint64_t	s_onfont2_hash[ONSCRN_NATIVE_FONT_TEXES];
static int			s_onfont2_ntex;
static uint8_t	s_onfont2_pix[ONSCRN_NATIVE_FONT_MAXPIX * 4];

static uint32_t onfont_nib(const uint8_t *blk, int i)
{
	return (uint32_t) ((i & 1) ? (blk[i >> 1] & 0x0fu) : (blk[i >> 1] >> 4));
}

/* `tile0` = the coverage/opacity block (the glyph, or the bar's GradientOverlay), `tile1` = the ramp
 * (FontRamp, or the bar's BarGradient). Both are `gw` x `gh` 4bpp `I` blocks whose ROW STRIDE is
 * `gw/2` bytes (the tile's `line` field is `gw/16` 64-bit words), so texel `k` of either block is at
 * nibble `k` — the same indexing the RDP's two-tile texrect uses, since both tiles are sampled at
 * the same s/t. (For the 16x8 small font, tile1 is the 16x16 FontRamp and the rect only covers rows
 * 0..7, which is still nibble `k` for `gw = 16`.) */
/* Makes the two textures of a glyph, 1 = done. Two, because the N64 filters each before it multiplies: one
 * texture of the products looks different wherever the letter does not sit on whole pixels. The channels the
 * combiner does not read are filled with something harmless. */
static int onfont_tex2_full(void *tile0, void *tile1, int gw, int gh, TGfxTex *o0, TGfxTex *o1, int *owned)
{
	uint64_t	x = 1469598103934665603ULL;
	const uint8_t *g = (const uint8_t *) tile0;
	const uint8_t *r = (const uint8_t *) tile1;
	int			i, n, k;

	*owned = 0;
	if (o0 == 0 || o1 == 0 || g == 0 || r == 0 || gw <= 0 || gh <= 0
		|| (gw * gh) > ONSCRN_NATIVE_FONT_MAXPIX)
		return 0;

	n = (gw * gh) / 2;
	for (i = 0; i < n; i++) x = (x ^ g[i]) * 1099511628211ULL;
	for (i = 0; i < n; i++) x = (x ^ r[i]) * 1099511628211ULL;
	x = (x ^ (uint64_t) gw) * 1099511628211ULL;
	x = (x ^ (uint64_t) gh) * 1099511628211ULL;
	if (x == 0) x = 1ULL;

	for (i = 0; i < s_onfont2_ntex; i++)
		if (s_onfont2_hash[i] == x) {
			*o0 = s_onfont2_tex0[i];
			*o1 = s_onfont2_tex1[i];
			*owned = 1;
			return 1;
		}

	if (s_onfont2_ntex >= ONSCRN_NATIVE_FONT_TEXES)
		return 0;

	for (k = 0; k < gw * gh; k++) {
		uint32_t cov = onfont_nib(g, k) * 17u;
		uint8_t *d = &s_onfont2_pix[k * 4];
		d[0] = d[1] = d[2] = d[3] = (uint8_t) cov;
	}
	*o0 = tgfx_tex_create(gw, gh, TGFX_TF_RGBA32, s_onfont2_pix, x ^ 0x11ULL);
	if (*o0 == TGFX_NULL)
		return 0;

	for (k = 0; k < gw * gh; k++) {
		uint32_t ramp = onfont_nib(r, k) * 17u;
		uint8_t *d = &s_onfont2_pix[k * 4];
		d[0] = d[1] = d[2] = (uint8_t) ramp;
		d[3] = 255;
	}
	*o1 = tgfx_tex_create(gw, gh, TGFX_TF_RGBA32, s_onfont2_pix, x ^ 0x22ULL);
	if (*o1 == TGFX_NULL) {
		*o0 = TGFX_NULL;	/* stays alive under its content: the next try is given it again */
		return 0;
	}

	s_onfont2_tex0[s_onfont2_ntex] = *o0;
	s_onfont2_tex1[s_onfont2_ntex] = *o1;
	s_onfont2_hash[s_onfont2_ntex] = x;
	s_onfont2_ntex++;
	*owned = 1;
	return 1;
}

/* Remembers what onfont_tex2_full answered, as s_on16_fc does. */
#define	ONFONT_FC_SIZE	256
typedef struct {
	const void	*t0, *t1;
	int			gw, gh;
	TGfxTex		o0, o1;
	int			valid;
} OnFontFC;
static OnFontFC	s_onfont_fc[ONFONT_FC_SIZE];

static int onfont_tex2(void *tile0, void *tile1, int gw, int gh, TGfxTex *o0, TGfxTex *o1)
{
	OnFontFC *e;
	int owned, r;
	unsigned ix = (unsigned) (((uintptr_t) tile0 >> 2) * 2654435761u + ((uintptr_t) tile1 >> 3) * 40503u
				+ (unsigned) gw * 31u + (unsigned) gh);

	if (o0 == 0 || o1 == 0)
		return 0;
	e = &s_onfont_fc[(ix >> 8) & (ONFONT_FC_SIZE - 1)];
	if (e->valid && e->t0 == tile0 && e->t1 == tile1 && e->gw == gw && e->gh == gh)
	{
		*o0 = e->o0;
		*o1 = e->o1;
		return 1;
	}
	r = onfont_tex2_full(tile0, tile1, gw, gh, o0, o1, &owned);
	if (r && owned)
	{
		e->t0 = tile0; e->t1 = tile1; e->gw = gw; e->gh = gh;
		e->o0 = *o0; e->o1 = *o1; e->valid = 1;
	}
	return r;
}

/* Stages one quad in the HUD's pixels; 1 = staged. u1 is the texture coordinate at the right edge: 1, except
 * for a bar, which shows the left part of its picture. */
static int on16_stage_uv(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h, float u1)
{	TGfxVtxDyn		v[4];
	TGfxMaterial	mat;
	uint32_t		idx;
	float			x0, x1, y0, y1;
	int				i;
	/* consume the pending second tile (two-unit glyph path) — read once, clear immediately so no
	 * early return can leave it armed for the next quad. */
	TGfxTex			tex1;

	tex1 = s_on16_tex1;
	s_on16_tex1 = TGFX_NULL;
	if (tex == TGFX_NULL)
		return 0;
	tgfx_hud_ndc(x,     y,     &x0, &y0);
	tgfx_hud_ndc(x + w, y + h, &x1, &y1);

	/* a triangle strip: upper left, lower left, upper right, lower right */
	v[0].x = x0; v[0].y = y0; v[0].z = -1.0f; v[0].u = 0.0f; v[0].v = 0.0f;
	v[1].x = x0; v[1].y = y1; v[1].z = -1.0f; v[1].u = 0.0f; v[1].v = 1.0f;
	v[2].x = x1; v[2].y = y0; v[2].z = -1.0f; v[2].u = u1; v[2].v = 0.0f;
	v[3].x = x1; v[3].y = y1; v[3].z = -1.0f; v[3].u = u1; v[3].v = 1.0f;
	for (i = 0; i < 4; i++)
	{
		if (s_on16_shade_on)
		{
			v[i].rgba[0] = s_on16_shade[0]; v[i].rgba[1] = s_on16_shade[1];
			v[i].rgba[2] = s_on16_shade[2]; v[i].rgba[3] = s_on16_shade[3];
		}
		else
			v[i].rgba[0] = v[i].rgba[1] = v[i].rgba[2] = v[i].rgba[3] = 255;
	}

	/* texel times vertex colour, alpha too: the alpha carries the block's opacity */
	mat.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;   /* TEXEL0 * SHADE, rgb AND alpha */
	mat.key.render  = (uint16_t) TGFX_RM_PASS_XLU_SURF_2D;
	/* clamped, or the first and the last pixel would blend in the opposite edge */
	mat.key.flags = (uint32_t) (TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T);
	{
		int pt = s_on16_tex_point;
		if (pt) mat.key.flags |= (uint32_t) TGFX_MF_TEX_POINT;
	}
	mat.tex         = tex;
	/* with a second texture this is text or a bar: opacity from the first, colours from the ramp */
	if (tex1 != TGFX_NULL) {
		mat.tex1 = tex1;
		mat.key.flags |= (uint32_t) TGFX_MF_TEX1;
		mat.key.combine = (uint16_t) TGFX_CC_MULTIBIT_ALPHA_PASS2;
	} else {
		mat.tex1 = TGFX_NULL;
	}
	mat.prim[0] = mat.prim[1] = mat.prim[2] = mat.prim[3] = 255;
	mat.env[0]  = mat.env[1]  = mat.env[2]  = mat.env[3]  = 255;
	if (tex1 != TGFX_NULL) {
		mat.prim[0] = (uint8_t) s_on16_prim[0];
		mat.prim[1] = (uint8_t) s_on16_prim[1];
		mat.prim[2] = (uint8_t) s_on16_prim[2];
		mat.env[0]  = (uint8_t) s_on16_env[0];
		mat.env[1]  = (uint8_t) s_on16_env[1];
		mat.env[2]  = (uint8_t) s_on16_env[2];
		mat.env[3]  = (uint8_t) s_on16_env[3];
	}
	mat.prim_lod    = 0;
	mat.tex_scale_s = 1.0f; mat.tex_scale_t = 1.0f;
	/* not used by a quad, but the renderer loads them with every material */
	mat.tex_q_s     = 0.0f; mat.tex_q_t     = 0.0f;

	{
		TGfxDrawState	ds = *tgfx_drawstate_get_frame();

		/* The render mode of the last Init*Draw or SetRenderMode, whichever that was. All of them blend,
		 * without depth and without fog. */
		tgfx_drawstate_apply_rendermode(&ds, tgfx_drawstate_last_rendermode());
		ds.cy2 = 1;
		/* dt: gfx_compute_depth_state at the site's own cycle (raw index 1 -> the cycle gate
		 * passes) with the live G_ZBUFFER bit and the frame's depth source — no 2-D op emits
		 * either. */
		ds.dt = (tgfx_drawstate_last_zbuf() || ds.dsp) ? 1 : 0;
		/* the fog bit the world left behind */
		ds.gf = (uint8_t) tgfx_drawstate_last_geomfog();

		idx = tgfx_native_stage_dyn_state(v, 4, &mat, TGFX_PRIM_QUADS_NDC, &ds);
	}
	if (idx == 0)
		return 0;
	return 1;
}

/* The whole-block case (every consumer but the bar): `u 0..1` across the quad. */
static int on16_stage(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h)
{
	return on16_stage_uv(ppDLP, tex, x, y, w, h, 1.0f);
}

/* A 16-bit HUD block. The texture is made once, in white; the tint and the opacity (on16_env) are the vertex
 * colour, so the weapon wheel and the sun, whose colour changes every frame, make no new textures. */
static int on16_stage_block(Gfx **ppDLP, void *image, void *opacity, int w, int h,
							float x, float y, float sw, float sh)
{
	static const int white[4] = { 255, 255, 255, 255 };
	TGfxTex	t = on16_tex(image, opacity, w, h, white);
	int		r;

	s_on16_shade[0] = (uint8_t) s_on16_env[0];
	s_on16_shade[1] = (uint8_t) s_on16_env[1];
	s_on16_shade[2] = (uint8_t) s_on16_env[2];
	s_on16_shade[3] = (uint8_t) s_on16_env[3];
	s_on16_shade_on = 1;
	r = on16_stage(ppDLP, t, x, y, sw, sh);
	s_on16_shade_on = 0;
	return r;
}

/* A quad snapped to a quarter pixel, as the N64 did it: text sits between pixels, and the filter shows it. */
static int on16_stage_texrect(Gfx **ppDLP, TGfxTex tex, float x, float y, float w, float h)
{
	int x0 = (int) (x * (1 << 2));
	int x1 = (int) ((x + w) * (1 << 2));
	int y0 = (int) (y * (1 << 2));
	int y1 = (int) ((y + h) * (1 << 2));

	return on16_stage_uv(ppDLP, tex, x0 * 0.25f, y0 * 0.25f,
	                     (x1 - x0) * 0.25f, (y1 - y0) * 0.25f, 1.0f);
}

/* ---- plain boxes ----
 * The menus' bars and frames: the box's own colour and alpha, no texture. */
static int onbox_stage(Gfx **ppDLP, INT32 x1, INT32 y1, INT32 x2, INT32 y2,
					   int r, int g, int b, int a)
{
	TGfxVtxDyn		v[4];
	TGfxMaterial	mat;
	uint32_t		idx;
	float			x0, y0, x1f, y1f;
	int				i;

	tgfx_fill_rect_ndc((float) x1, (float) y1, (float) x2, (float) y2, &x0, &y0, &x1f, &y1f);

	v[0].x = x0;  v[0].y = y0;  v[0].z = -1.0f; v[0].u = 0.0f; v[0].v = 0.0f;
	v[1].x = x0;  v[1].y = y1f; v[1].z = -1.0f; v[1].u = 0.0f; v[1].v = 1.0f;
	v[2].x = x1f; v[2].y = y0;  v[2].z = -1.0f; v[2].u = 1.0f; v[2].v = 0.0f;
	v[3].x = x1f; v[3].y = y1f; v[3].z = -1.0f; v[3].u = 1.0f; v[3].v = 1.0f;
	for (i = 0; i < 4; i++)
		v[i].rgba[0] = v[i].rgba[1] = v[i].rgba[2] = v[i].rgba[3] = 255;

	mat.key.combine = (uint16_t) current_combine_mode;
	mat.key.render  = (uint16_t) current_render_mode;
	mat.key.flags   = 0;
	mat.tex         = TGFX_NULL;
	mat.prim[0] = (uint8_t) r; mat.prim[1] = (uint8_t) g;
	mat.prim[2] = (uint8_t) b; mat.prim[3] = (uint8_t) a;
	mat.env[0]  = mat.env[1]  = mat.env[2]  = mat.env[3]  = 255;
	mat.prim_lod    = 0;
	mat.tex_scale_s = 1.0f; mat.tex_scale_t = 1.0f;
	mat.tex_q_s     = 0.0f; mat.tex_q_t     = 0.0f;

	{
		TGfxDrawState	ds = *tgfx_drawstate_get_frame();

		tgfx_drawstate_apply_rendermode(&ds, tgfx_drawstate_last_rendermode());
		ds.cy2 = 0;
		/* dt: gfx_compute_depth_state at the site's own cycle (0 -> gate passes) with the live
		 * G_ZBUFFER bit and the frame's depth source — the box emits neither. */
		ds.dt = (tgfx_drawstate_last_zbuf() || ds.dsp) ? 1 : 0;
		ds.gf = (uint8_t) tgfx_drawstate_last_geomfog();

		idx = tgfx_native_stage_dyn_state(v, 4, &mat, TGFX_PRIM_QUADS_NDC, &ds);
	}
	if (idx == 0)
		return 0;
	return 1;
}

void COnScreen__Init16BitDraw(Gfx **ppDLP, int opacity)
{
	on16_env(255, 255, 255, opacity);
	s_on16_tex_point = 1;

	CGeometry__SetCombineMode(ppDLP, G_CC_16RGBA_4A__G_CC_PASS2);
	CGeometry__SetRenderMode(ppDLP, G_RM_PASS__G_RM_XLU_SURF2);

}

// --------------------------------------------------------------------------
// Draw 16bit graphic blocks
// --------------------------------------------------------------------------
void COnScreen__Draw16BitGraphic(Gfx **ppDLP, C16BitGraphic *Graphic, INT16 X, INT16 Y)
{
	UINT32 		curx, XCount, YCount ;
	UINT32		width, height ;
	void			*image, *opacity ;
	UINT8			*Part ;

	Part = (UINT8 *)Graphic->m_pPart ;
	YCount = ONSCRN_SW16(Graphic->m_BlocksDown);
	while(YCount--)
	{
		XCount = ONSCRN_SW16(Graphic->m_BlocksAcross) ;

		curx = X ;
		while(XCount--)
		{
			width = ONSCRN_SW32(((C16BitPart *)Part)->m_BlockWidth) ;
			height = ONSCRN_SW32(((C16BitPart *)Part)->m_BlockHeight) ;

			image = ((C16BitPart *)Part)->m_pData ;
			opacity = ((C16BitPart *)Part)->m_pData + (width*height*2);
			/* curx is unsigned: a block left of the screen (the pause box slides in) needs its sign back */
			on16_stage_block(ppDLP, image, opacity, (int) width, (int) height,
						(float) (INT32) curx, (float) Y, (float) width, (float) height);

			curx += width ;
			Part += (width*height*2) + (width*height/2) ;

			// skip 2 long header
			Part += 8 ;
		}
		Y += height ;
	}
}

void COnScreen__Draw16BitScaledGraphic(Gfx **ppDLP, C16BitGraphic *Graphic, float X, float Y, float XScale, float YScale)
{
	float 		curx, XCount, YCount ;
	UINT32		width, height ;
	void			*image, *opacity ;
	UINT8			*Part ;

	Part = (UINT8 *)Graphic->m_pPart ;
	YCount = ONSCRN_SW16(Graphic->m_BlocksDown);
	while(YCount--)
	{
		XCount = ONSCRN_SW16(Graphic->m_BlocksAcross) ;

		curx = X ;
		while(XCount--)
		{
			width = ONSCRN_SW32(((C16BitPart *)Part)->m_BlockWidth) ;
			height = ONSCRN_SW32(((C16BitPart *)Part)->m_BlockHeight) ;
			image = ((C16BitPart *)Part)->m_pData ;
			opacity = ((C16BitPart *)Part)->m_pData + (width*height*2);
			on16_stage_block(ppDLP, image, opacity, (int) width, (int) height,
						curx, Y, (float) width * XScale, (float) height * YScale);

			curx += width * XScale ;
			Part += (width*height*2) + (width*height/2) ;

			// skip 2 long header
			Part += 8 ;
		}
		Y += height * YScale ;
	}
}

// -------------------------------------------------------------------------------------------------------------


// -------------------------------------------------------------------------------------------------------------
//
// ONSCREEN TEXT DISPLAY
// featuring 'Carl Slam (tm)'
//
// -------------------------------------------------------------------------------------------------------------

#define MAX_GAMETEXT		8

int			GameTextIndex ;
t_GameText	GameTextArray[MAX_GAMETEXT] ;

// setup array to be clear
void COnScreen__InitializeGameText(void)
{
	int	i ;

	GameTextIndex = 0;
	for (i=0; i<MAX_GAMETEXT; i++)
	{
		GameTextArray[i].Mode = GAMETEXT_NULL ;
		GameTextArray[i].Id = 0 ;
	}
}


// put entry in next position
t_GameText *COnScreen__AddGameText(char *String)
{
	t_GameText	*active ;

	active = &GameTextArray[GameTextIndex++] ;
	GameTextIndex &= (MAX_GAMETEXT-1) ;

	active->Mode = GAMETEXT_FADEUP ;
	active->String = String ;
	active->Alpha = 0 ;
	active->Scale = 1.0 ;
	active->DisplayTime = 1*FRAME_FPS ;
	active->Id = 0 ;

	return active ;
}


t_GameText *COnScreen__AddGameTextForTime(char *String, FLOAT Secs)
{
	t_GameText	*Active = COnScreen__AddGameText(String) ;
	if (Active)
		Active->DisplayTime = Secs*FRAME_FPS ;
	return Active ;
}


t_GameText	*activeID ;

// add an entry only if this id does not exist
t_GameText *COnScreen__AddGameTextWithId(char *String, int id)
{
	if (COnScreen__SearchForId(id) == FALSE)
	{
		t_GameText	*Active = COnScreen__AddGameText(String) ;
		if (Active)
		{
			Active->Id = id ;
		}
		return Active ;
	}
	else
	{
		activeID->Time = 2 ;	//activeID->DisplayTime ;
		activeID->String = String ;
	}
	return NULL ;
}

BOOL COnScreen__SearchForId(int id)
{
	int	i ;
	t_GameText	*active ;


	for (i=0; i<MAX_GAMETEXT; i++)
	{
		active = &GameTextArray[i] ;
		if (active->Mode != GAMETEXT_NULL)
		{
			if (active->Id == id)
			{
				activeID = active ;
				return TRUE ;
			}
		}
	}
	return FALSE ;
}


void COnScreen__UpdateGameText(Gfx **ppDLP)
{
	int	i, index ;
	int	y ;
	t_GameText	*active ;

	// move text up slightly in cinema modes (key cinema!)
	if (CCamera__InCinemaMode(&GetApp()->m_Camera))
		y = 192 - (MAX_GAMETEXT*18);
	else
		y = 200 - (MAX_GAMETEXT*18);

	index = GameTextIndex ;

	// using billinear interpolation for scaled bitmaps
	COnScreen__InitFontDraw(ppDLP) ;
	CGeometry__SetRenderMode(ppDLP, G_RM_XLU_SURF__G_RM_XLU_SURF2);

	for (i=0; i<MAX_GAMETEXT; i++)
	{
		active = &GameTextArray[index] ;
		if (active->Mode != GAMETEXT_NULL)
		{
			switch (active->Mode)
			{
				case GAMETEXT_FADEUP:
					active->Alpha += (255/8) ;
					if (active->Alpha >=255)
					{
						active->Alpha = 255 ;
						active->Mode = GAMETEXT_DISPLAY ;
						active->Time = active->DisplayTime ;
					}
					active->Scale = sin(active->Alpha * (M_PI/2)/255) ;
					break ;

				case GAMETEXT_DISPLAY:
					active->Scale = 1.0 ;

					active->Time -= frame_increment ;
					if (active->Time <0)
						active->Mode = GAMETEXT_FADEDOWN ;
					break ;

				case GAMETEXT_FADEDOWN:
					active->Scale -= sin(255-(active->Alpha * M_PI/255))/3 ;
					if (active->Scale <0)
						active->Scale = 0 ;
					active->Alpha -= 24 ;
					if (active->Alpha <0)
					{
						active->Alpha = 0 ;
						active->Mode = GAMETEXT_NULL ;
					}
					break ;

			}
			COnScreen__SetFontScale(g_cfg_language ? active->Scale*.8f : active->Scale, active->Scale) ;
			COnScreen__DrawText(ppDLP, active->String, 320/2, y, active->Alpha, TRUE, TRUE) ;
		}

		index++ ;
		index &= (MAX_GAMETEXT-1) ;
		y += 18 ;

	}
}


//-----------------------------------------------------------------------------------------------------
//
// Barrel Scroll o'rama
//
// Spin stuff around a barrel, fading and scaling for distance

void CBarrel__Construct(CBarrel *pThis, int items,
								int x, int y, int xstep, int ystep,
								float speed, int display)
{
	pThis->m_Current = 0 ;				// internally selected item
	pThis->m_Selected = 0 ;				// user chosen item
	pThis->m_CurrentAngle = 0;			// angle of internally chosen item
	pThis->m_SelectedAngle = 0 ;		// angle of chosen item to move to
	pThis->m_delta = 0 ;					// angle difference
	pThis->m_AngleAccel = 0 ;			// acceleration
	pThis->m_ViewAngleOffset = 0 ;	// angle to add to sin position of drawn object to make it spin

	pThis->m_Buffersize = items ;			// items in buffer

	pThis->m_X = x ;
	pThis->m_Y = y ;
	pThis->m_XStep = xstep ;
	pThis->m_YStep = ystep ;
	pThis->m_SpinSpeed = speed ;

	pThis->m_Display = display ;
	pThis->m_DisplayStep = (M_PI*2)/(float)display ;

	pThis->m_Direction = BARREL_UP ;

}

void CBarrel__Update(CBarrel *pThis)
{
	pThis->m_SelectedAngle = pThis->m_Selected * pThis->m_DisplayStep ;
	// if current is different from selected, find angle difference,
	// and interpolate to it.
	if (pThis->m_SelectedAngle != pThis->m_CurrentAngle)
	{
		// get difference in radians
		pThis->m_delta = pThis->m_SelectedAngle - pThis->m_CurrentAngle ;

		// if direction was DOWN, make sure accel correct sign
		if (pThis->m_Direction == BARREL_DOWN)
		{
			while (pThis->m_delta < 0)
				pThis->m_delta += (pThis->m_Buffersize * pThis->m_DisplayStep) ;
		}
		// direction was UP, make sure accel correct sign
		else
		{
			while (pThis->m_delta > 0)
				pThis->m_delta -= (pThis->m_Buffersize * pThis->m_DisplayStep) ;
		}


		pThis->m_AngleAccel = pThis->m_delta / pThis->m_SpinSpeed ;
		pThis->m_CurrentAngle += pThis->m_AngleAccel ;
		pThis->m_ViewAngleOffset += pThis->m_AngleAccel ;

		if (pThis->m_CurrentAngle < 0)
			pThis->m_CurrentAngle += (pThis->m_Buffersize * pThis->m_DisplayStep) ;
		else if (pThis->m_CurrentAngle > (pThis->m_Buffersize * pThis->m_DisplayStep))
			pThis->m_CurrentAngle -= (pThis->m_Buffersize * pThis->m_DisplayStep) ;


		// reached selected item (or very close to it), stop it
		if (fabs(pThis->m_delta) < 0.01)
		{
			pThis->m_CurrentAngle = pThis->m_SelectedAngle ;
			pThis->m_Current = pThis->m_Selected ;
			pThis->m_AngleAccel = 0;
			pThis->m_ViewAngleOffset = 0;
		}
	}

	// move along array to avoid 'popping'
	while (pThis->m_ViewAngleOffset >= pThis->m_DisplayStep)
	{
		pThis->m_ViewAngleOffset -= pThis->m_DisplayStep ;
		pThis->m_Current++ ;
		if (pThis->m_Current >= pThis->m_Buffersize)
			pThis->m_Current = 0 ;
	}
	while (pThis->m_ViewAngleOffset <= -pThis->m_DisplayStep)
	{
		pThis->m_ViewAngleOffset += pThis->m_DisplayStep ;
		pThis->m_Current-- ;
		if (pThis->m_Current < 0)
			pThis->m_Current = pThis->m_Buffersize-1 ;
	}
}


void CBarrel__Draw(CBarrel *pThis, Gfx **ppDLP)
{
	float	XPos, YPos ;
	int	i, index ;
	float	angle, alpha ;

	// draw list, starting with current
	pThis->InitGraphics(ppDLP) ;

	// item to start with
	i = pThis->m_Display/2 ;
	index = pThis->m_Current ;
	while (i--)
	{
		index-- ;
		if (index <0)
			index += pThis->m_Buffersize ;
	}

	// check incase not enough items!

	for (i=0 ; i<pThis->m_Display; i++)
	{
		angle = i*(3.141592654*2) / pThis->m_Display ;
		angle += 3.141592654 ;
		angle -= pThis->m_ViewAngleOffset ;

		XPos = pThis->m_X ;
		YPos = pThis->m_Y ;
		XPos += pThis->m_XStep * cos(angle) ;
		YPos += pThis->m_YStep * sin(angle) ;

		alpha = 128+(127*cos(angle)) ;

		if (alpha >0)
		{
			pThis->DrawItem(ppDLP,
								 index, XPos, YPos,
								 0.6+(0.4*cos(angle)), 0.6+(0.4*cos(angle)),
								 alpha) ;
		}
		index++ ;
		if (index > pThis->m_Buffersize-1)
			index = 0 ;
	}
}


//-----------------------------------------------------------------------------------------------------
// an attempt at a map
//-----------------------------------------------------------------------------------------------------

/* The frame readout (OPTIONS > DISPLAY "frame stats", turok.cfg perf_readout; numbers from
 * port/include/turok_perfstats.h): three lines of the small HUD font, right-aligned in the bottom-right corner,
 * clear of the health and ammo (bottom left, the ammo ends near x 150), lives (top left), tokens and run/walk
 * (top right) and the air and boss bars (top centre); with the HUD on the bottom screen, at the very bottom there. Not drawn while the game is paused (the menus sit there).
 *
 * ONE draw: the text is rasterised on the CPU into one RGBA32 texture, rewritten in place when the text changes
 * (twice a second, tgfx_tex_update), and staged as a single unscaled, point-sampled quad, so each glyph texel lands on one pixel of the 3DS top
 * screen. Drawn glyph by glyph it was 80+ extra 2-D draws a frame (measured on the host: 374 -> 456 at warp
 * 2000), several milliseconds on an Old 3DS, which would have skewed the very numbers it shows.
 * Called once per drawn frame while the readout is on; it also hands the game's warp id and pause state to
 * perf.log. */
#define PERF_TEX_W			256		/* texture size: 20 glyphs of 8 px plus the shadow fit in 256 x 32 */
#define PERF_TEX_H			32
#define PERF_READOUT_RIGHT	314		/* the texture's right edge, HUD x */
#define PERF_READOUT_Y		202		/* its top, HUD y: three 10 px rows end at 232 */
#define PERF_READOUT_STEP	10
#define PERF_BELOW_RIGHT	256		/* on the bottom screen: left of the map's buttons ... */
#define PERF_BELOW_Y		211		/* ... its three rows at the very bottom */

static uint8_t	s_perf_pix[PERF_TEX_W * PERF_TEX_H * 4] ;
static TGfxTex	s_perf_tex = TGFX_NULL ;
static int		s_perf_serial = -1 ;

/* The small font's glyph index for a character (COnScreen__WriteSmallText's table), 0 = blank. */
static int perf_glyph(int c)
{
	static const char sym[] = "!\"#'*+,-./:=?@(){}&" ;
	static const unsigned char code[] = { 0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x3b,0x3c,0x3d,
										  0x3e,0x3f,0x40,0x41,0x0d,0x0e,0x0b,0x0c,0x0a } ;
	int i ;
	if (c >= '0' && c <= '9') return c - 0x20 ;
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return (c & 0x1f) + 0x19 ;
	for (i = 0; sym[i]; i++)
		if (sym[i] == c) return code[i] ;
	return 0 ;
}

/* The font has no percent sign: one bit a texel, 7 rows, in the weight of its other glyphs. */
static const UINT8	s_percent_glyph[8] = { 0x62, 0x66, 0x0c, 0x18, 0x30, 0x66, 0x46, 0x00 } ;

/* One line of the small font into an RGBA32 image `tw` texels wide: a black shadow one pixel down-right (pass 0), then the
 * glyphs (pass 1), white fading to light grey down each 8-pixel row like the HUD's own ramp. */
static void small_raster(uint8_t *pix, int tw, int x0, int y0, const char *line, int len, int pass)
{
	const int off = pass ? 0 : 1 ;
	int k, gx, gy ;
	for (k = 0; k < len; k++)
	{
		const int pct = line[k] == '%' ;
		const int g = perf_glyph(line[k]) ;
		const UINT8 *src = &SmallFont[g * 64] ;
		if (!g && !pct) continue ;
		for (gy = 0; gy < 8; gy++)
		{
			const UINT8 *row = src + gy * 8 ;
			uint8_t *d = &pix[((y0 + gy + off) * tw + x0 + off + 8 * k) * 4] ;
			const int w = 255 - gy * 6 ;
			if (!pct && !(row[0] | row[1] | row[2] | row[3]))
				continue ;					/* an empty row (most of them) */
			for (gx = 0; gx < 8; gx++, d += 4)	/* the 16x8 cell's ink is in columns 0..7 */
			{
				const int nib = pct ? ((s_percent_glyph[gy] >> (7 - gx)) & 1) * 15
									: (gx & 1) ? (row[gx >> 1] & 0x0f) : (row[gx >> 1] >> 4) ;
				const int a = nib * 17 ;
				if (!nib) continue ;
				if (!pass)
				{	/* shadow: black */
					if (a > d[3]) { d[0] = d[1] = d[2] = 0 ; d[3] = (uint8_t) a ; }
				}
				else
				{	/* glyph over the shadow */
					d[0] = d[1] = d[2] = (uint8_t) ((w * a + d[0] * (255 - a)) / 255) ;
					if (a > d[3]) d[3] = (uint8_t) a ;
				}
			}
		}
	}
}

static void perf_raster(void)
{
	int pass, li ;
	memset(s_perf_pix, 0, sizeof s_perf_pix) ;
	for (pass = 0; pass < 2; pass++)
		for (li = 0; li < 3; li++)
		{
			const char *line = turok_perf_line(li) ;
			int len ;
			if (!line) continue ;
			len = (int) strlen(line) ;
			if (len > (PERF_TEX_W - 10) / 8) len = (PERF_TEX_W - 10) / 8 ;
			/* the first column is >= 1, and a glyph's 8 ink columns end inside */
			small_raster(s_perf_pix, PERF_TEX_W, PERF_TEX_W - 1 - 8 * len - 8, li * PERF_READOUT_STEP, line, len, pass) ;
		}
}

/* The text image in *pTex: rewritten in place, created again only if it lost its image. */
static void small_tex_put(TGfxTex *pTex, int w, int h, const uint8_t *pix, uint64_t key)
{
	if (*pTex != TGFX_NULL && tgfx_tex_update(*pTex, pix))
		return ;
	tgfx_owner_release(pTex) ;	/* a dead handle: freed at the end of the frame */
	tgfx_owner_begin(pTex) ;
	*pTex = tgfx_tex_create(w, h, TGFX_TF_RGBA32, pix, key) ;
	tgfx_owner_end() ;
}

void COnScreen__DrawPerfReadout(Gfx **ppDLP, int WarpID, BOOL Paused)
{
	const int serial = turok_perf_serial() ;

	turok_perf_game(WarpID, Paused ? 1 : 0) ;
	if (Paused || !turok_perf_line(0))		/* hidden under the pause and options menus */
		return ;
	if (serial != s_perf_serial || s_perf_tex == TGFX_NULL)
	{
		turok_perf_self(0) ;
		perf_raster() ;
		small_tex_put(&s_perf_tex, PERF_TEX_W, PERF_TEX_H, s_perf_pix, 0x7065726672656164ULL) ;	/* "perfread": its own key */
		turok_perf_self(1) ;
		s_perf_serial = serial ;
	}
	if (s_perf_tex == TGFX_NULL)
		return ;
	if (COnScreen__HudBelow())		/* with the HUD: COnScreen__DrawBelow */
	{
		s_PerfBelow = serial + 1 ;
		return ;
	}
	COnScreen__Init16BitDraw(ppDLP, 255) ;		/* point sampling, white ENV: the texels as they are */
	on16_stage_texrect(ppDLP, s_perf_tex, (float) (PERF_READOUT_RIGHT - PERF_TEX_W), (float) PERF_READOUT_Y,
					   (float) PERF_TEX_W, (float) PERF_TEX_H) ;
}

static void COnScreen__DrawPerfBelow(Gfx **ppDLP)
{
	COnScreen__Init16BitDraw(ppDLP, 255) ;
	on16_stage_texrect(ppDLP, s_perf_tex, (float) (PERF_BELOW_RIGHT - PERF_TEX_W), (float) PERF_BELOW_Y,
					   (float) PERF_TEX_W, (float) PERF_TEX_H) ;
}

#ifdef THREEDS_UPDATER
/* The update line (turok_updater.h), under the title menu box: like the readout one image and one draw however long the
 * text is, because it also runs along the attract demos. The image changes only with the text. */
#define UPDLINE_TEX_W		512
#define UPDLINE_TEX_H		16
#define UPDLINE_Y			230		/* HUD y: its 8 px and the shadow end at the screen's last row */

void COnScreen__DrawUpdateLine(Gfx **ppDLP)
{
	static uint8_t	s_pix[UPDLINE_TEX_W * UPDLINE_TEX_H * 4] ;
	static TGfxTex	s_tex = TGFX_NULL ;
	static char		s_shown[64] ;
	char			line[64] ;
	const int		how = turokUpdaterLine(line, sizeof line) ;
	const int		len = how == TUROK_UPD_LINE_NONE ? 0 : (int) strlen(line) ;
	const int		width = 8 * len ;

	if (!len)
		return ;
	if (s_tex == TGFX_NULL || strcmp(line, s_shown))
	{
		memset(s_pix, 0, sizeof s_pix) ;
		small_raster(s_pix, UPDLINE_TEX_W, 0, 0, line, len, 0) ;
		small_raster(s_pix, UPDLINE_TEX_W, 0, 0, line, len, 1) ;
		small_tex_put(&s_tex, UPDLINE_TEX_W, UPDLINE_TEX_H, s_pix, 0x7570646c696e6520ULL) ;	/* "updline " */
		strcpy(s_shown, line) ;
	}
	if (s_tex == TGFX_NULL)
		return ;
	COnScreen__Init16BitDraw(ppDLP, 255) ;		/* point sampling, white ENV: the texels as they are */
	on16_stage_texrect(ppDLP, s_tex, (float) (how == TUROK_UPD_LINE_SCROLLS ? turokUpdaterLineX(width) : (320 - width) / 2),
					   (float) UPDLINE_Y, (float) UPDLINE_TEX_W, (float) UPDLINE_TEX_H) ;
}
#endif
