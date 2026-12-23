// sun.cpp
//

#include "stdafx.h"
#include "sun.h"
#include "tengine.h"
#include "scaling.h"
#include "geometry.h"
#include "textload.h"
#include "tmove.h"

#include "debug.h"

#ifdef PLATFORM_PORT
#include "turok_gfx.h"      /* the sun probe: rendered depth at the sun (S12) */
#include "turok_fx.h"       /* the effects' game-side reads (below) */
#endif

/////////////////////////////////////////////////////////////////////////////

// globals
CSun		sun;

// CSunFrameData
/////////////////////////////////////////////////////////////////////////////

void CSunFrameData__Construct(CSunFrameData *pThis)
{
	pThis->m_Visible = FALSE;
	pThis->m_VisibleZ = FALSE;
}

// called every frame when RDP is complete
void CSunFrameData__RDPComplete(CSunFrameData *pThis)
{
	unsigned short		*zValues;
	int					i, v;

	// depth data must be on own cache line
	osInvalDCache(pThis->m_DepthData, 2*sizeof(u64));

	// should only be called by scheduler when last RDP task is complete

#ifdef PLATFORM_PORT
	/* The port has no z-block in m_DepthData: CSun__ReadZDepth takes sun.m_Opacity from the
	 * renderer's own depth probe (Sun__TakeProbe). Propagate visibility only. */
	{
		sun.m_Visible = pThis->m_Visible;
		return;
	}
#endif

	if (pThis->m_Visible)
	{
		zValues = (unsigned short*) pThis->m_DepthData;
		
		v = 0;
		for (i=0; i<8; i++)
		{
			if (zValues[i] > 0xfff0)
			{
				if (i == pThis->m_DepthPos)
					v += 3;	// sun pixel is weighted 3 times surrounding pixels
				else
					v++;		// surrounding pixel
			}
		}
		sun.m_Opacity = v*(1.0/10.0);
	}

	sun.m_Visible = pThis->m_Visible;
}

// CSun
/////////////////////////////////////////////////////////////////////////////

void CSun__Construct(CSun *pThis)
{
	pThis->m_vDir.x = -0.667424;
	pThis->m_vDir.y = 2*0.476731;
	pThis->m_vDir.z = -0.572078;
	CVector3__Normalize(&pThis->m_vDir);

	pThis->m_Visible = FALSE;
}

void CSun__SetSunDir(CSun *pThis, CVector3 *pvDir)
{
	pThis->m_vDir = *pvDir;
	
	CVector3__Normalize(&pThis->m_vDir);
}

// read sun visibility and position
void CSun__GetSunData(CSun *pThis, BOOL *pVisible, float *pX, float *pY, float *pOpacity)
{
	OSPri					ospri;

	ospri = osGetThreadPri(NULL);
	osSetThreadPri(NULL, PRIORITY_SCHEDLOCK);

	// m_Visible and m_Opacity are accessed by two threads, so they need synchronization
	*pVisible = pThis->m_Visible;
	*pOpacity = pThis->m_Opacity;

	osSetThreadPri(NULL, ospri);

	*pX = pThis->m_ScreenX;
	*pY = pThis->m_ScreenY;
}

#ifdef PLATFORM_PORT
/* Sun occlusion from the rendered depth. The N64 copies an 8x1 z-block around the sun's pixel after the
 * world is drawn and counts the samples still at the far value: the sun is hidden exactly where drawn
 * geometry covers it. The port asks its renderer the same question (tgfx_native_stage_sun_probe): the
 * probe is staged here, replays after the world and before the weapon's depth reset, and its answer
 * arrives once that frame has rendered, i.e. one frame later, as on the N64 (RDPComplete).
 * The points are where the sun star is DRAWN (tgfx_hud_ndc, the star's own mapping), so the star is
 * hidden by whatever is drawn under it. (vault: turok/findings/sun-occlusion-rendered-depth) */

/* The footprint, in N64 screen pixels around the sun: the centre weighted 3 like the N64's sun pixel,
 * eight neighbours 3 px out, so the flare fades as the sun slides behind an edge. */
