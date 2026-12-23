// actskin.c -- PORT: skinned actors
//
// An animated object is a tree of nodes, each with its own sections, and the engine draws every section under its node's
// matrix: 22 to 80 draws for one enemy, which is what an Old 3DS pays for (its CPU is the bottleneck, not its GPU). Here
// the sections that share a material become one mesh whose vertices name their node, and the vertex program poses them
// (port/include/turok_skin.h).
//
// A material is drawn by drawing ONE of its sections through CGeometry__DrawSection, with the merged mesh armed in place
// of that section's own. So fades, freezing, glare, lighting, fog and texture frames stay the game's own decisions.
//
// Nothing here is game state: the pose is the one the node walk computed, and hit tests, events, swooshes and the boss code
// read what they always read.

#include "stdafx.h"

#ifdef PLATFORM_PORT

#include "actskin.h"
#include "ai.h"
#include "aistruc.h"
#include "cartdir.h"
#include "geometry.h"
#include "matdefs.h"
#include "tengine.h"
#include "textload.h"
#include "turok_fx.h"			/* tgfx_mesh_geometry */
#include "turok_skin.h"

/* not <stdlib.h>: the engine declares its own memset (memory.h) */
extern void	*malloc(size_t n);
extern void	free(void *p);
extern int	memcmp(const void *a, const void *b, size_t n);
extern void	*memcpy(void *d, const void *s, size_t n);
extern uint32_t	tgfx_native_frame_no(void);

#define SKIN_NODES		64			/* the T-Rex has 57 */
#define SKIN_GROUPS		48			/* draws of one actor */
#define SKIN_MODELS		64			/* merged models kept: an actor type times its part and texture choices */

#define SKIN_ABS(v)		(((v) < 0.0f) ? -(v) : (v))	/* no fabsf: the engine headers do not declare it */

extern int	g_cfg_actor_skin;

/* One draw: a material, the mesh merged for it, and the section that stands for it. */
typedef struct
{
	TGfxMesh	mesh;
	DWORD		dwSection;			/* the section's block, from the start of the geometry data */
	BYTE		nNode;				/* whose texture frame it takes */
	BYTE		nBones, bone[TGFX_SKIN_BONES];		/* the draw's palette: nodes */
	BYTE		nBoxes, box[TGFX_SKIN_BONES];		/* the nodes it draws */
} CSkinGroup;

/* What picks a merged model: the geometry, and per node its model index and the first node with the same texture index. */
typedef struct
{
	ROMAddress	*rpGeometry;
	DWORD		nNodes;
	WORD		node[SKIN_NODES];
} CSkinKey;

typedef struct CActorSkin_t
{
	CSkinKey	key;
	DWORD		nLastFrame;
	int			nGroups;			/* 0: not mergeable, draw it node by node */
	BOOL		onePalette;			/* all its bones fit one draw: every group names the same list, which is sent once */
	CSkinGroup	*pGroups;
	signed char	parent[SKIN_NODES];
	BYTE		order[SKIN_NODES];	/* parents first */
	BYTE		hasBox[SKIN_NODES];
	float		centre[SKIN_NODES][3], half[SKIN_NODES][3];
} CActorSkin;

static CActorSkin	s_aSkins[SKIN_MODELS];
static TGfxBone		s_aBones[SKIN_NODES];		/* relative to the parent, then (Draw) to the actor */
static int			s_anTexture[SKIN_NODES];	/* this draw's texture index per node */

void CActorSkin__SetNode(int nNode, CMtxF mfNode)
{
	TGfxBone	*b;
	int			c;

	if (nNode < 0 || nNode >= SKIN_NODES)
		return;
	b = &s_aBones[nNode];
	for (c=0; c<3; c++)
	{
		b->r[c][0] = mfNode[0][c];
		b->r[c][1] = mfNode[1][c];
		b->r[c][2] = mfNode[2][c];
		b->r[c][3] = mfNode[3][c];
	}
}

/* pBone = pParent . pBone */
static void SkinCompose(const TGfxBone *pParent, TGfxBone *pBone)
{
	const float	(*p)[4] = pParent->r;
	TGfxBone	l = *pBone;
	int			i, j;

	for (i=0; i<3; i++)
		for (j=0; j<4; j++)
			pBone->r[i][j] = p[i][0]*l.r[0][j] + p[i][1]*l.r[1][j] + p[i][2]*l.r[2][j] + ((j == 3) ? p[i][3] : 0.0f);
}

