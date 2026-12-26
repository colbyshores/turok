// map.c

#include "cppu64.h"
#include "os_internal.h"

#include "tengine.h"
#include "dlists.h"
#include "map.h"
#include "tmove.h"
#include "scaling.h"
#include "regtype.h"
#include "cartdir.h"
#ifdef PLATFORM_PORT
#include "turok_gfx.h"       /* GBI-free HAL (S11: native automap lines) */

/* Todo 9 (GBI-free): matrix/pop emits. DL=1 keeps the GBI word (the walk feeds the
 * native stack); DL=0 feeds the native stack directly at build time and each staged
 * draw snapshots its MP at stage time. Flags are the build's G_MTX_* == native flags
 * (tools/check_gbi_flags.sh). The address argument is the RAW host pointer (the feed
 * decodes the Mtx bytes now); the DL form re-wraps it in RSP_ADDRESS. */
#ifdef PLATFORM_PORT
#define TUROK_MATRIX(pp, a, f)      turok_native_walk_matrix_n64((int)(f), (const void *)(a))
#define TUROK_POP_MATRIX(pp)        turok_native_walk_pop()
#else
#define TUROK_MATRIX(pp, a, f)      gSPMatrix((*(pp))++, RSP_ADDRESS(a), (f))
#define TUROK_POP_MATRIX(pp)        gSPPopMatrix((*(pp))++, G_MTX_MODELVIEW)
#endif

#endif


/////////////////////////////////////////////////////////////////////////////
// Constants
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////
// Variables
/////////////////////////////////////////////////////////////////////////////

void SetupMapVertices();
void DoDrawMap(Gfx **ppDLP);

#define	NOMAP_CLIPX		64
#define	NOMAP_CLIPY		(NOMAP_CLIPX*SCREEN_HT/SCREEN_WD)


#ifndef KANJI
#define MAX_MAP_VTXS 512
#define MAX_VISIBLE_ENEMIES 10
#else
#define MAX_MAP_VTXS 500
#define MAX_VISIBLE_ENEMIES 8
#endif

Vtx	map_vtxs[2][MAX_MAP_VTXS];		// map
Vtx	ply_vtxs[2][3];					// player
Vtx	enm_vtxs[2][MAX_VISIBLE_ENEMIES*3];				// enemies
Vtx	cmp_vtxs[2][8];					// compass
Mtx	mtx_map;

u16	Connections[MAX_MAP_VTXS+MAX_MAP_VTXS] ;

#ifdef PLATFORM_PORT
/* ★ S11 automap (native): the map draws with the gspL3DEX line microcode. The native path accumulates
 * the SAME endpoints (one Vtx pair per segment) and stages them as ONE dynamic draw per MATRIX SCOPE
 * — the map uses two, `mMap` for the region/player/enemy lines and `mIdent` for the compass — which
 * is replayed at a NOOP marker so it lands at its DL position with the interpreter's live MVP (the
 * same transport the sky fan and the particles use; see turok_gfx.h). Segment expansion to a
 * screen-space quad happens in the backend, mirroring the interpreter's own gfx_sp_line3d. */
#define	MAP_NATIVE_MAX_VTX		(2*MAX_MAP_VTXS + 4*MAX_VISIBLE_ENEMIES + 32)
static TGfxVtxDyn	s_mapNativeV[MAP_NATIVE_MAX_VTX];
static int			s_mapNativeN;

/* The four emit sites below each become ONE macro call, so the GBI emit and its native
 * accumulation can never drift apart: the native arm appends the same endpoints, the GBI arm
 * is the untouched gSPVertex/gSPLine3D. On an N64 build both macros are the plain emits. */
/* On the port the gspL3DEX emits are gone and the native accumulation is the only consumer. */
#define	MAP_VTX(ppDLP, pbase, n, v0) ((void)0)
#define	MAP_LINE(ppDLP, pbase, a, b) \
	do { MapNativeVert(&(pbase)[(a)]); MapNativeVert(&(pbase)[(b)]); } while (0)
#define	MAP_LINE_IDX(ppDLP, pbase, a, b) MAP_LINE(ppDLP, pbase, a, b)
#else
#define	MAP_VTX(ppDLP, pbase, n, v0)     gSPVertex((*ppDLP)++, RSP_ADDRESS(pbase), (n), (v0))
#define	MAP_LINE(ppDLP, pbase, a, b)     gSPLine3D((*ppDLP)++, (a), (b), 0)
#define	MAP_LINE_IDX(ppDLP, pbase, a, b) gSPLine3D((*ppDLP)++, (a), (b), 0)
#endif


#define		REVEAL_DIST			(40*SCALING_FACTOR)

#ifdef PLATFORM_PORT
static void MapBtmNoteReveal(CGameRegion *r);	/* the bottom-screen map (CEngineApp__DrawMapBottom) */
#endif

