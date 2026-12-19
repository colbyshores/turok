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

/* TRUE when the previous frame staged a probe, so the next result measured the sun as it is now. */
static BOOL s_bSunProbed;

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
		sun.m_Opacity = Sun__ProbeOpacity(mask);
	else if (!s_bSunProbed)
		sun.m_Opacity = 0.0f;

	s_bSunProbed = FALSE;
}

static void Sun__StageProbe(float X, float Y)
{
	float			ndc[SUN_PROBE_POINTS][2];
	int			i;

	for (i = 0; i < SUN_PROBE_POINTS; i++)
	{
		tgfx_hud_ndc(X + SUN_PROBE_REACH * (float) kSunProbeOffset[i][0],
						 Y + SUN_PROBE_REACH * (float) kSunProbeOffset[i][1],
						 &ndc[i][0], &ndc[i][1]);
	}

	s_bSunProbed = (tgfx_native_stage_sun_probe((const float (*)[2]) ndc, SUN_PROBE_POINTS) != 0);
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
#endif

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
#include "turok_fx.h"

static void fxgame_norm(float v[3])
{
	float m = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
	if (m > 1.0e-12f)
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
	if (f->fwd[0] == 0.0f && f->fwd[1] == 0.0f && f->fwd[2] == 0.0f)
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
	f->sun_dir[0] = sun.m_vDir.x;
	f->sun_dir[1] = sun.m_vDir.y;
	f->sun_dir[2] = sun.m_vDir.z;
	fxgame_norm(f->sun_dir);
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

#endif