#define SUN_PROBE_REACH		3.0f
#define SUN_PROBE_POINTS	9
static const signed char	kSunProbeOffset[SUN_PROBE_POINTS][2] =
	{ {0,0}, {-1,0}, {1,0}, {0,-1}, {0,1}, {-1,-1}, {1,-1}, {-1,1}, {1,1} };
#define SUN_PROBE_WEIGHT_SUM	11

/* The light shafts (fx_rays) also ask how much of the sky round the sun is clear: two rings of eight points, as wide
 * as the light they judge. */
#define SUN_RING_POINTS		16
static float s_fSunOpen;
static void Sun__RingPoint(int i, float *pX, float *pY)
{
	static const float	kDir[8][2] = { {1,0}, {.7071f,.7071f}, {0,1}, {-.7071f,.7071f}, {-1,0}, {-.7071f,-.7071f}, {0,-1}, {.7071f,-.7071f} };
	const float			fReach = (i < 8) ? 36.0f : 90.0f;

	*pX += fReach * kDir[i & 7][0];
	*pY += fReach * kDir[i & 7][1];
}

/* TRUE when the previous frame staged a probe, so the next result measured the sun as it is now; the second says
 * it asked for the sun star (the player stands in the sun), not only for the light shafts' rings. */
static BOOL s_bSunProbed, s_bStarProbed;

/* TRUE when this frame's probe waits for CSun__StageCinemaProbe (see CSun__ReadZDepth). */
static BOOL s_bSunProbeDeferred;

/* Opacity from a finished probe: 1.0 = every point saw the far plane, 0.0 = all covered. */
static float Sun__ProbeOpacity(uint32_t Mask)
{
	int		i, v;

	v = 0;
	for (i = 0; i < SUN_PROBE_POINTS; i++)
	{
		if (Mask & (1u << i))
			v += (i == 0) ? 3 : 1;
	}

	return (float) v * (1.0f / (float) SUN_PROBE_WEIGHT_SUM);
}

/* Take the last finished probe into sun.m_Opacity. A result from before a frame without the sun is
 * stale, so the opacity restarts at 0 (hidden until measured) instead of flashing an old value. */
static void Sun__TakeProbe(void)
{
	uint32_t		mask;

	if (tgfx_sun_probe_result(&mask) && s_bSunProbed)
	{
		if (s_bStarProbed)
			sun.m_Opacity = Sun__ProbeOpacity(mask);
		s_fSunOpen = (float) __builtin_popcount(mask >> SUN_PROBE_POINTS) * (1.0f / (float) SUN_RING_POINTS);
	}
	if (!s_bStarProbed)
		sun.m_Opacity = 0.0f;

	s_bSunProbed = s_bStarProbed = FALSE;
}

static BOOL CSun__InSun(void)
{
	return CTurokMovement.InSun || GetApp()->m_WarpID == CREDITS_WARP_ID;
}

/* The light shafts are wanted: the setting, and a level the sun shines on. */
static BOOL Sun__RaysOn(void)
{
	return g_cfg_fx_rays && turok_sunlight_level_sunlit() && !CCamera__InCinemaMode(&GetApp()->m_Camera);
}

static void Sun__StageProbe(float X, float Y)
{
	float			ndc[SUN_PROBE_POINTS + SUN_RING_POINTS][2];
	int			i, n = SUN_PROBE_POINTS;

	for (i = 0; i < SUN_PROBE_POINTS; i++)
	{
		tgfx_hud_ndc(X + SUN_PROBE_REACH * (float) kSunProbeOffset[i][0],
						 Y + SUN_PROBE_REACH * (float) kSunProbeOffset[i][1],
						 &ndc[i][0], &ndc[i][1]);
	}

	if (Sun__RaysOn())
	{
		for (i = 0; i < SUN_RING_POINTS; i++, n++)
		{
			float	x = X, y = Y;

			Sun__RingPoint(i, &x, &y);
			tgfx_hud_ndc(x, y, &ndc[n][0], &ndc[n][1]);
		}
	}

	s_bStarProbed = CSun__InSun();
	s_bSunProbed = (tgfx_native_stage_sun_probe((const float (*)[2]) ndc, n) != 0);
}