void DoRevealMap(CGameRegion *pRegion)
{
	// limit recursion if we're running out of stack space
	if ( (DWORD)&pRegion < ((DWORD)main_thread_stack + MAIN_STACKSIZE/10) )
		return;

#ifdef PLATFORM_PORT
	/* M5 collision parse: skip a region whose corner pointers are NULL/stale — the m_pCorners[]->m_vCorner
	 * reads below SEGV on host (harmless low-RDRAM read on N64). Same unparsed-region class the collision
	 * guard handles; the minimap reveal recurses from the player's region, which during a cinematic can
	 * be such a region. */
	if (PORT_REGION_BAD(pRegion))
		return;
#endif

	if (!(pRegion->m_wFlags & REGFLAG_REGIONENTERED))
	{
		CScene__SetRegionFlag(&GetApp()->m_Scene,
									 CScene__GetRegionIndex(&GetApp()->m_Scene, pRegion),
									 TRUE);
#ifdef PLATFORM_PORT
		MapBtmNoteReveal(pRegion);	/* the bottom-screen map draws it */
#endif
	}

	pRegion->m_wFlags |= REGFLAG_REGIONENTERED | REGFLAG_RECURSE;

#ifdef PLATFORM_PORT
	/* m_vCorner is a float CVector3 in the byte-parsed corner buffer; a direct .x/.z read emits vldr
	 * (ARM11 fault on a non-4-aligned corner). Copy the three corners into aligned locals first. */
	{
	CVector3 _c0, _c1, _c2;
	turok_memcpy_unaligned(&_c0, &pRegion->m_pCorners[0]->m_vCorner, sizeof _c0);
	turok_memcpy_unaligned(&_c1, &pRegion->m_pCorners[1]->m_vCorner, sizeof _c1);
	turok_memcpy_unaligned(&_c2, &pRegion->m_pCorners[2]->m_vCorner, sizeof _c2);
	if (		((SQR(_c0.x - GetApp()->m_XPos) + SQR(_c0.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST))
			|| ((SQR(_c1.x - GetApp()->m_XPos) + SQR(_c1.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST))
			|| ((SQR(_c2.x - GetApp()->m_XPos) + SQR(_c2.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST)) )
#else
	if (		((SQR(pRegion->m_pCorners[0]->m_vCorner.x - GetApp()->m_XPos) + SQR(pRegion->m_pCorners[0]->m_vCorner.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST))
			|| ((SQR(pRegion->m_pCorners[1]->m_vCorner.x - GetApp()->m_XPos) + SQR(pRegion->m_pCorners[1]->m_vCorner.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST))
			|| ((SQR(pRegion->m_pCorners[2]->m_vCorner.x - GetApp()->m_XPos) + SQR(pRegion->m_pCorners[2]->m_vCorner.z - GetApp()->m_ZPos)) < SQR(REVEAL_DIST)) )
#endif
	{
		if (pRegion->m_pNeighbors[0])
			if (!(pRegion->m_pNeighbors[0]->m_wFlags & REGFLAG_RECURSE))
				if (!(pRegion->m_pNeighbors[0]->m_wFlags & REGFLAG_DOOR) || (pRegion->m_pNeighbors[0]->m_wFlags & REGFLAG_OPENDOOR))
					DoRevealMap(pRegion->m_pNeighbors[0]);

		if (pRegion->m_pNeighbors[1])
			if (!(pRegion->m_pNeighbors[1]->m_wFlags & REGFLAG_RECURSE))
				if (!(pRegion->m_pNeighbors[1]->m_wFlags & REGFLAG_DOOR) || (pRegion->m_pNeighbors[1]->m_wFlags & REGFLAG_OPENDOOR))
					DoRevealMap(pRegion->m_pNeighbors[1]);

		if (pRegion->m_pNeighbors[2])
			if (!(pRegion->m_pNeighbors[2]->m_wFlags & REGFLAG_RECURSE))
				if (!(pRegion->m_pNeighbors[2]->m_wFlags & REGFLAG_DOOR) || (pRegion->m_pNeighbors[2]->m_wFlags & REGFLAG_OPENDOOR))
					DoRevealMap(pRegion->m_pNeighbors[2]);
	}
#ifdef PLATFORM_PORT
	}	/* close the _c0/_c1/_c2 aligned-corner scope */
#endif
}


void ClearRecurseFlags(CGameRegion *pRegion)
{
	pRegion->m_wFlags &= ~REGFLAG_RECURSE;

	if (pRegion->m_pNeighbors[0])
		if (pRegion->m_pNeighbors[0]->m_wFlags & REGFLAG_RECURSE)
			ClearRecurseFlags(pRegion->m_pNeighbors[0]);

	if (pRegion->m_pNeighbors[1])
		if (pRegion->m_pNeighbors[1]->m_wFlags & REGFLAG_RECURSE)
			ClearRecurseFlags(pRegion->m_pNeighbors[1]);

	if (pRegion->m_pNeighbors[2])
		if (pRegion->m_pNeighbors[2]->m_wFlags & REGFLAG_RECURSE)
			ClearRecurseFlags(pRegion->m_pNeighbors[2]);
}

#define REVEAL_EVERY		5
void RevealMap()
{
	CGameObjectInstance *pPlayer;
	static int occasion = REVEAL_EVERY;

	if (--occasion)
		return;
	else
		occasion = REVEAL_EVERY;

	pPlayer = CEngineApp__GetPlayer(GetApp());
	if (!pPlayer)
		return;

	if (!pPlayer->ah.ih.m_pCurrentRegion)
		return;

#ifdef PLATFORM_PORT
	/* M5 collision parse: if the player's region has NULL/stale corner pointers, skip the minimap reveal
	 * entirely — both DoRevealMap (corners) and ClearRecurseFlags (neighbor pointers) would SEGV. */
	if (PORT_REGION_BAD(pPlayer->ah.ih.m_pCurrentRegion))
		return;
#endif

	DoRevealMap(pPlayer->ah.ih.m_pCurrentRegion);
	ClearRecurseFlags(pPlayer->ah.ih.m_pCurrentRegion);
}

void CEngineApp__SetupMap(CEngineApp *pThis)
{
  guOrtho(&mtx_map,
	  0, SCREEN_WD-1,
	  0, SCREEN_HT-1,
	  -200, 200,
	  32);		// precision scaler

  SetupMapVertices();
}

void SetupMapVertices()
{
	int e, i;


	for (e=0; e<2; e++)
	{
		for (i=0; i<MAX_MAP_VTXS; i++)
		{
			map_vtxs[e][i].v.ob[0] = 0;
			map_vtxs[e][i].v.ob[1] = 0;
			map_vtxs[e][i].v.ob[2] = 0;
			map_vtxs[e][i].v.flag = 0;
			map_vtxs[e][i].v.tc[0] = 0;
			map_vtxs[e][i].v.tc[1] = 0;
			map_vtxs[e][i].v.cn[0] = 0;
			map_vtxs[e][i].v.cn[1] = 200;
			map_vtxs[e][i].v.cn[2] = 0;
			map_vtxs[e][i].v.cn[3] = 255;
		}

		for (i=0; i<3; i++)
		{
			ply_vtxs[e][i].v.ob[0] = 0;
			ply_vtxs[e][i].v.ob[1] = 0;
			ply_vtxs[e][i].v.ob[2] = 0;
			ply_vtxs[e][i].v.flag = 0;
			ply_vtxs[e][i].v.tc[0] = 0;
			ply_vtxs[e][i].v.tc[1] = 0;
			ply_vtxs[e][i].v.cn[0] = 200;
			ply_vtxs[e][i].v.cn[1] = 200;
			ply_vtxs[e][i].v.cn[2] = 0;
			ply_vtxs[e][i].v.cn[3] = 255;
		}

		for (i=0; i<MAX_VISIBLE_ENEMIES*3; i++)
		{
			enm_vtxs[e][i].v.ob[0] = 0;
			enm_vtxs[e][i].v.ob[1] = 0;
			enm_vtxs[e][i].v.ob[2] = 0;
			enm_vtxs[e][i].v.flag = 0;
			enm_vtxs[e][i].v.tc[0] = 0;
			enm_vtxs[e][i].v.tc[1] = 0;
			enm_vtxs[e][i].v.cn[0] = 200;
			enm_vtxs[e][i].v.cn[1] = 0;
			enm_vtxs[e][i].v.cn[2] = 0;
			enm_vtxs[e][i].v.cn[3] = 255;
		}

		for (i=0; i<8; i++)
		{
			cmp_vtxs[e][i].v.ob[0] = 0;
			cmp_vtxs[e][i].v.ob[1] = 0;
			cmp_vtxs[e][i].v.ob[2] = 0;
			cmp_vtxs[e][i].v.flag = 0;
			cmp_vtxs[e][i].v.tc[0] = 0;
			cmp_vtxs[e][i].v.tc[1] = 0;
			cmp_vtxs[e][i].v.cn[0] = 200;
			cmp_vtxs[e][i].v.cn[1] = 0;
			cmp_vtxs[e][i].v.cn[2] = 200;
			cmp_vtxs[e][i].v.cn[3] = 255;
		}
	}
}


void CEngineApp__DrawMap(CEngineApp *pThis)
{
	CEngineApp__SetupSegments(pThis);


	TUROK_MATRIX(&pThis->m_pDLP, &mtx_map, G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH);

	if (pThis->m_Scene.m_LevelInfo.m_bFlags & LEVEL_STORE_MAP)
		RevealMap();
	
	DoDrawMap(&pThis->m_pDLP);
}

BOOL ClipLine2D(CVector3 vCorners[], CVector3 *pvA, CVector3 *pvB)
{
	int			e;
	CVector3		*pvCornerA, *pvCornerB;
	float			vNX, vNY;

	for (e=0; e<4; e++)
	{
		pvCornerA = &vCorners[e];
		pvCornerB = &vCorners[(e == 3) ? 0 : (e + 1)];

		vNX = pvCornerB->y - pvCornerA->y;
		vNY = pvCornerA->x - pvCornerB->x;

		if (		((vNX*(pvA->x - pvCornerA->x) + vNY*(pvA->z - pvCornerA->y)) > 0)
				&& ((vNX*(pvB->x - pvCornerA->x) + vNY*(pvB->z - pvCornerA->y)) > 0) )
		{
			return FALSE;
		}
	}

	return TRUE;
}


// carls smashing macro to color a piece of map
#define	COLOR_VERTEX													\
{																				\
	opac = 255 ;															\
	col = 200 ;																\
	diff = ((pvCorner->y-pApp->m_YPos)/SCALING_FACTOR) *4 ;	\
																				\
	col += diff ;															\
	if (col < 150)															\
		col = 150 ;															\
	else if (col >255)													\
		col = 255 ;															\
	if (diff > 50)															\
	{																			\
		opac -= (diff-50) ;												\
		if (opac < 75)														\
			opac = 75 ;														\
	}																			\
	else if (diff < -50)													\
	{																			\
		opac -= (50-diff) ;												\
		if (opac < 75)														\
			opac = 75 ;														\
	}																			\
																				\
	switch (pRegionSet->m_MapColor)									\
	{																			\
		case REG_MAPCOLOR_WHITE:										\
			vtxs[cVertex].v.cn[0] = col; 								\
			vtxs[cVertex].v.cn[1] = col;								\
			vtxs[cVertex].v.cn[2] = col; 								\
			break ;															\
		case REG_MAPCOLOR_GREEN:										\
			vtxs[cVertex].v.cn[0] = 0;									\
			vtxs[cVertex].v.cn[1] = col;								\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
		case REG_MAPCOLOR_BLUE:											\
			vtxs[cVertex].v.cn[0] = 0;									\
			vtxs[cVertex].v.cn[1] = 0;									\
			vtxs[cVertex].v.cn[2] = col;								\
			break ;															\
		case REG_MAPCOLOR_RED:											\
			vtxs[cVertex].v.cn[0] = col;								\
			vtxs[cVertex].v.cn[1] = 0;									\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
		case REG_MAPCOLOR_PINK:											\
			vtxs[cVertex].v.cn[0] = col;								\
			vtxs[cVertex].v.cn[1] = 0;									\
			vtxs[cVertex].v.cn[2] = col/2; 							\
			break ;															\
		case REG_MAPCOLOR_PURPLE:										\
			vtxs[cVertex].v.cn[0] = col;								\
			vtxs[cVertex].v.cn[1] = 0;									\
			vtxs[cVertex].v.cn[2] = col; 								\
			break ;															\
		case REG_MAPCOLOR_BROWN:										\
			vtxs[cVertex].v.cn[0] = col/2; 							\
			vtxs[cVertex].v.cn[1] = col/4; 							\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
		case REG_MAPCOLOR_CYAN:											\
			vtxs[cVertex].v.cn[0] = 0;									\
			vtxs[cVertex].v.cn[1] = col;								\
			vtxs[cVertex].v.cn[2] = col;								\
			break ;															\
		case REG_MAPCOLOR_YELLOW:										\
			vtxs[cVertex].v.cn[0] = col;								\
			vtxs[cVertex].v.cn[1] = col;								\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
		case REG_MAPCOLOR_ORANGE:										\
			vtxs[cVertex].v.cn[0] = col;								\
			vtxs[cVertex].v.cn[1] = col/2;							\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
		case REG_MAPCOLOR_BLACK:										\
			vtxs[cVertex].v.cn[0] = 0;									\
			vtxs[cVertex].v.cn[1] = 0;									\
			vtxs[cVertex].v.cn[2] = 0;									\
			break ;															\
	}																			\
	vtxs[cVertex].v.cn[3] = opac * GetApp()->m_MapAlpha ;		\
}


#define		VIEW_DEPTH		(SQR(20*SCALING_FACTOR))

#define CLIP_LEFT		(1 << 0)
#define CLIP_TOP		(1 << 1)
#define CLIP_RIGHT	(1 << 2)
#define CLIP_BOTTOM	(1 << 3)
#ifdef PLATFORM_PORT
/* S11: append one N64 Vtx's endpoint (object-space x/z, per-vertex shade incl. the opacity in
 * cn[3]) to the pending native batch. */
static void MapNativeVert(Vtx *v)
{
	if (s_mapNativeN >= MAP_NATIVE_MAX_VTX)
		return;
	s_mapNativeV[s_mapNativeN].x = (float) v->v.ob[0];
	s_mapNativeV[s_mapNativeN].y = (float) v->v.ob[1];
	s_mapNativeV[s_mapNativeN].z = (float) v->v.ob[2];
	s_mapNativeV[s_mapNativeN].u = 0.0f;
	s_mapNativeV[s_mapNativeN].v = 0.0f;
	s_mapNativeV[s_mapNativeN].rgba[0] = v->v.cn[0];
	s_mapNativeV[s_mapNativeN].rgba[1] = v->v.cn[1];
	s_mapNativeV[s_mapNativeN].rgba[2] = v->v.cn[2];
	s_mapNativeV[s_mapNativeN].rgba[3] = v->v.cn[3];
	s_mapNativeN++;
}

/* Stage this matrix scope's segments and emit the marker that replays them (in place of the
 * gSPVertex/gSPLine3D emits, which the caller suppresses under the same flag). Un-textured,
 * alpha-blended, no depth test — the state the map's own DL head sets up. */
static void MapNativeFlush(Gfx **ppDLP)
{
	TGfxMaterial	mat;
	TGfxDrawState	ds;
	uint32_t		idx;

	if (s_mapNativeN >= 2)
	{
		/* G_CC_SHADE (the map's gDPSetCombineMode, CEngineApp__DrawMap): the numeric mode id from
		 * geometry.h is used directly because the map emits its DL state directly and so the
		 * geometry.c cache (current_combine_mode) says nothing about it. */
		mat.key.combine = (uint16_t) G_CC_SHADE__G_CC_SHADE;
		/* G_RM_AA_XLU_LINE = AA_EN|IM_RD|CVG_DST_CLAMP|**CVG_X_ALPHA**|ALPHA_CVG_SEL|FORCE_BL|
		 * ZMODE_OPA + (CLR_IN, A_IN, CLR_MEM, 1MA) — gbi.h:795. CVG_X_ALPHA is the TEX_EDGE bit,
		 * and the interpreter's fragment rule for it is `if (texel.a > 0.19) texel.a = 1.0; else
		 * discard;` (gfx_opengl.cpp:537). That rule is what draws the map: the lines are OPAQUE
		 * wherever the per-vertex cn[3] opacity clears 0.19 and absent below it (the fade-in
		 * snaps on rather than ramping). Using XLU_SURF_NODEPTH here blended every line by its
		 * cn[3] instead, so the map came out ~40-95% of the reference's brightness with a half-
		 * covered edge — measured as the whole of the S11 A/B residual
		 * (findings/s11-map-residual-is-missing-segments.md). The preset that says that net effect in
		 * one name is TGFX_RM_TEX_EDGE_OPAQUE_NODEPTH: the reference's 0.19 cutout, then the fragment
		 * written OPAQUE (blend off), depth off as the map's cleared G_ZBUFFER wants. Both backends
		 * realize it in the same change (tgfx_gl.c,tgfx_c3d.c) — TEX_EDGE_NODEPTH would have been the
		 * C3D arm's 0xC0 HW-foliage cutout, which DISCARDS a dim region instead of drawing it. */
		mat.key.render  = (uint16_t) TGFX_RM_TEX_EDGE_OPAQUE_NODEPTH;
		mat.key.flags   = 0;
		mat.tex         = TGFX_NULL;
		mat.prim[0] = mat.prim[1] = mat.prim[2] = mat.prim[3] = 255;
		mat.env[0] = mat.env[1] = mat.env[2] = mat.env[3] = 255;
		mat.prim_lod    = 0;
		mat.tex_scale_s = 1.0f; mat.tex_scale_t = 1.0f;
		mat.tex_q_s     = 1.0f; mat.tex_q_t     = 1.0f;

		/* ★ S11 STATE HALF: e718ccc removed the map's GBI state head (clear(-1)+
		 * set(SHADE|SMOOTH), RenderMode(AA_XLU_LINE)) with the =1 branches. The map's
		 * explicit state is built from these same ops below; the walk calls keep the
		 * inherited funnel mirrors exact for the G_FOG/G_ZBUFFER-cleared draw
		 * (S7 pattern, 36b1d65). */
		turok_native_walk_render_mode((uint32_t) (G_RM_AA_XLU_LINE | G_RM_AA_XLU_LINE2));
		turok_native_walk_geometry_mode(0xffffffffu, 0u);
		turok_native_walk_geometry_mode(0u, (uint32_t) (G_SHADE | G_SHADING_SMOOTH));

		/* T3: this draw owns its state. The frame base supplies fog colour/mul/off, the aspect
		 * triple and dsp (the depth-source bit the frame feeds track); every field the map's own
		 * ops set is derived from those ops, not read back from inherited state. */
		ds = *tgfx_drawstate_get_frame();
		/* cy2: the map's reference state is G_CYC_1CYCLE -> raw cycle index 0 -> 2-cycle off. */
		ds.cy2 = 0;
		/* df/du/dc/zm: decode the exact render-mode word the map emits above (AA_XLU_LINE). */
		tgfx_drawstate_apply_rendermode(&ds, (uint32_t) (G_RM_AA_XLU_LINE | G_RM_AA_XLU_LINE2));
		/* gf: the clear(-1)+set(SHADE|SHADING_SMOOTH) above leaves G_FOG clear -> 0. */
		ds.gf = 0;
		/* dt = ((zbuf || dsp) && cycle in {0,1}) ? 1 : 0; the same clear(-1) leaves zbuf=0 and
		 * cycle is 0 (1-cycle), so the predicate reduces to dsp. */
		ds.dt = (ds.dsp != 0) ? 1 : 0;

		idx = tgfx_native_stage_dyn_state(s_mapNativeV, s_mapNativeN, &mat, TGFX_PRIM_LINES, &ds);
		if (idx != 0)
		{
			(void) idx;
		}
	}
	s_mapNativeN = 0;
}
#endif

void DoDrawMap(Gfx **ppDLP)
{
	CGameRegion			*regions, *pRegion;
	int					cRegion,
							nBlocks,
							cBlock,
							cCorner,
							cEdge, cNextEdge;
	CIndexedSet			isCollision;
	CUnindexedSet		usRegions,
							usBlocks;
	void					*pbRegions,
							*pbBlocks;
	int					cVertex,
							nRemainingVertices,
							nLoad,
							i;
	DWORD					clip[3], *pClip;
	CVector3				*pvCorner, *pvCorner2;
#ifdef PLATFORM_PORT
	CVector3				_alignedCorner, _alignedCorner2;	/* aligned copies of byte-parsed corner-buffer vectors (ARM11 vldr) */
#endif
	Vtx					*vtxs ;
	CMtxF					mfMap, mfInvMap, mfNorth;
	static Mtx			mMap[2], mIdent[2];
	float					scaleX, scaleY;//, yrot;
	CROMRegionBlock	*blocks, *pBlock;
	CBoundsRect			clipRect;
	CEngineApp			*pApp;
	CGameObjectInstance	*pInstance, *pPlayer ;
	int					nInsts ;
	CVector3				vCorners[4], vTCorners[4];

	float					cx, cz ;
	float					opacity ;
	float					sinTheta, cosTheta;
	BOOL					addvertex, drawedge, drawWholeMap, showenemy;
	int					cConnection ;
	int					diff, col, opac ;

	CUnindexedSet			usRegionAttributes;
	CROMRegionSet			*regionSets, *pRegionSet;
	void						*pbRegionAttributes;

#ifdef PLATFORM_PORT
	s_mapNativeN  = 0;
#endif

	pApp = GetApp();

	if (!cache_is_valid)
		return;

	if (!pApp->m_Scene.m_pceCollision)
		return;

	vtxs = map_vtxs[even_odd];

	// get the centre position
	cx = pApp->m_XPos ;
	cz = pApp->m_ZPos ;

	// rotate the fucker so movements on x and z will be not dependant on the direction you're facing
	sinTheta = sin(pApp->m_RotY);
	cosTheta = cos(pApp->m_RotY);
	cx += (CTurokMovement.MapOffsetZ * sinTheta) - (CTurokMovement.MapOffsetX * cosTheta) ;
	cz += (CTurokMovement.MapOffsetZ * cosTheta) + (CTurokMovement.MapOffsetX * sinTheta) ;

	scaleX = 0.1;
	scaleY = 0.1;

	// Translate around player, and scale it
	cx = max(-32000, min(32000, cx));
	cz = max(-32000, min(32000, cz));
	CMtxF__Translate(mfMap, -cx, -cz, 0);

	CMtxF__PostMultScale(mfMap, scaleX, scaleY, 1);
	CMtxF__PostMultRotateZ(mfMap, pApp->m_RotY + ANGLE_DTOR(180));

	// translate to center of screen
	CMtxF__PostMultTranslate(mfMap, SCREEN_WD/2, SCREEN_HT/2, 0);

	CMtxF__Invert(mfInvMap, mfMap);

	vCorners[0].x = 0;			vCorners[0].y = 0;			vCorners[0].z = 0;
	vCorners[1].x = SCREEN_WD;	vCorners[1].y = 0;			vCorners[1].z = 0;
	vCorners[2].x = SCREEN_WD;	vCorners[2].y = SCREEN_HT;	vCorners[2].z = 0;
	vCorners[3].x = 0;			vCorners[3].y = SCREEN_HT;	vCorners[3].z = 0;

	for (i=0; i<4; i++)
		CMtxF__VectorMult(mfInvMap, &vCorners[i], &vTCorners[i]);

	clipRect.m_MinX = clipRect.m_MaxX = vTCorners[0].x;
	clipRect.m_MinZ = clipRect.m_MaxZ = vTCorners[0].y;
	for (i=1; i<4; i++)
	{
		clipRect.m_MinX = min(clipRect.m_MinX, vTCorners[i].x);
		clipRect.m_MinZ = min(clipRect.m_MinZ, vTCorners[i].y);

		clipRect.m_MaxX = max(clipRect.m_MaxX, vTCorners[i].x);
		clipRect.m_MaxZ = max(clipRect.m_MaxZ, vTCorners[i].y);
	}

	CMtxF__ToMtx(mfMap, mMap[even_odd]);
	TUROK_MATRIX(ppDLP, &mMap[even_odd], G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);


	// use CCacheEntry__GetDataPtr() if accessing cache in higher priority thread
	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pApp->m_Scene.m_pceCollision),
												 FALSE);


	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions);
	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE);

	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions);

	pbBlocks =  CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usBlockBounds);
	CUnindexedSet__ConstructFromRawData(&usBlocks, pbBlocks, FALSE);

	blocks = (CROMRegionBlock*) CUnindexedSet__GetBasePtr(&usBlocks);
	nBlocks = CUnindexedSet__GetBlockCount(&usBlocks);


	pbRegionAttributes = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegionAttributes);

	CUnindexedSet__ConstructFromRawData(&usRegionAttributes, pbRegionAttributes, FALSE);
	regionSets = (CROMRegionSet*) CUnindexedSet__GetBasePtr(&usRegionAttributes);


	cVertex = 0;
	cConnection = 0 ;

	drawWholeMap = !(pApp->m_Scene.m_LevelInfo.m_bFlags & LEVEL_STORE_MAP);

	if (GetApp()->m_dwCheatFlags & CHEATFLAG_ALLMAP)
		drawWholeMap = TRUE ;

	// search through blocks
	cRegion = 0;
	for (cBlock=0; cBlock<nBlocks; cBlock++)
	{
		pBlock = &blocks[cBlock];

#ifdef PLATFORM_PORT
		/* m_BoundsRect floats live in the byte-parsed (CROMRegionBlock) collision buffer; reading them
		 * directly emits vldr -> ARM11 data abort on a non-4-aligned block. Copy to an aligned local. */
		{
		CBoundsRect _blockBounds;
		turok_memcpy_unaligned(&_blockBounds, &pBlock->m_BoundsRect, sizeof _blockBounds);
		if (CBoundsRect__IsOverlapping(&_blockBounds, &clipRect))
#else
		if (CBoundsRect__IsOverlapping(&pBlock->m_BoundsRect, &clipRect))
#endif
		{
			for (i=0; i<pBlock->m_nRegions; i++)
			{
				// get a pointer to current region
				pRegion = &regions[cRegion];

				pRegionSet = &regionSets[pRegion->m_nRegionSet];
				if ((pRegionSet->m_dwFlags & REGFLAG_DONTDRAWONMAP) == 0)
				{
					// check if entire triangle is clipped
					for (cCorner=0; cCorner<3; cCorner++)
					{
						pvCorner = &pRegion->m_pCorners[cCorner]->m_vCorner;
#ifdef PLATFORM_PORT
						/* m_vCorner is a float CVector3 in the byte-parsed corner buffer; reading
						 * .x/.y/.z directly emits vldr (ARM11 fault on a non-4-aligned corner). Copy
						 * into an aligned local once and use it for every component read below. */
						turok_memcpy_unaligned(&_alignedCorner, pvCorner, sizeof _alignedCorner);
						pvCorner = &_alignedCorner;
#endif
						pClip = &clip[cCorner];

						if (pvCorner->x < clipRect.m_MinX)
							*pClip = CLIP_LEFT;
						else if (pvCorner->x >= clipRect.m_MaxX)
							*pClip = CLIP_RIGHT;
						else
							*pClip = 0;

						if (pvCorner->z < clipRect.m_MinZ)
							*pClip |= CLIP_BOTTOM;
						else if (pvCorner->z >= clipRect.m_MaxZ)
							*pClip |= CLIP_TOP;
					}

 					// if not completly clipped
					if (!(clip[0] & clip[1] & clip[2]))
					{
						if (drawWholeMap || (pRegion->m_wFlags & REGFLAG_REGIONENTERED))
						{
							// check each edge
							for (cEdge=0; cEdge<3; cEdge++)
							{
								drawedge = FALSE ;
								// if this edge has no neighbor, or is different from its neighbor
								if (!pRegion->m_pNeighbors[cEdge])
									drawedge = TRUE ;
								else if (pRegion->m_nRegionSet < pRegion->m_pNeighbors[cEdge]->m_nRegionSet)
									drawedge = TRUE ;


								if (drawedge)
								{
									cNextEdge = (cEdge == 2) ? 0 : (cEdge + 1);

									// if edge is not completely clipped
									if (!(clip[cEdge] & clip[cNextEdge]))
									{
										pvCorner = &pRegion->m_pCorners[cEdge]->m_vCorner;
										pvCorner2 = &pRegion->m_pCorners[cNextEdge]->m_vCorner;
#ifdef PLATFORM_PORT
										/* aligned copies of the two byte-parsed corner-buffer vectors
										 * so every float read below (incl. inside ClipLine2D and the
										 * COLOR_VERTEX macro) hits a 4-aligned local, not the buffer. */
										turok_memcpy_unaligned(&_alignedCorner,  pvCorner,  sizeof _alignedCorner);
										turok_memcpy_unaligned(&_alignedCorner2, pvCorner2, sizeof _alignedCorner2);
										pvCorner  = &_alignedCorner;
										pvCorner2 = &_alignedCorner2;
#endif


										// exact clip
										if (ClipLine2D(vTCorners, pvCorner, pvCorner2))
										{

											//---------------------------------- point 1

											addvertex = TRUE ;

											// check if connecting to previous vertex
								  			if ((cVertex !=0) &&
								  				 (vtxs[cVertex-1].v.ob[0] == (short)pvCorner->x) &&
								  				 (vtxs[cVertex-1].v.ob[1] == (short)pvCorner->z))
								  			{
								  					addvertex = FALSE ;
								  			}

											if (addvertex)
								  			{
												Connections[cConnection++] = cVertex ;
												vtxs[cVertex].v.ob[0] = (short) pvCorner->x;
												vtxs[cVertex].v.ob[1] = (short) pvCorner->z;

												COLOR_VERTEX ;
												cVertex++;
											}
											else
												Connections[cConnection++] = cVertex-1 ;

											//---------------------------------- point 2
											Connections[cConnection++] = cVertex ;
											vtxs[cVertex].v.ob[0] = (short) pvCorner2->x;
											vtxs[cVertex].v.ob[1] = (short) pvCorner2->z;

											COLOR_VERTEX ;
											cVertex++;

											if (cVertex >= (MAX_MAP_VTXS-1))
												goto map_finished_adding_vertices;
										}
									}
								}
							}
						}
					}
				}

				cRegion++;
			}
		}
		else
		{
			cRegion += pBlock->m_nRegions;
		}
#ifdef PLATFORM_PORT
		}	/* close the _blockBounds scope opened above */
#endif
	}

