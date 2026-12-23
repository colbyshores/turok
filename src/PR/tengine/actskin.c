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
// With the model pack (port/include/turok_models.h) and "new models", the sections a look names are left out and its body
// is drawn instead, at a level picked by the size on screen; far away the original is drawn, merged as above. The player (his
// body in a cinematic, his hands on a weapon) and a device that has a look (the opening logo's lizard) are drawn here only as a
// look, always at the close level: they are alone on screen.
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
#include "turok_models.h"
#include "turok_skin.h"

/* not <stdlib.h>: the engine declares its own memset (memory.h) */
extern void	*malloc(size_t n);
extern void	free(void *p);
extern int	memcmp(const void *a, const void *b, size_t n);
extern void	*memcpy(void *d, const void *s, size_t n);
extern uint32_t	tgfx_native_frame_no(void);

#define SKIN_NODES		64			/* the T-Rex has 57 */
#define SKIN_GROUPS		48			/* draws of one actor */
#define SKIN_ORIGINAL	TMODEL_LODS	/* the level that draws the original model */
#define SKIN_TOUCHES	32			/* cart blocks one actor's sections use: the geometry and its texture sets */
#define SKIN_MODELS		64			/* merged models kept: an actor type times its part and texture choices */

#define SKIN_ABS(v)		(((v) < 0.0f) ? -(v) : (v))	/* no fabsf: the engine headers do not declare it */

extern int	g_cfg_actor_skin;
extern float	g_cfg_model_lod_close, g_cfg_model_lod_mid;	/* least height on screen, as a share of its height */
extern int	g_cfg_model_lod_max;							/* actors at the close level at once */

/* One draw: a material, the mesh merged for it, and the section that stands for it. */
typedef struct
{
	TGfxMesh	mesh;
	DWORD		dwSection;			/* the section's block, from the start of the geometry data */
	BYTE		nNode;				/* whose texture frame it takes */
	BYTE		nBones, bone[TGFX_SKIN_BONES];		/* the draw's palette: nodes */
	BYTE		nBoxes, box[TGFX_SKIN_BONES];		/* the nodes it draws */
	TGfxTex		tex;								/* the look's own texture, or TGFX_NULL */
} CSkinGroup;

/* What picks a merged model: the geometry, and per node its model index and the first node with the same texture index. */
typedef struct
{
	ROMAddress	*rpGeometry;
	DWORD		nNodes;
	DWORD		nLevel;				/* SKIN_ORIGINAL, else a level of the look */
	WORD		node[SKIN_NODES];
} CSkinKey;

typedef struct CActorSkin_t
{
	CSkinKey	key;
	DWORD		nLastFrame;
	int			nGroups;			/* 0: not mergeable, draw it node by node */
	int			nBody;				/* the first of them are the look's own */
	const TModel	*pLook;
	BOOL		onePalette;			/* all its bones fit one draw: every group names the same list, which is sent once */
	CSkinGroup	*pGroups;
	signed char	parent[SKIN_NODES];
	BYTE		order[SKIN_NODES];	/* parents first */
	BYTE		hasBox[SKIN_NODES];
	int			nTouch;				/* the cart blocks its sections use, by their last use (SkinTouch) */
	DWORD		dwTouch[SKIN_TOUCHES];	/* the section that used it, from the start of the geometry data; 0 = the geometry itself */
	float		centre[SKIN_NODES][3], half[SKIN_NODES][3];
} CActorSkin;

static CActorSkin	s_aSkins[SKIN_MODELS];
static TGfxBone		s_aBones[SKIN_NODES];		/* relative to the parent, then (Draw) to the actor */
static int			s_anTexture[SKIN_NODES];	/* this draw's texture index per node */
static struct CSkinWatch_t	*s_pWatch;		/* the actor being drawn, in the level table */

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

/* The cart cache evicts by last use, and an eviction decides when a part of the level is built anew from the ROM: the order of
 * its list is game state. The engine used the geometry block at every node it drew and a section's texture set at every section,
 * culled or not; only each block's LAST use shows in the order. So those last uses are repeated here, in their order, whatever
 * the actor was drawn as (tools/dettick_ab.sh). */