/* Called by CScene__Draw once the world is drawn: stages the probe a cinema frame asked for. */
void CSun__StageCinemaProbe(void)
{
	if (!s_bSunProbeDeferred)
		return;

	s_bSunProbeDeferred = FALSE;
	Sun__StageProbe(sun.m_ScreenX, sun.m_ScreenY);
}

#endif /* PLATFORM_PORT */

// must call every frame for CSunFrame__RDPComplete() to work properly
void CSun__ReadZDepth(CSun *pThis, Gfx **ppDLP)
{
	int					alignedX;
	unsigned short		*pSource, *pDest;
	CVector3				vOffset, vPos;
	int					x, y,
							xm3;
	CSunFrameData		*pSunFrame;

	
	pSunFrame = CEngineApp__GetSunFrameData(GetApp());

#ifdef PLATFORM_PORT
	Sun__TakeProbe();

	if (!CSun__InSun() && !Sun__RaysOn())
	{
		pSunFrame->m_Visible = FALSE;
		return;
	}
#else

	if (		(!CTurokMovement.InSun)
			&& (!(GetApp()->m_WarpID == CREDITS_WARP_ID)) )
	{
		pSunFrame->m_Visible = FALSE;
		return;
	}
#endif
	
	// calculate visibility

#define SUN_DISTANCE		1000*SCALING_FACTOR
	CVector3__MultScaler(&vOffset, &pThis->m_vDir, SUN_DISTANCE);
	CVector3__Add(&vPos, &(CEngineApp__GetEyePos(GetApp())), &vOffset);
	
	pSunFrame->m_Visible = CViewVolume__IsOverlappingNoFarClip(&view_volume, 1, &vPos);

	if (!pSunFrame->m_Visible)
		return;
#ifdef PLATFORM_PORT
	pSunFrame->m_Visible = CSun__InSun();	/* the star shows only there; the shafts need the rings alone */
#endif

	CEngineApp__GetScreenCoordinates(GetApp(), &vPos, &pThis->m_ScreenX, &pThis->m_ScreenY);

	x = (int) pThis->m_ScreenX;
	y = (int) pThis->m_ScreenY;

	x = max(0, min(SCREEN_WD-1, x));
	y = max(0, min(SCREEN_HT-1, y));

	xm3 = max(0, x-3);

#ifdef PLATFORM_PORT
	/* The z-block copy becomes the renderer's probe. Nothing is emitted into the display list, so on
	 * the port this function is state-free apart from m_Visible / m_Opacity. In a cinema the game
	 * draws the player, and so calls this, BEFORE the world: the N64's copy then read an empty z-buffer
	 * and never hid the sun (its glare still draws in cinemas). The probe waits for the world there. */
	{
		if (CCamera__InCinemaMode(&GetApp()->m_Camera))
			s_bSunProbeDeferred = TRUE;
		else
			Sun__StageProbe(pThis->m_ScreenX, pThis->m_ScreenY);
		(void) pSource; (void) alignedX; (void) xm3; (void) x; (void) y;
		return;
	}
#endif

	alignedX = xm3 & 0xfffffffc;
	pSunFrame->m_DepthPos = x - alignedX;

	pSource = &zbuffer[alignedX + y*SCREEN_WD];
	pDest = (unsigned short*) pSunFrame->m_DepthData;

	CTextureLoader__InvalidateTextureCache();

	// leaves in copy mode
}


#ifdef PLATFORM_PORT
// -------- graphics effects: the game-side reads (port/include/turok_fx.h) --------
// Read-only: the camera eye and axes and the sun's screen position, visibility, probe opacity and
// direction, copied into the per-frame FX input block. Nothing here writes game state. The sun is read
// field by field: CSun__GetSunData raises the calling thread's priority, which is not a read.

static void fxgame_norm(float v[3])
{
	float m = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
	if (TURFX_LT(1.0e-12f, m))	// an integer-key compare: no vcmp/vmrs (CLAUDE.md 9c R3)
	{
		m = 1.0f / sqrtf(m);
		v[0] *= m; v[1] *= m; v[2] *= m;
	}
}