map_finished_adding_vertices:

	opacity = 255 * GetApp()->m_MapAlpha ;

	// draw all the added regions
	nRemainingVertices = cVertex;
	cVertex = 0;
	i = 0 ;
	while (nRemainingVertices > 1)
	{
		nLoad = min(VERTEX_CACHE_SIZE, nRemainingVertices);
		MAP_VTX(ppDLP, &vtxs[cVertex], nLoad, 0);

		// go through the lines until trying to draw out of loaded vertices range
		while ((Connections[i+1]-cVertex < nLoad) && (i < (cConnection-1)))
		{

			MAP_LINE_IDX(ppDLP, &vtxs[cVertex], Connections[i]-cVertex, Connections[i+1]-cVertex);

 			i += 2 ;
		}

		if (Connections[i+1]-cVertex == nLoad)
		{
			nLoad-- ;
	  	}

		nRemainingVertices -= nLoad;
		cVertex += nLoad;
	}


	// draw the player
	vtxs = ply_vtxs[even_odd];

#define XOFFSET	25
#define YOFFSET	40

	vtxs[0].v.ob[0] = pApp->m_XPos - (YOFFSET * sinTheta);
	vtxs[0].v.ob[1] = pApp->m_ZPos - (YOFFSET * cosTheta);

	vtxs[1].v.ob[0] = pApp->m_XPos + (XOFFSET * cosTheta) + (YOFFSET * sinTheta);
	vtxs[1].v.ob[1] = pApp->m_ZPos - (XOFFSET * sinTheta) + (YOFFSET * cosTheta);

	vtxs[2].v.ob[0] = pApp->m_XPos - (XOFFSET * cosTheta) + (YOFFSET * sinTheta);
	vtxs[2].v.ob[1] = pApp->m_ZPos + (XOFFSET * sinTheta) + (YOFFSET * cosTheta);

	vtxs[0].v.cn[3] = opacity ;
	vtxs[1].v.cn[3] = opacity ;
	vtxs[2].v.cn[3] = opacity ;

	MAP_VTX(ppDLP, vtxs, 3, 0);
	MAP_LINE(ppDLP, vtxs, 0, 1);
	MAP_LINE(ppDLP, vtxs, 0, 2);


	// draw animated instances
	vtxs = enm_vtxs[even_odd];
	cVertex = 0 ;
	nInsts = pApp->m_Scene.m_nActiveAnimInstances;

	pPlayer = CEngineApp__GetPlayer(pApp) ;

	for (i=1; i<nInsts; i++)
	{
		pInstance = GetApp()->m_Scene.m_pActiveAnimInstances[i];

		showenemy = FALSE ;


		if ((CAnimInstanceHdr__CastYeThyRay(&pPlayer->ah, &pInstance->ah.ih)) &&
			(!CGameObjectInstance__IsDevice(pInstance)) &&
			(!(AI_GetEA(pInstance)->m_dwTypeFlags2 & AI_TYPE2_DONTDRAWONMAP)))
			showenemy = TRUE ;

		// don't show interactive animations
		if ((showenemy) && (AI_GetDyn(pInstance)->m_dwStatusFlags & AI_INTERACTIVEANIMATION))
			showenemy = FALSE ;

		// if enemy is dead, don't show it
		if ((showenemy) && (AI_GetDyn(pInstance)->m_Health <=0))
			showenemy = FALSE ;

		if (showenemy)
		{
			sinTheta = sin(pInstance->m_RotY);
			cosTheta = cos(pInstance->m_RotY);
			
			vtxs[(cVertex*3)+0].v.ob[0] = pInstance->ah.ih.m_vPos.x - (YOFFSET * sinTheta);
			vtxs[(cVertex*3)+0].v.ob[1] = pInstance->ah.ih.m_vPos.z - (YOFFSET * cosTheta);

			vtxs[(cVertex*3)+1].v.ob[0] = pInstance->ah.ih.m_vPos.x + (XOFFSET * cosTheta) + (YOFFSET * sinTheta);
			vtxs[(cVertex*3)+1].v.ob[1] = pInstance->ah.ih.m_vPos.z - (XOFFSET * sinTheta) + (YOFFSET * cosTheta);

			vtxs[(cVertex*3)+2].v.ob[0] = pInstance->ah.ih.m_vPos.x - (XOFFSET * cosTheta) + (YOFFSET * sinTheta);
			vtxs[(cVertex*3)+2].v.ob[1] = pInstance->ah.ih.m_vPos.z + (XOFFSET * sinTheta) + (YOFFSET * cosTheta);


			opacity = 255 ;
			diff = ((pInstance->ah.ih.m_vPos.y-pApp->m_YPos)/SCALING_FACTOR) *4 ;
			if (diff > 50)
			{
				opacity -= (diff-50) ;
				if (opacity < 75)
					opacity = 75 ;
			}
			else if (diff < -50)
			{
				opacity -= (50-diff) ;
				if (opacity < 75)
					opacity = 75 ;
			}
			vtxs[(cVertex*3)+0].v.cn[3] = opacity * GetApp()->m_MapAlpha ;
			vtxs[(cVertex*3)+1].v.cn[3] = opacity * GetApp()->m_MapAlpha ;
			vtxs[(cVertex*3)+2].v.cn[3] = opacity * GetApp()->m_MapAlpha ;

			MAP_VTX(ppDLP, &vtxs[cVertex*3], 3, 0);
			MAP_LINE(ppDLP, &vtxs[cVertex*3], 0, 1);
			MAP_LINE(ppDLP, &vtxs[cVertex*3], 0, 2);

			cVertex++ ;
			if (cVertex == MAX_VISIBLE_ENEMIES)
				break ;
		}
	}

	// draw a compass