/* A section being merged: where its mesh goes. */
typedef struct
{
	CGameSection	*pSection;
	DWORD			dwOffset;
	int				nNode, nGroup;
} CSkinPart;

/* Do two sections draw with one material? Texture index equality is asked of their nodes, or does not matter when the set
 * has a single image. */
static BOOL SkinSameMaterial(const CSkinPart *a, const CSkinPart *b)
{
	const CGameSection	*s = a->pSection, *t = b->pSection;
	CTextureInfo		info;

	if (		s->m_dwMatFlags != t->m_dwMatFlags || s->m_TextureLoader.m_rpTextureSet != t->m_TextureLoader.m_rpTextureSet
			||	memcmp(s->m_Color, t->m_Color, 4) || memcmp(s->m_BlackColor, t->m_BlackColor, 4)
			||	s->m_MultU != t->m_MultU || s->m_MultV != t->m_MultV )
		return FALSE;
	if (!s->m_TextureLoader.m_rpTextureSet || s_anTexture[a->nNode] == s_anTexture[b->nNode])
		return TRUE;
	CTextureLoader__GetTextureInfo((CTextureLoader *) &s->m_TextureLoader, &info);
	return info.m_nBitmaps <= 1 && info.m_nPalettes <= 1;
}

/* The merged mesh of one group. FALSE: no memory, or more bones than a draw can name. */
static BOOL SkinMerge(CSkinGroup *pGroup, const CSkinPart *aParts, int nParts, int nGroup)
{
	const TGfxVtxN64	*v;
	const uint16_t		*idx;
	TGfxVtxN64			*pv;
	uint16_t			*pi;
	uint64_t			hash = 1469598103934665603ULL;
	const BYTE			*p;
	int					c, k, b, nv, ni, nVerts = 0, nIndices = 0;

	for (c=0; c<nParts; c++)
		if (aParts[c].nGroup == nGroup && tgfx_mesh_geometry(aParts[c].pSection->m_tgfxMesh, &v, &nv, &idx, &ni))
		{
			nVerts += nv;
			nIndices += ni;
		}
	if (!nIndices || nVerts > 0xffff)
		return FALSE;
	pv = (TGfxVtxN64 *) malloc(nVerts*sizeof(*pv));
	pi = (uint16_t *) malloc(nIndices*sizeof(*pi));
	if (pv && pi)
	{
		nVerts = nIndices = 0;
		for (c=0; c<nParts; c++)
			if (aParts[c].nGroup == nGroup && tgfx_mesh_geometry(aParts[c].pSection->m_tgfxMesh, &v, &nv, &idx, &ni))
			{
				for (b=0; b<pGroup->nBones && pGroup->bone[b] != aParts[c].nNode; b++)
					;
				for (k=0; k<nv; k++)
				{
					pv[nVerts + k] = v[k];
					pv[nVerts + k].flag = TGFX_SKIN_CODE(b, b, 0);
				}
				for (k=0; k<ni; k++)
					pi[nIndices + k] = (uint16_t) (idx[k] + nVerts);
				nVerts += nv;
				nIndices += ni;
			}
		for (p=(const BYTE *) pv, k=0; k<(int) (nVerts*sizeof(*pv)); k++)
			hash = (hash ^ p[k])*1099511628211ULL;
		for (p=(const BYTE *) pi, k=0; k<(int) (nIndices*sizeof(*pi)); k++)
			hash = (hash ^ p[k])*1099511628211ULL;
		pGroup->mesh = tgfx_mesh_create(pv, nVerts, pi, nIndices, hash ? hash : 1);
	}
	free(pv);
	free(pi);
	return pGroup->mesh != TGFX_NULL;
}

