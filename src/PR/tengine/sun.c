// sun.cpp
//

#include "stdafx.h"
#include "sun.h"
#include "tengine.h"
#include "scaling.h"
#include "geometry.h"
#include "textload.h"
#include "tmove.h"
#include "regtype.h"

#include "debug.h"

#ifdef PLATFORM_PORT
#include "turok_gfx.h"      /* GBI-free HAL (S12: native sun occlusion) */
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
	/* The port never copies the depth image back to m_DepthData (CSun__ReadZDepth computes
	 * sun.m_Opacity from the region graph instead, see Sun__NativeOpacity), so the z-block below is
	 * stale. Propagate visibility only and keep the computed opacity. */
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
/* Native sun occlusion. The N64 copies an 8x1 z-block around the sun's pixel and counts the samples
 * still at the far value (CSunFrameData__RDPComplete): "occluded" means level geometry is the nearest
 * surface there. The port has no depth readback (a one-pixel readback stalls the PICA on the 3DS), so a
 * CPU ray per footprint sample stands in for it, deterministic and identical on every backend.
 *
 * Each ray walks the region graph edge by edge (m_pNeighbors[e] lies across the edge from corner e to
 * corner e+1) from the player's region to the visual far clip, beyond which nothing is drawn. It never
 * calls CScene__NearestRegion: an O(nRegions) scan per frame is too slow on the 3DS.
 *  - Ground and ceiling are planes inside a region, so the two ends of the ray's span decide them.
 *  - An edge with no neighbour is a collision wall: solid level geometry stands there. Region data has no
 *    wall height, so the wall rises to the top of the drawn opaque static geometry that covers the
 *    crossing point (CSun__NoteOccluder), trusted up to SUN_WALL_MAX_RISE above the wall's foot, because
 *    a bounding box overstates the height of a sloping chunk.
 * Anything unresolved fails open (sun visible). (vault: turok/findings/sun-occlusion-region-walls) */
#define SUN_WALK_MAX_EDGES  96        /* region edges crossed per ray before failing open         */
#define SUN_WALL_MAX_RISE   800.0f    /* a wall hides the ray up to this far above its foot        */
#define SUN_OCCLUDER_MARGIN 8.0f      /* XZ slack when matching a wall crossing to a drawn box     */
#define SUN_OCCLUDERS_MAX   512       /* opaque statics kept per frame; any beyond are not tested  */
/* MEASURED 2026-12-17, PC sweep of warps 0-8000: at most 58 edges per ray, 350 opaque statics per frame. */

/* 3 px of a 320x240 screen at the engine's 47.5 deg vertical FOV (scaling.h
 * DEFAULT_FIELD_OF_VIEW): the angular radius of the RDP's 8x1 z-block footprint. */
#define SUN_RAY_ANGLE    0.010364f

typedef struct
{
	float		m_MinX, m_MinZ, m_MaxX, m_MaxZ, m_MaxY;
} CSunOccluder;

static CSunOccluder	s_SunOccluders[SUN_OCCLUDERS_MAX];
static int				s_nSunOccluders;

/* TRUE in a frame whose sun can be on screen; CGameStaticInstance__Draw records occluders only then. */
BOOL						g_bSunWantsOccluders;

/* CScene__DrawEnvironment empties the list before it draws, so it holds the frame's level geometry. The
 * camera and InSun are final by then, so this is CSun__ReadZDepth's own visibility test, made early:
 * a frame without the sun on screen records nothing. */
void CSun__ResetOccluders(void)
{
	CVector3		vOffset, vPos;

	s_nSunOccluders = 0;
	g_bSunWantsOccluders = FALSE;

	if ((!CTurokMovement.InSun) && (!(GetApp()->m_WarpID == CREDITS_WARP_ID)))
		return;

	CVector3__MultScaler(&vOffset, &sun.m_vDir, 1000*SCALING_FACTOR);
	CVector3__Add(&vPos, &(CEngineApp__GetEyePos(GetApp())), &vOffset);
	g_bSunWantsOccluders = CViewVolume__IsOverlappingNoFarClip(&view_volume, 1, &vPos);
}