void turok_fx_game_view(TurokFxFrame *f)
{
	CEngineApp	*a = GetApp();
	const float	*p = f->proj;

	f->eye[0] = a->m_vTCorners[0].x;
	f->eye[1] = a->m_vTCorners[0].y;
	f->eye[2] = a->m_vTCorners[0].z;
	// The world projection carries the camera (clip = world * P, row-vector layout P[i][j] = p[i*4+j]):
	// clip x and y run along the camera's right and up axes, and clip w is the distance along forward.
	f->right[0] = p[0];  f->right[1] = p[4];  f->right[2] = p[8];
	f->up[0]    = p[1];  f->up[1]    = p[5];  f->up[2]    = p[9];
	f->fwd[0]   = p[3];  f->fwd[1]   = p[7];  f->fwd[2]   = p[11];
	fxgame_norm(f->right);
	fxgame_norm(f->up);
	fxgame_norm(f->fwd);
	// N64 null-tolerance: a forward of zero (no projection yet) falls back to the corner average.
	if (!TURFX_LT(1.0e-12f, f->fwd[0] * f->fwd[0] + f->fwd[1] * f->fwd[1] + f->fwd[2] * f->fwd[2]))
	{
		f->fwd[0] = (a->m_vTCorners[1].x + a->m_vTCorners[2].x + a->m_vTCorners[3].x + a->m_vTCorners[4].x) * 0.25f - f->eye[0];
		f->fwd[1] = (a->m_vTCorners[1].y + a->m_vTCorners[2].y + a->m_vTCorners[3].y + a->m_vTCorners[4].y) * 0.25f - f->eye[1];
		f->fwd[2] = (a->m_vTCorners[1].z + a->m_vTCorners[2].z + a->m_vTCorners[3].z + a->m_vTCorners[4].z) * 0.25f - f->eye[2];
		fxgame_norm(f->fwd);
	}
	f->sun_visible = sun.m_Visible ? 1 : 0;
	f->sun_x = sun.m_ScreenX;
	f->sun_y = sun.m_ScreenY;
	f->sun_opacity = sun.m_Opacity;
	f->sun_on = Sun__RaysOn();
	f->sun_open = s_fSunOpen;
	f->sun_dir[0] = sun.m_vDir.x;
	f->sun_dir[1] = sun.m_vDir.y;
	f->sun_dir[2] = sun.m_vDir.z;
	fxgame_norm(f->sun_dir);
	if (g_cfg_fx_heat || g_cfg_fx_grass >= 2)	// the heat warp's waves and the grass's sway run on it
		turok_fx_game_heat_clock(&f->heat_fields, &f->heat_sub);
}

float turok_fx_game_ground(float x, float z, int *ok)
{
	CScene	*sc = &GetApp()->m_Scene;
	*ok = 0;
	if (!sc->m_pPlayer || !sc->m_pPlayer->ah.ih.m_pCurrentRegion)
		return 0.0f;
	*ok = 1;
	return CGameRegion__GetGroundHeight(sc->m_pPlayer->ah.ih.m_pCurrentRegion, x, z);
}

// -------- the heat warp's game-side reads (port/include/turok_fx.h seam 6) --------
// Both read only. The collision block is PEEKED (CCacheEntry__GetDataPtr): CCacheEntry__GetData stamps the
// entry's age and relinks the cart cache's LRU list, which is game state the discard policy reads (vault
// findings/draw-only-effects-must-peek-the-cart-cache).
#include "regtype.h"
#include "cartdir.h"
extern void *malloc(__SIZE_TYPE__);
extern void free(void *);

