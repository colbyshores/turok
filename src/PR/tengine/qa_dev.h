/* qa_dev.h -- the hooks of the capture and check tools: tools/golden_capture.sh, tools/heat_capture_check.sh,
 * tools/farvis_monotonic.py and banner/. The switches are environment variables (turok_env.h) and developer keys
 * (`qa_*`, config.c), so a shipped build has none of it. */
#ifndef QA_DEV_H
#define QA_DEV_H

#include "tengine.h"
#include "tmove.h"
#include "turok_dev.h"
#include "turok_env.h"

/* The level the game starts in instead of the legal screen: TUROK_WARP, on the 3DS the key `warp`; -1 = none.
 */
int		turokStartWarp(void);

#if TUROK_DEV
/* Once per tick, for a player who is in the level: arms him (`qa_weapon`) and stands him somewhere
 * (`qa_pos*`). */
void	turokQaFrame(CTMove *pMove, CGameObjectInstance *pPlayer);
#else
#define turokQaFrame(pMove, pPlayer)	((void) 0)
#endif

#ifndef PLATFORM_3DS
/* TUROK_FARVIS_PATH: takes the drawn camera along a path. pRot = pitch, yaw offset, roll. */
void	turokQaCameraPath(CVector3 *pPos, float *pRotY, float *pPitch, float *pYawOffset, float *pRoll,
						  float *pHeightOffset, CQuatern *pGround);
/* TUROK_QA_YAW, TUROK_QA_PITCH: turn the drawn camera. The cull frustum was built before, so the world at the
 * edge of the picture may be missing. */
void	turokQaCameraTurn(float *pPitch, float *pYawOffset);
/* TUROK_QA_SUN: the player always stands in the sun (disc, lens flare, glare). */
void	turokQaSun(void);
/* TUROK_QA_TINT "r,g,b,a": a full screen tint. */
void	turokQaTint(CEngineApp *pApp);
/* TUROK_HUD=0: no HUD. */
BOOL	turokQaHud(void);
/* TUROK_FXFORCE 1..7: one object effect (FXMODE_*) on every section. */
void	turokQaForceFx(void);
#else
#define turokQaCameraPath(pPos, pRotY, pPitch, pYawOffset, pRoll, pHeightOffset, pGround)	((void) 0)
#define turokQaCameraTurn(pPitch, pYawOffset)	((void) 0)
#define turokQaSun()				((void) 0)
#define turokQaTint(pApp)			((void) 0)
#define turokQaHud()				TRUE
#define turokQaForceFx()			((void) 0)
#endif

#endif