#define	CW		15
#define	CH		15
	vtxs = cmp_vtxs[even_odd];

	CMtxF__Scale(mfNorth, .5, .5, 1);
	CMtxF__PostMultTranslate(mfNorth, SCREEN_WD/2, 32, 0);

#ifdef PLATFORM_PORT
	/* the matrix scope changes here: replay the mMap batch (region edges + player + enemy
	 * markers) while mMap is still the live modelview */
	MapNativeFlush(ppDLP);
#endif
	CMtxF__ToMtx(mfNorth, mIdent[even_odd]);
	TUROK_MATRIX(ppDLP, &mIdent[even_odd], G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);


	// arrow head
	vtxs[0].v.ob[0] = CW*sin(pApp->m_RotY) ;
	vtxs[0].v.ob[1] = -CH*cos(pApp->m_RotY) ;
	vtxs[1].v.ob[0] = vtxs[0].v.ob[0] - (40 * sin(-pApp->m_RotY)) ;
	vtxs[1].v.ob[1] = vtxs[0].v.ob[1] - (40 * cos(-pApp->m_RotY)) ;
	vtxs[2].v.ob[0] = vtxs[1].v.ob[0] + (15 * sin(-pApp->m_RotY-.4));
	vtxs[2].v.ob[1] = vtxs[1].v.ob[1] + (15 * cos(-pApp->m_RotY-.4));
	vtxs[3].v.ob[0] = vtxs[1].v.ob[0] + (15 * sin(-pApp->m_RotY+.4));
	vtxs[3].v.ob[1] = vtxs[1].v.ob[1] + (15 * cos(-pApp->m_RotY+.4));

	// N
	vtxs[4].v.ob[0] = -CW/2 ;
	vtxs[4].v.ob[1] = -CH/2 ;
	vtxs[5].v.ob[0] = vtxs[4].v.ob[0] ;
	vtxs[5].v.ob[1] = vtxs[4].v.ob[1] +CH;
	vtxs[6].v.ob[0] = vtxs[5].v.ob[0] +CW; 
	vtxs[6].v.ob[1] = vtxs[5].v.ob[1] -CH;
	vtxs[7].v.ob[0] = vtxs[6].v.ob[0] ;
	vtxs[7].v.ob[1] = vtxs[6].v.ob[1] +CH;

	vtxs[0].v.cn[3] = opacity ;
	vtxs[1].v.cn[3] = opacity ;
	vtxs[2].v.cn[3] = opacity ;
	vtxs[3].v.cn[3] = opacity ;
	vtxs[4].v.cn[3] = opacity ;
	vtxs[5].v.cn[3] = opacity ;
	vtxs[6].v.cn[3] = opacity ;
	vtxs[7].v.cn[3] = opacity ;

	MAP_VTX(ppDLP, vtxs, 8, 0);
	MAP_LINE(ppDLP, vtxs, 0, 1);
	MAP_LINE(ppDLP, vtxs, 1, 2);
	MAP_LINE(ppDLP, vtxs, 1, 3);

	MAP_LINE(ppDLP, vtxs, 4, 5);
	MAP_LINE(ppDLP, vtxs, 5, 6);
	MAP_LINE(ppDLP, vtxs, 6, 7);

#ifdef PLATFORM_PORT
	/* end of the mIdent (compass) scope */
	MapNativeFlush(ppDLP);
#endif


	CUnindexedSet__Destruct(&usRegions);
	CUnindexedSet__Destruct(&usBlocks);
	CUnindexedSet__Destruct(&usRegionAttributes);
	CIndexedSet__Destruct(&isCollision);


	CEngineApp__DrawWarp(GetApp());
	CEngineApp__DrawDeath(GetApp());
	CEngineApp__DrawFade(GetApp()) ;
}


BOOL CEngineApp__DrawingMap(CEngineApp *pThis)
{
	return (pThis->m_MapMode && (pThis->m_Mode == MODE_GAME) && cache_is_valid);
}


// non drawing version, for walking through map and having it reveal iteslf
void CEngineApp__RevealMap(CEngineApp *pThis)
{
	RevealMap();
}