static int fxgame_lava_regions(CGameRegion **regions, CROMRegionSet **sets)
{
	CEngineApp		*a = GetApp();
	CScene			*s = &a->m_Scene;
	CIndexedSet		isC;
	CUnindexedSet	usR, usA;
	void			*data;
	int				nReg;
	if (!cache_is_valid || !s->m_pceCollision)
		return -1;
	data = CCacheEntry__GetDataPtr(s->m_pceCollision);
	if (!data)
		return -1;
	CIndexedSet__ConstructFromRawData(&isC, data, FALSE);
	CUnindexedSet__ConstructFromRawData(&usR, CIndexedSet__GetBlock(&isC, CART_COLLISION_usRegions), FALSE);
	CUnindexedSet__ConstructFromRawData(&usA, CIndexedSet__GetBlock(&isC, CART_COLLISION_usRegionAttributes), FALSE);
	*regions = (CGameRegion *) CUnindexedSet__GetBasePtr(&usR);
	*sets = (CROMRegionSet *) CUnindexedSet__GetBasePtr(&usA);
	nReg = (int) CUnindexedSet__GetBlockCount(&usR);
	CIndexedSet__Destruct(&isC);
	CUnindexedSet__Destruct(&usR);
	CUnindexedSet__Destruct(&usA);
	return nReg;
}

static void fxgame_corner(const CGameRegion *r, int c, float o[3])
{
	CVector3 v;
	memcpy(&v, &r->m_pCorners[c]->m_vCorner, sizeof v);
	o[0] = v.x; o[1] = v.y; o[2] = v.z;
}

static uint32_t fxgame_mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

// The collision's content signature: the region count and three regions' corners, as raw bits (a cart-cache move
// keeps them). 0 when a probed region is bad.
static int fxgame_signature(const CGameRegion *regions, int nReg, uint32_t *out)
{
	int				probe[3], i, c;
	uint32_t		h = 2166136261u;
	probe[0] = 0; probe[1] = nReg / 2; probe[2] = nReg - 1;
	h = fxgame_mix(h, (uint32_t) nReg);
	for (i = 0; i < 3; i++)
	{
		const CGameRegion *r = &regions[probe[i]];
		if (PORT_REGION_BAD(r))
			return 0;
		for (c = 0; c < 3; c++)
		{
			float p[3];
			uint32_t b[3];
			fxgame_corner(r, c, p);
			memcpy(b, p, sizeof b);
			h = fxgame_mix(fxgame_mix(fxgame_mix(h, b[0]), b[1]), b[2]);
		}
	}
	*out = h;
	return 1;
}

int turok_fx_game_lava(float *tri, uint8_t *edge, uint16_t *pool, uint8_t *molten, int max, uint32_t *sig)
{
	CGameRegion		*regions = NULL;
	CROMRegionSet	*sets = NULL;
	int				nReg = fxgame_lava_regions(&regions, &sets), i, c, k, nl = 0, npool = 0;
	int32_t			*map;
	uint32_t		h;
	if (nReg <= 0 || !regions || !sets)
		return -1;
	if (!fxgame_signature(regions, nReg, &h))
		return -1;
	if (sig)
		*sig = h;
	if (!tri)
		return 0;
	map = (int32_t *) malloc((__SIZE_TYPE__) nReg * sizeof(int32_t));
	if (!map)
		return 0;
	// the lava regions: the damage flag OR the lava ground material
	for (i = 0; i < nReg; i++)
	{
		const CGameRegion *r = &regions[i];
		const CROMRegionSet *rs = &sets[r->m_nRegionSet];
		map[i] = -1;
		if (!((rs->m_dwFlags & REGFLAG_LAVA) || rs->m_GroundMat == REGMAT_LAVA) || PORT_REGION_BAD(r) || nl >= max)
			continue;
		map[i] = nl;
		for (c = 0; c < 3; c++)
			fxgame_corner(r, c, &tri[nl * 9 + c * 3]);
		pool[nl] = (uint16_t) nl;          // union-find parent while building
		nl++;
	}
	// pools: lava regions joined across shared edges; a border edge has no lava neighbour
	for (i = 0; i < nReg; i++)
	{
		const CGameRegion *r = &regions[i];
		uint8_t em = 0;
		if (map[i] < 0)
			continue;
		for (c = 0; c < 3; c++)
		{
			const CGameRegion *nb = r->m_pNeighbors[c];
			int ni = (nb && nb >= regions && nb < regions + nReg) ? (int) (nb - regions) : -1;
			int a2 = map[i], b2 = (ni >= 0) ? map[ni] : -1;
			if (b2 < 0) { em |= (uint8_t) (1u << c); continue; }
			while (pool[a2] != a2) a2 = pool[a2];
			while (pool[b2] != b2) b2 = pool[b2];
			if (a2 != b2) pool[a2 > b2 ? a2 : b2] = (uint16_t) (a2 < b2 ? a2 : b2);
		}
		edge[map[i]] = em;
	}
	// pool ids 0..254. A union always makes the smaller root the parent, so every parent index is smaller
	// than its child: one forward pass labels a root and copies the (already final) label of a parent.
	for (i = 0; i < nl; i++)
	{
		if (pool[i] == i) { pool[i] = (uint16_t) (0x8000u | (unsigned) (npool < 254 ? npool : 254)); if (npool < 254) npool++; }
		else pool[i] = pool[pool[i]];
	}
	for (i = 0; i < nl; i++) pool[i] &= 0x7FFFu;
	for (k = 0; k < 255; k++) molten[k] = 0;
	for (i = 0; i < nReg; i++)
		if (map[i] >= 0 && sets[regions[i].m_nRegionSet].m_GroundMat == REGMAT_LAVA)
			molten[pool[map[i]]] = 1;
	free(map);
	return nl;
}