/* Walks the node tree from nNode: parents, draw order, each node's box, and the sections it draws. FALSE: not mergeable. */
static BOOL SkinCollect(CActorSkin *s, CIndexedSet *pisNodes, const BYTE *pBase, int nNode, int nParent, int *pnOrder,
						CSkinPart *aParts, int nMax, int *pnParts)
{
	CIndexedSet		isNode, isParts, isPart, isSection;
	CUnindexedSet	us;
	CGameSection	*g;
	DWORD			*pIndices;
	const float		*mn, *mx;
	float			lo[3], hi[3];
	int				nModel, nPartIndices, nSections, nChildren, c, k;

	if (nNode < 0 || nNode >= (int) s->key.nNodes || *pnOrder >= (int) s->key.nNodes)
		return FALSE;
	s->parent[nNode] = (signed char) nParent;
	s->order[(*pnOrder)++] = (BYTE) nNode;
	CIndexedSet__ConstructFromRawData(&isNode, CIndexedSet__GetBlock(pisNodes, nNode), FALSE);

	/* the part CGeometry__DrawPart picks */
	nModel = (int) (s->key.node[nNode] >> 8) - 1;
	CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isNode, CART_NODE_usPartIndices), FALSE);
	nPartIndices = CUnindexedSet__GetBlockCount(&us);
	if (nModel >= 0 && nPartIndices)
	{
		pIndices = (DWORD *) CUnindexedSet__GetBasePtr(&us);
		CIndexedSet__ConstructFromRawData(&isParts, CIndexedSet__GetBlock(&isNode, CART_NODE_isParts), FALSE);
		CIndexedSet__ConstructFromRawData(&isPart, CIndexedSet__GetBlock(&isParts, pIndices[nModel % nPartIndices]), FALSE);
		nSections = CIndexedSet__GetBlockCount(&isPart);
		for (c=0; c<nSections; c++)
		{
			CIndexedSet__ConstructFromRawData(&isSection, CIndexedSet__GetBlock(&isPart, c), FALSE);
			g = (CGameSection *) CIndexedSet__GetBlock(&isSection, 0);
			if (tgfx_mesh_bounds((TGfxMesh) g->m_tgfxMesh, &mn, &mx) <= 0)
				continue;		/* an empty section */
			if (*pnParts == nMax)
				return FALSE;
			if (		g->m_TextureLoader.m_rpTextureSet
					&&	!CTextureLoader__RequestTextureSet(&g->m_TextureLoader, GetCache(), "Geometry Texture (skin)") )
				return FALSE;
			aParts[*pnParts].pSection = g;
			aParts[*pnParts].dwOffset = (DWORD) ((const BYTE *) CIndexedSet__GetBlock(&isPart, c) - pBase);
			aParts[*pnParts].nNode = nNode;
			(*pnParts)++;
			for (k=0; k<3; k++)
			{
				lo[k] = s->hasBox[nNode] ? min(lo[k], mn[k]) : mn[k];
				hi[k] = s->hasBox[nNode] ? max(hi[k], mx[k]) : mx[k];
			}
			s->hasBox[nNode] = TRUE;
		}
		if (s->hasBox[nNode])
			for (k=0; k<3; k++)
			{
				s->centre[nNode][k] = 0.5f*(lo[k] + hi[k]);
				s->half[nNode][k] = 0.5f*(hi[k] - lo[k]);
			}
	}

	CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isNode, CART_NODE_usChildNodeIndices), FALSE);
	nChildren = CUnindexedSet__GetBlockCount(&us);
	pIndices = (DWORD *) CUnindexedSet__GetBasePtr(&us);
	for (c=0; c<nChildren; c++)
		if (!SkinCollect(s, pisNodes, pBase, (int) pIndices[c], nNode, pnOrder, aParts, nMax, pnParts))
			return FALSE;
	return TRUE;
}

/* Groups the sections by material (see-through ones last, in their own order) and merges each group. TRUE: a verdict was
 * reached (nGroups may be 0, not mergeable); FALSE: something is not in the cache yet, ask again next frame. */