#ifdef PLATFORM_PORT
/* =====================================================================================================
 * The automap on the second screen (the 3DS bottom screen; turok_gfx.h "the second screen").
 *
 * The map button (pad_map) opens it and closes it, and a tap on the dark panel opens it: it fades in on the bottom
 * screen, whose backlight comes on for it, and fades out to black before the backlight goes off again. Nothing of it is drawn on the top screen. It is
 * a north-up touch map (port/src/common/10_mapview.inc owns the view and the touch controls): drag to pan, buttons to
 * zoom in and out, to follow the player again and to switch between outlines on black and outlines over the
 * floors, and to close it; a double tap on the map also follows the player again. It stays live while the game
 * runs and stays up in the pause menu if it was open.
 *
 * Game state is the classic overlay's, frame by frame. The map's open/closed state IS the classic one
 * (m_MapMode, driven by the map button through CTMove__UpdateMap), and:
 *  - the region reveal (saved with the game) runs as the classic path runs it: the map's own reveal on a frame
 *    the classic map would draw, the silent reveal otherwise;
 *  - the cart cache's LRU order (later evictions and reloads) sees exactly the classic map's accesses: on a frame
 *    the classic map would draw, its one access (the collision block DoDrawMap reads) is made here, at the same
 *    point in the frame; everything else here reads the cache entry's data pointer only
 *    (CCacheEntry__GetDataPtr: no age, no relink);
 *  - the warp, death and fade tints the classic overlay draws last are drawn by the top screen's own pass
 *    (tengine.c CEngineApp__DrawGAME), once a frame either way;
 *  - the enemy markers' line-of-sight rays are the classic map's (CAnimInstanceHdr__CastYeThyRay restores the
 *    instance it moves).
 * The only game value written here is the close button's: it turns CTurokMovement.MapToggle off, which is what
 * a second press of the map button does.
 *
 * Cost (CLAUDE.md 9c). The map's lines and floors are retained meshes in world space; pan, zoom and follow are the
 * modelview the GPU applies. The main meshes are built when the map opens, the zoom step changes (the line width
 * is set per step), the style first needs floors or the level changes, MB_CHUNK regions a frame (the old meshes
 * are drawn until the new ones land), so no frame walks a whole level. Regions revealed while the map is open go
 * into a small delta mesh (at most MB_DELTA_MAX regions, rebuilt at most every MB_DELTA_FRAMES frames) that a main
 * build folds in when it is full. A shown frame stages two to four mesh draws and one batch of markers, buttons
 * and fade; a frame on which nothing moved keeps the panel's last picture (tgfx_bottom_keep) and stages none. The
 * enemy markers' rays run every MB_MARK_CADENCE render frames. A closed map costs nothing: no mesh, no draw, the
 * panel is black and its backlight off. The per-frame functions are integer and float add/multiply only.
 * ===================================================================================================== */
#include "turok_mapview.h"

extern int		turokGfxRenderFrame(void);
extern int		g_cfg_map_style, g_cfg_map_zoom, g_cfg_debug;
extern void		*malloc(__SIZE_TYPE__);
extern void		free(void *);
extern float	sqrtf(float);

enum { MB_NONE, MB_SAME, MB_NEW };	/* what the map has for the panel this frame */
#define	MB_CHUNK			512		/* regions a mesh build visits per render frame (about 1 ms on the Old 3DS, est.) */
#define	MB_DELTA_MAX		256		/* regions revealed since the last full build, drawn as a delta mesh ... */
#define	MB_DELTA_FRAMES		10		/* ... rebuilt at most every this many render frames; a full delta folds */
#define	MB_MARK_CADENCE		3		/* the enemy markers' rays: 10 Hz at the 30 fps cap */
#define	MB_HASH_TAG			0x6D61706200000000ull	/* "mapb": the meshes' content hashes (each build unique) */

enum { MB_LINE, MB_FILL, MB_KINDS };
enum { MB_MAIN, MB_DELTA, MB_SETS };

static MapView		s_mv;
static TGfxMesh		s_mbMesh[MB_SETS][MB_KINDS];		/* the retained meshes, TGFX_NULL = none */
static char			s_mbOwner[MB_SETS][MB_KINDS];		/* their owner tags (tgfx_owner_*: freed after the replay) */
static unsigned		s_mbHash;
/* what the main meshes were built from: a change of any rebuilds them */
static const void	*s_mbData, *s_mbEntry;			/* the collision block */
static DWORD		s_mbCheat;						/* the all-map cheat */
static int			s_mbZoom;						/* the zoom step (the line width) */
static int			s_mbFill;						/* the floors are built (the floors style has been used) */
static int			s_mbBuilt;						/* the main meshes exist for the above */
static float		s_mbYRef;						/* the player's height at the build: the height shading */
/* the regions revealed since the main build started (DoRevealMap), drawn by the delta meshes */
static CGameRegion	*s_mbNew[MB_DELTA_MAX];
static int			s_mbNewN, s_mbNewLost;			/* count; 1 = more than MB_DELTA_MAX (fold now) */
static int			s_mbDeltaN, s_mbDeltaFrame;		/* the delta meshes hold s_mbNew[0 .. s_mbDeltaN) */
static int			s_mbSaveDirty;				/* map_zoom / map_style changed since turok.cfg was written */
static int			s_mbMarkFrame;
static int			s_mbMarkN;					/* enemy markers: position and facing (panel sin, cos) */
static float		s_mbMarkX[MAX_VISIBLE_ENEMIES], s_mbMarkZ[MAX_VISIBLE_ENEMIES];
static float		s_mbMarkS[MAX_VISIBLE_ENEMIES], s_mbMarkC[MAX_VISIBLE_ENEMIES];
static uint32_t		s_mbMarkSig;				/* the markers' bits at the last draw, to tell a change */

/* A main build in progress: it visits MB_CHUNK regions a frame into growing scratch arrays and creates the meshes
 * when it has visited them all (lines that frame, floors the next), so no frame pays for a whole level. The old
 * meshes are drawn until then. */
typedef struct {
	int				active, step;			/* step 0 = visiting, 1 = create lines, 2 = create floors */
	int				next, nReg, fill;
	TGfxVtxN64		*v[MB_KINDS];
	uint16_t		*i[MB_KINDS];
	int				nv[MB_KINDS], ni[MB_KINDS], cap[MB_KINDS];
} MbBuild;
static MbBuild		s_mbB;
static MbBuild		s_mbD;		/* the delta's scratch: kept for the map session (a delta every MB_DELTA_FRAMES
								 * frames while regions are revealed must not malloc/free each time; it grows to
								 * MB_DELTA_MAX regions' worth at most) and freed with the meshes */

/* The collision block's regions and region sets, read through the cache entry's data pointer (no LRU touch). */
typedef struct {
	const void		*data;
	CGameRegion		*regions;
	CROMRegionSet	*sets;
	int				nReg, whole;
} MbLevel;

static int MapBtmLevel(CEngineApp *pApp, MbLevel *L)
{
	CIndexedSet		is;
	CUnindexedSet	usR, usA;

	L->data = pApp->m_Scene.m_pceCollision ? CCacheEntry__GetDataPtr(pApp->m_Scene.m_pceCollision) : NULL;
	if (!L->data)
		return 0;
	CIndexedSet__ConstructFromRawData(&is, (void *) L->data, FALSE);
	CUnindexedSet__ConstructFromRawData(&usR, CIndexedSet__GetBlock(&is, CART_COLLISION_usRegions), FALSE);
	CUnindexedSet__ConstructFromRawData(&usA, CIndexedSet__GetBlock(&is, CART_COLLISION_usRegionAttributes), FALSE);
	L->regions = (CGameRegion *) CUnindexedSet__GetBasePtr(&usR);
	L->sets = (CROMRegionSet *) CUnindexedSet__GetBasePtr(&usA);
	L->nReg = (int) CUnindexedSet__GetBlockCount(&usR);
	L->whole = !(pApp->m_Scene.m_LevelInfo.m_bFlags & LEVEL_STORE_MAP) || (pApp->m_dwCheatFlags & CHEATFLAG_ALLMAP);
	CIndexedSet__Destruct(&is);
	CUnindexedSet__Destruct(&usR);
	CUnindexedSet__Destruct(&usA);
	return 1;
}

/* ---- the retained meshes ---- */

static int16_t MapBtmS16(float f)
{
	if (f > 32767.0f) return 32767;
	if (f < -32767.0f) return -32767;
	return (int16_t) f;
}

/* The classic overlay's height cue (COLOR_VERTEX): brighter above the player, darker below, and faded (here:
 * darkened, the panel is black) more than 50 steps away; the reference height is the player's at the build. */
static void MapBtmShade(float y, int *col, int *opac)
{
	int diff = (int) (((y - s_mbYRef) / SCALING_FACTOR) * 4.0f);
	int c = 200 + diff, o = 255;
	if (c < 150) c = 150; else if (c > 255) c = 255;
	if (diff > 50) o -= diff - 50; else if (diff < -50) o -= 50 - diff;
	if (o < 75) o = 75;
	*col = c;
	*opac = o;
}

/* The classic overlay's colour per region set, at that height. */
static void MapBtmLineColor(int mapColor, float y, uint8_t c[4])
{
	int k, o, r, g, b;
	MapBtmShade(y, &k, &o);
	r = g = b = k;
	switch (mapColor)
	{
		case REG_MAPCOLOR_GREEN:	r = 0;     g = k;     b = 0;     break;
		case REG_MAPCOLOR_BLUE:		r = 0;     g = 0;     b = k;     break;
		case REG_MAPCOLOR_RED:		r = k;     g = 0;     b = 0;     break;
		case REG_MAPCOLOR_PINK:		r = k;     g = 0;     b = k / 2; break;
		case REG_MAPCOLOR_PURPLE:	r = k;     g = 0;     b = k;     break;
		case REG_MAPCOLOR_BROWN:	r = k / 2; g = k / 4; b = 0;     break;
		case REG_MAPCOLOR_CYAN:		r = 0;     g = k;     b = k;     break;
		case REG_MAPCOLOR_YELLOW:	r = k;     g = k;     b = 0;     break;
		case REG_MAPCOLOR_ORANGE:	r = k;     g = k / 2; b = 0;     break;
		case REG_MAPCOLOR_BLACK:	r = 0;     g = 0;     b = 0;     break;
		default:					break;		/* white */
	}
	c[0] = (uint8_t) ((r * o) >> 8); c[1] = (uint8_t) ((g * o) >> 8); c[2] = (uint8_t) ((b * o) >> 8); c[3] = 255;
}

/* The floors style's fill: the collision data has no link to the floor's texture, so a region is filled with the
 * colour of its ground material (the footstep surface: grass, water, stone, lava ...; the lava and water flags
 * first), under the same height cue. */
static void MapBtmFillColor(const CROMRegionSet *rs, float y, uint8_t c[4])
{
	static const uint8_t mat[10][3] = {
		{  66, 104,  46 },	/* grass */
		{  40,  76, 136 },	/* water surface */
		{  98, 106, 118 },	/* steel */
		{ 112, 104,  92 },	/* stone */
		{ 124,  66,  62 },	/* flesh */
		{  86, 110,  66 },	/* alien flesh */
		{ 104,  46,  66 },	/* flesh water */
		{ 200,  86,  22 },	/* lava */
		{  42,  38,  34 },	/* tar */
		{  62, 134, 158 },	/* force field */
	};
	int m = (rs->m_GroundMat < 10) ? rs->m_GroundMat : REGMAT_DEFAULT;
	int k, o, s;

	if (rs->m_dwFlags & REGFLAG_LAVA)
		m = REGMAT_LAVA;
	else if (rs->m_dwFlags & (REGFLAG_HASWATER | REGFLAG_SHALLOWWATER))
		m = REGMAT_WATERSURFACE;
	MapBtmShade(y, &k, &o);
	s = (k * o) >> 8;					/* 44 .. 255 */
	c[0] = (uint8_t) ((mat[m][0] * s) / 200);
	c[1] = (uint8_t) ((mat[m][1] * s) / 200);
	c[2] = (uint8_t) ((mat[m][2] * s) / 200);
	c[3] = 255;
}

