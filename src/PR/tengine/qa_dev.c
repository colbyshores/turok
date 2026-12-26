// qa_dev.c: the hooks of the capture and check tools (qa_dev.h).

#include "stdafx.h"

#include "tengine.h"
#include "tmove.h"
#include "scene.h"
#include "geometry.h"
#include "turok_env.h"
#include "qa_dev.h"

int turokStartWarp(void)
{
#ifdef PLATFORM_3DS
	extern int	g_cfg_warp;

	return g_cfg_warp;
#else
	const char	*p = turokEnv(TENV_WARP);
	int			warp = 0;

	if (!p || !*p)
		return -1;
	while (*p >= '0' && *p <= '9')
		warp = warp * 10 + (*p++ - '0');
	return warp;
#endif
}

#if TUROK_DEV
void turokQaFrame(CTMove *pMove, CGameObjectInstance *pPlayer)
{
	extern int		g_cfg_qa_weapon, g_cfg_qa_pos;
	extern float	g_cfg_qa_pos_x, g_cfg_qa_pos_z, g_cfg_qa_pos_yaw;
	CInstanceHdr	*pHdr = &pPlayer->ah.ih;
	CVector3		v;

	if (g_cfg_qa_weapon > 0)
	{
		GetApp()->m_dwCheatFlags |= CHEATFLAG_ALLWEAPONS | CHEATFLAG_UNLIMITEDAMMO;
		if (pMove->WeaponSelect != g_cfg_qa_weapon)
			CTMove__SelectWeaponByAIType(pMove, g_cfg_qa_weapon, FALSE);
	}
	if (g_cfg_qa_pos == 1)
	{
		v.x = g_cfg_qa_pos_x;
		v.y = pHdr->m_vPos.y;
		v.z = g_cfg_qa_pos_z;
		pHdr->m_pCurrentRegion = CScene__NearestRegion(&GetApp()->m_Scene, &v);
		if (pHdr->m_pCurrentRegion)
			v.y = CGameRegion__GetGroundHeight(pHdr->m_pCurrentRegion, v.x, v.z);
		pHdr->m_vPos = v;
		pPlayer->m_RotY = g_cfg_qa_pos_yaw;
		g_cfg_qa_pos = 2;
	}
}
#endif

#ifndef PLATFORM_3DS
extern int		sscanf(const char *, const char *, ...);
extern double	atof(const char *);

/* TUROK_FARVIS_PATH = "x0,y0,z0,x1,y1,z1,yaw,pitch,f0,f1": from the first point to the second between two frames. */
void turokQaCameraPath(CVector3 *pPos, float *pRotY, float *pPitch, float *pYawOffset, float *pRoll,
					   float *pHeightOffset, CQuatern *pGround)
{
	static int		s_n = -1;
	static float	s_p[10];
	float			u;

	if (s_n < 0)
	{
		const char *e = turokEnv(TENV_FARVIS_PATH);

		s_n = e ? sscanf(e, "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", &s_p[0], &s_p[1], &s_p[2], &s_p[3], &s_p[4], &s_p[5],
						 &s_p[6], &s_p[7], &s_p[8], &s_p[9]) : 0;
	}
	if (s_n != 10)
		return;
	u = (game_frame_number <= s_p[8]) ? 0.0f : (game_frame_number >= s_p[9]) ? 1.0f
		: (game_frame_number - s_p[8])/(s_p[9] - s_p[8]);
	pPos->x = s_p[0] + u*(s_p[3] - s_p[0]);
	pPos->y = s_p[1] + u*(s_p[4] - s_p[1]);
	pPos->z = s_p[2] + u*(s_p[5] - s_p[2]);
	*pRotY = s_p[6];
	*pPitch = s_p[7];
	*pYawOffset = *pRoll = *pHeightOffset = 0;
	CQuatern__Identity(pGround);
}

static float qa_angle(TurokEnvId id)
{
	const char *e = turokEnv(id);

	return (e && *e) ? (float) atof(e) : 0.0f;
}

void turokQaCameraTurn(float *pPitch, float *pYawOffset)
{
	*pPitch += qa_angle(TENV_QA_PITCH);
	*pYawOffset += qa_angle(TENV_QA_YAW);
}

void turokQaSun(void)
{
	const char *e = turokEnv(TENV_QA_SUN);

	if (e && *e == '1')
		CTurokMovement.InSun = TRUE;
}

void turokQaTint(CEngineApp *pApp)
{
	int			v[4] = { 0, 0, 0, 255 }, i;
	const char	*e = turokEnv(TENV_QA_TINT);
	BYTE		color[4];

	if (!e || !*e)
		return;
	sscanf(e, "%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3]);
	for (i=0; i<4; i++)
		color[i] = (BYTE) v[i];
	CEngineApp__RenderTint(pApp, color);
}

BOOL turokQaHud(void)
{
	const char *e = turokEnv(TENV_HUD);

	return !(e && *e == '0');
}

void turokQaForceFx(void)
{
	const char *e = turokEnv(TENV_FXFORCE);

	if (!e || *e < '1' || *e > '7' || e[1])
		return;
	fx_mode = *e - '0';
	fx_color[0] = 240; fx_color[1] = 40; fx_color[2] = 40; fx_color[3] = 200;
	fx_color[4] = 128;
}
#endif