static void SkinTouch(const CActorSkin *s, CGameObjectInstance *pThis, BYTE *pBase)
{
	CTextureLoader	*pLoader;
	int				c;

	for (c=0; c<s->nTouch; c++)
	{
		if (!s->dwTouch[c])
		{
			CCacheEntry__ResetAge(CGeometry__GetCacheEntry(&pThis->m_Geometry));
			continue;
		}
		pLoader = &((CGameSection *) (pBase + s->dwTouch[c]))->m_TextureLoader;
		if (pLoader->m_pceTextureSet && CCacheEntry__Held(pLoader->m_pceTextureSet, pLoader->m_rpTextureSet))
			CCacheEntry__ResetAge(pLoader->m_pceTextureSet);
		else
			CTextureLoader__RequestTextureSet(pLoader, GetCache(), "Geometry Texture (skin)");
	}
}

/* Is everything it touches in the cache? Right after a level load it is not, and then the engine's own walk must do the asking:
 * the order of the requests decides where each block goes. */
static BOOL SkinHeld(const CActorSkin *s, const BYTE *pBase)
{
	const CTextureLoader	*pLoader;
	int						c;

	for (c=0; c<s->nTouch; c++)
	{
		if (!s->dwTouch[c])
			continue;
		pLoader = &((const CGameSection *) (pBase + s->dwTouch[c]))->m_TextureLoader;
		if (!pLoader->m_pceTextureSet || !CCacheEntry__Held(pLoader->m_pceTextureSet, pLoader->m_rpTextureSet))
			return FALSE;
	}
	return TRUE;
}