/* Room for n more vertices and their indices in a scratch array (doubling); 0 = out of memory. */
static int MapBtmGrow(MbBuild *B, int k, int nv, int ni)
{
	if (B->nv[k] + nv > 65535)
		return 0;
	if (B->nv[k] + nv > B->cap[k] || B->ni[k] + ni > B->cap[k] * 2)
	{
		int cap = B->cap[k] ? B->cap[k] * 2 : 1024;
		TGfxVtxN64 *v;
		uint16_t *x;
		while (cap < B->nv[k] + nv || cap * 2 < B->ni[k] + ni)
			cap *= 2;
		v = (TGfxVtxN64 *) malloc((size_t) cap * sizeof *v);
		x = (uint16_t *) malloc((size_t) cap * 2 * sizeof *x);
		if (!v || !x)
		{
			free(v); free(x);
			return 0;
		}
		if (B->nv[k]) memcpy(v, B->v[k], (size_t) B->nv[k] * sizeof *v);
		if (B->ni[k]) memcpy(x, B->i[k], (size_t) B->ni[k] * sizeof *x);
		free(B->v[k]); free(B->i[k]);
		B->v[k] = v; B->i[k] = x; B->cap[k] = cap;
	}
	return 1;
}

static void MapBtmVert(MbBuild *B, int k, float x, float z, const uint8_t c[4])
{
	TGfxVtxN64 *o = &B->v[k][B->nv[k]++];
	o->x = MapBtmS16(x);
	o->y = MapBtmS16(z);
	o->z = 0;
	o->flag = 1;
	o->s = o->t = 0;
	o->cn.rgba[0] = c[0]; o->cn.rgba[1] = c[1]; o->cn.rgba[2] = c[2]; o->cn.rgba[3] = c[3];
}

/* One region into the scratch arrays, if the map shows it: its floor (when wanted) and the classic overlay's lines,
 * an edge with no neighbour or bordering a higher region set, each a quad 1.5 px wide at the build's zoom step,
 * extended by half a width at both ends so corners close. */
static void MapBtmRegion(MbBuild *B, const MbLevel *L, CGameRegion *r, float hw)
{
	const CROMRegionSet *rs;
	CVector3 c[3];
	int e;

	if (PORT_REGION_BAD(r) || (L->sets[r->m_nRegionSet].m_dwFlags & REGFLAG_DONTDRAWONMAP))
		return;
	if (!L->whole && !(r->m_wFlags & REGFLAG_REGIONENTERED))
		return;
	rs = &L->sets[r->m_nRegionSet];
	for (e = 0; e < 3; e++)
	{
		CVector3 cc;	/* a named local: the copy's store is aligned (turok_align.h) */
		turok_memcpy_unaligned(&cc, &r->m_pCorners[e]->m_vCorner, sizeof cc);
		c[e] = cc;
	}
	if (B->fill && MapBtmGrow(B, MB_FILL, 3, 3))
		for (e = 0; e < 3; e++)
		{
			uint8_t col[4];
			MapBtmFillColor(rs, c[e].y, col);
			B->i[MB_FILL][B->ni[MB_FILL]++] = (uint16_t) B->nv[MB_FILL];
			MapBtmVert(B, MB_FILL, c[e].x, c[e].z, col);
		}
	for (e = 0; e < 3; e++)
	{
		const CVector3 *a = &c[e], *b = &c[e == 2 ? 0 : e + 1];
		float dx, dz, len, ux, uz;
		uint8_t col[4];
		uint16_t *x, base;
		if (r->m_pNeighbors[e] && r->m_nRegionSet >= r->m_pNeighbors[e]->m_nRegionSet)
			continue;
		if (!MapBtmGrow(B, MB_LINE, 4, 6))
			return;
		dx = b->x - a->x;
		dz = b->z - a->z;
		len = sqrtf(dx * dx + dz * dz);
		ux = (len > 0.001f) ? dx * (hw / len) : hw;
		uz = (len > 0.001f) ? dz * (hw / len) : 0.0f;
		MapBtmLineColor(rs->m_MapColor, 0.5f * (a->y + b->y), col);
		base = (uint16_t) B->nv[MB_LINE];
		MapBtmVert(B, MB_LINE, a->x - ux - uz, a->z - uz + ux, col);
		MapBtmVert(B, MB_LINE, a->x - ux + uz, a->z - uz - ux, col);
		MapBtmVert(B, MB_LINE, b->x + ux - uz, b->z + uz + ux, col);
		MapBtmVert(B, MB_LINE, b->x + ux + uz, b->z + uz - ux, col);
		x = &B->i[MB_LINE][B->ni[MB_LINE]];
		x[0] = base; x[1] = base + 1; x[2] = base + 2; x[3] = base + 2; x[4] = base + 1; x[5] = base + 3;
		B->ni[MB_LINE] += 6;
	}
}

static void MapBtmScratchFree(MbBuild *B)
{
	int k;
	for (k = 0; k < MB_KINDS; k++)
	{
		free(B->v[k]); free(B->i[k]);
		B->v[k] = NULL; B->i[k] = NULL;
		B->nv[k] = B->ni[k] = B->cap[k] = 0;
	}
	B->active = 0;
}

/* Replace mesh [set][k] with the scratch's (the old one is freed after this frame's replay). */
static void MapBtmCreate(int set, int k, MbBuild *B)
{
	tgfx_owner_release(&s_mbOwner[set][k]);
	s_mbMesh[set][k] = TGFX_NULL;
	if (B->nv[k] <= 0 || B->ni[k] <= 0)
		return;
	tgfx_owner_begin(&s_mbOwner[set][k]);
	s_mbMesh[set][k] = tgfx_mesh_create(B->v[k], B->nv[k], B->i[k], B->ni[k], MB_HASH_TAG | (uint64_t) (++s_mbHash));
	tgfx_owner_end();
}

static void MapBtmRelease(void)
{
	int set, k;
	for (set = 0; set < MB_SETS; set++)
		for (k = 0; k < MB_KINDS; k++)
		{
			tgfx_owner_release(&s_mbOwner[set][k]);
			s_mbMesh[set][k] = TGFX_NULL;
		}
	MapBtmScratchFree(&s_mbB);
	MapBtmScratchFree(&s_mbD);
	s_mbBuilt = 0;
	s_mbData = s_mbEntry = NULL;
	s_mbNewN = s_mbNewLost = s_mbDeltaN = 0;
}

/* DoRevealMap: a region was revealed. While the map is open it is drawn by the delta meshes until the next main
 * build folds it in. */
static void MapBtmNoteReveal(CGameRegion *r)
{
	if (!s_mv.open)
		return;
	if (s_mbNewN < MB_DELTA_MAX)
		s_mbNew[s_mbNewN++] = r;
	else
		s_mbNewLost = 1;
}

/* Cold (event-driven; listed in check_fx_arm_ops): one step of a main build, or the whole delta build. */
static __attribute__((noinline)) void MapBtmBuildStep(CEngineApp *pApp, const MbLevel *L)
{
	MbBuild *B = &s_mbB;
	const float hw = 0.75f * (float) mapv_units_per_px(s_mv.zoom);	/* half of a 1.5 px line */
	int end;

	if (!B->active)
	{
		/* start: what the meshes will be built from, and an empty reveal list (reveals from now on are the delta) */
		MapBtmScratchFree(B);
		B->active = 1;
		B->step = 0;
		B->next = 0;
		B->nReg = L->nReg;
		B->fill = s_mbFill;
		s_mbData = L->data;
		s_mbEntry = pApp->m_Scene.m_pceCollision;
		s_mbCheat = pApp->m_dwCheatFlags & CHEATFLAG_ALLMAP;
		s_mbZoom = s_mv.zoom;
		s_mbYRef = pApp->m_YPos;
		s_mbNewN = s_mbNewLost = 0;
		s_mbDeltaN = -1;		/* the delta meshes are stale: rebuilt once this build lands */
	}
	if (B->step == 0)
	{
		end = B->next + MB_CHUNK;
		if (end > B->nReg)
			end = B->nReg;
		for (; B->next < end; B->next++)
			MapBtmRegion(B, L, &L->regions[B->next], hw);
		if (B->next >= B->nReg)
			B->step = 1;
		return;
	}
	if (B->step == 1)
	{
		MapBtmCreate(MB_MAIN, MB_LINE, B);
		B->step = 2;
		return;
	}
	MapBtmCreate(MB_MAIN, MB_FILL, B);
	if (g_cfg_debug)
	{
		char b[160];
		snprintf(b, sizeof b, "[mapbtm] build f=%d regions=%d lines=%d floors=%d zoom=%d",
				 turokGfxRenderFrame(), B->nReg, B->ni[MB_LINE] / 6, B->ni[MB_FILL] / 3, s_mv.zoom);
		turokMapLog(b);
	}
	MapBtmScratchFree(B);
	s_mbBuilt = 1;
}

static __attribute__((noinline)) void MapBtmBuildDelta(const MbLevel *L)
{
	MbBuild *D = &s_mbD;
	const float hw = 0.75f * (float) mapv_units_per_px(s_mv.zoom);
	int n, k;

	for (k = 0; k < MB_KINDS; k++)
		D->nv[k] = D->ni[k] = 0;		/* reuse the session's arrays (MapBtmGrow only grows them) */
	D->fill = s_mbFill;
	for (n = 0; n < s_mbNewN; n++)
		MapBtmRegion(D, L, s_mbNew[n], hw);
	MapBtmCreate(MB_DELTA, MB_LINE, D);
	MapBtmCreate(MB_DELTA, MB_FILL, D);
	if (g_cfg_debug)
	{
		char b[128];
		snprintf(b, sizeof b, "[mapbtm] delta f=%d revealed=%d lines=%d floors=%d", turokGfxRenderFrame(), s_mbNewN,
				 D->ni[MB_LINE] / 6, D->ni[MB_FILL] / 3);
		turokMapLog(b);
	}
	s_mbDeltaN = s_mbNewN;
	s_mbDeltaFrame = turokGfxRenderFrame();
}

/* 1 when a mesh changed this frame. Integer compares only: the level (cache entry and its data), the all-map cheat,
 * the zoom step and the floors' first use start a main build (a new one replaces one in progress); a build in
 * progress takes one step; a reveal list that grew is drawn by the delta (throttled), and one that is full folds
 * into a main build. */