/* Called by CGameStaticInstance__Draw. Translucent statics are left out: they do not hide the sun in
 * the reference render either. */
void CSun__NoteOccluder(struct CROMBounds_t *pBounds, DWORD dwFlags)
{
	CSunOccluder	*pOcc;

	if ((dwFlags & STATIC_INSTANCE_TRANSPARENCY) || (s_nSunOccluders >= SUN_OCCLUDERS_MAX))
		return;

	pOcc = &s_SunOccluders[s_nSunOccluders++];
	pOcc->m_MinX = pBounds->m_vMin.x - SUN_OCCLUDER_MARGIN;
	pOcc->m_MinZ = pBounds->m_vMin.z - SUN_OCCLUDER_MARGIN;
	pOcc->m_MaxX = pBounds->m_vMax.x + SUN_OCCLUDER_MARGIN;
	pOcc->m_MaxZ = pBounds->m_vMax.z + SUN_OCCLUDER_MARGIN;
	pOcc->m_MaxY = pBounds->m_vMax.y;
}

/* TRUE when drawn opaque level geometry stands above height Y at the wall crossing (X, Z). */
static BOOL Sun__WallHides(float X, float Y, float Z)
{
	int				i;
	CSunOccluder	*pOcc;

	for (i = 0, pOcc = s_SunOccluders; i < s_nSunOccluders; i++, pOcc++)
	{
		if (		(X >= pOcc->m_MinX) && (X <= pOcc->m_MaxX)
				&&	(Z >= pOcc->m_MinZ) && (Z <= pOcc->m_MaxZ)
				&&	(pOcc->m_MaxY > Y) )
			return TRUE;
	}

	return FALSE;
}

/* Clamp V into the range of the three values: a triangle's plane never leaves its corners' range
 * over its own footprint, so this changes nothing inside it and keeps a point the walk carries a
 * hair outside (edges of neighbouring regions do not meet exactly) from reading a near-vertical
 * cliff triangle's plane thousands of units off. */
static float Sun__Clamp3(float V, float A, float B, float C)
{
	float		lo, hi;

	lo = (A < B) ? A : B;
	hi = (A < B) ? B : A;
	if (C < lo) lo = C;
	if (C > hi) hi = C;

	return (V < lo) ? lo : ((V > hi) ? hi : V);
}

/* TRUE when the ray (pvFrom, unit pvDir) at distance T is below the region's ground, or above the
 * ceiling of a ceiling region. */
static BOOL Sun__SpanEndBlocked(CGameRegion *pRegion, CVector3 *pvFrom, CVector3 *pvDir, float T)
{
	float		x, y, z, ground, ceiling;

	x = pvFrom->x + pvDir->x*T;
	y = pvFrom->y + pvDir->y*T;
	z = pvFrom->z + pvDir->z*T;

	ground = Sun__Clamp3(CGameRegion__GetGroundHeight(pRegion, x, z),
								turok_rd_f32(&pRegion->m_pCorners[0]->m_vCorner.y),
								turok_rd_f32(&pRegion->m_pCorners[1]->m_vCorner.y),
								turok_rd_f32(&pRegion->m_pCorners[2]->m_vCorner.y));
	if (y < ground)
		return TRUE;

	if (!(pRegion->m_wFlags & REGFLAG_CEILING))
		return FALSE;

	ceiling = Sun__Clamp3(CGameRegion__GetCeilingHeight(pRegion, x, z),
								 turok_rd_f32(&pRegion->m_pCorners[0]->m_Ceiling),
								 turok_rd_f32(&pRegion->m_pCorners[1]->m_Ceiling),
								 turok_rd_f32(&pRegion->m_pCorners[2]->m_Ceiling));

	return (y > ceiling);
}