// fx_grass (turok_fx.h seam 7): the water regions as boxes (REGFLAG_HASWATER, the flag AI_GetWaterHeight reads) with the
// water surface of their region set, peeked like the lava above. Load-time and level-change only (cold).
#include "turok_grassbake.h"
#ifdef TUROK_GRASSBAKE_HOST
/* The ground-detail mask bake (host developer builds): which active-flag values the level's region sets carry
 * (seen[v] = 1). The player's region set's flags decide which instances draw (scene.c CScene__IsActive), so two
 * instances are ever seen together only if one region's flags meet both. Returns the region count, -1 without one. */
int turok_fx_game_region_active_flags(unsigned char seen[256])
{
	CGameRegion		*regions = NULL;
	CROMRegionSet	*sets = NULL;
	int				nReg = fxgame_lava_regions(&regions, &sets), i;
	if (nReg <= 0 || !regions || !sets)
		return -1;
	for (i = 0; i < nReg; i++)
		if (!PORT_REGION_BAD(&regions[i]))
			seen[sets[regions[i].m_nRegionSet].m_bActiveFlags] = 1;
	return nReg;
}
#endif

int turok_fx_game_water_boxes(float *box, float *elev, int max, uint32_t *sig)
{
	CGameRegion		*regions = NULL;
	CROMRegionSet	*sets = NULL;
	int				nReg = fxgame_lava_regions(&regions, &sets), i, c, n = 0;
	uint32_t		h;
	if (nReg <= 0 || !regions || !sets)
		return -1;
	if (!fxgame_signature(regions, nReg, &h))
		return -1;
	if (sig)
		*sig = h;
	if (!box)
		return 0;
	for (i = 0; i < nReg && n < max; i++)
	{
		const CGameRegion *r = &regions[i];
		float p[3], b[4];
		if (!(r->m_wFlags & REGFLAG_HASWATER) || PORT_REGION_BAD(r))
			continue;
		fxgame_corner(r, 0, p);
		b[0] = b[1] = p[0];
		b[2] = b[3] = p[2];
		for (c = 1; c < 3; c++)
		{
			fxgame_corner(r, c, p);
			if (TURFX_LT(p[0], b[0])) b[0] = p[0];
			if (TURFX_LT(b[1], p[0])) b[1] = p[0];
			if (TURFX_LT(p[2], b[2])) b[2] = p[2];
			if (TURFX_LT(b[3], p[2])) b[3] = p[2];
		}
		memcpy(&box[n * 4], b, sizeof b);
		elev[n] = sets[r->m_nRegionSet].m_WaterElevation;
		n++;
	}
	return n;
}