static __attribute__((noinline)) int MapBtmGeometry(CEngineApp *pApp)
{
	MbLevel	L;
	int		restart;

	if (!MapBtmLevel(pApp, &L))
	{
		if (s_mbBuilt || s_mbB.active)
			MapBtmRelease();
		return 0;
	}
	if (L.data != s_mbData || pApp->m_Scene.m_pceCollision != s_mbEntry)
	{
		if (s_mbData || s_mbB.active)
			MapBtmRelease();			/* another level (or the block moved): nothing of the old one is drawn */
		restart = 1;
	}
	else
		restart = (pApp->m_dwCheatFlags & CHEATFLAG_ALLMAP) != s_mbCheat || s_mv.zoom != s_mbZoom
				  || (s_mv.style == MAPV_STYLE_FLOORS && !s_mbFill);
	if (s_mv.style == MAPV_STYLE_FLOORS)
		s_mbFill = 1;
	if (restart || (!s_mbB.active && (!s_mbBuilt || (!L.whole && (s_mbNewLost || s_mbNewN >= MB_DELTA_MAX)))))
	{
		s_mbB.active = 0;				/* a build in progress starts over with the new settings */
		MapBtmBuildStep(pApp, &L);
		return 0;
	}
	if (s_mbB.active)
	{
		int step = s_mbB.step;
		MapBtmBuildStep(pApp, &L);
		return step != 0;
	}
	if (L.whole)
		return 0;					/* everything is drawn already: no delta */
	if (s_mbNewN != s_mbDeltaN && turokGfxRenderFrame() - s_mbDeltaFrame >= MB_DELTA_FRAMES)
	{
		MapBtmBuildDelta(&L);
		return 1;
	}
	return 0;
}

/* ---- the markers: the player every frame, the enemies the classic map shows on a cadence ---- */

/* The classic overlay's enemy markers (DoDrawMap): an active animated instance the player can see (one ray each),
 * not a device, not flagged off the map, not in an interactive animation, alive; at most MAX_VISIBLE_ENEMIES. */
static __attribute__((noinline)) void MapBtmMarkers(CEngineApp *pApp)
{
	CGameObjectInstance *pPlayer = CEngineApp__GetPlayer(pApp);
	int i, n = 0, nInsts = pApp->m_Scene.m_nActiveAnimInstances;

	for (i = 1; i < nInsts && pPlayer && n < MAX_VISIBLE_ENEMIES; i++)
	{
		CGameObjectInstance *pInstance = pApp->m_Scene.m_pActiveAnimInstances[i];
		if (!CAnimInstanceHdr__CastYeThyRay(&pPlayer->ah, &pInstance->ah.ih))
			continue;
		if (CGameObjectInstance__IsDevice(pInstance) || (AI_GetEA(pInstance)->m_dwTypeFlags2 & AI_TYPE2_DONTDRAWONMAP))
			continue;
		if ((AI_GetDyn(pInstance)->m_dwStatusFlags & AI_INTERACTIVEANIMATION) || AI_GetDyn(pInstance)->m_Health <= 0)
			continue;
		s_mbMarkX[n] = pInstance->ah.ih.m_vPos.x;
		s_mbMarkZ[n] = pInstance->ah.ih.m_vPos.z;
		mapv_sincos(pInstance->m_RotY, &s_mbMarkS[n], &s_mbMarkC[n]);
		n++;
	}
	s_mbMarkN = n;
}

/* ---- the batch of panel-space triangles: markers, the button column, the fade ---- */

#define	MB_UI_MAX	(6 * (2 * (1 + MAX_VISIBLE_ENEMIES) + 40))
static TGfxVtxDyn	s_mbUi[MB_UI_MAX];
static int			s_mbUiN;

static void MapBtmTri(float x0, float y0, float x1, float y1, float x2, float y2, const uint8_t c[4])
{
	TGfxVtxDyn *v = &s_mbUi[s_mbUiN];
	int k;
	if (s_mbUiN + 3 > MB_UI_MAX)
		return;
	v[0].x = x0; v[0].y = y0; v[1].x = x1; v[1].y = y1; v[2].x = x2; v[2].y = y2;
	for (k = 0; k < 3; k++)
	{
		v[k].z = 0.0f; v[k].u = 0.0f; v[k].v = 0.0f;
		v[k].rgba[0] = c[0]; v[k].rgba[1] = c[1]; v[k].rgba[2] = c[2]; v[k].rgba[3] = c[3];
	}
	s_mbUiN += 3;
}

static void MapBtmRect(int x0, int y0, int x1, int y1, const uint8_t c[4])
{
	const float a = (float) x0, b = (float) y0, d = (float) x1, e = (float) y1;
	MapBtmTri(a, b, d, b, a, e, c);
	MapBtmTri(a, e, d, b, d, e, c);
}

/* A hollow square of side 2r around (cx, cy), bars t thick. */
static void MapBtmRing(int cx, int cy, int r, int t, const uint8_t c[4])
{
	MapBtmRect(cx - r, cy - r, cx + r, cy - r + t, c);
	MapBtmRect(cx - r, cy + r - t, cx + r, cy + r, c);
	MapBtmRect(cx - r, cy - r + t, cx - r + t, cy + r - t, c);
	MapBtmRect(cx + r - t, cy - r + t, cx + r, cy + r - t, c);
}

/* An arrow at panel (x, y) facing the world yaw whose sin, cos are (s, c): the classic marker's shape, in pixels.
 * The panel is north-up with x mirrored (turok_mapview.h), so the world's facing (-s, -c) points along (s, -c). */
static void MapBtmArrow(float x, float y, float s, float c, float len, float wid, const uint8_t col[4])
{
	const float fx = s, fy = -c, rx = c, ry = s;
	const float tx = x + fx * len, ty = y + fy * len;
	const float bx = x - fx * (len * 0.6f), by = y - fy * (len * 0.6f);
	const float nx = x - fx * (len * 0.2f), ny = y - fy * (len * 0.2f);
	MapBtmTri(tx, ty, bx + rx * wid, by + ry * wid, nx, ny, col);
	MapBtmTri(tx, ty, nx, ny, bx - rx * wid, by - ry * wid, col);
}

static __attribute__((noinline)) void MapBtmPanel(CEngineApp *pApp)
{
	static const uint8_t kBar[4] = { 20, 20, 24, 255 }, kBtn[4] = { 44, 48, 56, 255 }, kLit[4] = { 92, 86, 30, 255 },
						 kHeld[4] = { 120, 120, 128, 255 }, kIcon[4] = { 226, 226, 214, 255 },
						 kFloor[4] = { 96, 120, 70, 255 }, kPlayer[4] = { 230, 230, 0, 255 },
						 kEnemy[4] = { 220, 30, 20, 255 };
	static const uint8_t kFade[MAPV_FADE_STEPS + 1] = { 255, 223, 191, 159, 128, 96, 64, 32, 0 };
	int i;
	float sx, sy, s, c;

	s_mbUiN = 0;

	/* markers: the enemies, then the player over them */
	for (i = 0; i < s_mbMarkN; i++)
	{
		mapv_to_panel(&s_mv, s_mbMarkX[i], s_mbMarkZ[i], &sx, &sy);
		MapBtmArrow(sx, sy, s_mbMarkS[i], s_mbMarkC[i], 7.0f, 4.0f, kEnemy);
	}
	mapv_to_panel(&s_mv, pApp->m_XPos, pApp->m_ZPos, &sx, &sy);
	mapv_sincos(pApp->m_RotY, &s, &c);
	MapBtmArrow(sx, sy, s, c, 10.0f, 6.0f, kPlayer);

	/* the button column over the map's right edge */
	MapBtmRect(MAPV_BAR_X, 0, MAPV_W, MAPV_H, kBar);
	for (i = 0; i < MAPV_BTN_COUNT; i++)
	{
		const MapvRect *r = &g_mapv_btn[i];
		const int cx = (r->x0 + r->x1) >> 1, cy = (r->y0 + r->y1) >> 1;
		const uint8_t *bg = (s_mv.pressed == i) ? kHeld : ((i == MAPV_BTN_FOLLOW && s_mv.follow) ? kLit : kBtn);
		MapBtmRect(r->x0 + 4, r->y0 + 3, r->x1 - 4, r->y1 - 3, bg);
		switch (i)
		{
			case MAPV_BTN_CLOSE:	/* x */
				MapBtmTri(cx - 12, cy - 9, cx - 9, cy - 12, cx + 12, cy + 9, kIcon);
				MapBtmTri(cx + 12, cy + 9, cx - 9, cy - 12, cx + 9, cy + 12, kIcon);
				MapBtmTri(cx + 9, cy - 12, cx + 12, cy - 9, cx - 12, cy + 9, kIcon);
				MapBtmTri(cx - 12, cy + 9, cx + 12, cy - 9, cx - 9, cy + 12, kIcon);
				break;
			case MAPV_BTN_ZOOMIN:	/* + */
				MapBtmRect(cx - 12, cy - 3, cx + 12, cy + 3, kIcon);
				MapBtmRect(cx - 3, cy - 12, cx + 3, cy - 3, kIcon);
				MapBtmRect(cx - 3, cy + 3, cx + 3, cy + 12, kIcon);
				break;
			case MAPV_BTN_ZOOMOUT:	/* - */
				MapBtmRect(cx - 12, cy - 3, cx + 12, cy + 3, kIcon);
				break;
			case MAPV_BTN_FOLLOW:	/* the player's arrow in a ring */
				MapBtmRing(cx, cy, 13, 3, kIcon);
				MapBtmArrow((float) cx, (float) cy + 2.0f, 0.0f, 1.0f, 8.0f, 5.0f, kPlayer);
				break;
			case MAPV_BTN_STYLE:	/* the current style: a hollow square, or a filled one */
				if (s_mv.style == MAPV_STYLE_FLOORS)
					MapBtmRect(cx - 10, cy - 10, cx + 10, cy + 10, kFloor);
				MapBtmRing(cx, cy, 13, 3, kIcon);
				break;
		}
	}

	/* the fade: black over everything */
	if (s_mv.fade < MAPV_FADE_STEPS)
	{
		uint8_t k[4] = { 0, 0, 0, 0 };
		k[3] = kFade[s_mv.fade];
		MapBtmRect(0, 0, MAPV_W, MAPV_H, k);
	}
}

/* ---- staging ---- */

static void MapBtmMaterial(TGfxMaterial *mat, TGfxDrawState *ds, int render, uint32_t rmWord)
{
	memset(mat, 0, sizeof *mat);
	mat->key.combine = (uint16_t) G_CC_SHADE__G_CC_SHADE;		/* vertex colour */
	mat->key.render  = (uint16_t) render;
	mat->tex = mat->tex1 = TGFX_NULL;
	mat->prim[0] = mat->prim[1] = mat->prim[2] = mat->prim[3] = 255;
	mat->env[0] = mat->env[1] = mat->env[2] = mat->env[3] = 255;
	mat->tex_scale_s = mat->tex_scale_t = 1.0f;
	mat->tex_q_s = mat->tex_q_t = 1.0f;
	*ds = *tgfx_drawstate_get_frame();
	ds->cy2 = 0;
	tgfx_drawstate_apply_rendermode(ds, rmWord);
	ds->gf = 0;
	ds->dt = (ds->dsp != 0) ? 1 : 0;
}