static BOOL SkinBuild(CActorSkin *s, CIndexedSet *pisNodes, const BYTE *pBase)
{
	static CSkinPart	aParts[4*SKIN_NODES];
	CSkinGroup			groups[SKIN_GROUPS], all;
	int					first[SKIN_GROUPS];
	int					nParts = 0, nOrder = 0, nGroups = 0, nPass, c, g, b;

	memset(s->hasBox, 0, sizeof s->hasBox);
	if (!SkinCollect(s, pisNodes, pBase, 0, -1, &nOrder, aParts, 4*SKIN_NODES, &nParts))
		return FALSE;
	s->nGroups = 0;
	if (nOrder != (int) s->key.nNodes || !nParts)
		return TRUE;
	memset(groups, 0, sizeof groups);
	for (nPass=0; nPass<2; nPass++)
		for (c=0; c<nParts; c++)
		{
			if (!(aParts[c].pSection->m_dwMatFlags & (MATERIAL_TRANSPARENCY | MATERIAL_INTERSECT)) != !nPass)
				continue;
			for (g=0; g<nGroups; g++)
			{
				if (!SkinSameMaterial(&aParts[first[g]], &aParts[c]))
					continue;
				for (b=0; b<groups[g].nBones && groups[g].bone[b] != aParts[c].nNode; b++)
					;
				if (b < TGFX_SKIN_BONES)
					break;		/* else this group's bones are used up: the next one of the material */
			}
			if (g == nGroups)
			{
				if (nGroups == SKIN_GROUPS)
					return TRUE;
				first[nGroups++] = c;
				groups[g].dwSection = aParts[c].dwOffset;
				groups[g].nNode = (BYTE) aParts[c].nNode;
				b = 0;
			}
			if (b == groups[g].nBones)
				groups[g].bone[groups[g].nBones++] = (BYTE) aParts[c].nNode;
			aParts[c].nGroup = g;
		}

	/* all the bones with geometry, when they fit: then the groups share one list */
	for (b=0, c=0; c<nOrder; c++)
		if (s->hasBox[s->order[c]] && b++ < TGFX_SKIN_BONES)
			all.bone[b-1] = s->order[c];
	if ((s->onePalette = (b <= TGFX_SKIN_BONES)) != FALSE)
		all.nBones = (BYTE) b;
	s->pGroups = (CSkinGroup *) malloc(nGroups*sizeof(CSkinGroup));
	if (!s->pGroups)
		return TRUE;
	tgfx_owner_begin(s);
	for (g=0; g<nGroups; g++)
	{
		groups[g].nBoxes = groups[g].nBones;
		memcpy(groups[g].box, groups[g].bone, sizeof groups[g].box);
		if (s->onePalette)
		{
			groups[g].nBones = all.nBones;
			memcpy(groups[g].bone, all.bone, sizeof all.bone);
		}
		if (!SkinMerge(&groups[g], aParts, nParts, g))
			break;
	}
	tgfx_owner_end();
	if (g < nGroups)
	{
		tgfx_owner_release(s);
		free(s->pGroups);
		s->pGroups = NULL;
		return TRUE;
	}
	memcpy(s->pGroups, groups, nGroups*sizeof(CSkinGroup));
	s->nGroups = nGroups;
	return TRUE;
}

CActorSkin *CActorSkin__Find(CGameObjectInstance *pThis, CAnimDraw *pAnimDraw)
{
	CSkinKey	key;
	CActorSkin	*s, *pFree = NULL;
	int			nType = CGameObjectInstance__TypeFlag(pThis), n, m, nModel;

	/* enemies and bosses; never a peeking draw (a far still actor keeps its own captured draw), nor the big-heads cheat,
	 * whose scaled bone would light too bright */
	if (		!g_cfg_actor_skin || g_cartPeekOnly
			||	nType == AI_OBJECT_CHARACTER_PLAYER
			||	(nType >= AI_OBJECT_WEAPON_START && nType < AI_OBJECT_CHARACTER_MANTIS_BOSS)
			||	(GetApp()->m_dwCheatFlags & CHEATFLAG_BIGHEADS) )
		return NULL;

	key.rpGeometry = CCacheEntry__GetRequestedAddress(CGeometry__GetCacheEntry(&pThis->m_Geometry));
	key.nNodes = CIndexedSet__GetBlockCount(pAnimDraw->pisNodes);
	if (key.nNodes > SKIN_NODES)
		return NULL;
	for (n=0; n<(int) key.nNodes; n++)
	{
		nModel = CGameObjectInstance__GetModelIndex(pThis, nType, n);
		s_anTexture[n] = CInstanceHdr__GetTextureIndex(&pThis->ah.ih, pThis->m_nTypeFlag, n);
		for (m=0; s_anTexture[m] != s_anTexture[n]; m++)
			;
		if (nModel < -1 || nModel > 254)
			return NULL;
		key.node[n] = (WORD) (((nModel + 1) << 8) | m);
	}

	for (s=s_aSkins; s<s_aSkins+SKIN_MODELS; s++)
	{
		if (		s->key.rpGeometry == key.rpGeometry && s->key.nNodes == key.nNodes
				&&	!memcmp(s->key.node, key.node, key.nNodes*sizeof(key.node[0])) )
		{
			s->nLastFrame = tgfx_native_frame_no();
			return s->nGroups ? s : NULL;
		}
		if (!pFree || (pFree->key.rpGeometry && (!s->key.rpGeometry || s->nLastFrame < pFree->nLastFrame)))
			pFree = s;
	}

	s = pFree;
	if (s->key.rpGeometry && s->nLastFrame == tgfx_native_frame_no())
		return NULL;			/* every model is in use this frame */
	if (s->pGroups)
	{
		tgfx_owner_release(s);
		free(s->pGroups);
	}
	memset(s, 0, sizeof *s);
	s->key = key;
	s->nLastFrame = tgfx_native_frame_no();
	if (!SkinBuild(s, pAnimDraw->pisNodes, (const BYTE *) CCacheEntry__GetData(CGeometry__GetCacheEntry(&pThis->m_Geometry))))
		s->key.rpGeometry = NULL;	/* not all there yet */
	return s->nGroups ? s : NULL;
}