/* TRUE when the segment pvFrom->pvTo, cut at MaxDist, is clear of level geometry. */
static BOOL Sun__RayClear(CVector3 *pvFrom, CVector3 *pvTo, float MaxDist)
{
	CGameObjectInstance	*pPlayer = CEngineApp__GetPlayer(GetApp());
	CGameRegion			*pRegion, *pNext;
	CVector3				vDir;
	float					dist, t, tExit, tEdge,
							ax, az, bx, bz, nx, nz, den,
							x, y, z;
	int					step, e, exitEdge;

	if (!pPlayer)
		return TRUE;

	pRegion = pPlayer->ah.ih.m_pCurrentRegion;
	if (!pRegion || PORT_REGION_BAD(pRegion))
		return TRUE;

	CVector3__Subtract(&vDir, pvTo, pvFrom);
	dist = CVector3__Magnitude(&vDir);
	if (!(dist > 0.0f))
		return TRUE;
	CVector3__MultScaler(&vDir, &vDir, 1.0f / dist);

	if (dist > MaxDist)
		dist = MaxDist;

	t = 0.0f;
	for (step = 0; step < SUN_WALK_MAX_EDGES; step++)
	{
		/* the edge the ray leaves this triangle through: the nearest one it is heading out of */
		tExit = dist;
		exitEdge = -1;
		for (e = 0; e < 3; e++)
		{
			ax = turok_rd_f32(&pRegion->m_pCorners[e]->m_vCorner.x);
			az = turok_rd_f32(&pRegion->m_pCorners[e]->m_vCorner.z);
			bx = turok_rd_f32(&pRegion->m_pCorners[(e == 2) ? 0 : (e + 1)]->m_vCorner.x);
			bz = turok_rd_f32(&pRegion->m_pCorners[(e == 2) ? 0 : (e + 1)]->m_vCorner.z);

			/* inward edge normal, the convention of CGameRegion__InRegion */
			nx = bz - az;
			nz = ax - bx;
			den = nx*vDir.x + nz*vDir.z;
			if (den < 0.0f)
			{
				tEdge = -(nx*(pvFrom->x - ax) + nz*(pvFrom->z - az)) / den;
				if ((tEdge < tExit) && (tEdge > (t - 0.01f)))
				{
					tExit = tEdge;
					exitEdge = e;
				}
			}
		}

		if (exitEdge < 0)
		{
			/* No way out before the far clip. Either the clip point lies in this triangle, or the walk
			 * lost the ray (a near-vertical cliff triangle has almost no XZ footprint): its ground plane
			 * must not be extrapolated outside the triangle, so a lost walk fails open. */
			x = pvFrom->x + vDir.x*dist;
			z = pvFrom->z + vDir.z*dist;
			if (!CGameRegion__InRegion(pRegion, x, z))
				return TRUE;
		}

		/* ground and ceiling are planes inside the triangle: the span's two ends decide it */
		if (Sun__SpanEndBlocked(pRegion, pvFrom, &vDir, t) || Sun__SpanEndBlocked(pRegion, pvFrom, &vDir, tExit))
			return FALSE;

		if (exitEdge < 0)
			return TRUE;						/* reached the far clip inside the graph */

		t = tExit + 0.001f;
		pNext = pRegion->m_pNeighbors[exitEdge];

		if (!pNext)
		{
			/* a collision wall: solid level geometry stands on this edge */
			x = pvFrom->x + vDir.x*t;
			y = pvFrom->y + vDir.y*t;
			z = pvFrom->z + vDir.z*t;

			if (		((y - CGameRegion__GetGroundHeight(pRegion, x, z)) < SUN_WALL_MAX_RISE)
					&&	Sun__WallHides(x, y, z) )
				return FALSE;

			return TRUE;
		}

		if (PORT_REGION_BAD(pNext))
			return TRUE;

		pRegion = pNext;
	}

	return TRUE;								/* edge budget spent: fail open */
}