/* The batch of panel-space triangles, blended. */
static void MapBtmUiStage(void)
{
	static const float ident[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
	TGfxMaterial	mat;
	TGfxDrawState	ds;
	float			proj[16];

	mapv_panel_proj(proj);
	turok_native_walk_matrix(G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH, proj);
	turok_native_walk_matrix(G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH, ident);
	MapBtmMaterial(&mat, &ds, TGFX_RM_XLU_SURF_NODEPTH, (uint32_t) (G_RM_XLU_SURF | G_RM_XLU_SURF2));
	if (s_mbUiN >= 3)
		tgfx_native_stage_dyn_state(s_mbUi, s_mbUiN, &mat, TGFX_PRIM_TRIS, &ds);
}

static __attribute__((noinline)) void MapBtmStage(CEngineApp *pApp)
{
	TGfxMaterial	mat;
	TGfxDrawState	ds;
	float			proj[16], world[16];

	mapv_panel_proj(proj);
	mapv_world_mtx(&s_mv, world);
	tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_MAP);
	turok_native_walk_matrix(G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH, proj);
	turok_native_walk_matrix(G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH, world);

	/* the floors, then the lines over them: opaque, no depth */
	MapBtmMaterial(&mat, &ds, TGFX_RM_TEX_EDGE_OPAQUE_NODEPTH, (uint32_t) (G_RM_AA_XLU_LINE | G_RM_AA_XLU_LINE2));
	if (s_mv.style == MAPV_STYLE_FLOORS)
	{
		if (s_mbMesh[MB_MAIN][MB_FILL] != TGFX_NULL)
			tgfx_native_stage_state(s_mbMesh[MB_MAIN][MB_FILL], &mat, &ds);
		if (s_mbMesh[MB_DELTA][MB_FILL] != TGFX_NULL)
			tgfx_native_stage_state(s_mbMesh[MB_DELTA][MB_FILL], &mat, &ds);
	}
	if (s_mbMesh[MB_MAIN][MB_LINE] != TGFX_NULL)
		tgfx_native_stage_state(s_mbMesh[MB_MAIN][MB_LINE], &mat, &ds);
	if (s_mbMesh[MB_DELTA][MB_LINE] != TGFX_NULL)
		tgfx_native_stage_state(s_mbMesh[MB_DELTA][MB_LINE], &mat, &ds);

	MapBtmPanel(pApp);
	MapBtmUiStage();
	tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_MAP);
}

/* A map session ended (the map closed): free the meshes; write the changed zoom/style to turok.cfg. */
static void MapBtmEnd(void)
{
	mapv_close(&s_mv);
	MapBtmRelease();
	s_mbFill = 0;
	s_mbMarkN = 0;
}

static void MapBtmSave(void)
{
	extern void turokConfigSave(void);
	s_mbSaveDirty = 0;
	if (tgfx_has_bottom_screen())		/* the PC host's TUROK_MAP_BOTTOM runs never write its turok.cfg */
		turokConfigSave();
}

/* The markers' bits, to tell a frame where they moved from one where they did not. */
static uint32_t MapBtmMarkSig(void)
{
	uint32_t h = 2166136261u, u;
	int i;
	for (i = 0; i < s_mbMarkN; i++)
	{
		memcpy(&u, &s_mbMarkX[i], 4); h = (h ^ u) * 16777619u;
		memcpy(&u, &s_mbMarkZ[i], 4); h = (h ^ u) * 16777619u;
		memcpy(&u, &s_mbMarkS[i], 4); h = (h ^ u) * 16777619u;
	}
	return h ^ (uint32_t) s_mbMarkN;
}

/* Replaces the classic overlay frame by frame (CEngineApp__CreateGraphicsTask): `classicOn` is the classic map's
 * own predicate for this frame. Returns what the map has for the panel: MB_NONE, MB_SAME (its last picture) or MB_NEW. */
static int CEngineApp__DrawMapBottom(CEngineApp *pThis, BOOL classicOn)
{
	static uint32_t	s_playerSig;
	static int		s_shownLog;
	int				frame, redraw = 0, shown;
	unsigned		r;
	MapvTouch		t;
	uint32_t		u, sig;

	turokMapTouchScript(turokGfxRenderFrame());		/* the PC host's scripted touches; nothing on the 3DS */

	/* the classic path's state, exactly (see the header above) */
	if (classicOn)
	{
		if (pThis->m_Scene.m_LevelInfo.m_bFlags & LEVEL_STORE_MAP)
			RevealMap();
		if (pThis->m_Scene.m_pceCollision)
			CCacheEntry__GetData(pThis->m_Scene.m_pceCollision);	/* the classic map's cache access */
	}
	else
		CEngineApp__RevealMap(pThis);

	/* turok.cfg: the zoom and style the player chose, written in a menu frame (pause) or when the map closes */
	if (s_mbSaveDirty && (pThis->m_bPause || !s_mv.open))
		MapBtmSave();

	/* The map opens with the classic map (m_MapMode) and stays up while the player wants it (the map button's
	 * state, MapToggle). The pause menu turns the classic map off (CEngineApp__DoPause clears m_MapMode and the
	 * next logic step after a resume sets it again), so the bottom-screen map stays up through the pause and the
	 * resume instead of flashing black: nothing of the game's state changes for that, it is drawn only. */
	shown = classicOn || (CTurokMovement.MapToggle && s_mv.open && pThis->m_Mode == MODE_GAME && cache_is_valid);
	if (g_cfg_debug && shown != s_shownLog)		/* edge only: the map's open/close timing in boot.log */
	{
		char b[128];
		snprintf(b, sizeof b, "[mapbtm] %s f=%d classic=%d pause=%d toggle=%d", shown ? "shown" : "hidden",
				 turokGfxRenderFrame(), (int) classicOn, (int) pThis->m_bPause, (int) CTurokMovement.MapToggle);
		turokMapLog(b);
		s_shownLog = shown;
	}
	if (!shown)
	{
		if (s_mv.open)
		{
			MapBtmEnd();
			if (s_mbSaveDirty)
				MapBtmSave();
		}
		return MB_NONE;
	}

	frame = turokGfxRenderFrame();
	if (!s_mv.open)
	{
		mapv_open(&s_mv, g_cfg_map_zoom, g_cfg_map_style, pThis->m_XPos, pThis->m_ZPos);
		s_mbMarkFrame = frame - MB_MARK_CADENCE;
	}
	turokMapTouchGet(&t);
	r = mapv_update(&s_mv, &t, CTurokMovement.MapToggle, pThis->m_XPos, pThis->m_ZPos);
	if (r & MAPV_R_CLOSE)
		CTurokMovement.MapToggle = FALSE;		/* = a second press of the map button */
	if (r & MAPV_R_SAVE)
	{
		g_cfg_map_zoom = s_mv.zoom;
		g_cfg_map_style = s_mv.style;
		s_mbSaveDirty = 1;
	}

	/* the panel belongs to another user this frame (the pad-rebind buttons), or the close has faded to black */
	if (tgfx_bottom_taken(TGFX_BOTTOM_MAP | TGFX_BOTTOM_HUD) || (s_mv.closing && s_mv.fade == 0))
		return MB_NONE;

	if (MapBtmGeometry(pThis))
		redraw = 1;
	if (frame - s_mbMarkFrame >= MB_MARK_CADENCE && !pThis->m_bPause)	/* paused: nothing moves */
	{
		s_mbMarkFrame = frame;
		MapBtmMarkers(pThis);
		sig = MapBtmMarkSig();
		if (sig != s_mbMarkSig)
			redraw = 1;
		s_mbMarkSig = sig;
	}
	/* the player's arrow moves or turns */
	memcpy(&u, &pThis->m_XPos, 4); sig = (2166136261u ^ u) * 16777619u;
	memcpy(&u, &pThis->m_ZPos, 4); sig = (sig ^ u) * 16777619u;
	memcpy(&u, &pThis->m_RotY, 4); sig = (sig ^ u) * 16777619u;
	if (sig != s_playerSig)
		redraw = 1;
	s_playerSig = sig;

	return (redraw || (r & MAPV_R_REDRAW)) ? MB_NEW : MB_SAME;
}

/* The map is on the bottom screen, or fading: its touches are its own (input_3ds.c). */
int turokMapBelowUp(void)
{
	return s_mv.open;
}

/* Touch aiming (turok_mapview.h) with the map closed: its button in the corner where the open map has its x, a folded map,
 * and a faint cross in the middle of the pad. */
static __attribute__((noinline)) void MapBtmAimStage(BOOL held)
{
	static const uint8_t kBtn[4] = { 44, 48, 56, 255 }, kHeld[4] = { 120, 120, 128, 255 }, kPad[4] = { 40, 44, 52, 255 },
						 kFold[2][4] = { { 226, 226, 214, 255 }, { 150, 152, 142, 255 } }, kPlayer[4] = { 230, 230, 0, 255 };
	const MapvRect	*r = &g_mapv_btn[MAPV_BTN_CLOSE];
	const int		cx = (r->x0 + r->x1) >> 1, cy = (r->y0 + r->y1) >> 1;
	int				i;

	s_mbUiN = 0;
	MapBtmRect(MAPV_CX - 10, MAPV_CY - 1, MAPV_CX + 10, MAPV_CY + 1, kPad);
	MapBtmRect(MAPV_CX - 1, MAPV_CY - 10, MAPV_CX + 1, MAPV_CY + 10, kPad);
	MapBtmRect(r->x0 + 4, r->y0 + 3, r->x1 - 4, r->y1 - 3, held ? kHeld : kBtn);
	for (i = 0; i < 3; i++)
	{
		const float x0 = (float) (cx - 15 + 10 * i), x1 = x0 + 10.0f;
		const float y0 = (float) (cy - 9 - 4 * (i & 1)), y1 = (float) (cy - 13 + 4 * (i & 1));
		MapBtmTri(x0, y0, x1, y1, x0, y0 + 22.0f, kFold[i & 1]);
		MapBtmTri(x0, y0 + 22.0f, x1, y1, x1, y1 + 22.0f, kFold[i & 1]);
	}
	MapBtmArrow((float) cx, (float) cy + 1.0f, 0.0f, 1.0f, 7.0f, 4.0f, kPlayer);
	tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_AIM);
	MapBtmUiStage();
	tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_AIM);
}

/* The bottom screen of a frame (CEngineApp__CreateGraphicsTask): the map while it is open or, with touch aiming on, the pad
 * and, with the option on, the HUD along the top, over it. One picture: it is drawn again when a part changed, else the
 * panel keeps it. */
void CEngineApp__DrawBottomScreen(CEngineApp *pThis, BOOL classicOn)
{
	extern int	g_cfg_touch_aim;
	static BOOL	s_aimHeld;
	const int	map = CEngineApp__DrawMapBottom(pThis, classicOn);
	const BOOL	game = (pThis->m_Mode == MODE_GAME) && cache_is_valid;
	const BOOL	aim = g_cfg_touch_aim && (map == MB_NONE) && game && !CAttractDemo__Active();
	const BOOL	aimHeld = aim && turokAimButtonHeld(), aimNew = aimHeld != s_aimHeld;
	const BOOL	hud = COnScreen__HudBelow() && game;
	const BOOL	hudNew = hud && COnScreen__BelowChanged(&pThis->m_OnScreen);
	const unsigned	users = (map != MB_NONE ? TGFX_BOTTOM_MAP : 0) | (aim ? TGFX_BOTTOM_AIM : 0) | (hud ? TGFX_BOTTOM_HUD : 0);

	s_aimHeld = aimHeld;

	if (!users || tgfx_bottom_taken(users))
		return;
	if (map != MB_NEW && !hudNew && !aimNew && tgfx_bottom_keep(users))
		return;
	if (map != MB_NONE)
		MapBtmStage(pThis);
	if (aim)
		MapBtmAimStage(aimHeld);
	if (hud)
	{
		tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_HUD);
		COnScreen__DrawBelow(&pThis->m_OnScreen, &pThis->m_pDLP);
		tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_HUD);
	}
}
#endif