// The water reflection's census (turok_fx.h seam 2b), read-only like the lava read above: the regions that carry
// REGFLAG_HASWATER, their region set's water elevation, and pools = water regions joined across shared edges at the
// same elevation (within 1 unit). Writes up to `max` triangles (world xyz x3), the elevation per triangle and the
// pool id per triangle (0..254); returns the count, -1 when the collision is not loaded. `sig` as the lava read.
int turok_fx_game_water(float *tri, float *elev, uint16_t *pool, int max, uint32_t *sig)
{
	CGameRegion		*regions = NULL;
	CROMRegionSet	*sets = NULL;
	int				nReg = fxgame_lava_regions(&regions, &sets), i, c, nw = 0, npool = 0;
	int32_t			*map;
	if (nReg <= 0 || !regions || !sets)
		return -1;
	if (sig)
	{
		uint32_t h = fxgame_mix(2166136261u, (uint32_t) nReg);
		for (i = 0; i < nReg; i += (nReg > 64 ? nReg / 64 : 1))
		{
			float p[3];
			uint32_t b[3];
			if (PORT_REGION_BAD(&regions[i]))
				return -1;
			fxgame_corner(&regions[i], 0, p);
			memcpy(b, p, sizeof b);
			h = fxgame_mix(fxgame_mix(fxgame_mix(h, b[0]), b[1]), b[2]);
		}
		*sig = h;
	}
	if (!tri)
		return 0;
	map = (int32_t *) malloc((__SIZE_TYPE__) nReg * sizeof(int32_t));
	if (!map)
		return 0;
	for (i = 0; i < nReg; i++)
	{
		const CGameRegion *r = &regions[i];
		map[i] = -1;
		if (!(r->m_wFlags & REGFLAG_HASWATER) || PORT_REGION_BAD(r) || nw >= max)
			continue;
		map[i] = nw;
		for (c = 0; c < 3; c++)
			fxgame_corner(r, c, &tri[nw * 9 + c * 3]);
		elev[nw] = sets[r->m_nRegionSet].m_WaterElevation;
		pool[nw] = (uint16_t) nw;          // union-find parent while building
		nw++;
	}
	for (i = 0; i < nReg; i++)
	{
		const CGameRegion *r = &regions[i];
		if (map[i] < 0)
			continue;
		for (c = 0; c < 3; c++)
		{
			const CGameRegion *nb = r->m_pNeighbors[c];
			int ni = (nb && nb >= regions && nb < regions + nReg) ? (int) (nb - regions) : -1;
			int a2 = map[i], b2 = (ni >= 0) ? map[ni] : -1;
			float de;
			if (b2 < 0)
				continue;
			de = elev[a2] - elev[b2];
			if (de > 1.0f || de < -1.0f)
				continue;
			while (pool[a2] != a2) a2 = pool[a2];
			while (pool[b2] != b2) b2 = pool[b2];
			if (a2 != b2) pool[a2 > b2 ? a2 : b2] = (uint16_t) (a2 < b2 ? a2 : b2);
		}
	}
	for (i = 0; i < nw; i++)
	{
		if (pool[i] == i) { pool[i] = (uint16_t) (0x8000u | (unsigned) (npool < 254 ? npool : 254)); if (npool < 254) npool++; }
		else pool[i] = pool[pool[i]];
	}
	for (i = 0; i < nw; i++) pool[i] &= 0x7FFFu;
	free(map);
	return nw;
}

// The heat warp's clock: the fields the logic stepped (the integer realstep count, os_shim.c), accumulated
// while the game is not paused, plus the render interpolation inside the current step (render-only frames at
// 60 fps over 30 Hz logic still move). Integer accumulation: no float -> int per frame (CLAUDE.md 9c R2).
// Called once per rendered frame (the FX input block's view fetch).
void turok_fx_game_heat_clock(uint32_t *fields, float *sub)
{
	extern float turok_render_alpha(void);
	extern unsigned long g_turok_step_fields;
	static uint32_t s_clock, s_step;
	CEngineApp *a = GetApp();
	if (a->m_bPause)
	{
		*fields = s_clock;
		*sub = 0.0f;
		return;
	}
	if (g_turok_step_fields)
	{
		s_step = (uint32_t) g_turok_step_fields;
		s_clock += s_step;
	}
	*fields = s_clock;
	*sub = turok_render_alpha() * (float) s_step;
}

#endif