/* Fraction of the sun's RDP footprint (9 rays, centre weighted 3x like the original 8x1 block)
 * that is clear of geometry — 1.0 = fully visible, 0.0 = fully occluded. */
static float Sun__NativeOpacity(CVector3 *pvSunPos)
{
	static const signed char	kOffset[9][2] = { {0,0}, {-1,0}, {1,0}, {0,-1}, {0,1}, {-1,-1}, {1,-1}, {-1,1}, {1,1} };
	static const int				kWeight[9]    = { 3,     1,      1,     1,      1,     1,       1,      1,      1 };
	CVector3						vEye, vDir, vRight, vAxis, vUp, vOffX, vOffY, vTarget;
	float							dist, radius, maxDist;
	int								i, v;

	vEye = CEngineApp__GetEyePos(GetApp());
	CVector3__Subtract(&vDir, pvSunPos, &vEye);
	dist = CVector3__Magnitude(&vDir);
	if (!(dist > 0.0f))
		return 1.0f;
	CVector3__MultScaler(&vDir, &vDir, 1.0f / dist);

	/* any perpendicular basis — the 3x3 cluster is symmetric so its orientation does not matter */
	if ((vDir.y > 0.99f) || (vDir.y < -0.99f))
	{
		CVector3__Set(&vAxis, 1.0f, 0.0f, 0.0f);
	}
	else
	{
		CVector3__Set(&vAxis, 0.0f, 1.0f, 0.0f);
	}

	CVector3__Cross(&vRight, &vDir, &vAxis);
	CVector3__Normalize(&vRight);
	CVector3__Cross(&vUp, &vRight, &vDir);
	CVector3__Normalize(&vUp);

	radius = dist * SUN_RAY_ANGLE;

	/* nothing beyond the visual far clip is drawn, so nothing there can hide the sun */
	maxDist = GetApp()->m_VisualFarClip;

	v = 0;
	for (i = 0; i < 9; i++)
	{
		CVector3__MultScaler(&vOffX, &vRight, (float) kOffset[i][0] * radius);
		CVector3__MultScaler(&vOffY, &vUp,    (float) kOffset[i][1] * radius);
		CVector3__Add(&vTarget, &vOffX, &vOffY);
		CVector3__Add(&vTarget, &vTarget, pvSunPos);

		if (Sun__RayClear(&vEye, &vTarget, maxDist))
			v += kWeight[i];
	}

	return (float) v * (1.0f / 11.0f);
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

	if (		(!CTurokMovement.InSun)
			&& (!(GetApp()->m_WarpID == CREDITS_WARP_ID)) )
	{
		pSunFrame->m_Visible = FALSE;
		return;
	}
	
	// calculate visibility

#define SUN_DISTANCE		1000*SCALING_FACTOR
	CVector3__MultScaler(&vOffset, &pThis->m_vDir, SUN_DISTANCE);
	CVector3__Add(&vPos, &(CEngineApp__GetEyePos(GetApp())), &vOffset);
	
	pSunFrame->m_Visible = CViewVolume__IsOverlappingNoFarClip(&view_volume, 1, &vPos);

	if (!pSunFrame->m_Visible)
		return;

	CEngineApp__GetScreenCoordinates(GetApp(), &vPos, &pThis->m_ScreenX, &pThis->m_ScreenY);

	x = (int) pThis->m_ScreenX;
	y = (int) pThis->m_ScreenY;

	x = max(0, min(SCREEN_WD-1, x));
	y = max(0, min(SCREEN_HT-1, y));

	xm3 = max(0, x-3);

#ifdef PLATFORM_PORT
	/* Replace the (unimplementable) z readback with the CPU ray. Nothing is emitted into the
	 * display list, so on the port this function is state-free apart from m_Visible / m_Opacity. */
	{
		sun.m_Opacity = Sun__NativeOpacity(&vPos);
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