typedef struct { float mn[3], mx[3]; } CSkinBox;

static void SkinGrow(CSkinBox *pBox, const CSkinBox *pAdd)
{
	int		k;

	for (k=0; k<3; k++)
	{
		pBox->mn[k] = min(pBox->mn[k], pAdd->mn[k]);
		pBox->mx[k] = max(pBox->mx[k], pAdd->mx[k]);
	}
}

void CActorSkin__Draw(CActorSkin *pSkin, CGameObjectInstance *pThis, CAnimDraw *pAnimDraw)
{
	extern volatile const char	*g_turok_phase;
	static CSkinBox	aBoxes[SKIN_NODES];
	static const CSkinBox	empty = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
	BYTE		*pBase = (BYTE *) CCacheEntry__GetData(CGeometry__GetCacheEntry(&pThis->m_Geometry));
	CIndexedSet	isSection;
	CSkinBox	box = empty, part;
	float		c, h;
	const float	(*r)[4], *pc, *ph;
	int			i, k, n;
	BOOL		sent = FALSE;		/* the actor's one palette is staged */

	/* parent-relative to actor-relative, and the posed boxes */
	for (i=0; i<(int) pSkin->key.nNodes; i++)
	{
		n = pSkin->order[i];
		if (pSkin->parent[n] >= 0)
			SkinCompose(&s_aBones[pSkin->parent[n]], &s_aBones[n]);
		if (!pSkin->hasBox[n])
			continue;
		r = (const float (*)[4]) s_aBones[n].r;
		pc = pSkin->centre[n];
		ph = pSkin->half[n];
		for (k=0; k<3; k++)
		{
			c = r[k][0]*pc[0] + r[k][1]*pc[1] + r[k][2]*pc[2] + r[k][3];
			h = SKIN_ABS(r[k][0])*ph[0] + SKIN_ABS(r[k][1])*ph[1] + SKIN_ABS(r[k][2])*ph[2];
			aBoxes[n].mn[k] = c - h;
			aBoxes[n].mx[k] = c + h;
		}
		SkinGrow(&box, &aBoxes[n]);
	}
	if (!tgfx_skin_actor_begin(box.mn, box.mx))
		return;

	g_turok_phase = "stage";
	for (i=0; i<pSkin->nGroups; i++)
	{
		CSkinGroup	*g = &pSkin->pGroups[i];

		part = empty;
		for (k=0; k<g->nBoxes; k++)
			SkinGrow(&part, &aBoxes[g->box[k]]);
		if (!tgfx_skin_box_visible(part.mn, part.mx))
			continue;
		if (!tgfx_skin_next(g->mesh, sent ? NULL : s_aBones, g->bone, g->nBones))
			break;
		sent = pSkin->onePalette;
		CIndexedSet__ConstructFromRawData(&isSection, pBase + g->dwSection, FALSE);
		CGeometry__DrawSection(&pThis->m_Geometry, pAnimDraw->ppDLP, &isSection, GetCache(), pAnimDraw->Inter, s_anTexture[g->nNode]);
	}
	tgfx_skin_actor_end();
	g_turok_phase = "game";
}

#endif // PLATFORM_PORT
