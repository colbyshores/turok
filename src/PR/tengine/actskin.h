// actskin.h -- PORT: skinned actors (one draw per material instead of one per section)

#ifndef _INC_ACTSKIN
#define _INC_ACTSKIN

#include "romstruc.h"

struct CActorSkin_t;

int					CGameObjectInstance__GetModelIndex(CGameObjectInstance *pThis, int nType, int nNode);	/* romstruc.c */

/* The merged model this actor is drawn as, or NULL: the actor is then drawn node by node. Call before its pose is built. */
struct CActorSkin_t	*CActorSkin__Find(CGameObjectInstance *pThis, CAnimDraw *pAnimDraw);
/* The pose pass hands over each node's own matrix (relative to its parent) as it builds it. */
void				CActorSkin__SetNode(int nNode, CMtxF mfNode);
/* Draws the actor under the orientation matrix its caller loaded. */
void				CActorSkin__Draw(struct CActorSkin_t *pSkin, CGameObjectInstance *pThis, CAnimDraw *pAnimDraw);

#endif // _INC_ACTSKIN