/* Notes a use while the sections are walked in the engine's order. dwSection 0 = the geometry. FALSE: too many. */
static BOOL SkinNoteTouch(CActorSkin *s, const BYTE *pBase, DWORD dwSection)
{
	ROMAddress	*rp = dwSection ? ((const CGameSection *) (pBase + dwSection))->m_TextureLoader.m_rpTextureSet : NULL;
	ROMAddress	*rpOther;
	int			c, k;

	for (c=0; c<s->nTouch; c++)
	{
		rpOther = s->dwTouch[c] ? ((const CGameSection *) (pBase + s->dwTouch[c]))->m_TextureLoader.m_rpTextureSet : NULL;
		if (rpOther == rp)
			break;
	}
	if (c == SKIN_TOUCHES)
		return FALSE;
	if (c == s->nTouch)
		s->nTouch++;
	for (k=c; k<s->nTouch-1; k++)		/* used again: it moves to the end */
		s->dwTouch[k] = s->dwTouch[k+1];
	s->dwTouch[s->nTouch-1] = dwSection;
	return TRUE;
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
	/* salted: with bone 0 for every vertex the mesh of a single section has that section's own bytes, and sharing its handle would
	 * share its vertex buffer, which the 3DS fills once, with bone codes or without */
	uint64_t			hash = 1469598103934665603ULL ^ 0x534b494e00000000ULL;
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
	int				nGroup, nPart;
	unsigned		dwBody = 0;		/* sections the look draws */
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
	if (nModel >= 0 && !SkinNoteTouch(s, pBase, 0))
		return FALSE;
	CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isNode, CART_NODE_usPartIndices), FALSE);
	nPartIndices = CUnindexedSet__GetBlockCount(&us);
	if (nModel >= 0 && nPartIndices)
	{
		pIndices = (DWORD *) CUnindexedSet__GetBasePtr(&us);
		CIndexedSet__ConstructFromRawData(&isParts, CIndexedSet__GetBlock(&isNode, CART_NODE_isParts), FALSE);
		nPart = (int) pIndices[nModel % nPartIndices];
		if (s->pLook)
			dwBody = turokModelBody(s->pLook, nNode, nPart);
		CIndexedSet__ConstructFromRawData(&isPart, CIndexedSet__GetBlock(&isParts, nPart), FALSE);
		nSections = CIndexedSet__GetBlockCount(&isPart);
		for (c=0; c<nSections; c++)
		{
			CIndexedSet__ConstructFromRawData(&isSection, CIndexedSet__GetBlock(&isPart, c), FALSE);
			g = (CGameSection *) CIndexedSet__GetBlock(&isSection, 0);
			if (g->m_TextureLoader.m_rpTextureSet)
			{
				if (		!SkinNoteTouch(s, pBase, (DWORD) ((const BYTE *) g - pBase))
						||	!CTextureLoader__RequestTextureSet(&g->m_TextureLoader, GetCache(), "Geometry Texture (skin)") )
					return FALSE;
			}
			if (tgfx_mesh_bounds((TGfxMesh) g->m_tgfxMesh, &mn, &mx) <= 0)
				continue;		/* an empty section */
			if (s->pLook)
			{
				for (nGroup=0; nGroup<s->pLook->ngroups[s->key.nLevel]; nGroup++)
					if (		s->pLook->rep_node[s->pLook->slot[s->key.nLevel][nGroup]] == nNode
							&&	s->pLook->rep_sect[s->pLook->slot[s->key.nLevel][nGroup]] == c )
						s->pGroups[nGroup].dwSection = (DWORD) ((const BYTE *) CIndexedSet__GetBlock(&isPart, c) - pBase);
				if (dwBody & (1u << c))
					continue;		/* the look draws this one */
			}
			if (*pnParts == nMax)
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

/* The look's own draws: one per group, its mesh at this level and the texture made for these texture indices.
 * FALSE: the look has no such colours, or no memory. */
static BOOL SkinLook(CActorSkin *s, int nLook)
{
	const TModel		*m = s->pLook;
	const TModelSkin	*pSkins = (const TModelSkin *) ((const BYTE *) m + m->skins);
	const TModelMesh	*e;
	CSkinGroup			*pGroup;
	int					g, k, n, slot;
	BOOL				own;		/* the slot has textures; else it keeps its section's (a reflection map) */
	unsigned			dwDamage = 0;	/* a boss's damaged regions, a bit each */

	if (m->blocks)
		for (n=0; n<(int) s->key.nNodes; n++)
			if (m->region[n] && s_anTexture[n])
				dwDamage |= 1u << m->region[n];

	for (g=0; g<m->ngroups[s->key.nLevel]; g++)
	{
		slot = m->slot[s->key.nLevel][g];
		pGroup = &s->pGroups[g];
		e = &m->mesh[s->key.nLevel][g];
		for (own=FALSE, k=0; k<m->nskins; k++)
		{
			if (m->blocks && !slot)
			{
				own = TRUE;		/* put together from the damaged regions */
				break;
			}
			if (pSkins[k].slot != slot)
				continue;
			own = TRUE;
			for (n=0; n<(int) s->key.nNodes && (pSkins[k].frame[n] == 0xff || pSkins[k].frame[n] == s_anTexture[n]); n++)
				;
			if (n == (int) s->key.nNodes)
				break;
		}
		if (own && k == m->nskins)
			return FALSE;
		pGroup->nNode = m->rep_node[slot];
		pGroup->tex = !own ? TGFX_NULL : (m->blocks && !slot) ? turokModelDamaged(nLook, dwDamage) : turokModelTexture(nLook, k);
		pGroup->mesh = tgfx_mesh_create((const TGfxVtxN64 *) ((const BYTE *) m + e->vtx), e->nv,
										(const uint16_t *) ((const BYTE *) m + e->idx), e->ni,
										0x4c4f4f4b00000000ULL ^ ((uint64_t) (DWORD) nLook << 16) ^ (s->key.nLevel << 8) ^ (DWORD) g);
		if ((own && pGroup->tex == TGFX_NULL) || pGroup->mesh == TGFX_NULL)
			return FALSE;
	}
	return TRUE;
}

/* Groups the sections by material (see-through ones last, in their own order) and merges each group. TRUE: a verdict was
 * reached (nGroups may be 0, not mergeable); FALSE: something is not in the cache yet, ask again next frame. */
static BOOL SkinBuild(CActorSkin *s, CIndexedSet *pisNodes, const BYTE *pBase, int nLook)
{
	static CSkinPart	aParts[4*SKIN_NODES];
	CSkinGroup			groups[SKIN_GROUPS], all;
	int					first[SKIN_GROUPS];
	int					nParts = 0, nOrder = 0, nGroups, nBody, nPass, c, g, b;
	float				lo = 1e30f, hi = -1e30f;

	nBody = nGroups = s->pLook ? s->pLook->ngroups[s->key.nLevel] : 0;
	memset(groups, 0, sizeof groups);
	s->pGroups = groups;		/* the walk fills in the look's sections */
	if (!SkinCollect(s, pisNodes, pBase, 0, -1, &nOrder, aParts, 4*SKIN_NODES, &nParts))
	{
		s->pGroups = NULL;
		return FALSE;
	}
	s->pGroups = NULL;
	if (nOrder != (int) s->key.nNodes || nParts + nBody == 0)
		return TRUE;
	for (nPass=0; nPass<2; nPass++)
		for (c=0; c<nParts; c++)
		{
			if (!(aParts[c].pSection->m_dwMatFlags & (MATERIAL_TRANSPARENCY | MATERIAL_INTERSECT)) != !nPass)
				continue;
			for (g=nBody; g<nGroups; g++)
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
		if (s->hasBox[s->order[c]])
		{
			if (b < TGFX_SKIN_BONES)
				all.bone[b] = s->order[c];
			b++;
		}
	s->onePalette = (b <= TGFX_SKIN_BONES);
	all.nBones = (BYTE) min(b, TGFX_SKIN_BONES);
	for (g=nBody; g<nGroups; g++)
	{
		groups[g].nBoxes = groups[g].nBones;
		memcpy(groups[g].box, groups[g].bone, sizeof groups[g].box);
		if (s->onePalette)
		{
			groups[g].nBones = all.nBones;
			memcpy(groups[g].bone, all.bone, sizeof all.bone);
		}
	}

	if (!(s->pGroups = (CSkinGroup *) malloc(nGroups*sizeof(CSkinGroup))))
		return TRUE;
	memcpy(s->pGroups, groups, nGroups*sizeof(CSkinGroup));
	tgfx_owner_begin(s);
	g = (nBody && !SkinLook(s, nLook)) ? -1 : nBody;
	while (g >= 0 && g < nGroups && SkinMerge(&s->pGroups[g], aParts, nParts, g))
		g++;
	tgfx_owner_end();
	if (g < nGroups)
	{
		tgfx_owner_release(s);
		free(s->pGroups);
		s->pGroups = NULL;
		return TRUE;
	}
	s->nGroups = nGroups;
	s->nBody = nBody;
	return TRUE;
}

static CActorSkin *SkinGet(CSkinKey *pKey, CIndexedSet *pisNodes, const BYTE *pBase, int nLook)
{
	CActorSkin		*s, *pFree = NULL;
	const TModel	*pLook = NULL;

	for (s=s_aSkins; s<s_aSkins+SKIN_MODELS; s++)
	{
		if (		s->key.rpGeometry == pKey->rpGeometry && s->key.nNodes == pKey->nNodes && s->key.nLevel == pKey->nLevel
				&&	!memcmp(s->key.node, pKey->node, pKey->nNodes*sizeof(pKey->node[0])) )
		{
			s->nLastFrame = tgfx_native_frame_no();
			if (s->nBody && !(s->pLook = turokModelGet(nLook)))		/* kept resident by being asked for */
				return NULL;
			return (s->nGroups && SkinHeld(s, pBase)) ? s : NULL;
		}
		if (!pFree || (pFree->key.rpGeometry && (!s->key.rpGeometry || s->nLastFrame < pFree->nLastFrame)))
			pFree = s;
	}
	if (pKey->nLevel != SKIN_ORIGINAL && !(pLook = turokModelGet(nLook)))
		return NULL;			/* still being read */

	s = pFree;
	if (s->key.rpGeometry && s->nLastFrame == tgfx_native_frame_no())
		return NULL;			/* every model is in use this frame */
	if (s->pGroups)
	{
		tgfx_owner_release(s);
		free(s->pGroups);
	}
	memset(s, 0, sizeof *s);
	s->key = *pKey;
	s->pLook = pLook;
	s->nLastFrame = tgfx_native_frame_no();
	if (!SkinBuild(s, pisNodes, pBase, nLook))
		s->key.rpGeometry = NULL;	/* not all there yet */
	return s->nGroups ? s : NULL;
}

/* The level each actor is drawn at, from its size on screen in the frame before. */
#define SKIN_WATCHED	32
typedef struct CSkinWatch_t
{
	const CGameObjectInstance	*pInst;
	DWORD						nLastFrame;
	int							nLevel;
	float						size;		/* its height on screen as a share of the screen's, last drawn */
} CSkinWatch;
static CSkinWatch	s_aWatch[SKIN_WATCHED];
static CSkinWatch	s_StarWatch;		/* the player's and the devices': they take no place among the actors at the close level */

static CSkinWatch *SkinWatch(const CGameObjectInstance *pInst)
{
	CSkinWatch	*w, *pFree = s_aWatch;

	for (w=s_aWatch; w<s_aWatch+SKIN_WATCHED; w++)
	{
		if (w->pInst == pInst)
			break;
		if (w->nLastFrame < pFree->nLastFrame)
			pFree = w;
	}
	if (w == s_aWatch+SKIN_WATCHED)
	{
		w = pFree;
		w->pInst = pInst;
		w->nLevel = SKIN_ORIGINAL;
		w->size = 0.0f;
	}
	w->nLastFrame = tgfx_native_frame_no();
	return w;
}

/* A level is entered at its size and left at 0.85 of it, so an actor at the edge of one does not flicker between two. Only the
 * largest g_cfg_model_lod_max actors are drawn at the close level; the ones that are there already count as a little larger. */
static int SkinLevel(CSkinWatch *w)
{
	const DWORD	now = w->nLastFrame;
	const float	keepClose = (w->nLevel == 0) ? 0.85f : 1.0f, keepMid = (w->nLevel <= 1) ? 0.85f : 1.0f;
	float		size = (w->nLevel == 0) ? w->size*1.2f : w->size;
	int			c, nLarger = 0;

	if (w->size < g_cfg_model_lod_mid*keepMid)
		return SKIN_ORIGINAL;
	if (w->size < g_cfg_model_lod_close*keepClose)
		return 1;
	for (c=0; c<SKIN_WATCHED; c++)
		if (		&s_aWatch[c] != w && s_aWatch[c].pInst && s_aWatch[c].nLastFrame + 1 >= now
				&&	((s_aWatch[c].nLevel == 0) ? s_aWatch[c].size*1.2f : s_aWatch[c].size) > size )
			nLarger++;
	return (nLarger < g_cfg_model_lod_max) ? 0 : 1;
}

/* The look for this actor's parts, or -1. */
static int SkinFindLook(CGameObjectInstance *pThis, const CSkinKey *pKey, CIndexedSet *pisNodes)
{
	CIndexedSet		isNode;
	CUnindexedSet	us;
	BYTE			part[SKIN_NODES];
	int				n, nModel, nParts;

	for (n=0; n<(int) pKey->nNodes; n++)
	{
		nModel = (int) (pKey->node[n] >> 8) - 1;
		CIndexedSet__ConstructFromRawData(&isNode, CIndexedSet__GetBlock(pisNodes, n), FALSE);
		CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isNode, CART_NODE_usPartIndices), FALSE);
		nParts = CUnindexedSet__GetBlockCount(&us);
		part[n] = (nModel < 0 || !nParts) ? 0xfe : (BYTE) ((DWORD *) CUnindexedSet__GetBasePtr(&us))[nModel % nParts];
	}
	return turokModelFind(pThis->ah.ih.m_nObjType, part, pKey->nNodes);
}

CActorSkin *CActorSkin__Find(CGameObjectInstance *pThis, CAnimDraw *pAnimDraw)
{
	CSkinKey	key;
	CSkinWatch	*pWatch;
	CActorSkin	*s;
	const BYTE	*pBase;
	int			nType = CGameObjectInstance__TypeFlag(pThis), nLook = -1, n, m, nModel;
	const BOOL	isStar = (nType == AI_OBJECT_CHARACTER_PLAYER || (nType >= AI_OBJECT_WEAPON_START && nType < AI_OBJECT_CHARACTER_MANTIS_BOSS));

	/* enemies and bosses, and of the rest what has a look; never a peeking draw (a far still actor keeps its own captured
	 * draw), nor the big-heads cheat, whose scaled bone would light too bright */
	if (		!g_cfg_actor_skin || g_cartPeekOnly
			||	(isStar && !(turokModelsEnabled() && turokModelNames(pThis->ah.ih.m_nObjType)))
			||	(GetApp()->m_dwCheatFlags & CHEATFLAG_BIGHEADS) )
		return NULL;

	key.rpGeometry = CCacheEntry__GetRequestedAddress(CGeometry__GetCacheEntry(&pThis->m_Geometry));
	key.nNodes = CIndexedSet__GetBlockCount(pAnimDraw->pisNodes);
	key.nLevel = SKIN_ORIGINAL;
	if (key.nNodes > SKIN_NODES)
		return NULL;
	for (n=0; n<(int) key.nNodes; n++)
	{
		nModel = CGameObjectInstance__GetModelIndex(pThis, nType, n);
		s_anTexture[n] = CInstanceHdr__GetTextureIndex(&pThis->ah.ih, pThis->m_nTypeFlag, n);
		for (m=0; s_anTexture[m] != s_anTexture[n]; m++)
			;
		if (nModel < (isStar ? 0 : -1) || nModel > 254)		/* a look has no hidden parts: the T-Rex swallows him whole */
			return NULL;
		key.node[n] = (WORD) (((nModel + 1) << 8) | m);
	}

	pBase = (const BYTE *) CCacheEntry__GetData(CGeometry__GetCacheEntry(&pThis->m_Geometry));
	s_pWatch = pWatch = isStar ? &s_StarWatch : SkinWatch(pThis);
	if (turokModelsEnabled())
		nLook = SkinFindLook(pThis, &key, pAnimDraw->pisNodes);
	if (nLook >= 0 && (key.nLevel = isStar ? 0 : SkinLevel(pWatch)) != SKIN_ORIGINAL)
	{
		for (n=0; n<(int) key.nNodes; n++)
			key.node[n] = (WORD) ((key.node[n] & 0xff00) | (s_anTexture[n] & 0xff));	/* the look's textures: by value */
		if ((s = SkinGet(&key, pAnimDraw->pisNodes, pBase, nLook)) != NULL)
		{
			pWatch->nLevel = key.nLevel;
			return s;
		}
		for (n=0; n<(int) key.nNodes; n++)
		{
			for (m=0; s_anTexture[m] != s_anTexture[n]; m++)
				;
			key.node[n] = (WORD) ((key.node[n] & 0xff00) | m);
		}
		key.nLevel = SKIN_ORIGINAL;
	}
	if (isStar)
		return NULL;
	pWatch->nLevel = SKIN_ORIGINAL;
	return SkinGet(&key, pAnimDraw->pisNodes, pBase, -1);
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

/* The box of a model-space box under a bone. */
static void SkinPoseBox(CSkinBox *pBox, const TGfxBone *pBone, const float *pc, const float *ph)
{
	const float	(*r)[4] = (const float (*)[4]) pBone->r;
	float		c, h;
	int			k;

	for (k=0; k<3; k++)
	{
		c = r[k][0]*pc[0] + r[k][1]*pc[1] + r[k][2]*pc[2] + r[k][3];
		h = SKIN_ABS(r[k][0])*ph[0] + SKIN_ABS(r[k][1])*ph[1] + SKIN_ABS(r[k][2])*ph[2];
		pBox->mn[k] = c - h;
		pBox->mx[k] = c + h;
	}
}

static void SkinDrawSection(CGameObjectInstance *pThis, CAnimDraw *pAnimDraw, BYTE *pBase, const CSkinGroup *g)
{
	CIndexedSet	isSection;

	CIndexedSet__ConstructFromRawData(&isSection, pBase + g->dwSection, FALSE);
	CGeometry__DrawSection(&pThis->m_Geometry, pAnimDraw->ppDLP, &isSection, GetCache(), pAnimDraw->Inter, s_anTexture[g->nNode]);
}

void CActorSkin__Draw(CActorSkin *pSkin, CGameObjectInstance *pThis, CAnimDraw *pAnimDraw)
{
	extern volatile const char	*g_turok_phase;
	static CSkinBox	aBoxes[SKIN_NODES];
	static TGfxBone	aLook[TMODEL_NODES];		/* vertex steps to actor space times the look's unit */
	static const CSkinBox	empty = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
	const TModel	*pLook = pSkin->nBody ? pSkin->pLook : NULL;
	BYTE		*pBase = (BYTE *) CCacheEntry__GetData(CGeometry__GetCacheEntry(&pThis->m_Geometry));
	CSkinBox	box = empty, body = empty, part;
	float		scale[16];
	int			i, k, n;
	BOOL		sent = FALSE;		/* the actor's one palette is staged */

	/* parent-relative to actor-relative, and the posed boxes */
	for (i=0; i<(int) pSkin->key.nNodes; i++)
	{
		n = pSkin->order[i];
		if (pSkin->parent[n] >= 0)
			SkinCompose(&s_aBones[pSkin->parent[n]], &s_aBones[n]);
		if (pSkin->hasBox[n])
		{
			SkinPoseBox(&aBoxes[n], &s_aBones[n], pSkin->centre[n], pSkin->half[n]);
			SkinGrow(&box, &aBoxes[n]);
		}
	}
	if (pLook)
	{
		for (i=0; i<pLook->nbones; i++)
		{
			memcpy(aLook[i].r, pLook->bind[i], sizeof aLook[i].r);
			SkinCompose(&s_aBones[pLook->bone[i]], &aLook[i]);
			SkinPoseBox(&part, &aLook[i], pLook->centre[i], pLook->half[i]);
			SkinGrow(&body, &part);
			for (k=0; k<3; k++)
				aLook[i].r[k][3] *= pLook->unit;
		}
		SkinGrow(&box, &body);
	}
	s_pWatch->size = tgfx_skin_screen_height(pLook ? body.mn : box.mn, pLook ? body.mx : box.mx);
	if (!tgfx_skin_actor_begin(box.mn, box.mx))
	{
		SkinTouch(pSkin, pThis, pBase);
		return;
	}

	g_turok_phase = "stage";
	if (pLook && tgfx_skin_box_visible(body.mn, body.mx))
	{
		memset(scale, 0, sizeof scale);
		scale[0] = scale[5] = scale[10] = 1.0f/pLook->unit;
		scale[15] = 1.0f;
		turok_native_walk_matrix(G_MTX_MODELVIEW | G_MTX_MUL | G_MTX_PUSH, scale);
		for (i=0; i<pSkin->nBody; i++)
			if (tgfx_skin_next(pSkin->pGroups[i].mesh, aLook, pLook->pal[pSkin->key.nLevel][i], pLook->npal[pSkin->key.nLevel][i]))
			{
				tgfx_skin_texture(pSkin->pGroups[i].tex);
				SkinDrawSection(pThis, pAnimDraw, pBase, &pSkin->pGroups[i]);
			}
		turok_native_walk_pop();
	}
	for (i=pSkin->nBody; i<pSkin->nGroups; i++)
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
		SkinDrawSection(pThis, pAnimDraw, pBase, g);
	}
	tgfx_skin_actor_end();
	SkinTouch(pSkin, pThis, pBase);
	g_turok_phase = "game";
}

#endif // PLATFORM_PORT
