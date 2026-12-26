// scene.c

#include "cppu64.h"
#ifdef PLATFORM_PORT
extern void *malloc(size_t); extern void *realloc(void *, size_t);
#endif
/* Host-only diagnostics: the env-driven oracles, censuses and stats (TUROK_INSTSCAN_CENSUS,
 * TUROK_COLLSCAN_*). The 3DS has no environment, so none of it can run there, and compiling it
 * in cost ~12 KB of text, ~20 KB of BSS, 28 double-precision instructions and a load-and-branch per instance in
 * CScene__DrawInstances, a loop the PMU pass found instruction-fetch bound (docs/audit/AUDIT_O3DS_SONNET_2026-12-15.md,
 * F2). SCENE_DIAG(stmt) is the one-line form at a use site and compiles to nothing off the host. */
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
#define SCENE_HOST_DIAG 1
#define SCENE_DIAG(stmt) do { stmt; } while (0)
#else
#define SCENE_DIAG(stmt) do { } while (0)
#endif
#include "scene.h"
#include "turok_hwinstr.h"
#include "turok_env.h"
#include "turok_fx.h"
#include "turok_german.h"
#include "cartdir.h"
#include "tengine.h"
#include "mattable.h"
#include "scaling.h"
#include "audio.h"
#include "sfx.h"
#include "audio.h"
#include "audiocfx.h"
#include "regtype.h"
#include "tmove.h"
#include "qsort.h"
#include "dlists.h"
#include "sun.h"
#include "cammodes.h"
#include "volume.h"
#include "boss.h"
#include "bossflgs.h"
#include "persist.h"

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

/* Todo 9: scene state emits. ClipRatio words have no interpreter handler at all
 * (no G_MW_CLIP case) and no native reader; PipeSync/TextureFilter/TexturePersp
 * likewise. Geometry feeds the native funnel mirrors at DL=0, so migrated sites
 * can inherit G_FOG/G_ZBUFFER. */
#ifdef PLATFORM_PORT
#define TUROK_PIPE_SYNC(p)     ((void)0)
#define TUROK_CYCLE(p, c)      ((void)0)
#define TUROK_CLIP(p, r)       ((void)0)
#define TUROK_TEXFILTER(p, v)  ((void)0)
#define TUROK_TEXPERSP(p, v)   ((void)0)
#define TUROK_GEOM_SET(p, m)   turok_native_walk_geometry_mode(0u, (uint32_t)(m))
#define TUROK_GEOM_CLR(p, m)   turok_native_walk_geometry_mode((uint32_t)(m), 0u)
#else
#define TUROK_PIPE_SYNC(p)     gDPPipeSync((p)++)
#define TUROK_CYCLE(p, c)      gDPSetCycleType((p)++, (c))
#define TUROK_CLIP(p, r)       gSPClipRatio((p)++, r)
#define TUROK_TEXFILTER(p, v)  gDPSetTextureFilter((p)++, (v))
#define TUROK_TEXPERSP(p, v)   gDPSetTexturePersp((p)++, (v))
#define TUROK_GEOM_SET(p, m)   gSPSetGeometryMode((p)++, (m))
#define TUROK_GEOM_CLR(p, m)   gSPClearGeometryMode((p)++, (m))
#endif


// globals

BOOL persistant_data_loaded = FALSE;

BYTE	light_table_red[64];
BYTE	light_table_green[64];
BYTE	light_table_blue[64];

CGameRegion *p_regions;

// CScene implementation
/////////////////////////////////////////////////////////////////////////////

void		CScene__BuildInstanceCollisionList(CScene *pThis, CUnindexedSet *pusAnimInstances);
void		CScene__DrawParticles(CScene *pThis, Gfx **ppDLP);
void 		CScene__DrawSky(CScene *pThis, Gfx **ppDLP);
void 		CScene__DrawInstances(CScene *pThis, Gfx **ppDLP, CUnindexedSet *pusInstances);
void 		CScene__DrawEnvironment(CScene *pThis, Gfx **ppDLP);
#ifdef PLATFORM_PORT
static void	CScene__DrawMirrored(CScene *pThis, Gfx **ppDLP, float h, const float *pRect);
/* This frame's sky as the water's mirrored camera sees it (CScene__DrawSky fills it, CScene__DrawMirrored draws it). */
#include "turok_gfx.h"
static struct { TGfxVtxDyn v[2*2*4*3]; int n; TGfxMaterial mat; TGfxDrawState ds; } s_SkyMirror;
#endif
void		CScene__DrawTransparentInstances(CScene *pThis, Gfx **ppDLP);
void		CScene__PreDrawSelf(CScene *pThis, CUnindexedSet *pusInstances, Gfx **ppDLP);
void		CScene__DrawSelf(CScene *pThis, Gfx **ppDLP, CUnindexedSet *pusInstances);
void 		CScene__RequestLevel(CScene *pThis, int nLevel);
void		CScene__SendStaticEvents(CScene *pThis);
BOOL		CScene__BetterSelfClipping(CScene *pThis, CGameObjectInstance *pSelf);
int		CScene__FindGridSection(CScene *pThis, CCacheEntry **ppceGridSection);
/* #10: capacity-aware append. The old macro silently discarded an entry when the list was full, and a
 * visible translucent ACTOR takes this path INSTEAD of calling its actor routine in the opaque walk (the
 * Draw call is also its AI, Advance and anim-event dispatch), so a full list skipped a live enemy's whole
 * tick. Returns 1 when queued for the sorted back-to-front pass; 0 means the list is full and the CALLER
 * must dispatch the instance immediately (out of depth order, only on overflow) so it still runs exactly
 * once. Never both. */
static int s_nTransparentOverflow, s_nTransparentHigh;
static int CScene__TryAddTransparentInstance(CScene *pThis, CInstanceHdr *pInst)
{
	if (pThis->m_nTransparentInstances >= MAX_TRANSPARENT_INSTANCES)
	{
		s_nTransparentOverflow++;
		return 0;
	}
	pThis->m_pTransparentInstances[pThis->m_nTransparentInstances++] = pInst;
	if (pThis->m_nTransparentInstances > s_nTransparentHigh)
		s_nTransparentHigh = pThis->m_nTransparentInstances;
	return 1;
}
#ifdef PLATFORM_PORT
/* B5: attempted vs accepted adds for the three gameplay lists (collision 1024, static events 64, active anim 128 on 3DS). A full list drops
 * the add silently (multi-target damage, trigger and pickup consumers then never see the entry), so each list counts every attempt, every
 * accepted add, the high-water mark and the FIRST present at which an add was refused. Reported as one [listcap] line per ~600 presents
 * (3DS boot log / host stderr) when anything changed; zero overhead beyond three increments. */
typedef struct { unsigned att, acc, high, firstDrop; } ListCapStat;
ListCapStat g_lcsColl, g_lcsEvents, g_lcsAnim;
#define LCS_ADD(st, n, cap) do { (st).att++; if ((n) != (cap)) { (st).acc++; if ((unsigned)(n) + 1u > (st).high) (st).high = (unsigned)(n) + 1u; } \
                                 else if (!(st).firstDrop) (st).firstDrop = (unsigned) frame_number + 1u; } while (0)   /* per-PRESENT counter (+1 so 0 = never) */
#define	CScene__AddStaticEventsInstance(pThis, pInst) do { LCS_ADD(g_lcsEvents, (pThis)->m_nStaticEventsInstances, STATICEVENTS_MAX_INSTANCES); if ((pThis)->m_nStaticEventsInstances != STATICEVENTS_MAX_INSTANCES) (pThis)->m_pStaticEventsInstances[(pThis)->m_nStaticEventsInstances++] = (pInst); } while (0)
#define	CScene__AddActiveAnimInstance(pThis, pInst) do { LCS_ADD(g_lcsAnim, (pThis)->m_nActiveAnimInstances, MAX_ACTIVE_ANIM_INSTANCES); if ((pThis)->m_nActiveAnimInstances != MAX_ACTIVE_ANIM_INSTANCES) (pThis)->m_pActiveAnimInstances[(pThis)->m_nActiveAnimInstances++] = (pInst); } while (0)
#else
#define	CScene__AddStaticEventsInstance(pThis, pInst) if ((pThis)->m_nStaticEventsInstances != STATICEVENTS_MAX_INSTANCES) (pThis)->m_pStaticEventsInstances[(pThis)->m_nStaticEventsInstances++] = (pInst)
#define	CScene__AddActiveAnimInstance(pThis, pInst) if ((pThis)->m_nActiveAnimInstances != MAX_ACTIVE_ANIM_INSTANCES) (pThis)->m_pActiveAnimInstances[(pThis)->m_nActiveAnimInstances++] = (pInst)
#endif
void		CScene__GetGridSections(CScene *pThis, CBoundsRect *pBoundsRect,
											CGameGridBounds **ppGrids[], int *pIndices[], int *pnGrids);
void		CScene__RequestWarpPoints(CScene *pThis);
int		CScene__GetAnimInstanceIndex(CScene *pThis, CGameObjectInstance *pAnim);
BYTE*		CScene__GetPersistantBitstream(CScene *pThis, int nLevel, int nBitstream);
BYTE*		CScene__GetRegionBitstream(CScene *pThis);
void		CScene__SetUpActiveFlags(CScene *pThis, CUnindexedSet *pusAnimInstances);
#define	CScene__IsActive(pThis, pInst) ((pThis)->m_bPlayerActiveFlags & ((CInstanceHdr*)(pInst))->m_bActiveFlags)

// callbacks
void 		CScene__CartridgeIndexReceived(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__PersistantCountsReceived(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__WarpPointsReceived(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__BinaryTypesReceived(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__ObjectTypesReceived(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__ObjectAttributesReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__ObjectsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__ObjectsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__TextureSetsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__TextureSetsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__DecompressCollision(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__CollisionReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__DecompressInstances(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__InstancesReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__LevelsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__LevelsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__LevelIndexReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__LevelInfoReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__GridBoundsReceived(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__DecompressGridBounds(CScene *pThis, CCacheEntry **ppceTarget);
void 		CScene__DecompressGridSection(CScene *pThis, CCacheEntry **ppceTarget);
void		CScene__DecompressGridPickupCounts(CScene *pThis, CCacheEntry **ppceTarget);

void		CScene__SetInstanceFlagByIndex(CScene *pThis, int nInstance, BOOL Set) ;

// CScene
/////////////////////////////////////////////////////////////////////////////

#ifdef PLATFORM_PORT
static void collscan_reset(void);   /* #13: drop the collision-candidate table whenever a scene is (re)built */
static void gridview_reset(void);   /* #21: drop the parsed grid-directory view whenever a scene is (re)built */
#endif
void CScene__Construct(CScene *pThis, int nWarpID)
{
#ifdef PLATFORM_PORT
	collscan_reset();
	gridview_reset();
#endif
	TUROK_TRACE("A: CScene__Construct enter");

	pThis->m_nWarpID = nWarpID;

	CCartCache__Construct(&pThis->m_Cache);
	turokGermanSceneStart();		/* nothing of the last scene is resident: the version may change */
	CAnimationMtxs__Construct();

	// base address of game data on cartridge for DMA operations
	pThis->m_rpBaseAddress = (ROMAddress*) CEngineApp__GetStaticAddress(GetApp());

   pThis->m_pceIndex = pThis->m_pceInstances
							= pThis->m_pceTextureSetsIndex = NULL;
   pThis->m_rpObjectsAddress = pThis->m_rpLevelsAddress
							= pThis->m_rpLevelAddress
							= pThis->m_rpGridSectionsAddress
							= pThis->m_rpParticleEffectsAddress
							= pThis->m_rpGridBoundsAddress = NULL;

   pThis->m_pceObjectsHeader = pThis->m_pceObjectsIndex
							= pThis->m_pceGridSectionsIndex = NULL;
	pThis->m_pceLevelsHeader = pThis->m_pceLevelsIndex = pThis->m_pceLevelIndex = NULL;

	pThis->m_pceGridBounds = pThis->m_pceCollision
							= pThis->m_pceObjectTypes
							= pThis->m_pceWarpPoints
							= pThis->m_pceBinariesIndex
							= pThis->m_pceSoundEffects = NULL;

	pThis->m_nInstances = pThis->m_nActiveAnimInstances = 0;
	pThis->m_pPlayer = NULL;
	pThis->m_bPlayerActiveFlags = (BYTE) -1;
	pThis->m_SkyTextureReady = FALSE;
	pThis->m_SkyHeightSet = FALSE ;
	pThis->m_SkyHeight = 0 ;
	pThis->m_LevelInfoReceived = FALSE;

	pThis->m_RotYPickup = 0;
	CQuatern__Identity(&pThis->m_qRotYPickup);

	// must go before request cartridge index
	CParticleSystem__Construct(&pThis->m_ParticleSystem);
	CSimplePool__Construct(&pThis->m_SimplePool);

	// Prepare the olde pickup monitor
	CPickupMonitor__Construct(&pThis->m_PickupMonitor) ;

	// request cartridge index
   CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, NULL, (pfnCACHENOTIFY) CScene__CartridgeIndexReceived,
									 &pThis->m_pceIndex,
                        	 pThis->m_rpBaseAddress, IS_INDEX_SIZE(CART_ROOT_nItems),
                        	 "Cartridge Index");

	// Reset misc
	pThis->m_cSendStaticEventsFrame = 0 ;
	TUROK_TRACE("A: CScene__Construct done (cartridge-index requested, load chain running)");
}

void CScene__Destruct(CScene *pThis)
{
	CCartCache__Destruct(&pThis->m_Cache);
}


#ifdef PLATFORM_PORT
#define CScene__AddCollisionInstance(pThis, pInst) do { LCS_ADD(g_lcsColl, pThis->m_nInstances, COLLISION_MAX_INSTANCES); if (pThis->m_nInstances != COLLISION_MAX_INSTANCES) pThis->m_pInstances[pThis->m_nInstances++] = pInst; } while (0)
#else
#define CScene__AddCollisionInstance(pThis, pInst) if (pThis->m_nInstances != COLLISION_MAX_INSTANCES) pThis->m_pInstances[pThis->m_nInstances++] = pInst;
#endif

void CScene__CartridgeIndexReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet 	isIndex;
	ROMAddress		*rpPersistantCounts,
						*rpSoundEffects,
						*rpBinaryTypes;
	DWORD				persistantCountsSize,
						soundEffectsSize,
						binaryTypesSize;

	// attatch to isIndex
   CIndexedSet__ConstructFromRawData(&isIndex,
												 CCacheEntry__GetData(pThis->m_pceIndex),
												 FALSE);


	// find address of isLevels
   pThis->m_rpLevelsAddress = CIndexedSet__GetROMAddress(&isIndex,
																			pThis->m_rpBaseAddress,
																			CART_ROOT_isLevels);

	// find address of isTextureSets
	pThis->m_rpTextureSetsAddress = CIndexedSet__GetROMAddress(&isIndex,
																				  pThis->m_rpBaseAddress,
																				  CART_ROOT_isTextureSets);

	// find address and size of particle effects
	pThis->m_rpParticleEffectsAddress = CIndexedSet__GetROMAddressAndSize(&isIndex,
																								 pThis->m_rpBaseAddress,
																								 CART_ROOT_isParticleEffects,
																								 &pThis->m_ParticleEffectsSize);

   // request instances, textures, and particle effects later

   // find address of isObjects
   pThis->m_rpObjectsAddress = CIndexedSet__GetROMAddress(&isIndex,
																			 pThis->m_rpBaseAddress,
																			 CART_ROOT_isGraphicObjects);


	// find address of object attributes
	pThis->m_rpObjectAttributesAddress = CIndexedSet__GetROMAddressAndSize(&isIndex,
																								  pThis->m_rpBaseAddress,
																								  CART_ROOT_usObjectAttributes,
																								  &pThis->m_ObjectAttributesSize);

	// find address of object types
	pThis->m_rpObjectTypesAddress = CIndexedSet__GetROMAddressAndSize(&isIndex,
																							pThis->m_rpBaseAddress,
																							CART_ROOT_usObjectTypes,
																							&pThis->m_ObjectTypesSize);


	// find address of persistant counts
	rpPersistantCounts = CIndexedSet__GetROMAddressAndSize(&isIndex,
																			 pThis->m_rpBaseAddress,
																			 CART_ROOT_isPersistantCounts,
																			 &persistantCountsSize);
	// find address of warp points
	pThis->m_rpWarpPointsAddress = CIndexedSet__GetROMAddressAndSize(&isIndex,
																						  pThis->m_rpBaseAddress,
																						  CART_ROOT_isWarpDests,
																						  &pThis->m_WarpPointsSize);

	if (persistant_data_loaded)
	{
		CScene__RequestWarpPoints(pThis);
	}
	else
	{
		// request persistant counts
		CCartCache__RequestBlock(&pThis->m_Cache,
										 pThis, NULL, (pfnCACHENOTIFY) CScene__PersistantCountsReceived,
										 &pThis->m_pcePersistantCounts,
										 rpPersistantCounts, persistantCountsSize,
										 "Persistant Counts");

		// warp points get requested in CScene__PersistantCountsReceived()
	}

	// find address and size of sound effects
	rpSoundEffects = CIndexedSet__GetROMAddressAndSize(&isIndex,
																		pThis->m_rpBaseAddress,
																		CART_ROOT_isSoundEffects,
																		&soundEffectsSize);
	// request sound effects
   CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, (pfnCACHENOTIFY) CCacheEntry__DecompressCallback, NULL,
                            &pThis->m_pceSoundEffects,
                            rpSoundEffects, soundEffectsSize,
                            "Sound Effects");


	// find address of binary blocks
	pThis->m_rpBinaries = CIndexedSet__GetROMAddress(&isIndex,
																	 pThis->m_rpBaseAddress,
																	 CART_ROOT_isBinaries);

	// find address and size of binary block types
	rpBinaryTypes = CIndexedSet__GetROMAddressAndSize(&isIndex,
																	  pThis->m_rpBaseAddress,
																	  CART_ROOT_usBinaryTypes,
																	  &binaryTypesSize);
	// request sound effects
   CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, NULL, (pfnCACHENOTIFY) CScene__BinaryTypesReceived,
                            &pThis->m_pceBinaryTypes,
                            rpBinaryTypes, binaryTypesSize,
                            "Binary Block Types");


   CIndexedSet__Destruct(&isIndex);
}

void CScene__BinaryTypesReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CUnindexedSet	usBinaryTypes;
	int				nBinaries;

	CUnindexedSet__ConstructFromRawData(&usBinaryTypes,
													CCacheEntry__GetData(pThis->m_pceBinaryTypes),
													FALSE);

	nBinaries = CUnindexedSet__GetBlockCount(&usBinaryTypes);

	// request binaries index
   CCartCache__RequestBlock(&pThis->m_Cache,
									 NULL, NULL, NULL,
                            &pThis->m_pceBinariesIndex,
                            pThis->m_rpBinaries, IS_INDEX_SIZE(nBinaries),
                            "Binary Blocks Index");

	CUnindexedSet__Destruct(&usBinaryTypes);
}

// NOTE: caller is responsible for keeping block in cache!
BOOL CScene__RequestBinaryBlock(CScene *pThis, int nBlockType,
										  CCacheEntry **ppceBinaryBlock,
										  void *pNotifyPtr, pfnCACHENOTIFY pfnBlockReceived)
{
	CUnindexedSet	usBinaryTypes;
	CIndexedSet		isBinaries;
	int				nBinaries,
						pos;
	DWORD				*types,
						size;
	ROMAddress		*rpBlock;

	if (!pThis->m_pceBinariesIndex || !pThis->m_pceBinaryTypes)
		return FALSE;

	CUnindexedSet__ConstructFromRawData(&usBinaryTypes,
													CCacheEntry__GetData(pThis->m_pceBinaryTypes),
													FALSE);

	nBinaries = CUnindexedSet__GetBlockCount(&usBinaryTypes);
	types = (DWORD*) CUnindexedSet__GetBasePtr(&usBinaryTypes);

	pos = BinarySearch(types, nBinaries, nBlockType)

	CUnindexedSet__Destruct(&usBinaryTypes);

	if (pos == -1)
		return FALSE;

	CIndexedSet__ConstructFromRawData(&isBinaries,
												 CCacheEntry__GetData(pThis->m_pceBinariesIndex),
												 FALSE);

   rpBlock = CIndexedSet__GetROMAddressAndSize(&isBinaries, pThis->m_rpBinaries,
															  pos, &size);

   CCartCache__RequestBlock(&pThis->m_Cache,
									 pNotifyPtr, (pfnCACHENOTIFY) CCacheEntry__DecompressCallback, pfnBlockReceived,
                            ppceBinaryBlock,
                            rpBlock, size,
                            "Binary Block");

	CIndexedSet__Destruct(&isBinaries);

	return TRUE;
}

void CScene__RequestWarpPoints(CScene *pThis)
{
	// request warp destinations
   CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, NULL, (pfnCACHENOTIFY) CScene__WarpPointsReceived,
                            &pThis->m_pceWarpPoints,
                            pThis->m_rpWarpPointsAddress, pThis->m_WarpPointsSize,
                            "Warp Points");
}

void CScene__WarpPointsReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet		isWarpPoints;
	CUnindexedSet	usIDs,
						usWarpDests;
	void				*pbIDs,
						*pbWarpDests;
	DWORD				*ids;
	int				nWarpPoints,
						first, last,
						choice;
	CROMWarpPoint	*warpPoints;

	CIndexedSet__ConstructFromRawData(&isWarpPoints,
												 CCacheEntry__GetData(pThis->m_pceWarpPoints),
												 FALSE);

	pbIDs = CIndexedSet__GetBlock(&isWarpPoints, CART_WARPDESTS_usIDs);
	CUnindexedSet__ConstructFromRawData(&usIDs, pbIDs, FALSE);
	ids = (DWORD*) CUnindexedSet__GetBasePtr(&usIDs);
	nWarpPoints = CUnindexedSet__GetBlockCount(&usIDs);
	/* PORT: warp-dest ID DWORDs are big-endian, but BinaryRange (defs.c) now byte-swaps each key on
	 * read — so the in-place swap that used to be here is gone (it would double-swap and miss the warp). */

	pbWarpDests = CIndexedSet__GetBlock(&isWarpPoints, CART_WARPDESTS_usWarpDests);
	CUnindexedSet__ConstructFromRawData(&usWarpDests, pbWarpDests, FALSE);
	warpPoints = (CROMWarpPoint*) CUnindexedSet__GetBasePtr(&usWarpDests);

	// handle ID -1 as return warp
	if (pThis->m_nWarpID == RETURN_WARP_ID)
	{
		if (GetApp()->m_ReturnWarpSaved)
		{
			pThis->m_WarpFound = TRUE;
			pThis->m_WarpPoint = GetApp()->m_ReturnWarp;
			pThis->m_nLevel = pThis->m_WarpPoint.m_nLevel;
		}
		else
		{
			pThis->m_WarpFound = FALSE;
			pThis->m_nLevel = 0;
		}
	}
	else
	if (pThis->m_nWarpID == CINEMA_WARP_ID)
	{
			pThis->m_WarpFound = TRUE ;
			pThis->m_WarpPoint = GetApp()->m_CinemaWarp ;
			pThis->m_nLevel = pThis->m_WarpPoint.m_nLevel ;
	}
	else
	{
		pThis->m_WarpFound = BinaryRange(ids, nWarpPoints, pThis->m_nWarpID, &first, &last);
		if (pThis->m_WarpFound)
		{
			choice = first + RANDOM((last + 1) - first);
#ifdef PLATFORM_PORT
			/* ★ BLUE-PORTAL KEY GATE: a hub/bonus warp can list the key-gated Campaigner-boss approach as one
			 * of its destinations (e.g. id 9600 -> lvl 26 bonus OR lvl 27, where lvl 27 RE-LISTS the dedicated
			 * 9004 boss approach). The original gates the boss on all keys (aidoor.c PortalAI: LevelN_Access >=
			 * MAX_KEYN). Mirror that: until the player has ALL access keys, skip any matched destination that
			 * duplicates a dedicated LOWER-id warp's destination (= a boss approach re-listed under a bonus id)
			 * and use the warp's own primary (first non-gated) point. With all keys, the original RANDOM stands.
			 * Only multi-point warps (all 9100-9800) are affected; single-point/in-level warps are untouched. */
			{ extern int CTMove__HasAllKeys(void);
			  if (last > first && !CTMove__HasAllKeys()) {
			    int _c, _k, _best = -1;
			    for (_c = first; _c <= last && _best < 0; _c++) {
			      int _gated = 0;
			      for (_k = 0; _k < nWarpPoints; _k++)
			        if ((int)ORDERBYTES(ids[_k]) < (int)ORDERBYTES(ids[_c])
			         && warpPoints[_k].m_nLevel == warpPoints[_c].m_nLevel
			         && ORDERBYTES(warpPoints[_k].m_vPos.x) == ORDERBYTES(warpPoints[_c].m_vPos.x)
			         && ORDERBYTES(warpPoints[_k].m_vPos.y) == ORDERBYTES(warpPoints[_c].m_vPos.y)
			         && ORDERBYTES(warpPoints[_k].m_vPos.z) == ORDERBYTES(warpPoints[_c].m_vPos.z))
			          { _gated = 1; break; }
			      if (!_gated) _best = _c;
			    }
			    if (_best >= 0) choice = _best;
			  } }
#endif

			// must copy data because pceWarpPoints may not be around later
			/* PORT/ARM: warpPoints is a byte-parsed cart buffer; a direct struct copy fuses to
			 * ldm/vldr (faults on a non-4-aligned warp point). Copy out byte-wise. */
			turok_memcpy_unaligned(&pThis->m_WarpPoint, &warpPoints[choice], sizeof(pThis->m_WarpPoint));
#ifdef PLATFORM_PORT
			/* warpPoints[] is big-endian cart data. Swap the fields consumed in NATIVE order here: m_vPos
			 * (the instance decode's ORDERBYTES on the CVector3 aggregate is a NO-OP, so it must be native
			 * already) and m_nLevel (used directly to select the level). Leave m_nRegion & m_RotY big-endian
			 * — the instance decode ORDERBYTES'es them, and cinecam ORDERBYTES'es m_nRegion. This is the
			 * BinaryRange branch only; the Return and Cinema warps are stored in this same layout by their
			 * writers (CEngineApp__DoWarp, CCamera__FadeToCinema). */
			pThis->m_WarpPoint.m_vPos.x = ORDERBYTES(pThis->m_WarpPoint.m_vPos.x);
			pThis->m_WarpPoint.m_vPos.y = ORDERBYTES(pThis->m_WarpPoint.m_vPos.y);
			pThis->m_WarpPoint.m_vPos.z = ORDERBYTES(pThis->m_WarpPoint.m_vPos.z);
			pThis->m_WarpPoint.m_nLevel = ORDERBYTES(pThis->m_WarpPoint.m_nLevel);
#endif
			pThis->m_nLevel = pThis->m_WarpPoint.m_nLevel;
		}
		else
		{
			pThis->m_nLevel = 0;
		}
	}

	// request object types
   CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, NULL, (pfnCACHENOTIFY) CScene__ObjectTypesReceived,
                            &pThis->m_pceObjectTypes,
                            pThis->m_rpObjectTypesAddress, pThis->m_ObjectTypesSize,
                            "Objects Types");

	CIndexedSet__Destruct(&isWarpPoints);
	CUnindexedSet__Destruct(&usIDs);
	CUnindexedSet__Destruct(&usWarpDests);
}

void* CScene__GetPersistantDataAddress(CScene *pThis)
{
	return persistant_data;
}

int CScene__GetPersistantDataSize(CScene *pThis)
{
	CIndexedSet			isPersistantData;
	void					*pData;
	DWORD					Size;


	CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);

	CIndexedSet__GetRawData(&isPersistantData, &pData, &Size);

	CIndexedSet__Destruct(&isPersistantData);

	return Size;
}

void CScene__PersistantDataLoaded(CScene *pThis)
{
	persistant_data_loaded = TRUE;
}

CPersistantData* CScene__GetPersistantDataStruct(CScene *pThis)
{
	CIndexedSet			isPersistantData;
	CPersistantData	*pPersist;

	CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);

	pPersist = (CPersistantData*) CIndexedSet__GetBlock(&isPersistantData, 0);

	CIndexedSet__Destruct(&isPersistantData);

	return pPersist;
}


#define PERSIST_ROOT_nItems					3

#define PERSIST_ROOT_persistStruct			0
#define PERSIST_ROOT_isLevels					1
#define PERSIST_ROOT_regionStream			2


#define PERSIST_LEVEL_nItems					2

#define PERSIST_LEVEL_pickupStream			0
#define PERSIST_LEVEL_animStream				1


void CScene__ResetPersistantData()
{
	CIndexedSet		isPersistantData,
						isLevels, isLevel;
	void				*pbPersistStruct,
						*pbLevels, *pbLevel,
						*pbPickupStream, *pbAnimStream,
						*pbRegionStream;
	DWORD				persistStructSize,
						pickupStreamSize, animStreamSize,
						regionStreamSize;
	int				cLevel, nLevels;

	if (persistant_data_loaded)
	{
		CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);
	
		pbPersistStruct = CIndexedSet__GetBlockAndSize(&isPersistantData, PERSIST_ROOT_persistStruct, &persistStructSize);
		memset(pbPersistStruct, 0, persistStructSize);

		pbLevels = CIndexedSet__GetBlock(&isPersistantData, PERSIST_ROOT_isLevels);
		CIndexedSet__ConstructFromRawData(&isLevels, pbLevels, FALSE);

		nLevels = CIndexedSet__GetBlockCount(&isLevels);
		
		for (cLevel=0; cLevel<nLevels; cLevel++)
		{
			pbLevel = CIndexedSet__GetBlock(&isLevels, cLevel);

			CIndexedSet__ConstructFromRawData(&isLevel, pbLevel, FALSE);

			pbPickupStream = CIndexedSet__GetBlockAndSize(&isLevel, PERSIST_LEVEL_pickupStream, &pickupStreamSize);
			memset(pbPickupStream, 0, pickupStreamSize);

			pbAnimStream = CIndexedSet__GetBlockAndSize(&isLevel, PERSIST_LEVEL_animStream, &animStreamSize);
			memset(pbAnimStream, 0, animStreamSize);
			
			CIndexedSet__Destruct(&isLevel);
		}

		pbRegionStream = CIndexedSet__GetBlockAndSize(&isPersistantData, PERSIST_ROOT_regionStream, &regionStreamSize);
		memset(pbRegionStream, 0, regionStreamSize);

		CIndexedSet__Destruct(&isPersistantData);
		CIndexedSet__Destruct(&isLevels);
	}
}


BYTE* CScene__GetPersistantBitstream(CScene *pThis, int nLevel, int nBitstream)
{
	CIndexedSet		isPersistantData,
						isLevels, isLevel;
	void				*pbLevels, *pbLevel;
	BYTE				*pBitStream;

	CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);

	pbLevels = CIndexedSet__GetBlock(&isPersistantData, 1);
	CIndexedSet__ConstructFromRawData(&isLevels, pbLevels, FALSE);

	pbLevel = CIndexedSet__GetBlock(&isLevels, nLevel);
	CIndexedSet__ConstructFromRawData(&isLevel, pbLevel, FALSE);

	pBitStream = (BYTE*) CIndexedSet__GetBlock(&isLevel, nBitstream);

	CIndexedSet__Destruct(&isPersistantData);
	CIndexedSet__Destruct(&isLevels);
	CIndexedSet__Destruct(&isLevel);

	return pBitStream;
}

void CScene__SetPickupFlag(CScene *pThis, CGameSimpleInstance *pSimple, BOOL Set)
{
	BYTE *pBitStream;

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_pickupStream);
	SetBitStreamFlag(pBitStream, pSimple->m_nID, Set);
}
BOOL CScene__GetPickupFlag(CScene *pThis, CGameSimpleInstance *pSimple)
{
	BYTE *pBitStream;

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_pickupStream);
	return GetBitStreamFlag(pBitStream, pSimple->m_nID);
}

int CScene__GetAnimInstanceIndex(CScene *pThis, CGameObjectInstance *pAnim)
{
   CUnindexedSet			usInstances;
	CGameObjectInstance	*instances;
	int						offset, index;

	CUnindexedSet__ConstructFromRawData(&usInstances,
													CCacheEntry__GetData(pThis->m_pceInstances),
													FALSE);

   instances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(&usInstances);
	offset = (DWORD)pAnim - (DWORD)instances;
	index = offset/sizeof(CGameObjectInstance);

	CUnindexedSet__Destruct(&usInstances);

	return index;
}

void CScene__SetInstanceFlag(CScene *pThis, CGameObjectInstance *pAnim, BOOL Set)
{
	int	index;
	BYTE	*pBitStream;

	index = CScene__GetAnimInstanceIndex(pThis, pAnim);

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_animStream);
	SetBitStreamFlag(pBitStream, index, Set);
}
BOOL CScene__GetInstanceFlag(CScene *pThis, CGameObjectInstance *pAnim)
{
	int	index;
	BYTE	*pBitStream;

	index = CScene__GetAnimInstanceIndex(pThis, pAnim);

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_animStream);
	return GetBitStreamFlag(pBitStream, index);
}
BOOL CScene__GetInstanceFlagByIndex(CScene *pThis, int nInstance)
{
	BYTE	*pBitStream;

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_animStream);
	return GetBitStreamFlag(pBitStream, nInstance);
}

void CScene__SetInstanceFlagByIndex(CScene *pThis, int nInstance, BOOL Set)
{
	BYTE	*pBitStream;

	pBitStream = CScene__GetPersistantBitstream(pThis, pThis->m_nLevel, PERSIST_LEVEL_animStream);
	SetBitStreamFlag(pBitStream, nInstance, Set);
}

void CScene__ClearAllRegionFlags(CScene *pThis)
{
	CIndexedSet			isPersistantData;
	BYTE					*pBitstream;
	DWORD					size;

	CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);

	pBitstream = (BYTE*) CIndexedSet__GetBlockAndSize(&isPersistantData, 2, &size);
	memset(pBitstream, 0, size);

	CIndexedSet__Destruct(&isPersistantData);
}

BYTE* CScene__GetRegionBitstream(CScene *pThis)
{
	CIndexedSet			isPersistantData;
	BYTE					*pBitstream;

	CIndexedSet__ConstructFromRawData(&isPersistantData, &persistant_data, FALSE);

	pBitstream = (BYTE*) CIndexedSet__GetBlock(&isPersistantData, 2);

	CIndexedSet__Destruct(&isPersistantData);

	return pBitstream;
}

void CScene__SetRegionFlag(CScene *pThis, int nRegion, BOOL Set)
{
	BYTE	*pBitStream;

	pBitStream = CScene__GetRegionBitstream(pThis);
	SetBitStreamFlag(pBitStream, nRegion, Set);
}

BOOL CScene__GetRegionFlag(CScene *pThis, int nRegion)
{
	BYTE	*pBitStream;

	pBitStream = CScene__GetRegionBitstream(pThis);
	return GetBitStreamFlag(pBitStream, nRegion);
}

void CScene__PersistantCountsReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet		isPersistantCounts,
						isPersistantData,
						isLevels, isLevel;
	void				*pbPickupCounts, *pbAnimCounts,
						*pbPersistantData,
						*pbLevels, *pbLevel;
	BYTE				*pBytes;
	CUnindexedSet	usPickupCounts, usAnimCounts;
	int				cLevel, nLevels,
						offset,
						levelsOffset, levelOffset;
	DWORD				*pickupCounts, *animCounts,
						*pMaxRegionCount;

	CIndexedSet__ConstructFromRawData(&isPersistantCounts,
												 CCacheEntry__GetData(pThis->m_pcePersistantCounts),
												 FALSE);

	pbPickupCounts = CIndexedSet__GetBlock(&isPersistantCounts, CART_PERSIST_usPickupCounts);
	CUnindexedSet__ConstructFromRawData(&usPickupCounts, pbPickupCounts, FALSE);
	pickupCounts = (DWORD*) CUnindexedSet__GetBasePtr(&usPickupCounts);
	nLevels = CUnindexedSet__GetBlockCount(&usPickupCounts);

	pbAnimCounts = CIndexedSet__GetBlock(&isPersistantCounts, CART_PERSIST_usAnimCounts);
	CUnindexedSet__ConstructFromRawData(&usAnimCounts, pbAnimCounts, FALSE);
	animCounts = (DWORD*) CUnindexedSet__GetBasePtr(&usAnimCounts);

	pMaxRegionCount = (DWORD*) CIndexedSet__GetBlock(&isPersistantCounts, CART_PERSIST_MaxRegionCount);

	memset(persistant_data, 0, PERSISTANT_DATA_MAX_SIZE);

	pBytes = (BYTE*) persistant_data;
	pbPersistantData = pBytes;
	CIndexedSet__ConstructFromRawData(&isPersistantData, pbPersistantData, FALSE);

	offset = IS_INDEX_SIZE(3);
	CIndexedSet__SetBlockCount(&isPersistantData, 0);
	CIndexedSet__SetNextOffset(&isPersistantData, offset);

	// persistant data struct
	offset += FixAlignment(sizeof(CPersistantData), IS_ALIGNMENT);
	CIndexedSet__SetBlockCount(&isPersistantData, 1);
	CIndexedSet__SetNextOffset(&isPersistantData, offset);

	// isLevels
	pbLevels = pBytes + offset;
	CIndexedSet__ConstructFromRawData(&isLevels, pbLevels, FALSE);

	// isLevels index
	levelsOffset = IS_INDEX_SIZE(nLevels);
	CIndexedSet__SetBlockCount(&isLevels, 0);
	CIndexedSet__SetNextOffset(&isLevels, levelsOffset);

	for (cLevel=0; cLevel<nLevels; cLevel++)
	{
		// isLevel
		pbLevel = pBytes + offset + levelsOffset;
		CIndexedSet__ConstructFromRawData(&isLevel, pbLevel, FALSE);

		// isLevel index
		levelOffset = IS_INDEX_SIZE(2);
		CIndexedSet__SetBlockCount(&isLevel, 0);
		CIndexedSet__SetNextOffset(&isLevel, levelOffset);

		// pickup stream
		levelOffset += FixAlignment(GetBitStreamSize(ORDERBYTES(pickupCounts[cLevel])), IS_ALIGNMENT);  /* PORT: big-endian count */
		CIndexedSet__SetBlockCount(&isLevel, 1);
		CIndexedSet__SetNextOffset(&isLevel, levelOffset);

		// anim stream
		levelOffset += FixAlignment(GetBitStreamSize(ORDERBYTES(animCounts[cLevel])), IS_ALIGNMENT);  /* PORT: big-endian count */
		CIndexedSet__SetBlockCount(&isLevel, 2);
		CIndexedSet__SetNextOffset(&isLevel, levelOffset);


		levelsOffset += levelOffset;
		CIndexedSet__SetBlockCount(&isLevels, cLevel + 1);
		CIndexedSet__SetNextOffset(&isLevels, levelsOffset);


		CIndexedSet__Destruct(&isLevel);
	}

	offset += levelsOffset;
	CIndexedSet__SetBlockCount(&isPersistantData, 2);
	CIndexedSet__SetNextOffset(&isPersistantData, offset);


	// region visibility flags
	offset += FixAlignment(GetBitStreamSize(ORDERBYTES(*pMaxRegionCount)), IS_ALIGNMENT);  /* PORT: big-endian count */
	CIndexedSet__SetBlockCount(&isPersistantData, 3);
	CIndexedSet__SetNextOffset(&isPersistantData, offset);


	CIndexedSet__Destruct(&isPersistantCounts);
	CUnindexedSet__Destruct(&usPickupCounts);
	CUnindexedSet__Destruct(&usAnimCounts);
	CIndexedSet__Destruct(&isLevels);
	CIndexedSet__Destruct(&isPersistantData);

	persistant_data_loaded = TRUE;

	CScene__RequestWarpPoints(pThis);
}

void CScene__ObjectTypesReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	// request object attributes
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, (pfnCACHENOTIFY) CCacheEntry__DecompressCallback, (pfnCACHENOTIFY) CScene__ObjectAttributesReceived,
                            &pThis->m_pceObjectAttributes,
                            pThis->m_rpObjectAttributesAddress, pThis->m_ObjectAttributesSize,
                            "Objects Attributes");
}


void CScene__ObjectAttributesReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
#ifdef PLATFORM_PORT
	/* PORT (deferred M5 "#6 Variations"): the CEnemyAttributes (Variations) block is consumed RAW
	 * (scene.c casts GetBasePtr -> CEnemyAttributes*), so its big-endian multi-byte fields must be
	 * byte-swapped ONCE here, on the decompressed block. Layout (aistruc.h) = 13 floats + 3 DWORDs
	 * (16 contiguous 4-byte fields), then WORD m_wTypeFlags3, then 4 shorts (StartHealth/Id/DeathId/
	 * Regenerate); the trailing 6 bytes (Aggression/InteractiveAnim/nModel/nTexture/AttackStyle/unused)
	 * are endian-safe. Spec = CEnemyAttributes__TakeFromVariation (aistruc.c). Without this the AI
	 * type-flag tests read garbage so AI_VISIBLE is never set -> every enemy/pickup is culled at the
	 * romstruc.c draw gate, and triggers/AI misbehave. */
	{
		CUnindexedSet usEA; CEnemyAttributes *ea; int n, i;
		CUnindexedSet__ConstructFromRawData(&usEA, CCacheEntry__GetData(*ppceTarget), FALSE);
		n  = CUnindexedSet__GetBlockCount(&usEA);
		ea = (CEnemyAttributes*) CUnindexedSet__GetBasePtr(&usEA);
		{ extern int fprintf(void*,const char*,...); extern void *stderr;
		  if (n < 0 || n > 4096) {   /* a level can't have this many enemy variations -> a bad count would stomp the heap */
		    fprintf(stderr, "[scene] EnemyAttributes count=%d implausible — skipping swap (would OOB)\n", n);
		    n = 0;
		  } }
		for (i = 0; i < n; i++) {
			unsigned int *w = (unsigned int*) &ea[i];
			int j;
			for (j = 0; j < 16; j++) w[j] = __builtin_bswap32(w[j]);   /* 13 floats + species/typeflags/typeflags2 */
			ea[i].m_wTypeFlags3 = __builtin_bswap16(ea[i].m_wTypeFlags3);
			ea[i].m_StartHealth = (short) __builtin_bswap16((unsigned short) ea[i].m_StartHealth);
			ea[i].m_Id          = (short) __builtin_bswap16((unsigned short) ea[i].m_Id);
			ea[i].m_DeathId     = (short) __builtin_bswap16((unsigned short) ea[i].m_DeathId);
			ea[i].m_Regenerate  = (short) __builtin_bswap16((unsigned short) ea[i].m_Regenerate);
		}
	}
#endif

   // request objects header (need to know number of items to know index size)
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__ObjectsHeaderReceived,
                            &pThis->m_pceObjectsHeader,
                            pThis->m_rpObjectsAddress, IS_HEADER_SIZE,
                            "Objects Header");
}

void CScene__ObjectsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet isObjects;
	int 			nObjects;

   // attatch to isObjects
   CIndexedSet__ConstructFromRawData(&isObjects,
												 CCacheEntry__GetData(pThis->m_pceObjectsHeader),
												 FALSE);

	nObjects = CIndexedSet__GetBlockCount(&isObjects);

   // request objects index
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__ObjectsIndexReceived,
                            &pThis->m_pceObjectsIndex,
                            pThis->m_rpObjectsAddress, IS_INDEX_SIZE(nObjects),
                            "Objects Index");

   CIndexedSet__Destruct(&isObjects);
}

void CScene__ObjectsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CSimplePool__Initialize(&pThis->m_SimplePool, &pThis->m_Cache,
									pThis->m_pceObjectsIndex, pThis->m_rpObjectsAddress);

   // request texture sets header (need to know number of items to know index size)
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__TextureSetsHeaderReceived,
                            &pThis->m_pceTextureSetsHeader,
                            pThis->m_rpTextureSetsAddress, IS_HEADER_SIZE,
                            "TextureSets Header");
}

void CScene__TextureSetsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet isTextureSets;
	int			nTextures;

   // attatch to isTextureSets
   CIndexedSet__ConstructFromRawData(&isTextureSets,
												 CCacheEntry__GetData(pThis->m_pceTextureSetsHeader),
												 FALSE);

	nTextures = CIndexedSet__GetBlockCount(&isTextureSets);

	// request texture sets index
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__TextureSetsIndexReceived,
                            &pThis->m_pceTextureSetsIndex,
                            pThis->m_rpTextureSetsAddress, IS_INDEX_SIZE(nTextures),
                            "TextureSets Index");

   CIndexedSet__Destruct(&isTextureSets);
}

void CScene__TextureSetsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
#ifdef PLATFORM_PORT
	{	/* HD pack: which ROM address is which texture set (port/src/common/08_hdtex.inc) */
		extern void turokHdRegisterTextureSets(const void *pIndexData, const void *rpTextureSets);
		turokHdRegisterTextureSets(CCacheEntry__GetData(pThis->m_pceTextureSetsIndex), pThis->m_rpTextureSetsAddress);
	}
#endif

	// request particle effects
	CParticleSystem__RequestData(&pThis->m_ParticleSystem, &pThis->m_Cache,
										  pThis->m_rpParticleEffectsAddress, pThis->m_ParticleEffectsSize,
										  pThis->m_pceTextureSetsIndex);

	// request levels header (need to know number of items to know index size)
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__LevelsHeaderReceived,
                            &pThis->m_pceLevelsHeader,
                            pThis->m_rpLevelsAddress, IS_HEADER_SIZE,
                            "Levels Header");
}

void CScene__LevelsHeaderReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet isLevels;
	int			nLevels;

	CIndexedSet__ConstructFromRawData(&isLevels,
												 CCacheEntry__GetData(pThis->m_pceLevelsHeader),
												 FALSE);

	nLevels = CIndexedSet__GetBlockCount(&isLevels);

	// request levels index
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__LevelsIndexReceived,
                            &pThis->m_pceLevelsIndex,
                            pThis->m_rpLevelsAddress, IS_INDEX_SIZE(nLevels),
                            "Levels Index");

	CIndexedSet__Destruct(&isLevels);
}

void CScene__LevelsIndexReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CScene__RequestLevel(pThis, pThis->m_nLevel);
}

void CScene__RequestLevel(CScene *pThis, int nLevel)
{
	CIndexedSet isLevels;

	// invalidate pointers
	pThis->m_pceInstances			= NULL;
	pThis->m_pceLevelIndex			= NULL;
	pThis->m_pceGridBounds			= NULL;
	pThis->m_pceGridSectionsIndex = NULL;
	pThis->m_pceCollision			= NULL;

	pThis->m_nInstances = pThis->m_nActiveAnimInstances = 0;
	pThis->m_pPlayer = NULL;

	CIndexedSet__ConstructFromRawData(&isLevels,
												 CCacheEntry__GetData(pThis->m_pceLevelsIndex),
												 FALSE);

	nLevel %= CIndexedSet__GetBlockCount(&isLevels);

	// find address of level
   pThis->m_rpLevelAddress = CIndexedSet__GetROMAddress(&isLevels,
																  		  pThis->m_rpLevelsAddress,
																  		  nLevel);

	CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, NULL, (pfnCACHENOTIFY) CScene__LevelIndexReceived,
                            &pThis->m_pceLevelIndex,
                            pThis->m_rpLevelAddress, IS_INDEX_SIZE(CART_LEVEL_nItems),
                            "Level Index");

	CIndexedSet__Destruct(&isLevels);
}

void CScene__LevelIndexReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet 	isLevel;
	ROMAddress		*rpLevelInfo,
						*rpCollisionAddress,
						*rpSkyTextureSetAddress;
	DWORD				levelInfoSize,
						collisionSize,
						skyTextureSetSize;

	CIndexedSet__ConstructFromRawData(&isLevel,
												 CCacheEntry__GetData(pThis->m_pceLevelIndex),
												 FALSE);

	// find collision address
	rpCollisionAddress = CIndexedSet__GetROMAddressAndSize(&isLevel, pThis->m_rpLevelAddress,
																			 CART_LEVEL_isCollision, &collisionSize);

	// request collision (will be decompressed)
	// (must be received before requesting animated instances)
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, (pfnCACHENOTIFY) CScene__DecompressCollision, (pfnCACHENOTIFY) CScene__CollisionReceived,
                            &pThis->m_pceCollision,
                            rpCollisionAddress, collisionSize,
                            "Collision");


	// find grid bounds address	(must happen before request level info)
	pThis->m_rpGridBoundsAddress = CIndexedSet__GetROMAddressAndSize(&isLevel, pThis->m_rpLevelAddress,
																						  CART_LEVEL_isGridBounds, &pThis->m_GridBoundsSize);

	// find grid sections address (must be done before grid bounds request)
	pThis->m_rpGridSectionsAddress = CIndexedSet__GetROMAddress(&isLevel, pThis->m_rpLevelAddress,
																		  			CART_LEVEL_isGridSections);

	// find level info addres
	rpLevelInfo = CIndexedSet__GetROMAddressAndSize(&isLevel, pThis->m_rpLevelAddress,
																	CART_LEVEL_level, &levelInfoSize);
	// request level info
	CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, NULL, (pfnCACHENOTIFY) CScene__LevelInfoReceived,
									 &pThis->m_pceLevelInfo,
									 rpLevelInfo, levelInfoSize,
									 "Level Info");


	// find sky texture address
	rpSkyTextureSetAddress = CIndexedSet__GetROMAddressAndSize(&isLevel, pThis->m_rpLevelAddress,
																				  CART_LEVEL_isSkyTextureSet, &skyTextureSetSize);
	CTextureLoader__ConstructFromAddressSize(&pThis->m_SkyTextureLoader, rpSkyTextureSetAddress, skyTextureSetSize);
	pThis->m_SkyTextureReady = TRUE;


	CIndexedSet__Destruct(&isLevel);
}


void CScene__SetupRealTimeLight(CScene *pThis)
{
	int			i ;
	CVector3		vDir ;
	float			mag;

	// set up real-time light
	for (i=0; i<3; i++)
	{
		thelight.a.l.colc[i] = thelight.a.l.col[i] = pThis->m_LevelInfo.m_AmbientLight[i];
		thelight.l[0].l.colc[i] = thelight.l[0].l.col[i] = pThis->m_LevelInfo.m_DirectionalLight[i];
		thelight.l[0].l.dir[i] = pThis->m_LevelInfo.m_Direction[i];
	}
#ifdef PLATFORM_PORT
	/* fx_sunlight (turok_fx.h seam 5): the record is render-only; no-op unless this level was latched on */
	turok_sunlight_actor(thelight.a.l.col, thelight.a.l.colc, thelight.l[0].l.col, thelight.l[0].l.colc);
#endif

	vDir.x = pThis->m_LevelInfo.m_Direction[0];
	vDir.y = pThis->m_LevelInfo.m_Direction[1];
	vDir.z = pThis->m_LevelInfo.m_Direction[2];

	mag = CVector3__Magnitude(&vDir);
	if (mag != 0)
	{
		CVector3__MultScaler(&vDir, &vDir, 127/mag);

		pThis->m_LightDirection[0] = (signed short) vDir.x;
		pThis->m_LightDirection[1] = (signed short) vDir.y;
		pThis->m_LightDirection[2] = (signed short) vDir.z;
	}
}


void CScene__LevelInfoReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	void			*pbRomLevel;
	int			i;
	float			lighting;
	int			v;

	pbRomLevel = CCacheEntry__GetData(pThis->m_pceLevelInfo);
	memcpy(&pThis->m_LevelInfo, pbRomLevel, sizeof(CROMLevel));
#ifdef PLATFORM_PORT
	/* CROMLevel.m_GridDistance is the ONLY big-endian (float) field; all others are BYTE/signed char. */
	pThis->m_LevelInfo.m_GridDistance = ORDERBYTES(pThis->m_LevelInfo.m_GridDistance);
#endif

	pThis->m_LevelInfoReceived = TRUE;

	// clear map if player just entered another major level
	if ((pThis->m_LevelInfo.m_bFlags & LEVEL_STORE_MAP) && (pThis->m_nLevel != GetApp()->m_LastSaveMapLevel))
	{
		CScene__ClearAllRegionFlags(pThis);

		GetApp()->m_LastSaveMapLevel = pThis->m_nLevel;
	}

	// pick microcode version
	if (pThis->m_LevelInfo.m_bFlags & LEVEL_LOW_PRECISION)
		microcode_version = MICROCODE_LOW_PRECISION;
	else
		microcode_version = MICROCODE_HIGH_PRECISION;


#ifdef PLATFORM_PORT
	/* fx_sunlight: latch the step for this level from its own light (the census came with the collision) */
	turok_sunlight_level(pThis->m_nLevel, pThis->m_LevelInfo.m_AmbientLight, pThis->m_LevelInfo.m_DirectionalLight,
	                     pThis->m_LevelInfo.m_Direction);
#endif

	// set up real-time light
	CScene__SetupRealTimeLight(pThis) ;

	// build pre-light table
	for (i=0; i<64; i++)
	{
		lighting = i/63.0f;
		v = max(0, min(255, lighting*255));

		light_table_red[i]	= (BYTE) min(255, ( (((int)pThis->m_LevelInfo.m_AmbientLight[0]) << 8)
												 + pThis->m_LevelInfo.m_DirectionalLight[0]*v ) >> 8);
		light_table_green[i]	= (BYTE) min(255, ( (((int)pThis->m_LevelInfo.m_AmbientLight[1]) << 8)
												 + pThis->m_LevelInfo.m_DirectionalLight[1]*v ) >> 8);
		light_table_blue[i]	= (BYTE) min(255, ( (((int)pThis->m_LevelInfo.m_AmbientLight[2]) << 8)
												 + pThis->m_LevelInfo.m_DirectionalLight[2]*v ) >> 8);

/*
		rmonPrintf("r:%d, g:%d, b:%d\n",
				light_table_red[i],
				light_table_green[i],
				light_table_blue[i]);
*/
	}

	// request grid bounds
	CCartCache__RequestBlock(&pThis->m_Cache,
									 pThis, (pfnCACHENOTIFY) CScene__DecompressGridBounds, (pfnCACHENOTIFY) CScene__GridBoundsReceived,
									 &pThis->m_pceGridBounds,
									 pThis->m_rpGridBoundsAddress, pThis->m_GridBoundsSize,
									 "Grid Bounds");

}

void CScene__DecompressCollision(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet			isCollision, isNewCollision;
	CUnindexedSet		usAttributes, usRegions, usCorners, usBlocks,
							usNewRegions, usNewCorners;
	void					*pbRegionAttributes, *pbNewRegionAttributes,
							*pbCorners, *pbNewCorners,
							*pbRegions, *pbNewRegions,
							*pbBlocks, *pbNewBlocks,
							*pbNewCollision;
	DWORD					regionAttributesSize,
							cornersSize,
							blocksSize,
							newRegionsSize;
	int					cRegion, nRegions,
							cCorner, nCorners,
							newSize,
							offset;
	BYTE					*pBytes;
	CROMRegion			*regions;
	CROMCorner			*newCorners;
	CGameRegion			*newRegions;

	if (!CCacheEntry__DecompressTemp(pThis->m_pceCollision))
		return;

	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE);

	pbRegionAttributes = CIndexedSet__GetBlockAndSize(&isCollision, CART_COLLISION_usRegionAttributes, &regionAttributesSize);
	CUnindexedSet__ConstructFromRawData(&usAttributes, pbRegionAttributes, FALSE);

	pbCorners = CIndexedSet__GetBlockAndSize(&isCollision, CART_COLLISION_usCorners, &cornersSize);
	CUnindexedSet__ConstructFromRawData(&usCorners, pbCorners, FALSE);

	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions);
	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE);

	nRegions = CUnindexedSet__GetBlockCount(&usRegions);

	pbBlocks = CIndexedSet__GetBlockAndSize(&isCollision, CART_COLLISION_usBlockBounds, &blocksSize);
	CUnindexedSet__ConstructFromRawData(&usBlocks, pbBlocks, FALSE);

	newRegionsSize = FixAlignment(US_TOTAL_SIZE(sizeof(CGameRegion), nRegions), IS_ALIGNMENT);
	newSize = IS_INDEX_SIZE(4) + regionAttributesSize + cornersSize + newRegionsSize + blocksSize;

	pBytes = CCacheEntry__AllocDataForReplacement(pThis->m_pceCollision, newSize);
	if (pBytes)
	{
		pbNewCollision = pBytes;
		CIndexedSet__ConstructFromRawData(&isNewCollision, pbNewCollision, FALSE);

		offset = IS_INDEX_SIZE(4);
		CIndexedSet__SetBlockCount(&isNewCollision, 0);
		CIndexedSet__SetNextOffset(&isNewCollision, offset);


		pbNewRegionAttributes = pBytes + offset;
		CUnindexedSet__DeinterleaveCopy(&usAttributes, pbNewRegionAttributes, FALSE);
#ifdef PLATFORM_PORT
		/* CROMRegionSet has no decode fn — swap once here. 2 DWORD + 9 float (swap4), m_dwFlags (swap4),
		 * 5 WORD (swap2); the BYTE color/material/sound fields stay raw. */
		{
			CUnindexedSet usNewRS; int nRS, r; CROMRegionSet *rs;
			CUnindexedSet__ConstructFromRawData(&usNewRS, pbNewRegionAttributes, FALSE);	/* skip US header */
			nRS = CUnindexedSet__GetBlockCount(&usNewRS);
			rs = (CROMRegionSet*) CUnindexedSet__GetBasePtr(&usNewRS);
			for (r = 0; r < nRS; r++) {
				rs[r].m_FogStart=ORDERBYTES(rs[r].m_FogStart); rs[r].m_WaterStart=ORDERBYTES(rs[r].m_WaterStart);
				rs[r].m_FarClip=ORDERBYTES(rs[r].m_FarClip); rs[r].m_FieldOfView=ORDERBYTES(rs[r].m_FieldOfView);
				rs[r].m_WaterFarClip=ORDERBYTES(rs[r].m_WaterFarClip); rs[r].m_WaterFieldOfView=ORDERBYTES(rs[r].m_WaterFieldOfView);
				rs[r].m_WaterElevation=ORDERBYTES(rs[r].m_WaterElevation); rs[r].m_SkyElevation=ORDERBYTES(rs[r].m_SkyElevation);
				rs[r].m_SkySpeed=ORDERBYTES(rs[r].m_SkySpeed); rs[r].m_BlendLength=ORDERBYTES(rs[r].m_BlendLength);
				rs[r].m_DeathTimeDelay=ORDERBYTES(rs[r].m_DeathTimeDelay); rs[r].m_dwFlags=ORDERBYTES(rs[r].m_dwFlags);
				rs[r].m_WarpID=ORDERBYTES(rs[r].m_WarpID); rs[r].m_PressurePlateSoundNumber=ORDERBYTES(rs[r].m_PressurePlateSoundNumber);
				rs[r].m_SaveCheckpointID=ORDERBYTES(rs[r].m_SaveCheckpointID); rs[r].m_PressureID=ORDERBYTES(rs[r].m_PressureID);
				rs[r].m_DeathHitPoints=ORDERBYTES(rs[r].m_DeathHitPoints);
			}
		}
#endif

		offset += regionAttributesSize;
		CIndexedSet__SetBlockCount(&isNewCollision, 1);
		CIndexedSet__SetNextOffset(&isNewCollision, offset);


		pbNewCorners = pBytes + offset;
		CUnindexedSet__DeinterleaveCopy(&usCorners, pbNewCorners, FALSE);

		CUnindexedSet__ConstructFromRawData(&usNewCorners, pbNewCorners, FALSE);

		offset += cornersSize;
		CIndexedSet__SetBlockCount(&isNewCollision, 2);
		CIndexedSet__SetNextOffset(&isNewCollision, offset);

		pbNewRegions = pBytes + offset;
		CUnindexedSet__DeinterleaveCopy(&usRegions, pbNewRegions, TRUE);

		CUnindexedSet__ConstructWithAllocatedBlock(&usNewRegions,
															  	 pbNewRegions,				// data ptr
															  	 sizeof(CGameRegion),	// block size
															  	 nRegions,					// block count
															  	 FALSE);						// don't auto delete data

		regions = (CROMRegion*) CUnindexedSet__GetBasePtr(&usRegions);
		newRegions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usNewRegions);
		newCorners = (CROMCorner*) CUnindexedSet__GetBasePtr(&usNewCorners);


		nCorners = CUnindexedSet__GetBlockCount(&usCorners);
		for (cCorner=0; cCorner<nCorners; cCorner++)
			CROMCorner__Decode(&newCorners[cCorner]);


		p_regions = newRegions;
		
		for (cRegion=0; cRegion<nRegions; cRegion++)
		{
			CGameRegion__TakeFromROMRegion(&newRegions[cRegion], &regions[cRegion],
													 newCorners, newRegions, nCorners);
			if (CScene__GetRegionFlag(pThis, cRegion))
				newRegions[cRegion].m_wFlags |= REGFLAG_REGIONENTERED ;
		}

		offset += newRegionsSize;
		CIndexedSet__SetBlockCount(&isNewCollision, 3);
		CIndexedSet__SetNextOffset(&isNewCollision, offset);

		// region block bounds
		pbNewBlocks = pBytes + offset;
		CUnindexedSet__DeinterleaveCopy(&usBlocks, pbNewBlocks, FALSE);
#ifdef PLATFORM_PORT
		/* CROMRegionBlock = { CBoundsRect m_BoundsRect{float MinX,MinZ,MaxX,MaxZ}; DWORD m_nRegions } —
		 * all 5 scalars big-endian, no decode fn. A raw
		 * big-endian m_nRegions overruns regions[] in CGameRegion__FindNextLowerRegion → wild ptr. Swap once. */
		{
			CUnindexedSet usNewBlk; int nBlocks, b; CROMRegionBlock *swb;
			CUnindexedSet__ConstructFromRawData(&usNewBlk, pbNewBlocks, FALSE);	/* blocks start AFTER the US header */
			nBlocks = CUnindexedSet__GetBlockCount(&usNewBlk);
			swb = (CROMRegionBlock*) CUnindexedSet__GetBasePtr(&usNewBlk);
			for (b = 0; b < nBlocks; b++) {
				swb[b].m_nRegions          = ORDERBYTES(swb[b].m_nRegions);
				swb[b].m_BoundsRect.m_MinX = ORDERBYTES(swb[b].m_BoundsRect.m_MinX);
				swb[b].m_BoundsRect.m_MinZ = ORDERBYTES(swb[b].m_BoundsRect.m_MinZ);
				swb[b].m_BoundsRect.m_MaxX = ORDERBYTES(swb[b].m_BoundsRect.m_MaxX);
				swb[b].m_BoundsRect.m_MaxZ = ORDERBYTES(swb[b].m_BoundsRect.m_MaxZ);
			}
		}
#endif

		offset += blocksSize;
		CIndexedSet__SetBlockCount(&isNewCollision, 4);
		CIndexedSet__SetNextOffset(&isNewCollision, offset);


		CIndexedSet__Destruct(&isNewCollision);
		CUnindexedSet__Destruct(&usNewCorners);
		CUnindexedSet__Destruct(&usNewRegions);
	}

	CCacheEntry__DeallocAndReplaceData(pThis->m_pceCollision, pBytes, newSize);

	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usAttributes);
	CUnindexedSet__Destruct(&usRegions);
	CUnindexedSet__Destruct(&usCorners);
	CUnindexedSet__Destruct(&usBlocks);
}

#ifdef PLATFORM_PORT
/* fx_sunlight (turok_fx.h seam 5): how many of this level's regions are in the sun (REGFLAG_SUN, the flag that
 * shows the sun disc). GetDataPtr, not GetData: reading for the renderer must not age the block or move it in the
 * cache's LRU list (game state). */
static void CScene__SunlightCensus(CScene *pThis)
{
	CIndexedSet		isCollision;
	CUnindexedSet	usAttributes, usRegions;
	CROMRegionSet	*regionSets;
	CGameRegion		*regions;
	int				nSets, nRegions, cRegion, nSun = 0;

	if (!pThis->m_pceCollision || !CCacheEntry__GetDataPtr(pThis->m_pceCollision))
	{
		turok_sunlight_regions(0, 0);
		return;
	}
	CIndexedSet__ConstructFromRawData(&isCollision, CCacheEntry__GetDataPtr(pThis->m_pceCollision), FALSE);
	CUnindexedSet__ConstructFromRawData(&usAttributes,
													CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegionAttributes), FALSE);
	CUnindexedSet__ConstructFromRawData(&usRegions, CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions), FALSE);
	nSets = CUnindexedSet__GetBlockCount(&usAttributes);
	regionSets = (CROMRegionSet*) CUnindexedSet__GetBasePtr(&usAttributes);
	nRegions = CUnindexedSet__GetBlockCount(&usRegions);
	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions);
	for (cRegion = 0; cRegion < nRegions; cRegion++)
		if (regions[cRegion].m_nRegionSet < nSets && (regionSets[regions[cRegion].m_nRegionSet].m_dwFlags & REGFLAG_SUN))
			nSun++;
	turok_sunlight_regions(nSun, nRegions);
	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usAttributes);
	CUnindexedSet__Destruct(&usRegions);
}
#endif

void CScene__CollisionReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet		isLevel;
	ROMAddress		*rpInstancesAddress;
	DWORD 			instancesSize;

#ifdef PLATFORM_PORT
	CScene__SunlightCensus(pThis);
#endif

	CIndexedSet__ConstructFromRawData(&isLevel,
												 CCacheEntry__GetData(pThis->m_pceLevelIndex),
												 FALSE);

	// find animated instances address
	rpInstancesAddress = CIndexedSet__GetROMAddressAndSize(&isLevel, pThis->m_rpLevelAddress,
																			 CART_LEVEL_usInstances, &instancesSize);

	// request instances (will be decompressed)
   CCartCache__RequestBlock(&pThis->m_Cache,
                            pThis, (pfnCACHENOTIFY) CScene__DecompressInstances, (pfnCACHENOTIFY) CScene__InstancesReceived,
                            &pThis->m_pceInstances,
                            rpInstancesAddress, instancesSize,
                            "Instances");

	CIndexedSet__Destruct(&isLevel);
}

int CScene__GetRegionIndex(CScene *pThis, CGameRegion *pRegion)
{
	CIndexedSet		isCollision;
	void				*pbRegions;
	CUnindexedSet	usRegions;
	CGameRegion		*regions;
	int				index;

	if (!pRegion)
		return -1;

	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE);

	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions);

	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE);
	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions);

	index = ((DWORD)pRegion - (DWORD)regions)/sizeof(CGameRegion);

	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usRegions);

	return index;
}


CGameRegion* CScene__GetRegionPtr(CScene *pThis, int Index)
{
	CUnindexedSet			usRegions ;
	CIndexedSet				isCollision ;
	void						*pbRegions ;
	CGameRegion				*regions, *IndexRegion ;

	if (!pThis->m_pceCollision)
		return NULL;

	// get base ptr to regions
	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE) ;


	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions) ;

	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE) ;
	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions) ;

	IndexRegion = &regions[Index] ;

	CIndexedSet__Destruct(&isCollision) ;
	CUnindexedSet__Destruct(&usRegions) ;

	return IndexRegion ;
}

void CScene__DecompressInstances(CScene *pThis, CCacheEntry **ppceTarget)
{
	CUnindexedSet			usInstances,
								usGameInstances,
								usRegions,
								usObjectAttributes;
	CIndexedSet				isObjectsIndex,
								isCollision;
	int						newSize,
								cInstance, nInstances,
								nTypeFlag,
								startupAnim, StartupAnimFrame ;
	BOOL						instanceFlag;
	BOOL						access ;
	void						*pNewData,
								*pbRegions;
   CROMObjectInstance   *pROMInstances, *pROMInstance;
   CGameObjectInstance  *pGameInstances, *pGameInstance;
	CGameRegion				*regions;
	CEnemyAttributes		*variations;
	INT32						BossFlags ;


	// must already have been received in order to decompress instances

	if (!CCacheEntry__DecompressTemp(*ppceTarget))
		return;

	// get base ptr to regions
	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE);

	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions);

	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE);
	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions);

	// attatch collection for CGameObjectInstance__Reset()
	CIndexedSet__ConstructFromRawData(&isObjectsIndex,
												 CCacheEntry__GetData(pThis->m_pceObjectsIndex),
												 FALSE);

	// attatch collection to old data
   CUnindexedSet__ConstructFromRawData(&usInstances,
													CCacheEntry__GetData(pThis->m_pceInstances),
													FALSE);

	nInstances = CUnindexedSet__GetBlockCount(&usInstances);

	// allocate block for new data collection
   newSize = US_TOTAL_SIZE(sizeof(CGameObjectInstance), nInstances);

	pNewData = CCacheEntry__AllocDataForReplacement(pThis->m_pceInstances, newSize);
   if (pNewData)
   {
		CUnindexedSet__DeinterleaveCopy(&usInstances, pNewData, TRUE);

		// set up new collection
      CUnindexedSet__ConstructWithAllocatedBlock(&usGameInstances,
                                                 pNewData,                    // data ptr
                                                 sizeof(CGameObjectInstance), // block size
                                                 nInstances,						// block count
                                                 FALSE);                      // don't auto delete data

      // do decompression

      pROMInstances = (CROMObjectInstance*) CUnindexedSet__GetBasePtr(&usInstances);
      pGameInstances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(&usGameInstances);

		CUnindexedSet__ConstructFromRawData(&usObjectAttributes,
														CCacheEntry__GetData(pThis->m_pceObjectAttributes),
														FALSE);

		variations = (CEnemyAttributes*) CUnindexedSet__GetBasePtr(&usObjectAttributes);

		if (pThis->m_WarpFound)
		{
			// use m_WarpPoint to position player

         pROMInstance = &pROMInstances[0];

			pROMInstance->m_nCurrentRegion = pThis->m_WarpPoint.m_nRegion;

#ifdef PLATFORM_PORT
			/* pROMInstances[0] is the player; it is decoded by TakeFromROMObjectInstance, which now
			 * ORDERBYTES m_vPos (component-wise) and m_RotY back to host order. So feed it BIG-ENDIAN
			 * values: m_WarpPoint.m_vPos is already host-order -> re-swap to
			 * big; m_RotY is stored big-endian -> decode locally, normalize, re-encode big. Without
			 * this the player double-swaps to a garbage position -> garbage camera -> world clip-rejects. */
			{
				float realRotY = ORDERBYTES(pThis->m_WarpPoint.m_RotY);   /* big -> host */
				NormalizeRotation(&realRotY);
				pROMInstance->m_RotY = ORDERBYTES((INT16)FLOAT2INT16(
				                          max(-ANGLE_PI, min(ANGLE_PI, realRotY)), ANGLE_PI));  /* host -> big */
				pROMInstance->m_vPos.x = ORDERBYTES(pThis->m_WarpPoint.m_vPos.x);  /* host -> big */
				pROMInstance->m_vPos.y = ORDERBYTES(pThis->m_WarpPoint.m_vPos.y);
				pROMInstance->m_vPos.z = ORDERBYTES(pThis->m_WarpPoint.m_vPos.z);
			}
#else
			NormalizeRotation(&pThis->m_WarpPoint.m_RotY);
			pROMInstance->m_RotY = FLOAT2INT16(max(-ANGLE_PI, min(ANGLE_PI, pThis->m_WarpPoint.m_RotY)), ANGLE_PI);

			pROMInstance->m_vPos = pThis->m_WarpPoint.m_vPos;
#endif
		}

		for (cInstance=0; cInstance<nInstances; cInstance++)
		{
         pROMInstance = &pROMInstances[cInstance];
			pGameInstance = &pGameInstances[cInstance];

			CGameObjectInstance__TakeFromROMObjectInstance(pGameInstance, pROMInstance,
																		  regions, variations);

			nTypeFlag = CGameObjectInstance__TypeFlag(pGameInstance);

			CAIDynamic__SetHealth(&pGameInstance->m_AI,
										 pGameInstance->ah.ih.m_pEA,
										 nTypeFlag);

			// Boss reset?
			BossFlags = GetApp()->m_BossFlags ;
			if ((BossFlags & BOSS_FLAG_RESET_LEVEL) && (GetApp()->m_BossLevel))
				CScene__SetInstanceFlagByIndex(pThis, cInstance, FALSE) ;

			instanceFlag = CScene__GetInstanceFlagByIndex(pThis, cInstance);

			startupAnim = -1;	// use first anim in list by default
			StartupAnimFrame = 0 ;

			switch (nTypeFlag)
			{
				// types that need setting properly
				case AI_OBJECT_DEVICE_DOOR:
					if (instanceFlag)
					{
						startupAnim = AI_ANIM_DOOR_OPEN ;
						pGameInstance->m_AI.m_dwStatusFlags |= (AI_STARTED|AI_DOOROPEN) ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
						pGameInstance->m_AI.m_RetreatTimer = 0 ;
					}
					break ;

				case AI_OBJECT_DEVICE_ACTION:
				case AI_OBJECT_DEVICE_ANIMOFFSCREENACTION:

					// Setup start
					if (instanceFlag)
					{
						// Special cases
						if ((GetApp()->m_BossLevel == MANTIS_BOSS_LEVEL) &&
							 (AI_GetEA(pGameInstance)->m_Id == MANTIS_LEVEL_UP_WALLS_ID))
							CGameObjectInstance__SetGone(pGameInstance) ;
						else				
						{
							startupAnim = AI_ANIM_ACTION_GO ;
							pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED ;
							pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
						}
					}
					break ;

				case AI_OBJECT_DEVICE_EXPTARGET:
					if (instanceFlag)
					{
						startupAnim = AI_ANIM_EXPTARGET_GO ;
						pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED ;
						pGameInstance->m_AI.m_dwStatusFlags |= AI_ALREADY_DEAD ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
					}
					break ;

				// if elevator is set, must be at its extreme
				case AI_OBJECT_DEVICE_ELEVATOR:
				case AI_OBJECT_DEVICE_SPINELEVATOR:
				case AI_OBJECT_DEVICE_FOOTELEVATOR:

					// Set startup
					if (instanceFlag)
					{
						pGameInstance->m_AI.m_dwStatusFlags |= (AI_STARTED | AI_DOOROPEN) ;

						// store original positions
						pGameInstance->m_AI.m_Time2 = pGameInstance->ah.ih.m_vPos.y ;
						pGameInstance->m_AI.m_TeleportTime = CGameRegion__GetGroundHeight(pGameInstance->ah.ih.m_pCurrentRegion, pGameInstance->ah.ih.m_vPos.x, pGameInstance->ah.ih.m_vPos.z) ;

						pGameInstance->m_AI.m_Time1 = 1 ;		// extreme time
					}
					break ;

				case AI_OBJECT_DEVICE_PLATFORM:
					if (instanceFlag)
					{
						pGameInstance->m_AI.m_Time1 = 0 ;
						pGameInstance->m_AI.m_dwStatusFlags |= (AI_STARTED | AI_DOOROPEN) ;
						pGameInstance->m_AI.m_dwStatusFlags &= ~AI_DOORPREOPEN;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;

						// store original positions
						pGameInstance->m_AI.m_Time2 = pGameInstance->ah.ih.m_vPos.y ;
						pGameInstance->m_AI.m_TeleportTime = CGameRegion__GetGroundHeight(pGameInstance->ah.ih.m_pCurrentRegion, pGameInstance->ah.ih.m_vPos.x, pGameInstance->ah.ih.m_vPos.z) ;
					}
					break ;


				case AI_OBJECT_DEVICE_PORTAL:
					access = FALSE ;
					switch (AI_GetEA(pGameInstance)->m_Id)
					{
						case 2:
							if (CTurokMovement.Level2Access >= MAX_KEY2)
								access = TRUE ;
							break ;
						case 3:
							if (CTurokMovement.Level3Access >= MAX_KEY3)
								access = TRUE ;
							break ;
						case 4:
							if (CTurokMovement.Level4Access >= MAX_KEY4)
								access = TRUE ;
							break ;
						case 5:
							if (CTurokMovement.Level5Access >= MAX_KEY5)
								access = TRUE ;
							break ;
						case 6:
							if (CTurokMovement.Level6Access >= MAX_KEY6)
								access = TRUE ;
							break ;
						case 7:
							if (CTurokMovement.Level7Access >= MAX_KEY7)
								access = TRUE ;
							break ;
						case 8:
							if (CTurokMovement.Level8Access >= MAX_KEY8)
								access = TRUE ;
							break ;
					}

					if ((access) || (instanceFlag))
					{
						pGameInstance->m_AI.m_Time1 = 1 ;
						pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
					}
					break ;

				case AI_OBJECT_DEVICE_DRAIN:
					if (instanceFlag)
					{
						pGameInstance->m_AI.m_dwStatusFlags |= (AI_STARTED | AI_DOOROPEN | AI_DOORPREOPEN) ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
					}
					break ;

				case AI_OBJECT_DEVICE_FLOOD:
					if (instanceFlag)
					{
						pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;

						CGameRegion__UnMakeInstantDeath(pGameInstance->ah.ih.m_pCurrentRegion) ;
						CGameRegion__ToWater(pGameInstance->ah.ih.m_pCurrentRegion) ;
					}
					break ;

				case AI_OBJECT_DEVICE_LOCK:
					if (instanceFlag)
					{
						pGameInstance->m_AI.m_dwStatusFlags |= (AI_STARTED | AI_DOOROPEN) ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;

						// store original positions
						pGameInstance->m_AI.m_Time2 = pGameInstance->ah.ih.m_vPos.y ;
						pGameInstance->m_AI.m_TeleportTime = CGameRegion__GetGroundHeight(pGameInstance->ah.ih.m_pCurrentRegion, pGameInstance->ah.ih.m_vPos.x, pGameInstance->ah.ih.m_vPos.z) ;

						pGameInstance->m_AI.m_Time1 = 1 ;		// extreme time
					}
					break ;

				// randomize the humans features
				case AI_OBJECT_CHARACTER_HUMAN1:
					if (instanceFlag)
						CGameObjectInstance__SetGone(pGameInstance);

					CAIDynamic__RandomizeHuman(AI_GetDyn(pGameInstance), AI_GetEA(pGameInstance), pGameInstance) ;
					break ;

				// reset to initial state
				case AI_OBJECT_DEVICE_ARROWTARGET:
				case AI_OBJECT_DEVICE_TIMERACTION:
				case AI_OBJECT_DEVICE_CONSTANTACTION:
				case AI_OBJECT_DEVICE_SPINDOOR:
				case AI_OBJECT_DEVICE_LASER:
				case AI_OBJECT_DEVICE_SPINPLATFORM:
				case AI_OBJECT_DEVICE_DEATHELEVATOR:
				case AI_OBJECT_DEVICE_TREXPLATFORM:
				case AI_OBJECT_DEVICE_COLLAPSINGPLATFORM:
				case AI_OBJECT_DEVICE_GATE:
				case AI_OBJECT_DEVICE_KEYFLOOR:
					break ;

				case AI_OBJECT_DEVICE_CRYSTAL:
					if (BossFlags & BOSS_FLAG_MANTIS_CRYSTAL_STARTED)
					{
						pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED ;
						pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
						pGameInstance->m_AI.m_TeleportTime = 0 ;
						pGameInstance->m_AI.m_Time1 = 0 ;
						pGameInstance->m_AI.m_Time2 = 0 ;

						if (BossFlags & BOSS_FLAG_MANTIS_CRYSTAL_DOWN)
						{
							startupAnim = AI_ANIM_CRYSTAL_SINK ;
							pGameInstance->m_AI.m_dwStatusFlags |= AI_DOOROPEN;
							pGameInstance->m_AI.m_TeleportTime = 0 ;

						}
						else
						{
							startupAnim = AI_ANIM_CRYSTAL_RISE ;
							pGameInstance->m_AI.m_dwStatusFlags |= AI_DOOROPEN;
							pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
							pGameInstance->m_AI.m_TeleportTime = 0 ;

						}
					}
					break ;

				case AI_OBJECT_DEVICE_WALL:

					// There?
					if (instanceFlag)
						CGameObjectInstance__SetGone(pGameInstance) ;
					break ;

				case AI_OBJECT_DEVICE_STATUE:

					if (BossFlags & BOSS_FLAG_MANTIS_CACOON_OPEN)
						CGameObjectInstance__SetGone(pGameInstance) ;
					break ;

				// Boss status may need to be restored
				case AI_OBJECT_CHARACTER_MANTIS_BOSS:
				case AI_OBJECT_CHARACTER_TREX_BOSS:
				case AI_OBJECT_CHARACTER_CAMPAIGNER_BOSS:
				case AI_OBJECT_CHARACTER_LONGHUNTER_BOSS:
				case AI_OBJECT_CHARACTER_HUMVEE_BOSS:

					// Start bosses on saved frames
					if (CBossesStatus__BossWasSaved(&GetApp()->m_BossesStatus, pGameInstance))
					{
						startupAnim = CBossesStatus__BossWasSaved(&GetApp()->m_BossesStatus, pGameInstance)->m_Anim ;
						StartupAnimFrame = CBossesStatus__BossWasSaved(&GetApp()->m_BossesStatus, pGameInstance)->m_CurrentAnimFrame ;
						CBossesStatus__RestoreBossStatus(&GetApp()->m_BossesStatus, pGameInstance) ;
					}	
					break ;

				case AI_OBJECT_DEVICE_FADEINFADEOUT:

					switch(AI_GetEA(pGameInstance)->m_Id)
					{
						case LONGHUNT_LEVEL_FORCEFIELD_ID:
							if (!(GetApp()->m_BossFlags & BOSS_FLAG_LONGHUNTER_FORCEFIELD_GONE))
							{	
								pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED | AI_DOOROPEN ;
								pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
								CGameObjectInstance__SetNotGone(pGameInstance) ;
							}
							break ;

						case LONGHUNT_LEVEL_WATER1_ID:
						case LONGHUNT_LEVEL_WATER2_ID:
						case LONGHUNT_LEVEL_WATER3_ID:
						case LONGHUNT_LEVEL_WATER4_ID:
							if (GetApp()->m_BossFlags & BOSS_FLAG_LONGHUNTER_DEAD)
							{
								pGameInstance->m_AI.m_dwStatusFlags |= AI_STARTED | AI_DOOROPEN ;
								pGameInstance->m_AI.m_dwStatusFlags2 |= AI_IGNORESOUNDEVENTS ;
								CGameObjectInstance__SetNotGone(pGameInstance) ;
							}
							break ;
					}

					break ;

				case AI_OBJECT_CINEMA_TUROK_ARROW:
					switch(GetApp()->m_WarpID)
					{
						case INTRO_ZOOM_TO_LOGO_WARP_ID:
							startupAnim = AI_ANIM_WEAPON_FIRE1 ;
							break ;

						default:
							startupAnim = AI_ANIM_WEAPON_IDLE ;
							break ;
					}
					break ;

				case AI_OBJECT_CHARACTER_PLAYER:
					switch(GetApp()->m_WarpID)
					{
						case INTRO_TUROK_DRAWING_BOW_WARP_ID:
							startupAnim = AI_ANIM_EXTRA1 ;
							break ;
					}
					break ;

				// non device animated instances
				default:
					if (instanceFlag)
						CGameObjectInstance__SetGone(pGameInstance);
					break;
			}

			CGameObjectInstance__Reset(pGameInstance,
												&isObjectsIndex, pThis->m_rpObjectsAddress,
												startupAnim);

			// Anim not starting on frame 0?
			if (StartupAnimFrame)
			{
				pGameInstance->m_asCurrent.m_cFrame = StartupAnimFrame ;
				CGameObjectInstance__SetAnimNotChanged(pGameInstance) ;
				CGameObjectInstance__SetNotBlending(pGameInstance) ;
				pGameInstance->m_asCurrent.m_cFrame = StartupAnimFrame ;
			}
		}

      CUnindexedSet__Destruct(&usGameInstances);
		CUnindexedSet__Destruct(&usObjectAttributes);
   }

	CCacheEntry__DeallocAndReplaceData(pThis->m_pceInstances, pNewData, newSize);

	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usRegions);
	CIndexedSet__Destruct(&isObjectsIndex);
	CUnindexedSet__Destruct(&usInstances);


	GetApp()->m_BossFlags &= ~BOSS_FLAG_RESET_LEVEL ;
}

void CScene__InstancesReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CUnindexedSet			usInstances;
	CGameObjectInstance	*instances;

	CUnindexedSet__ConstructFromRawData(&usInstances,
													CCacheEntry__GetData(pThis->m_pceInstances),
													FALSE);

	// animated instances
   instances	= (CGameObjectInstance*) CUnindexedSet__GetBasePtr(&usInstances);

	pThis->m_pPlayer = &instances[0];

	CUnindexedSet__Destruct(&usInstances);
}

// change to binary search after these are stored in order!
int CScene__LookupObjectType(CScene *pThis, int nType)
{
	CUnindexedSet	usObjectTypes;
	WORD				*objectTypes;
	WORD				wType;
	int				cObj, nObjs,
						foundObject;

	CUnindexedSet__ConstructFromRawData(&usObjectTypes,
													CCacheEntry__GetData(pThis->m_pceObjectTypes),
													FALSE);

	objectTypes = (WORD*) CUnindexedSet__GetBasePtr(&usObjectTypes);
	nObjs = CUnindexedSet__GetBlockCount(&usObjectTypes);

	wType = (WORD) nType;
	foundObject = -1;

	for (cObj=0; cObj<nObjs; cObj++)
	{
		/* PORT: the Object Types block is a big-endian WORD array, consumed RAW here; on a little-
		 * endian host objectTypes[cObj] is byte-swapped, so the lookup (e.g. the player's weapon
		 * model type 100=knife) never matches -> CScene__LoadObjectModelType bails -> the player keeps
		 * the full BODY model (anim 0) instead of the first-person WEAPON model. ORDERBYTES is identity
		 * off-PLATFORM_PORT. */
		if (ORDERBYTES(objectTypes[cObj]) == wType)
		{
			foundObject = cObj;
			break;
		}
	}

	CUnindexedSet__Destruct(&usObjectTypes);

	return foundObject;
}

int CScene__GetObjectTypeFlag(CScene *pThis, int nObjType)
{
	CUnindexedSet	usObjectTypes;
	WORD				*objectTypes;

	CUnindexedSet__ConstructFromRawData(&usObjectTypes,
													CCacheEntry__GetData(pThis->m_pceObjectTypes),
													FALSE);

	objectTypes = (WORD*) CUnindexedSet__GetBasePtr(&usObjectTypes);

	CUnindexedSet__Destruct(&usObjectTypes);

	/* PORT: the Object Types block is a big-endian WORD array consumed RAW; on a little-endian host
	 * the reverse lookup (object index -> logical type) for simple/static instances returns a byte-
	 * swapped type, so AI_IsPickup() fails -> SIMPLE_FLAG_VISIBLE is never set ->
	 * item PICKUPS never draw. (Sibling of the LookupObjectType fix.) ORDERBYTES = identity off-port. */
	return ORDERBYTES(objectTypes[nObjType]);
}

void CScene__LoadObjectModelType(CScene *pThis, CGameObjectInstance *pInstance,
											int nObjectType, int nAnimType)
{
	int				nObject;
	CIndexedSet		isObjectsIndex;

	if (!cache_is_valid)
		return;

	// No model swapping on player when in cinema mode (unless player object is required)
	if (	 (CEngineApp__GetPlayer(GetApp()) == pInstance) 
 		 && (CCamera__InCinemaMode(&GetApp()->m_Camera)) 
		 && (nObjectType != AI_OBJECT_CHARACTER_PLAYER) )
		return ;

	if (pInstance->m_nTypeFlag == nObjectType)
		return;

	if ((pThis->m_pceObjectsIndex) && (pThis->m_pceObjectTypes) && (pThis->m_rpObjectsAddress))
	{
		nObject = CScene__LookupObjectType(pThis, nObjectType);
		if (nObject != -1)
		{
			pInstance->ah.ih.m_nObjType = nObject;
			pInstance->m_nTypeFlag = nObjectType;

			CIndexedSet__ConstructFromRawData(&isObjectsIndex,
														 CCacheEntry__GetData(pThis->m_pceObjectsIndex),
														 FALSE);

			// make sure it doesn't start with a higher animation than the object has
			// load object data
			CGameObjectInstance__Reset(pInstance,
												&isObjectsIndex, pThis->m_rpObjectsAddress,
												nAnimType);

			CIndexedSet__Destruct(&isObjectsIndex);
		}
	}
}

void CScene__DecompressGridBounds(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet			isGridBounds,
							isNewGridBounds;
	void					*pbMinXs, *pbMaxXs,
							*pbMinZs, *pbMaxZs,
							*pbBounds,
							*pbNewGridBounds,
							*pbNewMinXs, *pbNewMaxXs,
							*pbNewMinZs, *pbNewMaxZs,
							*pbNewBounds;
	DWORD					minXSize, maxXSize,
							minZSize, maxZSize;
	CUnindexedSet		usBounds,
							usNewBounds;
	int					cBound, nBounds,
							newBoundsSize,
							newSize,
							offset;
	CROMGridBounds		*romGridBounds;
	CGameGridBounds	*gameGridBounds;
	BYTE					*pBytes;

	if (!CCacheEntry__DecompressTemp(*ppceTarget))
		return;

	// attatch collection to old data
	CIndexedSet__ConstructFromRawData(&isGridBounds,
												 CCacheEntry__GetData(pThis->m_pceGridBounds),
												 FALSE);

	pbMinXs = CIndexedSet__GetBlockAndSize(&isGridBounds, CART_GRIDBOUNDS_usMinXs, &minXSize);
	pbMaxXs = CIndexedSet__GetBlockAndSize(&isGridBounds, CART_GRIDBOUNDS_usMaxXs, &maxXSize);
	pbMinZs = CIndexedSet__GetBlockAndSize(&isGridBounds, CART_GRIDBOUNDS_usMinZs, &minZSize);
	pbMaxZs = CIndexedSet__GetBlockAndSize(&isGridBounds, CART_GRIDBOUNDS_usMaxZs, &maxZSize);

	pbBounds = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usBounds);
	CUnindexedSet__ConstructFromRawData(&usBounds, pbBounds, FALSE);

	nBounds = CUnindexedSet__GetBlockCount(&usBounds);

	newBoundsSize = FixAlignment(US_TOTAL_SIZE(sizeof(CGameGridBounds), nBounds), IS_ALIGNMENT);

	newSize = IS_INDEX_SIZE(5) + minXSize + maxXSize + minZSize + maxZSize + newBoundsSize;

	pBytes = CCacheEntry__AllocDataForReplacement(pThis->m_pceGridBounds, newSize);
	if (pBytes)
	{
		pbNewGridBounds = pBytes;
		CIndexedSet__ConstructFromRawData(&isNewGridBounds, pbNewGridBounds, FALSE);

		offset = IS_INDEX_SIZE(5);
		CIndexedSet__SetBlockCount(&isNewGridBounds, 0);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);


		pbNewMinXs = pBytes + offset;
		memcpy(pbNewMinXs, pbMinXs, minXSize);
#ifdef PLATFORM_PORT
		/* swap only the float DATA (after the US header); the big-endian header count stays for GetBlockCount */
		{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewMinXs,FALSE);
		  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
		  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }
#endif

		offset += minXSize;
		CIndexedSet__SetBlockCount(&isNewGridBounds, 1);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);


		pbNewMaxXs = pBytes + offset;
		memcpy(pbNewMaxXs, pbMaxXs, maxXSize);
#ifdef PLATFORM_PORT
		{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewMaxXs,FALSE);
		  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
		  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }
#endif

		offset += maxXSize;
		CIndexedSet__SetBlockCount(&isNewGridBounds, 2);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);


		pbNewMinZs = pBytes + offset;
		memcpy(pbNewMinZs, pbMinZs, minZSize);
#ifdef PLATFORM_PORT
		{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewMinZs,FALSE);
		  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
		  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }
#endif

		offset += minZSize;
		CIndexedSet__SetBlockCount(&isNewGridBounds, 3);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);


		pbNewMaxZs = pBytes + offset;
		memcpy(pbNewMaxZs, pbMaxZs, minZSize);
#ifdef PLATFORM_PORT
		{ CUnindexedSet _us; int _n,_i; DWORD *_d; CUnindexedSet__ConstructFromRawData(&_us,pbNewMaxZs,FALSE);
		  _n=CUnindexedSet__GetBlockCount(&_us); _d=(DWORD*)CUnindexedSet__GetBasePtr(&_us);
		  for(_i=0;_i<_n;_i++) _d[_i]=ORDERBYTES(_d[_i]); }
#endif

		offset += maxZSize;
		CIndexedSet__SetBlockCount(&isNewGridBounds, 4);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);


		pbNewBounds = pBytes + offset;
		CUnindexedSet__ConstructWithAllocatedBlock(&usNewBounds,
																 pbNewBounds,					// data ptr
                                                 sizeof(CGameGridBounds),	// block size
                                                 nBounds,						// block count
                                                 FALSE);                   // don't auto delete data

		romGridBounds = (CROMGridBounds*) CUnindexedSet__GetBasePtr(&usBounds);
		gameGridBounds = (CGameGridBounds*) CUnindexedSet__GetBasePtr(&usNewBounds);

		for (cBound=0; cBound<nBounds; cBound++)
			CGameGridBounds__TakeFromROMGridBounds(&gameGridBounds[cBound], &romGridBounds[cBound]);

		offset += newBoundsSize;
		CIndexedSet__SetBlockCount(&isNewGridBounds, 5);
		CIndexedSet__SetNextOffset(&isNewGridBounds, offset);

		CIndexedSet__Destruct(&isNewGridBounds);
		CUnindexedSet__Destruct(&usNewBounds);
	}

	CCacheEntry__DeallocAndReplaceData(pThis->m_pceGridBounds, pBytes, newSize);

	CUnindexedSet__Destruct(&usBounds);
	CIndexedSet__Destruct(&isGridBounds);
}

void CScene__GridBoundsReceived(CScene *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet		isGridBounds;
	void				*pbBounds;
	CUnindexedSet	usBounds;
	int				nGridSections;

	CIndexedSet__ConstructFromRawData(&isGridBounds,
												 CCacheEntry__GetData(pThis->m_pceGridBounds),
												 FALSE);

	pbBounds = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usBounds);
	CUnindexedSet__ConstructFromRawData(&usBounds, pbBounds, FALSE);

	nGridSections = CUnindexedSet__GetBlockCount(&usBounds);


	// request grid sections index
	// the number of entries is known from grid bounds
   CCartCache__RequestBlock(&pThis->m_Cache,
                            NULL, NULL, NULL,
                            &pThis->m_pceGridSectionsIndex,
                            pThis->m_rpGridSectionsAddress, IS_INDEX_SIZE(nGridSections),
                            "Grid Sections Index");

	CIndexedSet__Destruct(&isGridBounds);
	CUnindexedSet__Destruct(&usBounds);
}

void CScene__DecompressGridSection(CScene *pThis, CCacheEntry **ppceTarget)
{
	CCacheEntry				*pceGridSection;
	CIndexedSet				isCollision,
								isObjectsIndex,
								isGridSection,
								isNewGridSection;
	void						*pbEStaticInstances,
								*pbStaticInstances,
								*pbSimpleInstances,
								*pbNewGridSection,
								*pbNewStaticInstances,
								*pbNewSimpleInstances,
								*pbRegions;
	CUnindexedSet			usEStaticInstances,
								usStaticInstances,
								usSimpleInstances,
								usNewStaticInstances,
								usNewSimpleInstances,
								usObjectAttributes,
								usRegions;
	BYTE						*pBytes;
	int						//nGridSection,
								cEStatic, nEStatics,
								cStatic, nStatics,
								cSimple, nSimples,
								newStaticSize, newSimpleSize,
								newSize,
								offset;
   CROMEfficientStaticInstance	*romEStaticInstances;
   CROMStaticInstance   *romStaticInstances;
   CGameStaticInstance  *gameStaticInstances;
   CROMSimpleInstance   *romSimpleInstances;
   CGameSimpleInstance  *gameSimpleInstances;
	CGameRegion				*regions;
	CEnemyAttributes		*variations;
	ROMAddress				*rpObjectAddress;

	if (!CCacheEntry__DecompressTemp(*ppceTarget))
		return;

	pceGridSection = *ppceTarget;

	// attatch collection to old data
   CIndexedSet__ConstructFromRawData(&isGridSection,
												 CCacheEntry__GetData(pceGridSection),
												 FALSE);

	// empty grid sections have zero entries
	if (!CIndexedSet__GetBlockCount(&isGridSection))
	{
		CIndexedSet__Destruct(&isGridSection);
		return;
	}

	pbEStaticInstances = CIndexedSet__GetBlock(&isGridSection, CART_GRIDSECTION_usEStaticInstances);
	CUnindexedSet__ConstructFromRawData(&usEStaticInstances, pbEStaticInstances, FALSE);
	nEStatics = CUnindexedSet__GetBlockCount(&usEStaticInstances);

	pbStaticInstances = CIndexedSet__GetBlock(&isGridSection, CART_GRIDSECTION_usStaticInstances);
	CUnindexedSet__ConstructFromRawData(&usStaticInstances, pbStaticInstances, FALSE);
	nStatics = CUnindexedSet__GetBlockCount(&usStaticInstances);

	newStaticSize = FixAlignment(US_TOTAL_SIZE(sizeof(CGameStaticInstance), nEStatics + nStatics), IS_ALIGNMENT);

	pbSimpleInstances = CIndexedSet__GetBlock(&isGridSection, CART_GRIDSECTION_usSimpleInstances);
	CUnindexedSet__ConstructFromRawData(&usSimpleInstances, pbSimpleInstances, FALSE);
	nSimples = CUnindexedSet__GetBlockCount(&usSimpleInstances);

	newSimpleSize = FixAlignment(US_TOTAL_SIZE(sizeof(CGameSimpleInstance), nSimples), IS_ALIGNMENT);

	newSize = IS_INDEX_SIZE(2) + newStaticSize + newSimpleSize;

	pBytes = CCacheEntry__AllocDataForReplacement(pThis->m_pceCollision, newSize);
	if (pBytes)
	{
		pbNewGridSection = pBytes;
		CIndexedSet__ConstructFromRawData(&isNewGridSection, pbNewGridSection, FALSE);

		offset = IS_INDEX_SIZE(2);
		CIndexedSet__SetBlockCount(&isNewGridSection, 0);
		CIndexedSet__SetNextOffset(&isNewGridSection, offset);

		pbNewStaticInstances = pBytes + offset;

		CUnindexedSet__DeinterleaveCopy(&usEStaticInstances, pbNewStaticInstances, TRUE);

		CUnindexedSet__DeinterleaveCopy(&usStaticInstances, pbNewStaticInstances, TRUE);


		CUnindexedSet__ConstructWithAllocatedBlock(&usNewStaticInstances,
																 pbNewStaticInstances,				// data ptr
																 sizeof(CGameStaticInstance),		// block size
																 nEStatics + nStatics,				// block count
																 FALSE);									// don't auto delete data

		romEStaticInstances = (CROMEfficientStaticInstance*) CUnindexedSet__GetBasePtr(&usEStaticInstances);
		romStaticInstances = (CROMStaticInstance*) CUnindexedSet__GetBasePtr(&usStaticInstances);
		gameStaticInstances = (CGameStaticInstance*) CUnindexedSet__GetBasePtr(&usNewStaticInstances);


		CIndexedSet__ConstructFromRawData(&isCollision,
													 CCacheEntry__GetData(pThis->m_pceCollision),
													 FALSE);

		pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions);

		CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE);
		regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions);


		CIndexedSet__ConstructFromRawData(&isObjectsIndex,
													 CCacheEntry__GetData(pThis->m_pceObjectsIndex),
													 FALSE);


		CUnindexedSet__ConstructFromRawData(&usObjectAttributes,
														CCacheEntry__GetData(pThis->m_pceObjectAttributes),
														FALSE);
		variations = (CEnemyAttributes*) CUnindexedSet__GetBasePtr(&usObjectAttributes);

		// efficient static instances
		for (cEStatic=0; cEStatic<nEStatics; cEStatic++)
		{
			// find object address
			rpObjectAddress = CIndexedSet__GetROMAddress(&isObjectsIndex,
																		pThis->m_rpObjectsAddress,
																		ORDERBYTES(romEStaticInstances[cEStatic].m_nObjType));	/* PORT: big-endian WORD index */

			CGameStaticInstance__TakeFromROMEfficientStaticInstance(&gameStaticInstances[cEStatic],
																					  &romEStaticInstances[cEStatic],
																					  rpObjectAddress,
																					  regions, variations,
																					  pThis->m_LevelInfo.m_GridDistance);
		}

		// static instances
		for (cStatic=0; cStatic<nStatics; cStatic++)
		{
			// find object address
			rpObjectAddress = CIndexedSet__GetROMAddress(&isObjectsIndex,
																		pThis->m_rpObjectsAddress,
																		ORDERBYTES(romStaticInstances[cStatic].m_nObjType));	/* PORT: big-endian WORD index */

			CGameStaticInstance__TakeFromROMStaticInstance(&gameStaticInstances[cStatic + nEStatics],
																		  &romStaticInstances[cStatic],
																		  rpObjectAddress,
																		  regions, variations);
		}

		offset += newStaticSize;
		CIndexedSet__SetBlockCount(&isNewGridSection, 1);
		CIndexedSet__SetNextOffset(&isNewGridSection, offset);

		pbNewSimpleInstances = pBytes + offset;

		CUnindexedSet__DeinterleaveCopy(&usSimpleInstances, pbNewSimpleInstances, TRUE);


		CUnindexedSet__ConstructWithAllocatedBlock(&usNewSimpleInstances,
																 pbNewSimpleInstances,				// data ptr
																 sizeof(CGameSimpleInstance),		// block size
																 nSimples,								// block count
																 FALSE);									// don't auto delete data

		romSimpleInstances = (CROMSimpleInstance*) CUnindexedSet__GetBasePtr(&usSimpleInstances);
		gameSimpleInstances = (CGameSimpleInstance*) CUnindexedSet__GetBasePtr(&usNewSimpleInstances);

		// simple instances
		for (cSimple=0; cSimple<nSimples; cSimple++)
		{
			// find object address
			rpObjectAddress = CIndexedSet__GetROMAddress(&isObjectsIndex,
																		pThis->m_rpObjectsAddress,
																		ORDERBYTES(romSimpleInstances[cSimple].m_nObjType));	/* PORT: big-endian WORD index */

			CGameSimpleInstance__TakeFromROMSimpleInstance(&gameSimpleInstances[cSimple],
																		  &romSimpleInstances[cSimple],
																		  rpObjectAddress,
																		  regions, variations);
			{ BOOL _pf = CScene__GetPickupFlag(pThis, &gameSimpleInstances[cSimple]);
			  if (_pf)
				gameSimpleInstances[cSimple].m_wFlags |= SIMPLE_FLAG_GONE; }
		}

		offset += newSimpleSize;
		CIndexedSet__SetBlockCount(&isNewGridSection, 2);
		CIndexedSet__SetNextOffset(&isNewGridSection, offset);


		CUnindexedSet__Destruct(&usNewStaticInstances);
      CUnindexedSet__Destruct(&usNewSimpleInstances);
		CUnindexedSet__Destruct(&usObjectAttributes);
		CIndexedSet__Destruct(&isCollision);
		CUnindexedSet__Destruct(&usRegions);
		CIndexedSet__Destruct(&isObjectsIndex);
		CIndexedSet__Destruct(&isNewGridSection);
	}

	CCacheEntry__DeallocAndReplaceData(pceGridSection, pBytes, newSize);

	CIndexedSet__Destruct(&isGridSection);
	CUnindexedSet__Destruct(&usStaticInstances);
	CUnindexedSet__Destruct(&usSimpleInstances);
}

#ifdef PLATFORM_PORT
/* ==== #02 collision-list residency snapshot =============================================
 * On a render-only present (g_turok_logic_tick == 0 && game_frame_number != 0) the old code
 * rebuilt the collision / active-anim / static-event lists with the previous tick's anim rect
 * and then threw the rebuilt lists away, restoring the tick's lists. The only real effect of
 * that discarded rebuild was the CCartCache__RequestBlock it issued for every grid section
 * overlapping the tick's anim rect (aging / refreshing those cache entries so the sections the
 * tick's lists point into stay resident). Here we record, on the tick that built the lists, the
 * ordered set of grid sections the build requested (bounds, index, cache entry, data pointer).
 * On an intervening render-only present we replay exactly those requests (same order, same
 * arguments, same notify, same NULL-before-request) so the cache aging is identical, then verify
 * every section is still resident at the SAME entry and SAME data pointer. If so the tick's
 * lists are still valid and we keep them (zero list builds, zero array save/restores). If any
 * section moved we fall back to the original rebuild+restore path. */

typedef struct CollGridSnap_t
{
	CGameGridBounds	*pBounds;   /* the grid bounds the builder requested */
	int					index;      /* its section index into the grid sections index */
	CCacheEntry		*entry;     /* cache entry the build got back (NULL => not resident) */
	void				*data;      /* CCacheEntry__GetData(entry) at build time */
} CollGridSnap;

#define COLLGRID_SNAP_MAX 192   /* GetGridSections is uncapped since #09 (17x8 = 136 cells exists); bigger results still invalidate the snapshot and take the rebuild path */

static CScene			*s_collSnapScene = NULL;
static CollGridSnap		s_collSnap[COLLGRID_SNAP_MAX];
static int				s_collSnapCount = 0;
static int				s_collSnapValid = 0;
static CBoundsRect		s_collSnapRect;

/* Record the grid sections the tick's build just requested. pRect is the anim rect the build
 * used. Invalidates the snapshot (so the old path runs) if the grid directory is unavailable,
 * the count would exceed capacity, or any requested section came back non-resident. */
static void coll_snap_record(CScene *pThis, CBoundsRect *pRect)
{
	CGameGridBounds	**pGridBounds;
	int				*indices, nGrids, c;

	s_collSnapValid = 0;
	s_collSnapCount = 0;
	s_collSnapScene = NULL;

	if (!pThis->m_pceGridBounds || !pThis->m_pceGridSectionsIndex)
		return;   /* grid directory unavailable -> old path */

	CScene__GetGridSections(pThis, pRect, &pGridBounds, &indices, &nGrids);

	if (nGrids > COLLGRID_SNAP_MAX)
		return;   /* would truncate -> invalidate, old path */

	for (c = 0; c < nGrids; c++)
	{
		s_collSnap[c].pBounds = pGridBounds[c];
		s_collSnap[c].index   = indices[c];
		s_collSnap[c].entry   = pGridBounds[c]->m_pceGridSection;
		s_collSnap[c].data    = s_collSnap[c].entry ? CCacheEntry__GetData(s_collSnap[c].entry) : NULL;
		if (!s_collSnap[c].entry)
			return;   /* a requested section was not resident at build time -> old path */
	}

	s_collSnapCount = nGrids;
	s_collSnapScene = pThis;
	s_collSnapRect  = *pRect;
	s_collSnapValid = 1;
}

/* Replay the tick's grid-section requests (identical aging) and verify residency. Returns 1 if
 * the tick's lists are still valid (keep them), 0 if anything moved (caller runs the old path). */
static int coll_snap_replay(CScene *pThis)
{
	CGameGridBounds	**pGridBounds;
	int				*indices, nGrids, c;
	CIndexedSet		isGridSections;
	ROMAddress		*rpAddr;
	DWORD			size;
	int				ok = 1;

	if (!s_collSnapValid || s_collSnapScene != pThis)
		return 0;
	if (!pThis->m_pceGridBounds || !pThis->m_pceGridSectionsIndex)
		return 0;

	CScene__GetGridSections(pThis, &s_collSnapRect, &pGridBounds, &indices, &nGrids);
	if (nGrids != s_collSnapCount)
		return 0;   /* grid directory changed -> old path */

	CIndexedSet__ConstructFromRawData(&isGridSections,
			CCacheEntry__GetData(pThis->m_pceGridSectionsIndex), FALSE);

	for (c = 0; c < nGrids; c++)
	{
		if (indices[c] != s_collSnap[c].index)
			{ ok = 0; break; }   /* order/contents changed -> old path */

		rpAddr = CIndexedSet__GetROMAddressAndSize(&isGridSections,
					pThis->m_rpGridSectionsAddress, indices[c], &size);

		/* exactly what CScene__BuildInstanceCollisionList does for this section */
		pGridBounds[c]->m_pceGridSection = NULL;
		CCartCache__RequestBlock(&pThis->m_Cache,
				pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
				&pGridBounds[c]->m_pceGridSection, rpAddr, size, "Grid Section");

		if (pGridBounds[c]->m_pceGridSection != s_collSnap[c].entry)
			{ ok = 0; break; }   /* relocated -> old path */
		if (CCacheEntry__GetData(pGridBounds[c]->m_pceGridSection) != s_collSnap[c].data)
			{ ok = 0; break; }   /* data relocated -> old path */
	}

	CIndexedSet__Destruct(&isGridSections);
	return ok;
}

#endif /* PLATFORM_PORT */

#ifdef SCENE_HOST_DIAG
/* FAR VISIBILITY CENSUS (TUROK_FARVIS_CENSUS=1, host only; tools/farvis_monotonic.py). After the frame is built,
 * every static, simple and actor the far visibility policy says is in view (inside the visual frustum, short of full fog,
 * active, and in a state that draws: CEngineApp__FarVisibleBounds / FarVisibleCorners / FarFoggedOut) is listed with its distance and whether anything drew it this frame (FARVIS_MARK at the draw sites: 1), or a far draw is waiting
 * for its blocks (FARVIS_PENDING: 2, the far store builds one a frame). The test drives the
 * camera along a line (TUROK_FARVIS_PATH) and fails on an object that drew, stopped drawing while still in view and
 * nearer, and drew again: the mid-distance vanish, whatever the object's class. */
#define FARVIS_MARKS	8192	/* open-addressed set of the instances drawn this frame */
static struct { const void *p; DWORD frame; int how; } s_fvMark[FARVIS_MARKS];
static int s_fvOn = -1;
static float s_fvFarTranspCut[2] = { -1.0f, -1.0f };	/* the keys from which the far budget left far translucent statics / simples out this frame, -1 none */
static int scene_env_on(TurokEnvId id);

static int CScene__FarVisOn(void)
{
	if (s_fvOn < 0)
		s_fvOn = scene_env_on(TENV_FARVIS_CENSUS);
	return s_fvOn;
}

void CScene__FarVisMark(const void *pInst, int how)
{
	unsigned	h;
	int			k;

	if (!CScene__FarVisOn())
		return;
	h = ((unsigned) (size_t) pInst >> 3) * 2654435761u;
	for (k=0; k<FARVIS_MARKS; k++, h++)
	{
		h &= FARVIS_MARKS-1;
		if (s_fvMark[h].frame != frame_number)
		{
			s_fvMark[h].p = pInst;
			s_fvMark[h].frame = frame_number;
			s_fvMark[h].how = how;
			return;
		}
		if (s_fvMark[h].p == pInst)
		{
			if (how == 1)
				s_fvMark[h].how = 1;	/* drew wins over waiting */
			return;
		}
	}
}

static int CScene__FarVisMarked(const void *pInst)
{
	unsigned	h = ((unsigned) (size_t) pInst >> 3) * 2654435761u;
	int			k;

	for (k=0; k<FARVIS_MARKS; k++, h++)
	{
		h &= FARVIS_MARKS-1;
		if (s_fvMark[h].frame != frame_number)
			return 0;
		if (s_fvMark[h].p == pInst)
			return s_fvMark[h].how;
	}
	return 0;
}

/* distance: from the eye to the bounds center (statics, simples: the far translucent list's key), or across XZ to the
 * position */
static void CScene__FarVisEntry(char kind, int ot, CVector3 *pC, int drawn)
{
	extern int fprintf(void *, const char *, ...); extern void *stderr; extern float sqrtf(float);
	CVector3	*pE = &GetApp()->m_vTCorners[0];
	float		dx = pC->x - pE->x, dy = (kind == 'A' || kind == 'B') ? 0.0f : pC->y - pE->y, dz = pC->z - pE->z;

	fprintf(stderr, " %c%d@%d,%d,%d:%d:%d", kind, ot, (int) pC->x, (int) pC->y, (int) pC->z,
			(int) sqrtf(dx*dx + dy*dy + dz*dz), drawn);
}

static void CScene__FarVisCensus(CScene *pThis, CUnindexedSet *pusInstances)
{
	extern int fprintf(void *, const char *, ...); extern void *stderr; extern float sqrtf(float);
	CEngineApp				*pApp = GetApp();
	CGameGridBounds			**pGrids;
	CIndexedSet				isGridSections, isGridSection;
	CUnindexedSet			us;
	CGameStaticInstance		*pStat;
	CGameSimpleInstance		*pSimp;
	CGameObjectInstance		*pInst;
	ROMAddress				*rp;
	DWORD					size;
	CVector3				vC, vCorners[8];
	int						*indices, nGrids, cGrid, c, n;
	float					r, h;

	if (!CScene__FarVisOn() || !CEngineApp__FarBand() || CCamera__InCinemaMode(&pApp->m_Camera))
		return;
	/* the budgets' cuts (nearest first: what they left out is at or past these distances), -1 when nothing was left out */
	{
		float	*cut = s_fvFarTranspCut;

		fprintf(stderr, "[farvis] f%u far=%d vfar=%d eye=%d,%d,%d tstaticcut=%d tsimplecut=%d :", (unsigned) game_frame_number,
				(int) pApp->m_FarClip, (int) pApp->m_VisualFarClip, (int) pApp->m_vTCorners[0].x, (int) pApp->m_vTCorners[0].y, (int) pApp->m_vTCorners[0].z,
				(cut[0] < 0.0f) ? -1 : (int) (0.5f*sqrtf(cut[0])), (cut[1] < 0.0f) ? -1 : (int) (0.5f*sqrtf(cut[1])));
	}

	CScene__GetGridSections(pThis, &pApp->visual_view_bounds_rect, &pGrids, &indices, &nGrids);
	CIndexedSet__ConstructFromRawData(&isGridSections, CCacheEntry__GetData(pThis->m_pceGridSectionsIndex), FALSE);
	for (cGrid=0; cGrid<nGrids; cGrid++)
	{
		rp = CIndexedSet__GetROMAddressAndSize(&isGridSections, pThis->m_rpGridSectionsAddress, indices[cGrid], &size);
		pGrids[cGrid]->m_pceGridSection = NULL;
		CCartCache__RequestBlock(&pThis->m_Cache, pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
										 &pGrids[cGrid]->m_pceGridSection, rp, size, "Grid Section (census)");
		if (!pGrids[cGrid]->m_pceGridSection)
			continue;
		CIndexedSet__ConstructFromRawData(&isGridSection, CCacheEntry__GetData(pGrids[cGrid]->m_pceGridSection), FALSE);
		if (CIndexedSet__GetBlockCount(&isGridSection))
		{
			CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isGridSection, 0), FALSE);
			pStat = (CGameStaticInstance*) CUnindexedSet__GetBasePtr(&us);
			n = CUnindexedSet__GetBlockCount(&us);
			for (c=0; c<n; c++, pStat++)
				if (CScene__IsActive(pThis, pStat) && CEngineApp__FarVisibleBounds(&pStat->m_Bounds) && !CEngineApp__FarFoggedOut(&pStat->m_Bounds))
				{
					vC.x = 0.5f*(pStat->m_Bounds.m_vMin.x + pStat->m_Bounds.m_vMax.x);
					vC.y = 0.5f*(pStat->m_Bounds.m_vMin.y + pStat->m_Bounds.m_vMax.y);
					vC.z = 0.5f*(pStat->m_Bounds.m_vMin.z + pStat->m_Bounds.m_vMax.z);
					CScene__FarVisEntry((pStat->m_dwFlags & STATIC_INSTANCE_TRANSPARENCY) ? 'T' : 'S', pStat->ih.m_nObjType, &vC, CScene__FarVisMarked(pStat));
				}
			CUnindexedSet__Destruct(&us);
			CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isGridSection, 1), FALSE);
			pSimp = (CGameSimpleInstance*) CUnindexedSet__GetBasePtr(&us);
			n = CUnindexedSet__GetBlockCount(&us);
			for (c=0; c<n; c++, pSimp++)
				if (    !(pSimp->m_wFlags & SIMPLE_FLAG_GONE) && (pSimp->m_wFlags & SIMPLE_FLAG_VISIBLE)
					 && CScene__IsActive(pThis, pSimp) && CEngineApp__FarVisibleBounds(&pSimp->m_Bounds) && !CEngineApp__FarFoggedOut(&pSimp->m_Bounds))
					CScene__FarVisEntry((pSimp->m_wFlags & SIMPLE_FLAG_TRANSPARENCY) ? 'P' : 'p', pSimp->ah.ih.m_nObjType, &pSimp->ah.ih.m_vPos, CScene__FarVisMarked(pSimp));
			CUnindexedSet__Destruct(&us);
		}
		CIndexedSet__Destruct(&isGridSection);
	}
	CIndexedSet__Destruct(&isGridSections);

	/* actors and devices in a state that draws, in view (a coarse box) and short of full fog */
	pInst = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusInstances);
	n = CUnindexedSet__GetBlockCount(pusInstances);
	for (c=1, pInst++; c<n; c++, pInst++)
	{
		if (    !pInst->m_pceObjectInfo || !pInst->m_nAnims || !CScene__IsActive(pThis, pInst) || CGameObjectInstance__IsGone(pInst)
			 || pInst->m_pBoss || pInst->m_Mode != IDLE_MODE || pInst->m_ActiveSwooshes || pInst->m_pCalculateOrientation)
			continue;
		if (CGameObjectInstance__IsDevice(pInst))
		{
			r = 0.5f*max(pInst->m_BoundsRect.m_MaxX - pInst->m_BoundsRect.m_MinX, pInst->m_BoundsRect.m_MaxZ - pInst->m_BoundsRect.m_MinZ);
			for (cGrid=0; cGrid<8; cGrid++)
			{
				vCorners[cGrid].x = (cGrid & 1) ? pInst->m_BoundsRect.m_MaxX : pInst->m_BoundsRect.m_MinX;
				vCorners[cGrid].y = pInst->ah.ih.m_vPos.y + ((cGrid & 2) ? 2*r : 0.0f);
				vCorners[cGrid].z = (cGrid & 4) ? pInst->m_BoundsRect.m_MaxZ : pInst->m_BoundsRect.m_MinZ;
			}
		}
		else
		{
			if (    !pInst->ah.ih.m_pEA
				 || (pInst->m_AI.m_dwStatusFlags & AI_ALREADY_DEAD) || !pInst->m_AI.m_Health
				 || !(pInst->m_AI.m_dwStatusFlags2 & AI_VISIBLE) || (pInst->m_AI.m_dwStatusFlags2 & (AI_KILLOUTSIDEOFVIEW | AI_IGNORESOUNDEVENTS))
				 || pInst->m_AI.m_cRegenerateAppearance || pInst->m_AI.m_cRegenerateAppearanceWhite || pInst->m_AI.m_FreezeTimer != 0.0f )
				continue;
			r = pInst->ah.ih.m_pEA->m_CollisionRadius;
			h = pInst->ah.ih.m_pEA->m_CollisionHeight;
			for (cGrid=0; cGrid<8; cGrid++)
			{
				vCorners[cGrid].x = pInst->ah.ih.m_vPos.x + ((cGrid & 1) ? r : -r);
				vCorners[cGrid].y = pInst->ah.ih.m_vPos.y + ((cGrid & 2) ? h : 0.0f);
				vCorners[cGrid].z = pInst->ah.ih.m_vPos.z + ((cGrid & 4) ? r : -r);
			}
		}
		if (CEngineApp__FarVisibleCorners(NULL, 8, vCorners) && !CEngineApp__FarFoggedOutCorners(8, vCorners))
			CScene__FarVisEntry(CGameObjectInstance__HasTransparency(pInst) ? 'B' : 'A', c, &pInst->ah.ih.m_vPos, CScene__FarVisMarked(pInst));
	}
	fprintf(stderr, "\n");
}
#endif

void CScene__Draw(CScene *pThis, Gfx **ppDLP)
{
   CUnindexedSet usInstances;
	BOOL				DrawSelf ;

	// keep main indexes in cache
	if (pThis->m_pceObjectsIndex)
		CCacheEntry__ResetAge(pThis->m_pceObjectsIndex);
	if (pThis->m_pceTextureSetsIndex)
		CCacheEntry__ResetAge(pThis->m_pceTextureSetsIndex);
	if (pThis->m_pceLevelsIndex)
		CCacheEntry__ResetAge(pThis->m_pceLevelsIndex);
	if (pThis->m_pceLevelIndex)
		CCacheEntry__ResetAge(pThis->m_pceLevelIndex);
	if (pThis->m_pceGridBounds)
		CCacheEntry__ResetAge(pThis->m_pceGridBounds);
	if (pThis->m_pceCollision)
		CCacheEntry__ResetAge(pThis->m_pceCollision);
	if (pThis->m_pceGridSectionsIndex)
		CCacheEntry__ResetAge(pThis->m_pceGridSectionsIndex);
	if (pThis->m_pceObjectAttributes)
		CCacheEntry__ResetAge(pThis->m_pceObjectAttributes);
	if (pThis->m_pceObjectTypes)
		CCacheEntry__ResetAge(pThis->m_pceObjectTypes);
	if (pThis->m_pceSoundEffects)
		CCacheEntry__ResetAge(pThis->m_pceSoundEffects);
	if (pThis->m_pceBinaryTypes)
		CCacheEntry__ResetAge(pThis->m_pceBinaryTypes);
	if (pThis->m_pceBinariesIndex)
		CCacheEntry__ResetAge(pThis->m_pceBinariesIndex);

	if (pThis->m_pceObjectAttributes && pThis->m_pceObjectsIndex && pThis->m_pceCollision && pThis->m_pceInstances && pThis->m_pceTextureSetsIndex
		 && pThis->m_pceGridBounds && pThis->m_pceGridSectionsIndex && pThis->m_pceObjectTypes
		 && pThis->m_pceBinaryTypes && pThis->m_pceBinariesIndex)
	{
		cache_is_valid = TRUE;

      // attatch to usInstances
		CUnindexedSet__ConstructFromRawData(&usInstances,
														CCacheEntry__GetData(pThis->m_pceInstances),
														FALSE);

		CScene__SetUpActiveFlags(pThis, &usInstances);
		
#ifdef PLATFORM_PORT
		/* SIMGATE: the collision, active-anim and static-event lists built here are read by the next
		 * logic tick (its player update and event broadcasts run before that tick's rebuild), so they
		 * must be the ones the last tick built: built from the anim rect of that tick, and from the
		 * instance bounds as they were before that tick's draws. A render-only frame still runs the
		 * build, with the tick's anim rect, because it refreshes the cache age of the grid sections the
		 * lists point into (a section idle for more than one frame can be discarded), and then puts the
		 * tick's lists back. Before the first tick of a level (game_frame_number 0) there is no tick
		 * rect yet and the lists stay as the level load reset them. */
		{
			static CBoundsRect	s_tickAnimRect, s_tickActorRect;
			static CInstanceHdr	*s_pInstances[COLLISION_MAX_INSTANCES];
			static CGameStaticInstance *s_pStaticEvents[STATICEVENTS_MAX_INSTANCES];
			static CGameObjectInstance *s_pActiveAnim[MAX_ACTIVE_ANIM_INSTANCES];
			int					nInstances, nStaticEvents, nActiveAnim;
			CBoundsRect			drawAnimRect = anim_bounds_rect, drawActorRect = actor_bounds_rect;

			if (game_frame_number == 0)
				s_collSnapValid = 0;   /* level start: drop the previous level's snapshot */

			if (g_turok_logic_tick)
			{
				s_tickAnimRect = anim_bounds_rect;
				s_tickActorRect = actor_bounds_rect;
				CScene__BuildInstanceCollisionList(pThis, &usInstances);
				coll_snap_record(pThis, &s_tickAnimRect);
			}
			else if (game_frame_number)
			{
				/* If every grid section the tick requested is still resident at the same cache
				 * entry and data pointer, the lists the tick built are still valid: keep them, no
				 * rebuild and no array save/restore this present. */
				if (!coll_snap_replay(pThis))
				{
					nInstances = pThis->m_nInstances;
					nStaticEvents = pThis->m_nStaticEventsInstances;
					nActiveAnim = pThis->m_nActiveAnimInstances;
					memcpy(s_pInstances, pThis->m_pInstances, nInstances * sizeof(s_pInstances[0]));
					memcpy(s_pStaticEvents, pThis->m_pStaticEventsInstances, nStaticEvents * sizeof(s_pStaticEvents[0]));
					memcpy(s_pActiveAnim, pThis->m_pActiveAnimInstances, nActiveAnim * sizeof(s_pActiveAnim[0]));

					anim_bounds_rect = s_tickAnimRect;
					actor_bounds_rect = s_tickActorRect;
					CScene__BuildInstanceCollisionList(pThis, &usInstances);
					anim_bounds_rect = drawAnimRect;
					actor_bounds_rect = drawActorRect;

					pThis->m_nInstances = nInstances;
					pThis->m_nStaticEventsInstances = nStaticEvents;
					pThis->m_nActiveAnimInstances = nActiveAnim;
					memcpy(pThis->m_pInstances, s_pInstances, nInstances * sizeof(s_pInstances[0]));
					memcpy(pThis->m_pStaticEventsInstances, s_pStaticEvents, nStaticEvents * sizeof(s_pStaticEvents[0]));
					memcpy(pThis->m_pActiveAnimInstances, s_pActiveAnim, nActiveAnim * sizeof(s_pActiveAnim[0]));
				}
			}
		}
#else
		CScene__BuildInstanceCollisionList(pThis, &usInstances);
#endif

		// dont spin pickups during pause
		if (GetApp()->m_bPause == FALSE)
			pThis->m_RotYPickup += ANGLE_DTOR(5)*frame_increment;
		CQuatern__BuildFromAxisAngle(&pThis->m_qRotYPickup, 0,1,0, pThis->m_RotYPickup);


		// MAKE SURE THIS IS BEFORE DRAW ENVIRONMENT SO THAT IF THE DISPLAY LIST RUNS OUT, TUROK IS STILL DRAWN!!!
		// (fixes the trex level bug!!!)
		// If in cinema mode, draw player like other objects
		if (CCamera__InCinemaMode(&GetApp()->m_Camera))
		{
			DrawSelf = TRUE ;

			// Special warp id's
			// DO NOT CHANGE THIS BACK TO WARP ID (See Carl for more...)
			switch(GetApp()->m_CurrentWarpID)
			{
				case LEGALSCREEN_WARP_ID:
				case INTRO_ACCLAIM_LOGO_WARP_ID:
				case INTRO_IGGY_WARP_ID:
				case INTRO_ZOOM_TO_LOGO_WARP_ID:
				case GAME_INTRO_WARP_ID:
				case CHEAT_GALLERY_WARP_ID:
					DrawSelf = FALSE ;
					break;

				case CREDITS_WARP_ID:
					DrawSelf = FALSE ;
					CSun__ReadZDepth(&sun, ppDLP);
					TUROK_PIPE_SYNC(*ppDLP);
					TUROK_CYCLE(*ppDLP, G_CYC_2CYCLE);
					break ;
			}

			// Special camera modes
			switch(GetApp()->m_Camera.m_Mode)
			{
				case CAMERA_CINEMA_LONGHUNTER_MODE:
				case CAMERA_CINEMA_FIRST_HUMVEE_MODE:
				case CAMERA_CINEMA_FINAL_HUMVEE_MODE:
				case CAMERA_CINEMA_TUROK_KILL_MANTIS_MODE:
				case CAMERA_CINEMA_TUROK_KILL_TREX_MODE:
				case CAMERA_CINEMA_TUROK_KILL_LONGHUNTER_MODE:
				case CAMERA_CINEMA_TUROK_KILL_CAMPAIGNER_MODE:

					DrawSelf = FALSE ;
					break ;
			}

			// Don't draw after loaded game or selecting 'training'
			if (!((GetApp()->m_JustLoadedGame == FALSE) &&
				  ((GetApp()->m_bTrainingMode == FALSE) || (GetApp()->m_bTrainingMode == -1))))
					DrawSelf = FALSE ;

			// Do draw if needed
			if (DrawSelf)
			{
				CScene__PreDrawSelf(pThis, &usInstances, ppDLP);
				CScene__DrawSelf(pThis, ppDLP, &usInstances);
			}
		}


		HWI_ZONE_BEGIN(env);
		CScene__DrawEnvironment(pThis, ppDLP);
		HWI_ZONE_END(env);
#ifdef PLATFORM_PORT
		if (g_cfg_fx_grass)
			turok_fx_stage_grass();	/* shell grass over the ground just drawn, before actors and water (turok_fx.h) */
		turok_fx_stage_lights();		/* the flames' light on the world just drawn */
#endif
#ifdef PLATFORM_PORT
		/* SIMGATE: static-instance events fire on logic ticks only. With frame_increment 0 the
		 * constant-rate flag is false, but the every-frame events still fired on render-only frames. */
		if (g_turok_logic_tick)
#endif
		CScene__SendStaticEvents(pThis);

		CScene__DrawInstances(pThis, ppDLP, &usInstances);

		CScene__DrawTransparentInstances(pThis, ppDLP);
#ifdef PLATFORM_PORT
		turok_fx_stage_shadows();	/* the drawn enemies' own shapes, on the ground and walls behind them */
#endif

#ifdef PLATFORM_PORT
		if (g_turok_logic_tick)   /* SIMGATE: pickups/debris advance, expire and draw RNG on logic ticks only */
#endif
		CSimplePool__Advance(&pThis->m_SimplePool);
		CSimplePool__Draw(&pThis->m_SimplePool, ppDLP, pThis->m_pceTextureSetsIndex);

		// must do some player stuff before particles to position them correctly
		if (!CCamera__InCinemaMode(&GetApp()->m_Camera))
			CScene__PreDrawSelf(pThis, &usInstances, ppDLP);

		CScene__DrawSky(pThis, ppDLP);

		CScene__DrawParticles(pThis, ppDLP);

		CFxSystem__Draw(&GetApp()->m_FxSystem, ppDLP) ;

#ifdef PLATFORM_PORT
		CSun__StageCinemaProbe();	/* a cinema's sun probe, now that the world is drawn */
		{
			float	h, rect[4];
			if (turok_fx_mirror_begin(&(CEngineApp__FarBand() ? GetApp()->m_vTCornersVisual : GetApp()->m_vTCorners)[2].x, &h, rect))
			{
				CScene__DrawMirrored(pThis, ppDLP, h, rect);
				turok_fx_mirror_end();
			}
		}
		turok_fx_stage_overlays();	/* graphics effects: glow halos and light pools, before the weapon (turok_fx.h) */
#endif

		// must draw self after particles because it
		// clears the Z buffer
		if (!CCamera__InCinemaMode(&GetApp()->m_Camera))
		{
#ifdef PLATFORM_PORT
			COnScreen__StageCrosshair();
#endif
			CScene__DrawSelf(pThis, ppDLP, &usInstances);
		}

#ifdef PLATFORM_PORT
		if (g_turok_logic_tick)   /* SIMGATE: particles move, spawn, expire and draw RNG on logic ticks only */
#endif
		CParticleSystem__Advance(&pThis->m_ParticleSystem);

#ifdef PLATFORM_PORT
		if (g_turok_logic_tick)   /* SIMGATE: pickup generators choose and spawn (RNG) on logic ticks only */
#endif
		CPickupMonitor__Update(&pThis->m_PickupMonitor) ;

		SCENE_DIAG(CScene__FarVisCensus(pThis, &usInstances));
		CUnindexedSet__Destruct(&usInstances);
	}
}


#ifdef PLATFORM_PORT
/* M4-S5: CROMSoundElement is a big-endian asset — 15 consecutive WORDs (5 element fields, then
 * 2 CROMEnvelopes x 5 WORDs each; SF==WORD), then 2 endian-safe trailing BYTEs. Swap a per-trigger
 * COPY (the SFX path is read-only on pElement). */
static void turokSwapSoundElement(CROMSoundElement *e)
{
	unsigned short *w = (unsigned short *)e;
	int i;
	for (i = 0; i < 15; i++) w[i] = (unsigned short)__builtin_bswap16(w[i]);
}
#endif

int CScene__DoSoundEffect(CScene *pThis,
								  int nSoundType, float Volume,
								  void *pSource, CVector3 *pvSourcePos, int SndFlags)
{
	CIndexedSet			isSoundEffects,
							isSounds;
	CUnindexedSet		usTypes,
							usSound;
	void					*pbTypes,
							*pbSounds,
							*pbSound;
	DWORD					*types,
							nSounds,
							cElement, nElements;
	int					nIndex,
							cFX;
	CROMSoundElement	*elements, *pElement;
	OSPri					ospri;

#ifdef PLATFORM_PORT
	/* PORT (M4-S5): the audio manager + players + banks now exist (initAudio runs fully), so the SFX
	 * dispatch is UN-GATED. Guard only on the ready flag so a call before initAudio doesn't reach the
	 * synth. The big-endian CROMSoundElement is byte-swapped into a local COPY per element below — the
	 * SFX path only READS pElement (SetCFXPitch/Volume copy the envelope to a channel buffer before
	 * mutating; initCFX/PlayEnvironmentSound copy field values), and never stores the pointer, so a
	 * stack copy is safe + avoids corrupting the shared (and possibly re-streamed) cart block. */
	{ extern int turok_audio_ready; if (!turok_audio_ready) return -1; }
#ifdef SCENE_HOST_DIAG
	/* Banner audio hook (banner/README.md): TUROK_SFXLOG=1 logs every sound trigger, TUROK_SFX_ONLY=<id>
	 * lets only that sound id through and TUROK_SFX_FORCE=<id> plays that id in its place, so one effect
	 * can be captured alone with TUROK_AUDIO_WAV. */
	{ extern int atoi(const char *); extern int fprintf(void *, const char *, ...); extern void *stderr;
	  static int s_read, s_log, s_only = -1, s_force = -1;
	  if (!s_read) {
		const char *e = turokEnv(TENV_SFXLOG);
		s_log = (e && *e == '1');
		e = turokEnv(TENV_SFX_ONLY);
		if (e && *e) s_only = atoi(e);
		e = turokEnv(TENV_SFX_FORCE);
		if (e && *e) s_force = atoi(e);
		s_read = 1;
	  }
	  if (s_log)
		fprintf(stderr, "[sfx] id=%d vol=%.2f frame=%d\n", nSoundType, (double) Volume, (int) game_frame_number);
	  if (s_only >= 0 && nSoundType != s_only) return -1;
	  if (s_force >= 0) nSoundType = s_force; }
#endif
#ifdef PLATFORM_3DS
	/* 3DS: audio output is off by default (ndsp skipped); the SFX dispatch (DoSoundElement) then derefs a
	 * NULL sound element on host (unmapped Read @ +0xC/+0xE), crashing the level. Gate it on the same
	 * audio_3ds flag — default 0 => no SFX dispatch => silent + stable. Re-enable with `audio_3ds 1`. */
	{ extern int g_cfg_audio_3ds; if (!g_cfg_audio_3ds) return -1; }
#endif
#endif

	if (!cache_is_valid)
		return -1;

	if (!pThis->m_pceSoundEffects)
		return -1;

	// can this sfx be heard underwater
	if (		(CTurokMovement.WaterFlag == PLAYER_BELOW_WATERSURFACE)
			&&	(!AI_IsSfxUnderwater(nSoundType))
			&& (!CTurokMovement.InAntiGrav) )
	{
		return -1;
	}

	// This function can be called by the audio thread.  Since the audio thread
	// can preempt the game thread, using CCacheEntry__GetData() could corrupt
	// CCartCache if both threads modify it at the same time.  To avoid this,
	// I'm using CCacheEntry__GetDataPtr() instead of CCacheEntry__GetData().
	// This version does not modify CCartCache.
	CIndexedSet__ConstructFromRawData(&isSoundEffects,
												 CCacheEntry__GetDataPtr(pThis->m_pceSoundEffects),
												 FALSE);

	// search for type
	pbTypes = CIndexedSet__GetBlock(&isSoundEffects, CART_SOUNDEFFECTS_usTypes);
	CUnindexedSet__ConstructFromRawData(&usTypes, pbTypes, FALSE);

	nSounds = CUnindexedSet__GetBlockCount(&usTypes);
	types = (DWORD*) CUnindexedSet__GetBasePtr(&usTypes);

	nIndex = BinarySearch(types, nSounds, nSoundType);


	if (nIndex != -1)
	{
		pbSounds = CIndexedSet__GetBlock(&isSoundEffects, CART_SOUNDEFFECTS_isSounds);
		CIndexedSet__ConstructFromRawData(&isSounds, pbSounds, FALSE);

		pbSound = CIndexedSet__GetBlock(&isSounds, nIndex);
		CUnindexedSet__ConstructFromRawData(&usSound, pbSound, FALSE);

		nElements = CUnindexedSet__GetBlockCount(&usSound);
		elements = (CROMSoundElement*) CUnindexedSet__GetBasePtr(&usSound);

		// It is possible that the audio thread could preempt the game thread
		// while it is inside this function.  If that happens between the time
		// AW.cfx_counter is incremented and the time the result is stored in
		// cFX, sound elements will get the wrong identifier.  The result of this
		// is usually sounds getting cut off at the wrong time.  Setting the current
		// thread to a higher priority than the audio thread delays the preemption
		// until the result is copied into cFX, fixing this problem.
#ifdef PLATFORM_PORT
		/* PORT: the original serialized the game/audio thread across this critical section via
		 * PRIORITY_AUDIOLOCK (osSetThreadPri), which is a NO-OP in our cooperative port — here the
		 * audio thread is a real pthread that runs alAudioFrame concurrently. Take the SAME recursive
		 * synthLock the audio thread holds, so the cfx_counter bump + the event-queue posts below
		 * (DoSoundElement -> alSndp* -> alEvtqPostEvent) can't race the synth and splice the
		 * ALEventQueue into a cycle (the freeze class). Recursive => an audio-thread caller is safe. */
		{ extern void audioSynthLock(void); audioSynthLock(); }
#endif
		ospri = osGetThreadPri(NULL);
		osSetThreadPri(NULL, PRIORITY_AUDIOLOCK);
		cFX = ++AW.cfx_counter;
		osSetThreadPri(NULL, ospri);


		for (cElement=0; cElement<nElements; cElement++)
		{
			pElement = &elements[cElement];
#ifdef PLATFORM_PORT
			{
				CROMSoundElement elSwap = *pElement;   /* big-endian -> host copy (path is read-only) */
				turokSwapSoundElement(&elSwap);
				turokGermanSound(nSoundType, &elSwap.m_nSampleNum, &elSwap.m_Pitch.m_MaxValue);
				DoSoundElement(&elSwap, pSource, pvSourcePos, Volume, nSoundType, cFX, SndFlags);
			}
#else
			DoSoundElement(pElement, pSource,
								pvSourcePos,
								Volume,
								nSoundType, cFX, SndFlags);
#endif
		}

		CIndexedSet__Destruct(&isSounds);
		CUnindexedSet__Destruct(&usSound);
#ifdef PLATFORM_PORT
		{ extern void audioSynthUnlock(void); audioSynthUnlock(); }   /* pairs with the lock above (both inside this block) */
#endif
	}

	CIndexedSet__Destruct(&isSoundEffects);
	CUnindexedSet__Destruct(&usTypes);

	return AW.cfx_counter;
}

BOOL CScene__Idle(CScene *pThis)
{
	return FALSE;
}

void CScene__DrawParticles(CScene *pThis, Gfx **ppDLP)
{
	// 1 makes ground aligned particles look better
	TUROK_CLIP(*ppDLP, FRUSTRATIO_1);

	CParticleSystem__Draw(&pThis->m_ParticleSystem, ppDLP);
#ifdef PLATFORM_PORT
	CParticleSystem__DrawFarEmitters(&pThis->m_ParticleSystem, ppDLP);	/* split policy: the flames of far emitters */
#endif
}

#ifdef SCENE_HOST_DIAG
/* #12 census (host-only, TUROK_INSTSCAN_CENSUS=1): quantify how much of the animated-instance stride
 * the FIRST cheap test of CScene__DrawInstances (pInst->m_pceObjectInfo == NULL) actually skips, so a
 * compact level-owned side list can be judged against the full indexed walk. Observational only: it
 * never changes which instances are drawn or the order they are visited. A "present" is one call to
 * CScene__DrawInstances (one per CScene__Draw, including render-only presents). */
static unsigned long s_isPresents   = 0;
static unsigned long s_isTotalSum   = 0;   /* nInstances (includes slot 0 = self/player) */
static unsigned long s_isWalkSum    = 0;   /* walked slots = max(nInstances-1,0) */
static unsigned long s_isInitSum    = 0;   /* pass test1: m_pceObjectInfo != NULL */
static unsigned long s_isAnimSum    = 0;   /* pass test1 && m_asCurrent.m_pceAnim != NULL */
static unsigned long s_isNoAnimSum  = 0;   /* pass test1 && m_asCurrent.m_pceAnim == NULL */
static unsigned long s_isRectSum    = 0;   /* pass test1 && (bounds||boss) && active (both branches) */
static unsigned long s_isDrawSum    = 0;   /* CGameObjectInstance__Draw called */
static unsigned long s_isQueueSum   = 0;   /* queued via CScene__TryAddTransparentInstance -> TRUE */
static unsigned long s_isKillSum    = 0;   /* CGameObjectInstance__WentOutOfAnimBounds actually called */
static int s_isCensusEnabled = -1;

/* 1 when the switch is set to a value that does not start with '0'. */
static int scene_env_on(TurokEnvId id)
{
	const char *v = turokEnv(id);
	return (v && *v && *v != '0');
}

static void instscan_census_atexit(void)
{
	extern int fprintf(void*, const char*, ...);
	extern void *stderr;
	double p = s_isPresents ? (double)s_isPresents : 1.0;
	fprintf(stderr, "instscan census: presents=%lu\n", s_isPresents);
	fprintf(stderr, "instscan census: metric                 sum      per-present\n");
	fprintf(stderr, "instscan census: total_slots      %10lu  %11.2f\n", s_isTotalSum,  (double)s_isTotalSum/p);
	fprintf(stderr, "instscan census: walked_slots     %10lu  %11.2f\n", s_isWalkSum,   (double)s_isWalkSum/p);
	fprintf(stderr, "instscan census: init(objinfo)    %10lu  %11.2f\n", s_isInitSum,   (double)s_isInitSum/p);
	fprintf(stderr, "instscan census: skip_first_test  %10lu  %11.2f\n", s_isWalkSum - s_isInitSum, (double)(s_isWalkSum - s_isInitSum)/p);
	fprintf(stderr, "instscan census: has_anim         %10lu  %11.2f\n", s_isAnimSum,   (double)s_isAnimSum/p);
	fprintf(stderr, "instscan census: no_anim          %10lu  %11.2f\n", s_isNoAnimSum, (double)s_isNoAnimSum/p);
	fprintf(stderr, "instscan census: rect_active_pass %10lu  %11.2f\n", s_isRectSum,   (double)s_isRectSum/p);
	fprintf(stderr, "instscan census: draw_called      %10lu  %11.2f\n", s_isDrawSum,   (double)s_isDrawSum/p);
	fprintf(stderr, "instscan census: queued_transp    %10lu  %11.2f\n", s_isQueueSum,  (double)s_isQueueSum/p);
	fprintf(stderr, "instscan census: kill_oob         %10lu  %11.2f\n", s_isKillSum,   (double)s_isKillSum/p);
	if (s_isWalkSum)
		fprintf(stderr, "instscan census: skip_first_test_pct=%.1f%% init_pct=%.1f%%\n",
			100.0*(double)(s_isWalkSum - s_isInitSum)/(double)s_isWalkSum,
			100.0*(double)s_isInitSum/(double)s_isWalkSum);
}

static void instscan_instr_init(void)
{
	extern int atexit(void (*)(void));
	if (s_isCensusEnabled < 0)
	{
		s_isCensusEnabled = scene_env_on(TENV_INSTSCAN_CENSUS);
		if (s_isCensusEnabled) atexit(instscan_census_atexit);
	}
}

#define IS_CENSUS(stmt) do { if (s_isCensusEnabled) { stmt; } } while (0)
#else
#define IS_CENSUS(stmt) do { } while (0)
#endif /* SCENE_HOST_DIAG */

void CScene__DrawInstances(CScene *pThis, Gfx **ppDLP, CUnindexedSet *pusInstances)
{
	int 						cInstance, nInstances;
#ifdef PLATFORM_PORT
#endif
	CGameObjectInstance	*instances, *pInst;

	// animated instances

   nInstances = CUnindexedSet__GetBlockCount(pusInstances);
   instances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusInstances);

#ifdef SCENE_HOST_DIAG
	instscan_instr_init();
	IS_CENSUS({ s_isPresents++; s_isTotalSum += (unsigned long)nInstances;
	            s_isWalkSum += (unsigned long)(nInstances > 0 ? nInstances - 1 : 0); });
#endif

	// performance tuned
	TUROK_CLIP(*ppDLP, FRUSTRATIO_5);
	// repeated in CGameObjectInstance__DrawShadow()


 	// skip self
   for (cInstance=1; cInstance<nInstances; cInstance++)
	{
		pInst = &instances[cInstance];

		if (pInst->m_pceObjectInfo)
		{
			/* Both arms of the anim test below opened with this exact expression, so it is evaluated
			 * once per instance either way; hoisting it above the arms keeps that count and leaves one
			 * copy of the inlined body instead of two. Both halves are pure field reads —
			 * CBoundsRect__IsOverlapping and CScene__IsActive — so the
			 * hoist cannot reorder a side effect. Worth doing here and not elsewhere: the PMU pass put
			 * 27-39% of cycles in instruction-fetch stalls (docs/perf/PMU_COUNTERS_2026-12.md), so this
			 * instance loop is competing for I-cache, and it is one of the hottest loops in the frame. */
			const int inAnimRect =    (CBoundsRect__IsOverlapping(&pInst->m_BoundsRect, &actor_bounds_rect)
			                            || pInst->m_pBoss)
			                         && CScene__IsActive(pThis, pInst);

			IS_CENSUS(s_isInitSum++);
			if (pInst->m_asCurrent.m_pceAnim)
			{
				IS_CENSUS(s_isAnimSum++);
				if (inAnimRect)
				{
					IS_CENSUS(s_isRectSum++);
					if (CGameObjectInstance__IsVisible(pInst) && CGameObjectInstance__HasTransparency(pInst)
						 && CScene__TryAddTransparentInstance(pThis, &pInst->ah.ih))
					{
						IS_CENSUS(s_isQueueSum++);
						/* queued: drawn (and advanced, once) by the sorted transparent pass */
					}
					else
					{
						IS_CENSUS(s_isDrawSum++);
						CGameObjectInstance__Draw(pInst, ppDLP,
														  pThis->m_pceTextureSetsIndex);
					}
				}
				else
				{
#ifdef PLATFORM_PORT
					/* SIMGATE: leaving the anim rect drops the animation and can kill the instance
					 * (AI_KILLOUTSIDEOFVIEW). Decide it on logic ticks only: on render-only frames the
					 * anim rect follows the interpolated eye. */
					if (g_turok_logic_tick)
					{
						IS_CENSUS(s_isKillSum++);
						CGameObjectInstance__WentOutOfAnimBounds(pInst);
					}
#else
					CGameObjectInstance__WentOutOfAnimBounds(pInst);
#endif
				}
			}
			else
			{
				IS_CENSUS(s_isNoAnimSum++);
				if (inAnimRect)
				{
					IS_CENSUS(s_isRectSum++);
					CGameObjectInstance__Draw(pInst, ppDLP,
													  pThis->m_pceTextureSetsIndex);
				}
			}
		}
	}


}

BOOL CScene__BetterSelfClipping(CScene *pThis, CGameObjectInstance *pSelf)
{
	switch (CGameObjectInstance__TypeFlag(pSelf))
	{
		case AI_OBJECT_WEAPON_TEKBOW:
		case AI_OBJECT_WEAPON_RIOTSHOTGUN:
		case AI_OBJECT_WEAPON_ROCKET:
		case AI_OBJECT_WEAPON_CHRONOSCEPTER:
			return TRUE;

		default:
			return FALSE;
	}
}

void CScene__PreDrawSelf(CScene *pThis, CUnindexedSet *pusInstances, Gfx **ppDLP)
{
	int 						nInstances;
	CGameObjectInstance	*instances;

   nInstances = CUnindexedSet__GetBlockCount(pusInstances);
   instances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusInstances);

	if (nInstances)
		CGameObjectInstance__PreDrawPlayer(&instances[0], ppDLP);
}

void CScene__DrawSelf(CScene *pThis, Gfx **ppDLP, CUnindexedSet *pusInstances)
{
	int 						nInstances;
	CGameObjectInstance	*instances, *pSelf;
	int						sx, sy, ex, ey;


	CSun__ReadZDepth(&sun, ppDLP);

	if (!CCamera__InCinemaMode(&GetApp()->m_Camera))
	{
		COnScreen__Init16BitDraw(ppDLP, 100);
		COnScreen__DrawSunLensFlare(&GetApp()->m_OnScreen, ppDLP);

		if (!(GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE))
			TUROK_TEXFILTER(*ppDLP, G_TF_BILERP);

		TUROK_TEXPERSP(*ppDLP, G_TP_PERSP);
		CGeometry__ResetDrawModes();
#ifdef PLATFORM_PORT
		CGeometry__ResetEffect();
#endif
	}

	// Only clear z buffer if not in cinema mode
	if (CCamera__InCinemaMode(&GetApp()->m_Camera))
	{
		TUROK_PIPE_SYNC(*ppDLP);

		TUROK_CYCLE(*ppDLP, G_CYC_2CYCLE);
	}
	else
	{
		if (CTMove__ClearWeaponZBuffer(&CTurokMovement))
		{
			switch (CTurokMovement.WeaponCurrent)
			{
				case AI_OBJECT_WEAPON_KNIFE:
					sx = 0;
					sy = SCREEN_HT*2/5;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_TOMAHAWK:
					sx = 0;
					sy = SCREEN_HT*2/5;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_TEKBOW:
					sx = 80;
					sy = SCREEN_HT*3/5;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_SEMIAUTOMATICPISTOL:
					sx = 180;
					sy = 155;
					ex = SCREEN_WD-30;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_ASSAULTRIFLE:
					sx = 110;
					sy = 135;
					ex = SCREEN_WD-20;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_MACHINEGUN:
					sx = 170;
					sy = 90;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_RIOTSHOTGUN:
					sx = 50;
					sy = 80;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_AUTOMATICSHOTGUN:
					sx = 190;
					sy = 150;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_MINIGUN:
					sx = 140;
					sy = 145;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_GRENADE_LAUNCHER:
					sx = 220;
					sy = 110;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_TECHWEAPON1:
					sx = 110;
					sy = 170;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_ROCKET:
					sx = 194;
					sy = 135;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_SHOCKWAVE:
					sx = 157;
					sy = 150;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_TECHWEAPON2:
					sx = 150;
					sy = 135;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				case AI_OBJECT_WEAPON_CHRONOSCEPTER:
					sx = 120;
					sy = 0;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;

				// fills 2/5 of the screen
				default:
					sx = 0;
					sy = SCREEN_HT*2/5;
					ex = SCREEN_WD-1;
					ey = SCREEN_HT-1;
					break;
			}

			// clear the z buffer to the correct dimensions
			CEngineApp__ClearZBuffer(GetApp(), sx, ex, sy, ey);
		}
	}

	TUROK_GEOM_SET(*ppDLP, G_FOG);

   nInstances = CUnindexedSet__GetBlockCount(pusInstances);
   instances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusInstances);

	if (nInstances)
	{
		pSelf = &instances[0];

		if (CScene__BetterSelfClipping(pThis, pSelf))
		{
			TUROK_CLIP(*ppDLP, FRUSTRATIO_1);
		}
		else
		{
			// performance tuned
			TUROK_CLIP(*ppDLP, FRUSTRATIO_2);
		}

		if (pSelf->m_pceObjectInfo)
		{
			CGameObjectInstance__Draw(pSelf, ppDLP,
											  pThis->m_pceTextureSetsIndex);
		}
	}
}

/* #09: the query result used to be two static arrays of 128 entries and the loop below silently stopped
 * accepting cells after 128 in row-major order, so a near cell visited late could be dropped from BOTH
 * the draw and the collision list (a 17x8 map has 136 cells). The result buffers are now grown to the
 * checked cell count nXs*nZs, the largest the query can ever return. They remain single-instance
 * scratch: a caller must consume (or copy) a result before it issues the next query, exactly as with the
 * old statics (the two callers, BuildInstanceCollisionList and DrawEnvironment, run sequentially).
 * Allocation failure degrades to the legacy 128-entry prefix and says so once, never to an overrun. */
#define MAX_GRID	128
#ifdef PLATFORM_PORT
/* #21: parsed view of the grid directory, see CScene__GetGridSections. */
static struct { void *pData; CCacheEntry *pEntry; CScene *pScene; int nXs, nZs; float *minXs, *maxXs, *minZs, *maxZs; CGameGridBounds *gridBounds; } s_gv;
static void gridview_reset(void) { s_gv.pData = NULL; s_gv.pEntry = NULL; s_gv.pScene = NULL; s_gv.nXs = 0; s_gv.nZs = 0; s_gv.minXs = s_gv.maxXs = s_gv.minZs = s_gv.maxZs = NULL; s_gv.gridBounds = NULL; }
#endif

static CGameGridBounds	**s_ppGridQuery;
static int					*s_piGridQuery;
static int					s_nGridQueryCap;
static int					s_bGridQueryDiag;

static int CScene__GridQueryReserve(int nNeed)
{
	CGameGridBounds	**ppNew;
	int					*piNew;

	if (nNeed <= s_nGridQueryCap)
		return 1;
	ppNew = (CGameGridBounds**) realloc(s_ppGridQuery, (size_t) nNeed * sizeof(*ppNew));
	if (!ppNew)
		return 0;
	s_ppGridQuery = ppNew;
	piNew = (int*) realloc(s_piGridQuery, (size_t) nNeed * sizeof(*piNew));
	if (!piNew)
		return 0;
	s_piGridQuery = piNew;
	s_nGridQueryCap = nNeed;
	return 1;
}

void CScene__GetGridSections(CScene *pThis, CBoundsRect *pBoundsRect,
									  CGameGridBounds **ppGrids[], int *pIndices[], int *pnGrids)
{
	int					nGridSections, nQueryCap,
							cX, nXs,
							cZ, nZs,
							leftX, rightX,
							leftZ, rightZ,
							index;
	CIndexedSet			isGridBounds;
	CUnindexedSet		usMinXs, usMaxXs,
							usMinZs, usMaxZs,
							usBounds;
	float					*minXs, *maxXs,
							*minZs, *maxZs;
	CGameGridBounds	*gridBounds, *pBounds;
	void					*pbMinXs, *pbMaxXs,
							*pbMinZs, *pbMaxZs,
							*pbBounds;
	CGameGridBounds	**pgrids;
	int					*indices;
	static CGameGridBounds	*pFallbackGrids[MAX_GRID];
	static int					nFallbackIndices[MAX_GRID];

	if (!pThis->m_pceGridBounds)
	{
		*pnGrids = 0;
		return;
	}

	nGridSections = 0;
#ifdef PLATFORM_PORT
	int					gvBuilt = 1;
#endif

#ifdef PLATFORM_PORT
	/* #21 (skip-work): the grid directory (cell counts, the four axis arrays and the cell table) is level-owned and immutable, so its parsed VIEW is kept
	 * while the cache entry's data pointer and the scene are the same, instead of re-constructing five CUnindexedSet views per query (a collision-list query and an
	 * environment query run every present, plus one for the #01 band). The view is dropped by gridview_reset() from CScene__Construct (a new level) and rebuilt
	 * whenever the data pointer differs. CCacheEntry__GetData is still called here (it ages the entry exactly as before). */
	{
		void *pData = CCacheEntry__GetData(pThis->m_pceGridBounds);
		if (s_gv.pData == pData && s_gv.pEntry == pThis->m_pceGridBounds && s_gv.pScene == pThis && s_gv.nXs > 0)
		{
			nXs = s_gv.nXs; nZs = s_gv.nZs;
			minXs = s_gv.minXs; maxXs = s_gv.maxXs; minZs = s_gv.minZs; maxZs = s_gv.maxZs;
			gridBounds = s_gv.gridBounds;
			gvBuilt = 0;
		}
		else
		{
#endif
	CIndexedSet__ConstructFromRawData(&isGridBounds,
												 CCacheEntry__GetData(pThis->m_pceGridBounds),
												 FALSE);

	pbMinXs = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usMinXs);
	CUnindexedSet__ConstructFromRawData(&usMinXs, pbMinXs, FALSE);
	nXs = CUnindexedSet__GetBlockCount(&usMinXs);
	minXs = (float*) CUnindexedSet__GetBasePtr(&usMinXs);

	pbMaxXs = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usMaxXs);
	CUnindexedSet__ConstructFromRawData(&usMaxXs, pbMaxXs, FALSE);
	maxXs = (float*) CUnindexedSet__GetBasePtr(&usMaxXs);

	pbMinZs = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usMinZs);
	CUnindexedSet__ConstructFromRawData(&usMinZs, pbMinZs, FALSE);
	nZs = CUnindexedSet__GetBlockCount(&usMinZs);
	minZs = (float*) CUnindexedSet__GetBasePtr(&usMinZs);

	pbMaxZs = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usMaxZs);
	CUnindexedSet__ConstructFromRawData(&usMaxZs, pbMaxZs, FALSE);
	maxZs = (float*) CUnindexedSet__GetBasePtr(&usMaxZs);

	pbBounds = CIndexedSet__GetBlock(&isGridBounds, CART_GRIDBOUNDS_usBounds);
	CUnindexedSet__ConstructFromRawData(&usBounds, pbBounds, FALSE);
	gridBounds = (CGameGridBounds*) CUnindexedSet__GetBasePtr(&usBounds);
#ifdef PLATFORM_PORT
			s_gv.pData = pData; s_gv.pEntry = pThis->m_pceGridBounds; s_gv.pScene = pThis; s_gv.nXs = nXs; s_gv.nZs = nZs;
			s_gv.minXs = minXs; s_gv.maxXs = maxXs; s_gv.minZs = minZs; s_gv.maxZs = maxZs; s_gv.gridBounds = gridBounds;
		}
	}
#endif

	/* capacity for the complete result: every cell, checked against int overflow */
	if (nXs > 0 && nZs > 0 && nZs <= 0x7fffffff / nXs && CScene__GridQueryReserve(nXs * nZs))
	{
		pgrids = s_ppGridQuery;
		indices = s_piGridQuery;
		nQueryCap = nXs * nZs;
	}
	else
	{
		if (!s_bGridQueryDiag)
		{
			s_bGridQueryDiag = 1;
			{ extern int fprintf(void *, const char *, ...); extern void *stderr;
			  fprintf(stderr, "[scene] grid query buffer unavailable: legacy 128-cell prefix\n"); }
		}
		pgrids = pFallbackGrids;
		indices = nFallbackIndices;
		nQueryCap = MAX_GRID;
	}

	leftX = 0;
	while ((leftX < nXs) && (pBoundsRect->m_MinX > maxXs[leftX]))
		leftX++;

	rightX = nXs - 1;
	while ((rightX >= 0) && (pBoundsRect->m_MaxX < minXs[rightX]))
		rightX--;

	leftZ = 0;
	while ((leftZ < nZs) && (pBoundsRect->m_MinZ > maxZs[leftZ]))
		leftZ++;

	rightZ = nZs - 1;
	while ((rightZ >= 0) && (pBoundsRect->m_MaxZ < minZs[rightZ]))
		rightZ--;

	for (cZ=leftZ; cZ<=rightZ; cZ++)
	{
		for (cX=leftX; cX<=rightX; cX++)
		{
			index = cX + cZ*nXs;

			pBounds = &gridBounds[index];
			if (CBoundsRect__IsOverlapping(&pBounds->m_BoundsRect, pBoundsRect))
			{
				if (nGridSections < nQueryCap)
				{
					indices[nGridSections] = index;
					pgrids[nGridSections] = pBounds;

					nGridSections++;
				}
			}
		}
	}

	*ppGrids = pgrids;
	*pIndices = indices;
	*pnGrids = nGridSections;


#ifdef PLATFORM_PORT
	if (gvBuilt)     /* #21 review: the six views exist only when this call re-parsed (a cache hit constructs none) */
#endif
	{
	CIndexedSet__Destruct(&isGridBounds);
	CUnindexedSet__Destruct(&usMinXs);
	CUnindexedSet__Destruct(&usMaxXs);
	CUnindexedSet__Destruct(&usMinZs);
	CUnindexedSet__Destruct(&usMaxZs);
	CUnindexedSet__Destruct(&usBounds);
	}
}

void CScene__SetUpActiveFlags(CScene *pThis, CUnindexedSet *pusAnimInstances)
{
	CGameObjectInstance	*instances, *pInstance;
	CROMRegionSet			*pRegionSet;

   instances = (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusAnimInstances);

	pInstance = &instances[0];

	pRegionSet = CScene__GetRegionAttributes(pThis, pInstance->ah.ih.m_pCurrentRegion);

	if (pRegionSet)
		pThis->m_bPlayerActiveFlags = pRegionSet->m_bActiveFlags;
	else
		pThis->m_bPlayerActiveFlags = (BYTE) -1;

}

#ifdef PLATFORM_PORT
/* ===== #13 grid-local collision candidate table =========================================
 * CScene__BuildInstanceCollisionList walks EVERY static instance in every grid section that
 * overlaps the animation rect each tick and keeps only those whose object can take part in
 * collision or static events: (ih.m_pEA != NULL) && (AI_TYPE_COLLISION || STATIC_INSTANCE_HASEVENTS).
 * The attribute/flag half of that predicate is fixed at grid-section decompression time and is never
 * mutated afterwards: m_pEA and the STATIC_INSTANCE_HASEVENTS bit of m_dwFlags are written only by
 * CGameStaticInstance__TakeFromROM* during decompression and no
 * runtime code clears them (grep STATIC_INSTANCE_HASEVENTS / m_pEA= / m_dwFlags= for statics), so the
 * set of slots that can EVER pass is exactly the set that passes at decompression. We precompute that
 * ordered slot list once per grid section and, on later builds, touch only those slots -- still
 * re-running the per-frame bounds/active test and the collision-vs-events split -- so the emitted
 * m_pInstances / m_pStaticEventsInstances lists are byte-identical to the full scan. The table is a
 * heap side table keyed by (decompressed data pointer, grid index, level generation): it is dropped
 * wholesale on a level reload / new CScene, and a single cell is rebuilt when its section's data
 * pointer changes (cache eviction + reload). If a candidate array cannot be allocated, or the resident
 * table is over its byte budget, that section falls back to the original full scan. */

extern void free(void *);

#define COLLSCAN_TABLE_SLOTS 256
#define COLLSCAN_TABLE_CAP   65536   /* bytes of candidate index storage allowed across all cells */
/* Drop the table for a cell when this % of its statics already qualify (little to save, memory cost).
 * Measured census (see report) drives this; 100 == only drop when literally every static qualifies. */
#define COLLSCAN_DROP_PCT    100

typedef struct CollScanCell_t
{
	void				*data;		/* CCacheEntry__GetData(section) this cell describes (NULL = empty slot) */
	int					gridIndex;	/* grid cell index (cX + cZ*nXs) */
	int					levelGen;	/* level generation when built */
	int					*cand;		/* ascending slot indices that can pass the attribute predicate (NULL if nCand==0) */
	int					nCand;
	int					nTotal;		/* statics in the section (census) */
} CollScanCell;

static CollScanCell	s_csTable[COLLSCAN_TABLE_SLOTS];
static int			s_csBytes = 0;
static CScene		*s_csScene = NULL;
static int			s_csSceneResetSeen = 0;
static int			s_csLevelGen = 0;
static int			s_csLastFrame = -1;

#ifdef SCENE_HOST_DIAG
/* census / oracle counters */
static unsigned long s_csCandSum = 0, s_csTotalSum = 0;
static unsigned long s_csBuilds = 0, s_csCellHits = 0, s_csCellBuilds = 0, s_csFullScans = 0, s_csSkips = 0;
static unsigned long s_csOracleCompares = 0, s_csOracleMismatches = 0;
static int s_csOracleEnabled = -1, s_csStatsEnabled = -1, s_csSelfTest = -1;
#endif

static void collscan_free_cell(CollScanCell *c)
{
	if (c->cand) { free(c->cand); s_csBytes -= (int)(c->nCand * sizeof(int)); c->cand = NULL; }   /* nCand<0 => no array */
	c->nCand = 0; c->nTotal = 0; c->data = NULL; c->gridIndex = -1; c->levelGen = -1;
}

static void collscan_reset(void)
{
	int i;
	for (i = 0; i < COLLSCAN_TABLE_SLOTS; i++)
		if (s_csTable[i].cand || s_csTable[i].data) collscan_free_cell(&s_csTable[i]);
	s_csBytes = 0;
	s_csLevelGen++;
}

#ifdef SCENE_HOST_DIAG
static void collscan_census_atexit(void)
{
	extern int fprintf(void*, const char*, ...);
	extern void *stderr;
	fprintf(stderr, "collscan census: builds=%lu cellHits=%lu cellBuilds=%lu fullScans=%lu skips=%lu candidates/total statics=%lu/%lu table_bytes=%d/%d\n",
			s_csBuilds, s_csCellHits, s_csCellBuilds, s_csFullScans, s_csSkips,
			s_csCandSum, s_csTotalSum, s_csBytes, COLLSCAN_TABLE_CAP);
}

static void collscan_oracle_atexit(void)
{
	extern int fprintf(void*, const char*, ...);
	extern void *stderr;
	fprintf(stderr, "collscan oracle: %lu compares, %lu mismatches, candidates/total statics=%lu/%lu\n",
			s_csOracleCompares, s_csOracleMismatches, s_csCandSum, s_csTotalSum);
}

static void collscan_instr_init(void)
{
	extern int atexit(void (*)(void));
	if (s_csOracleEnabled < 0)
	{
		s_csOracleEnabled  = scene_env_on(TENV_COLLSCAN_ORACLE);
		s_csStatsEnabled   = scene_env_on(TENV_COLLSCAN_STATS);
		s_csSelfTest       = scene_env_on(TENV_COLLSCAN_SELFTEST);
		if (s_csOracleEnabled) atexit(collscan_oracle_atexit);
		if (s_csStatsEnabled)  atexit(collscan_census_atexit);
	}
}
#endif /* SCENE_HOST_DIAG */

/* Evaluate the static predicate for one grid section and append matches (ascending slot order) to the
 * caller's collision / static-events output arrays. useFull!=0 scans every slot 0..nStatInsts-1 (the
 * original full scan); otherwise it scans only cand[0..nCand-1]. Predicate and appends are identical to
 * the original loop. */
static void collscan_statics(CScene *pThis, CGameStaticInstance *staticInstances, int nStatInsts,
							const int *cand, int nCand, int useFull,
							CInstanceHdr **collOut, int *pNColl, int collCap,
							CGameStaticInstance **evOut, int *pNEv, int evCap)
{
	int i, n, slot;
	n = useFull ? nStatInsts : nCand;
	for (i = 0; i < n; i++)
	{
		int slotI = useFull ? i : cand[i];
		CGameStaticInstance *pStat;
		if (slotI < 0 || slotI >= nStatInsts) continue;   /* defensive: a stale table must never index past the live section */
		pStat = &staticInstances[slotI];
		if (pStat->ih.m_pEA)
		{
			int collision = pStat->ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION;
			int hasEvents = pStat->m_dwFlags & STATIC_INSTANCE_HASEVENTS;
			if (collision || hasEvents)
			{
				if (CBoundsRect__IsOverlappingBounds(&anim_bounds_rect, &pStat->m_Bounds) && CScene__IsActive(pThis, pStat))
				{
					if (collision && *pNColl < collCap) collOut[(*pNColl)++] = &pStat->ih;
					if (hasEvents && *pNEv < evCap) evOut[(*pNEv)++] = pStat;
				}
			}
		}
	}
}

/* Look up (or lazily build) the candidate list for one grid section. Sets *pUseFull (1 => run the full
 * scan), and *ppCand/*pnCand for the candidate scan (pnCand may be 0 => nothing in the section qualifies). */
static void collscan_get(CScene *pThis, void *data, int gridIndex,
						CGameStaticInstance *staticInstances, int nStatInsts,
						const int **ppCand, int *pnCand, int *pUseFull)
{
	unsigned	h;
	int			probe, sloti, i, n;
	int			*arr;
	CollScanCell *cell;

	/* level / scene invalidation: a new CScene, or the transition into frame 0 (level start), drops
	 * the whole table. Resetting only on the frame-0 EDGE (not every frame-0 build) keeps cells built
	 * earlier in the same level-start frame alive. */
	if (!s_csSceneResetSeen || pThis != s_csScene)
	{
		collscan_reset(); s_csScene = pThis; s_csSceneResetSeen = 1;
	}
	else if (game_frame_number == 0 && s_csLastFrame != 0)
	{
		collscan_reset();
	}
	s_csLastFrame = (int) game_frame_number;

	h = ((unsigned) gridIndex) % COLLSCAN_TABLE_SLOTS;
	sloti = (int) h;
	for (probe = 0; probe < COLLSCAN_TABLE_SLOTS; probe++)
	{
		sloti = (int)((h + (unsigned) probe) % COLLSCAN_TABLE_SLOTS);
		cell = &s_csTable[sloti];
		if (cell->data == data && cell->gridIndex == gridIndex && cell->levelGen == s_csLevelGen
			&& cell->nTotal == nStatInsts)   /* review: a cell built for another static count can never be reused */
		{
			SCENE_DIAG(s_csCellHits++);
			if (cell->nCand < 0) { *pUseFull = 1; *ppCand = NULL; *pnCand = 0; return; }   /* memoized full-scan decision */
			*pUseFull = 0; *ppCand = cell->cand; *pnCand = cell->nCand;
			return;
		}
		if (!cell->data && !cell->cand)
			break;   /* empty slot: insertion point, no existing cell for this section */
	}
	cell = &s_csTable[sloti];

	/* count slots that can EVER pass the attribute/flag predicate */
	n = 0;
	for (i = 0; i < nStatInsts; i++)
		if (staticInstances[i].ih.m_pEA &&
			((staticInstances[i].ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION) ||
			 (staticInstances[i].m_dwFlags & STATIC_INSTANCE_HASEVENTS)))
			n++;

	/* little to gain (near-full or full) -> full scan, spend no memory. The DECISION is memoized as a cell with
	 * nCand < 0 (no array) so the O(n) counting pass above is not repeated every tick (review finding 2). */
	if (n >= nStatInsts || (nStatInsts > 0 && (unsigned long) n * 100 >= (unsigned long) nStatInsts * COLLSCAN_DROP_PCT))
	{
		if (cell->cand || cell->data) collscan_free_cell(cell);
		cell->data = data; cell->gridIndex = gridIndex; cell->levelGen = s_csLevelGen;
		cell->cand = NULL; cell->nCand = -1; cell->nTotal = nStatInsts;
		*pUseFull = 1; *ppCand = NULL; *pnCand = 0; SCENE_DIAG(s_csFullScans++);
		return;
	}
	/* nothing can ever qualify -> empty cell, scan nothing */
	if (n == 0)
	{
		if (cell->cand || cell->data) collscan_free_cell(cell);
		cell->data = data; cell->gridIndex = gridIndex; cell->levelGen = s_csLevelGen;
		cell->cand = NULL; cell->nCand = 0; cell->nTotal = nStatInsts;
		SCENE_DIAG(s_csSkips++);
		*pUseFull = 0; *ppCand = NULL; *pnCand = 0;
		return;
	}
	/* over byte budget -> full scan */
	if (s_csBytes + (int)(n * sizeof(int)) > COLLSCAN_TABLE_CAP)
	{
		if (cell->cand || cell->data) collscan_free_cell(cell);
		*pUseFull = 1; *ppCand = NULL; *pnCand = 0; SCENE_DIAG(s_csFullScans++);
		return;
	}
	arr = (int*) malloc((size_t) n * sizeof(int));
	if (!arr)
	{
		if (cell->cand || cell->data) collscan_free_cell(cell);
		*pUseFull = 1; *ppCand = NULL; *pnCand = 0; SCENE_DIAG(s_csFullScans++);
		return;
	}
	{
		int k = 0;
		for (i = 0; i < nStatInsts; i++)
			if (staticInstances[i].ih.m_pEA &&
				((staticInstances[i].ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION) ||
				 (staticInstances[i].m_dwFlags & STATIC_INSTANCE_HASEVENTS)))
				arr[k++] = i;
		/* scratch: drop a candidate to prove the oracle can fail */
		SCENE_DIAG(if (s_csSelfTest && s_csOracleEnabled && k > 0) k--);
		n = k;
	}
	if (cell->cand || cell->data) collscan_free_cell(cell);
	cell->data = data; cell->gridIndex = gridIndex; cell->levelGen = s_csLevelGen;
	cell->cand = arr; cell->nCand = n; cell->nTotal = nStatInsts;
	s_csBytes += (int)(n * sizeof(int));
	SCENE_DIAG(s_csCellBuilds++);
	*pUseFull = 0; *ppCand = arr; *pnCand = n;
}

#ifdef SCENE_HOST_DIAG
/* Oracle (host, TUROK_COLLSCAN_ORACLE): compare the candidate-scan output (saved in candColl/candEv,
 * appended to pThis from base n0/e0) against the full scan now resident in pThis from the same base,
 * element by element. Any difference is a hard failure. */
static void collscan_oracle_compare(CScene *pThis, int n0, int gotC, int e0, int gotE,
									CInstanceHdr **candColl, CGameStaticInstance **candEv)
{
	extern int fprintf(void*, const char*, ...);
	extern void *stderr;
	extern void exit(int);
	int c;
	int fullC = pThis->m_nInstances - n0;
	int fullE = pThis->m_nStaticEventsInstances - e0;

	s_csOracleCompares += 2;   /* the two length comparisons */
	if (gotC != fullC || gotE != fullE)
	{
		s_csOracleMismatches++;
		fprintf(stderr, "COLLSCAN MISMATCH frame %u: length collision %d/%d events %d/%d\n",
				(unsigned) game_frame_number, gotC, fullC, gotE, fullE);
		exit(1);
	}
	for (c = 0; c < gotC; c++)
	{
		s_csOracleCompares++;
		if (candColl[c] != pThis->m_pInstances[n0 + c])
		{
			s_csOracleMismatches++;
			fprintf(stderr, "COLLSCAN MISMATCH frame %u: collision[%d] %p != %p\n",
					(unsigned) game_frame_number, c, (void*) candColl[c], (void*) pThis->m_pInstances[n0 + c]);
			exit(1);
		}
	}
	for (c = 0; c < gotE; c++)
	{
		s_csOracleCompares++;
		if (candEv[c] != pThis->m_pStaticEventsInstances[e0 + c])
		{
			s_csOracleMismatches++;
			fprintf(stderr, "COLLSCAN MISMATCH frame %u: events[%d] %p != %p\n",
					(unsigned) game_frame_number, c, (void*) candEv[c], (void*) pThis->m_pStaticEventsInstances[e0 + c]);
			exit(1);
		}
	}
}
#endif /* SCENE_HOST_DIAG */
#endif /* PLATFORM_PORT */

void CScene__BuildInstanceCollisionList(CScene *pThis, CUnindexedSet *pusAnimInstances)
{
	CUnindexedSet			usStaticInstances,
								usSimpleInstances;
	CIndexedSet				isGridSections, isGridSection;
	void						*pbStaticInstances,
								*pbSimpleInstances;
	int						cGrid, nGrids,
								cStatInst, nStatInsts,
								cSimpleInst, nSimpleInsts,
								*indices;
	CGameGridBounds		**pGridBounds, *pBounds;
	ROMAddress				*rpGridSectionAddress;
	DWORD						gridSectionSize;
	CGameStaticInstance	*staticInstances, *pStatInstance;
	CGameObjectInstance	*instances, *pInstance;
	CGameSimpleInstance	*simpleInstances, *pSimpleInstance;
	int 						cInstance, nInstances;
	BOOL						collision, hasEvents;

	pThis->m_nInstances = 0;
	pThis->m_nActiveAnimInstances = 0;
	pThis->m_nStaticEventsInstances = 0;

	// animated instances
   instances	= (CGameObjectInstance*) CUnindexedSet__GetBasePtr(pusAnimInstances);
   nInstances	= CUnindexedSet__GetBlockCount(pusAnimInstances);

	// always add player to active instance list
	pInstance = &instances[0];
	CScene__AddActiveAnimInstance(pThis, pInstance);
	if (pInstance->m_pceObjectInfo && !CGameObjectInstance__IsGone(pInstance))
		if (pInstance->ah.ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION)
			if (CBoundsRect__IsOverlapping(&pInstance->m_BoundsRect, &actor_bounds_rect))
				CScene__AddCollisionInstance(pThis, &pInstance->ah.ih);

	// COMBINE WITH DRAW INSTANCES?
	for (cInstance=1; cInstance<nInstances; cInstance++)
	{
		pInstance = &instances[cInstance];

		// pInstance->m_BoundsRect isn't available until (pInstance->m_pceObjectInfo != NULL)
		if (pInstance->m_pceObjectInfo && !CGameObjectInstance__IsGone(pInstance))
		{
			if (CBoundsRect__IsOverlapping(&pInstance->m_BoundsRect, &actor_bounds_rect) && CScene__IsActive(pThis, pInstance))
			{
				CScene__AddActiveAnimInstance(pThis, pInstance);

				if (pInstance->ah.ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION)
					CScene__AddCollisionInstance(pThis, &pInstance->ah.ih);
			}
		}
	}

	// add static instances if grid section bounds rect intersects anim rect
	if (pThis->m_pceGridBounds && pThis->m_pceGridSectionsIndex)// && pThis->m_pceGridPickupCounts)
	{
		CScene__GetGridSections(pThis, &anim_bounds_rect,
										&pGridBounds, &indices, &nGrids);

		CIndexedSet__ConstructFromRawData(&isGridSections,
													 CCacheEntry__GetData(pThis->m_pceGridSectionsIndex),
													 FALSE);

		for (cGrid=0; cGrid<nGrids; cGrid++)
		{
			pBounds = pGridBounds[cGrid];

			rpGridSectionAddress = CIndexedSet__GetROMAddressAndSize(&isGridSections, pThis->m_rpGridSectionsAddress,
																						indices[cGrid], &gridSectionSize);

			// make sure we use current cache entry
			pBounds->m_pceGridSection = NULL;

			CCartCache__RequestBlock(&pThis->m_Cache,
                        			 //pThis, (pfnCACHENOTIFY) CScene__DecompressStaticInstances, NULL,
											 pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
                        			 &pBounds->m_pceGridSection,
                        			 rpGridSectionAddress, gridSectionSize,
                        			 "Grid Section");

			if (pBounds->m_pceGridSection)
			{
				CIndexedSet__ConstructFromRawData(&isGridSection,
															 CCacheEntry__GetData(pBounds->m_pceGridSection),
															 FALSE);

				// there are zero blocks in an empty grid section
				if (CIndexedSet__GetBlockCount(&isGridSection))
				{
					pbStaticInstances = CIndexedSet__GetBlock(&isGridSection, 0);

					CUnindexedSet__ConstructFromRawData(&usStaticInstances, pbStaticInstances, FALSE);

					staticInstances = (CGameStaticInstance*) CUnindexedSet__GetBasePtr(&usStaticInstances);
					nStatInsts = CUnindexedSet__GetBlockCount(&usStaticInstances);

#ifdef PLATFORM_PORT
					{
						const int	*cand = NULL;
						int			nCand = 0, useFull = 1;
						SCENE_DIAG(collscan_instr_init());
						SCENE_DIAG(s_csBuilds++);
						collscan_get(pThis, CCacheEntry__GetData(pBounds->m_pceGridSection), indices[cGrid],
									 staticInstances, nStatInsts, &cand, &nCand, &useFull);
						SCENE_DIAG(s_csTotalSum += (unsigned long) nStatInsts);
						SCENE_DIAG(s_csCandSum  += (unsigned long) (useFull ? nStatInsts : nCand));

#ifdef SCENE_HOST_DIAG
						if (s_csOracleEnabled)
						{
							static CInstanceHdr			*s_candColl[COLLISION_MAX_INSTANCES];
							static CGameStaticInstance	*s_candEv[STATICEVENTS_MAX_INSTANCES];
							int n0 = pThis->m_nInstances, e0 = pThis->m_nStaticEventsInstances;
							int gotC, gotE;
							/* candidate scan appends to pThis from base n0/e0 */
							collscan_statics(pThis, staticInstances, nStatInsts, cand, nCand, useFull,
											 pThis->m_pInstances, &pThis->m_nInstances, COLLISION_MAX_INSTANCES,
											 pThis->m_pStaticEventsInstances, &pThis->m_nStaticEventsInstances, STATICEVENTS_MAX_INSTANCES);
							gotC = pThis->m_nInstances - n0; gotE = pThis->m_nStaticEventsInstances - e0;
							memcpy(s_candColl, &pThis->m_pInstances[n0], (size_t) gotC * sizeof(s_candColl[0]));
							memcpy(s_candEv,   &pThis->m_pStaticEventsInstances[e0], (size_t) gotE * sizeof(s_candEv[0]));
							/* full scan appends to pThis from the SAME base, so both scans see the same cap */
							pThis->m_nInstances = n0; pThis->m_nStaticEventsInstances = e0;
							collscan_statics(pThis, staticInstances, nStatInsts, NULL, 0, 1,
											 pThis->m_pInstances, &pThis->m_nInstances, COLLISION_MAX_INSTANCES,
											 pThis->m_pStaticEventsInstances, &pThis->m_nStaticEventsInstances, STATICEVENTS_MAX_INSTANCES);
							collscan_oracle_compare(pThis, n0, gotC, e0, gotE, s_candColl, s_candEv);
						}
						else
#endif
						{
							collscan_statics(pThis, staticInstances, nStatInsts, cand, nCand, useFull,
											 pThis->m_pInstances, &pThis->m_nInstances, COLLISION_MAX_INSTANCES,
											 pThis->m_pStaticEventsInstances, &pThis->m_nStaticEventsInstances, STATICEVENTS_MAX_INSTANCES);
						}
					}
#else
					for (cStatInst=0; cStatInst<nStatInsts; cStatInst++)
					{
						pStatInstance = &staticInstances[cStatInst];

						if (pStatInstance->ih.m_pEA)
						{
							collision = pStatInstance->ih.m_pEA->m_dwTypeFlags & AI_TYPE_COLLISION;
							hasEvents = pStatInstance->m_dwFlags & STATIC_INSTANCE_HASEVENTS;
							if (collision || hasEvents)
							{
								// check if instance bounds intersects animation rect
								if (CBoundsRect__IsOverlappingBounds(&anim_bounds_rect, &pStatInstance->m_Bounds) && CScene__IsActive(pThis, pStatInstance))
								{
									if (collision)
										CScene__AddCollisionInstance(pThis, &pStatInstance->ih);

									if (hasEvents)
										CScene__AddStaticEventsInstance(pThis, pStatInstance);
								}
							}
						}
					}
#endif

					pbSimpleInstances = CIndexedSet__GetBlock(&isGridSection, 1);

					CUnindexedSet__ConstructFromRawData(&usSimpleInstances, pbSimpleInstances, FALSE);

					simpleInstances = CUnindexedSet__GetBasePtr(&usSimpleInstances);
					nSimpleInsts = CUnindexedSet__GetBlockCount(&usSimpleInstances);

					for (cSimpleInst=0; cSimpleInst<nSimpleInsts; cSimpleInst++)
					{
						pSimpleInstance = &simpleInstances[cSimpleInst];

						if (!(pSimpleInstance->m_wFlags & (SIMPLE_FLAG_GONE | SIMPLE_FLAG_CLOSEDWARP)))
						{
							// check if instance bounds intersects animation rect
							if (CBoundsRect__IsOverlappingBounds(&anim_bounds_rect, &pSimpleInstance->m_Bounds) && CScene__IsActive(pThis, pSimpleInstance))
								CScene__AddCollisionInstance(pThis, &pSimpleInstance->ah.ih);
						}
					}

					CUnindexedSet__Destruct(&usStaticInstances);
					CUnindexedSet__Destruct(&usSimpleInstances);
					CIndexedSet__Destruct(&isGridSection);
				}
			}
		}

		CIndexedSet__Destruct(&isGridSections);
	}

	// add pickups
	CSimplePool__AddToCollisionList(&pThis->m_SimplePool, pThis);
}


void CScene__SendStaticEvents(CScene *pThis)
{
	int				cInst;
	BOOL				constantRateFrame;

	pThis->m_cSendStaticEventsFrame += frame_increment ;

	constantRateFrame = (pThis->m_cSendStaticEventsFrame > 0);
	if (constantRateFrame)
		pThis->m_cSendStaticEventsFrame -= ((int) pThis->m_cSendStaticEventsFrame) + 1;

	for (cInst=0; cInst<pThis->m_nStaticEventsInstances; cInst++)
		CGameStaticInstance__SendEvents(pThis->m_pStaticEventsInstances[cInst], &pThis->m_Cache, constantRateFrame);
}

typedef struct SortStruct_t
{
	void	*p;
	float	dist;
} SortStruct;

void SortSwap(const void *pA, const void *pB)
{
	SortStruct temp;

	temp = *((SortStruct*)pA);
	*((SortStruct*)pA) = *((SortStruct*)pB);
	*((SortStruct*)pB) = temp;
}

int RevSortCompare(const void *pA, const void *pB)
{
	return ((((SortStruct*)pA)->dist < ((SortStruct*)pB)->dist)) ? -1 : 1;
}
int SortCompare(const void *pA, const void *pB)
{
	return ((((SortStruct*)pA)->dist > ((SortStruct*)pB)->dist)) ? -1 : 1;
}

#define MAX_SORT 2048
#ifdef PLATFORM_PORT
/* FAR TRANSLUCENT SCENERY (split policy, draw distance above 1x). The scenery band's translucent statics (waterfalls, water)
 * used to go into the 64-entry gameplay transparent list only while it held fewer than FARVIS_STOCK_TRANSP_ROOM, and were
 * dropped otherwise, in walk order. That list is filled first by the gameplay walk, which queues a level's translucent
 * simples whether or not they are in view (warp 1000's river: 71 tiles), so a waterfall in the band vanished whenever the
 * near frustum held enough of them, and came back once it entered the gameplay frustum. Translucent simples (the rivers'
 * flowing-water tiles) were not drawn in the band at all.
 * The gameplay list still takes what it took (it orders the translucent actors' AI, and its draws touch the cart cache,
 * so what it holds is game state). What it does not take, and the band's translucent simples, go to the far list below,
 * kept nearest first and skipping what the fog hides. CScene__FarTranspAdmit then spends the far budget on it nearest
 * first (tengine.h FARVIS_FAR_DRAWS_MAX draws and FARVIS_FAR_VERTS_MAX vertices a frame), and CScene__DrawFarTransparent
 * merges what it admitted into the back-to-front order. Those draws are cache neutral (CScene__DrawFarTransparentOne)
 * and advance nothing. */
static SortStruct	s_farTCand[2][FARVIS_FAR_CANDIDATES];	/* statics, simples: ascending dist, the transparent pass's key (|2*center - 2*eye|^2) */
static int			s_nFarTCand[2];
static SortStruct	s_farT[2*FARVIS_FAR_CANDIDATES];		/* the admitted ones, ascending dist */
static int			s_nFarT;
/* Far translucent entries the far budget left out (the farthest ones). Reported by CScene__TransparentDropReport. */
unsigned g_nFarTranspDrops;

static void CScene__FarTranspConsider(CInstanceHdr *pInst, float dist)
{
	int			k = (pInst->m_Type == I_SIMPLE), c;
	SortStruct	*pList = s_farTCand[k];

	if (s_nFarTCand[k] == FARVIS_FAR_CANDIDATES)
		g_nFarTranspDrops++;		/* this one or the current farthest */
	c = CEngineApp__FarListSlot(pList, sizeof(SortStruct), offsetof(SortStruct, dist), &s_nFarTCand[k], FARVIS_FAR_CANDIDATES, dist);
	if (c >= 0)
	{
		pList[c].p = pInst;
		pList[c].dist = dist;
	}
	SCENE_DIAG(if (s_nFarTCand[k] == FARVIS_FAR_CANDIDATES) s_fvFarTranspCut[k] = pList[FARVIS_FAR_CANDIDATES-1].dist);
}

/* With g_cartPeekOnly set: TRUE when every block the far draw of pInst uses is at hand (CGeometry__FarAtHand), and the
 * vertices it submits. Remembered for the frame per object (a river's tiles are one object), so the admission and the
 * draws ask once. */
#define FARVIS_ATHAND_MEMO	8
static struct { ROMAddress *rp; int nPart, nVerts; BOOL atHand; } s_farAtHand[FARVIS_ATHAND_MEMO];
static int		s_nFarAtHand;
static DWORD	s_farAtHandFrame = (DWORD) -1;

static BOOL CScene__FarTranspAtHand(CScene *pThis, CInstanceHdr *pInst, int *pnVerts)
{
	ROMAddress	*rp;
	DWORD		dwVersion = 0;
	int			nPart, c;

	if (pInst->m_Type == I_SIMPLE)
	{
		rp = ((CGameSimpleInstance*) pInst)->m_rpObjectIndexAddress;
		nPart = (AI_IsWarp(CInstanceHdr__TypeFlag(pInst)) || AI_IsMorph(CInstanceHdr__TypeFlag(pInst))) ? even_odd : 0;
	}
	else
	{
		rp = ((CGameStaticInstance*) pInst)->m_rpObjectIndexAddress;
		dwVersion = CACHE_BLOCK_VERSION(((CGameStaticInstance*) pInst)->m_dwFlags & STATIC_INSTANCE_GEOMVER_MASK);
		nPart = pInst->m_pEA->m_nModel;
	}
	rp = (ROMAddress*) ((DWORD) rp | dwVersion);		/* the memo key: object, lighting version, part */
	if (s_farAtHandFrame != frame_number)
	{
		s_farAtHandFrame = frame_number;
		s_nFarAtHand = 0;
	}
	for (c=0; c<s_nFarAtHand; c++)
		if (s_farAtHand[c].rp == rp && s_farAtHand[c].nPart == nPart)
			break;
	if (c == s_nFarAtHand)
	{
		if (c == FARVIS_ATHAND_MEMO)
			c--;		/* full: the last slot is asked again */
		else
			s_nFarAtHand++;
		s_farAtHand[c].rp = rp;
		s_farAtHand[c].nPart = nPart;
		s_farAtHand[c].nVerts = 0;
		s_farAtHand[c].atHand = CGeometry__FarAtHand(&pThis->m_Cache, (ROMAddress*) ((DWORD) rp & ~CACHE_BLOCK_VERSION_MASK), dwVersion, nPart,
																 pThis->m_pceTextureSetsIndex, &s_farAtHand[c].nVerts);
	}
	if (pnVerts)
		*pnVerts = s_farAtHand[c].nVerts;
	return s_farAtHand[c].atHand;
}

/* Spend the far budget: translucent statics first (level structures: waterfalls, glass, water panels), then simples (small
 * repeated pieces: the rivers' flowing-water tiles), each nearest first, within FARVIS_FAR_DRAWS_MAX draws and
 * FARVIS_FAR_VERTS_MAX vertices a frame. In each class the first entry that does not fit and everything farther is left
 * out, so a nearer entry is never dropped for a farther one of its class. An entry whose blocks are not at hand yet (the
 * far store builds one a frame) waits without using budget. */
static void CScene__FarTranspAdmit(CScene *pThis)
{
	int		c, k, i, j, n[2] = { 0, 0 }, nVerts = 0, v;

	g_cartPeekOnly = TRUE;
	for (k=0; k<2; k++)
	{
		for (c=0; c<s_nFarTCand[k]; c++)
		{
			if (!CScene__FarTranspAtHand(pThis, (CInstanceHdr*) s_farTCand[k][c].p, &v))
			{
				FARVIS_PENDING(s_farTCand[k][c].p);
				continue;
			}
			if (n[0] + n[1] == FARVIS_FAR_DRAWS_MAX || nVerts + v > FARVIS_FAR_VERTS_MAX)
			{
				g_nFarTranspDrops += s_nFarTCand[k] - c;
				SCENE_DIAG(s_fvFarTranspCut[k] = s_farTCand[k][c].dist);
				break;
			}
			nVerts += v;
			s_farTCand[k][n[k]++] = s_farTCand[k][c];	/* compacts in place, in order */
		}
	}
	g_cartPeekOnly = FALSE;
	/* merge the two admitted runs into one ascending list */
	for (i=0, j=0, s_nFarT=0; i < n[0] || j < n[1]; )
		s_farT[s_nFarT++] = (j >= n[1] || (i < n[0] && s_farTCand[0][i].dist < s_farTCand[1][j].dist)) ? s_farTCand[0][i++] : s_farTCand[1][j++];
}

/* One far translucent draw, cache neutral: the cart
 * cache is only peeked (a block that is not resident comes from the far store), the blocks were found at hand by
 * CScene__FarTranspAdmit this frame (never half drawn, unless the gameplay draws in between evicted one), and the instance
 * is copied back after the draw (the draw writes its cache pointers, geometry and orientation matrices; the native renderer
 * has already converted the matrices), all but a static's world-retain slot, which is render state. */
static void CScene__DrawFarTransparentOne(CScene *pThis, Gfx **ppDLP, CInstanceHdr *pInst)
{
	static union { CGameStaticInstance st; CGameSimpleInstance si; } s_saved;
	DWORD	dwRetain;
	const BOOL	bPeek = g_cartPeekOnly;	/* the mirrored walk peeks from end to end */

	g_cartPeekOnly = TRUE;
	if (pInst->m_Type == I_SIMPLE)
	{
		s_saved.si = *(CGameSimpleInstance*) pInst;
		CGameSimpleInstance__DrawFarBand((CGameSimpleInstance*) pInst, ppDLP, &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
		*(CGameSimpleInstance*) pInst = s_saved.si;
	}
	else
	{
		s_saved.st = *(CGameStaticInstance*) pInst;
		CGameStaticInstance__Draw((CGameStaticInstance*) pInst, ppDLP, &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
		dwRetain = ((CGameStaticInstance*) pInst)->m_tgfxRetain;
		*(CGameStaticInstance*) pInst = s_saved.st;
		((CGameStaticInstance*) pInst)->m_tgfxRetain = dwRetain;
	}
	g_cartPeekOnly = bPeek;
}

/* Draw, farthest first, the far list's admitted entries farther than `dist` (all of them for a negative dist). */
/* @vfp-exempt R3,T2 — the loop is bounded by the count s_nFarT; the distance only stops it early, a few entries a frame. measured n/a. Verified 2026-12-23. */
static void CScene__DrawFarTransparent(CScene *pThis, Gfx **ppDLP, float dist)
{
	while (s_nFarT > 0 && s_farT[s_nFarT-1].dist > dist)
		CScene__DrawFarTransparentOne(pThis, ppDLP, (CInstanceHdr*) s_farT[--s_nFarT].p);
}
#endif
/* Scratch for CScene__DrawEnvironment. Growing it reallocates, which would invalidate the pointers the
 * caller holds, so the gridIndices permutation is preserved by being stored in its own array and
 * `sorts` is only ever replaced BETWEEN grids (the grid-sort entries are dead by then: gridIndices has
 * already been extracted from them). */
static SortStruct	*s_pEnvSorts;
static int			*s_piEnvGridIdx;
static int			s_nEnvSortCap, s_nEnvGridIdxCap;
int					g_nEnvSortHigh, g_nEnvSortOverflow;		/* host stats */

static int CScene__EnvScratchReserve(int nGrids, int nStatics, SortStruct **ppSorts, int **ppGridIdx, int *pnCap)
{
	int nNeed = (nStatics > nGrids) ? nStatics : nGrids;
	SortStruct *pSortNew = s_pEnvSorts;
	int *pIdxNew = s_piEnvGridIdx;
	int nSortCapNew = s_nEnvSortCap, nIdxCapNew = s_nEnvGridIdxCap;
	if (nNeed < 16) nNeed = 16;

	/* Both buffers are grown into temporaries and committed together: a realloc that moved (and freed) the
	 * old sorts array while the second one then failed used to leave the CALLER's `sorts` dangling. On any
	 * failure the existing buffers stay exactly as they were and still describe a valid capacity. */
	if (nNeed > s_nEnvSortCap)
	{
		pSortNew = (SortStruct*) realloc(s_pEnvSorts, (size_t) nNeed * sizeof(*pSortNew));
		if (!pSortNew)
			return 0;
		s_pEnvSorts = pSortNew;				/* the old block is gone: record the move immediately */
		s_nEnvSortCap = nSortCapNew = nNeed;
		*ppSorts = pSortNew;				/* and tell the caller before anything else can fail */
		*pnCap = nNeed;
	}
	if (nGrids > s_nEnvGridIdxCap)
	{
		pIdxNew = (int*) realloc(s_piEnvGridIdx, (size_t) nGrids * sizeof(*pIdxNew));
		if (!pIdxNew)
			return 0;
		s_piEnvGridIdx = pIdxNew;
		s_nEnvGridIdxCap = nIdxCapNew = nGrids;
	}
	*ppSorts = s_pEnvSorts;
	*ppGridIdx = s_piEnvGridIdx;
	*pnCap = s_nEnvSortCap;
	(void) nSortCapNew; (void) nIdxCapNew;
	return 1;
}

#include "turok_grassbake.h"
#ifdef TUROK_GRASSBAKE_HOST
/* The ground-detail mask bake's tour (port/host/grass_bake.c, TUROK_GRASS_BAKE; host developer builds only): instead of
 * the view, ONE grid section of the level per frame or few, every static instance in it drawn whatever the camera,
 * its active flags or the section cull say (the cull steps aside while touring), so the bake sees the whole level.
 * Simple instances (the pond's water tiles are simple instances) are drawn through their far-band draw, which never
 * advances them, under an accept-all visual volume (zero plane normals: n.(V - P) >= 0 holds everywhere) and rect,
 * put back after; the logic is held while touring (os_shim.c), so nothing moves. The bake records them as water or
 * grass only, never as a thin object or ground. 1 = the tour drew this frame's environment. */
static int CScene__GrassBakeTour(CScene *pThis, Gfx **ppDLP)
{
	CBoundsRect				all;
	CGameGridBounds		**pGrids, *pBounds;
	int						*indices, nGrids, g, c, nStat, nDrawn = 0;
	CIndexedSet				isGridSections, isGridSection;
	CUnindexedSet			usStatic;
	ROMAddress				*rpAddr;
	DWORD						size;
	CGameStaticInstance	*statics;
	CGameSimpleInstance	*simples;
	CEngineApp				*pApp = GetApp();

	all.m_MinX = all.m_MinZ = -1.0e9f;
	all.m_MaxX = all.m_MaxZ = 1.0e9f;
	CScene__GetGridSections(pThis, &all, &pGrids, &indices, &nGrids);
	g = turok_grassbake_tour_grid(nGrids, pThis->m_nLevel);
	if (g == TUROK_GRASSBAKE_OBJECTS)
	{
		/* the level's objects (index 0 is the player), each drawn still where the level puts it, under the same
		 * accept-all visual volume as the simple instances below */
		extern BOOL CGameObjectInstance__DrawStillBake(CGameObjectInstance *pThis, Gfx **ppDLP, CCacheEntry *pceTextureSetsIndex);
		CViewVolume				volSave = pApp->visual_view_volume;
		CBoundsRect				rectSave = pApp->visual_view_bounds_rect;
		CGameObjectInstance	*inst;
		int						p, n;
		float						pos[3];
		pThis->m_nTransparentInstances = 0;
		if (pThis->m_pceInstances)
		{
			for (p = 0; p < 6; p++)
				pApp->visual_view_volume.m_Planes[p].m_vNormal.x = pApp->visual_view_volume.m_Planes[p].m_vNormal.y
					= pApp->visual_view_volume.m_Planes[p].m_vNormal.z = 0.0f;
			pApp->visual_view_bounds_rect = all;
			CUnindexedSet__ConstructFromRawData(&usStatic, CCacheEntry__GetData(pThis->m_pceInstances), FALSE);
			inst = (CGameObjectInstance *) CUnindexedSet__GetBasePtr(&usStatic);
			n = CUnindexedSet__GetBlockCount(&usStatic);
			for (c = 1; c < n; c++)
			{
				pos[0] = inst[c].ah.ih.m_vPos.x; pos[1] = inst[c].ah.ih.m_vPos.y; pos[2] = inst[c].ah.ih.m_vPos.z;
				if (CGameObjectInstance__IsGone(&inst[c])
					 || !turok_grassbake_object(c, CGameObjectInstance__TypeFlag(&inst[c]), CGameObjectInstance__IsDevice(&inst[c]) ? 1 : 0, pos))
					continue;
				turok_grassbake_active(inst[c].ah.ih.m_bActiveFlags);
				turok_grassbake_object_drawn(c, CGameObjectInstance__DrawStillBake(&inst[c], ppDLP, pThis->m_pceTextureSetsIndex));
			}
			CUnindexedSet__Destruct(&usStatic);
			pApp->visual_view_volume = volSave;
			pApp->visual_view_bounds_rect = rectSave;
		}
		turok_grassbake_objects_report();
		return 1;
	}
	if (g < 0)
		return 0;
	pThis->m_nTransparentInstances = 0;
	pBounds = pGrids[g];
	CIndexedSet__ConstructFromRawData(&isGridSections, CCacheEntry__GetData(pThis->m_pceGridSectionsIndex), FALSE);
	rpAddr = CIndexedSet__GetROMAddressAndSize(&isGridSections, pThis->m_rpGridSectionsAddress, indices[g], &size);
	pBounds->m_pceGridSection = NULL;
	CCartCache__RequestBlock(&pThis->m_Cache, pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
									 &pBounds->m_pceGridSection, rpAddr, size, "Grid Section");
	nStat = -1;
	if (pBounds->m_pceGridSection)
	{
		CIndexedSet__ConstructFromRawData(&isGridSection, CCacheEntry__GetData(pBounds->m_pceGridSection), FALSE);
		nStat = 0;
		if (CIndexedSet__GetBlockCount(&isGridSection))
		{
			CUnindexedSet__ConstructFromRawData(&usStatic, CIndexedSet__GetBlock(&isGridSection, 0), FALSE);
			statics = CUnindexedSet__GetBasePtr(&usStatic);
			nStat = CUnindexedSet__GetBlockCount(&usStatic);
			turok_grassbake_static(1);
			for (c = 0; c < nStat; c++)
			{
				turok_grassbake_active(((CInstanceHdr *) &statics[c])->m_bActiveFlags);
				CGameStaticInstance__Draw(&statics[c], ppDLP, &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
				if (CGeometry__GetCacheEntry(&statics[c].m_Geometry))
					nDrawn++;
			}
			turok_grassbake_static(0);
			CUnindexedSet__Destruct(&usStatic);
			{
				CViewVolume		volSave = pApp->visual_view_volume;
				CBoundsRect		rectSave = pApp->visual_view_bounds_rect;
				int				p, nSimple;
				for (p = 0; p < 6; p++)
					pApp->visual_view_volume.m_Planes[p].m_vNormal.x = pApp->visual_view_volume.m_Planes[p].m_vNormal.y
						= pApp->visual_view_volume.m_Planes[p].m_vNormal.z = 0.0f;
				pApp->visual_view_bounds_rect = all;
				CUnindexedSet__ConstructFromRawData(&usStatic, CIndexedSet__GetBlock(&isGridSection, 1), FALSE);
				simples = CUnindexedSet__GetBasePtr(&usStatic);
				nSimple = CUnindexedSet__GetBlockCount(&usStatic);
				turok_grassbake_static(2);
				for (c = 0; c < nSimple; c++)
					if (!(simples[c].m_wFlags & SIMPLE_FLAG_GONE))
					{
						turok_grassbake_simple(CInstanceHdr__TypeFlag(&simples[c].ah.ih));
						turok_grassbake_active(simples[c].ah.ih.m_bActiveFlags);
						CGameSimpleInstance__DrawFarBand(&simples[c], ppDLP, &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
					}
				turok_grassbake_static(0);
				CUnindexedSet__Destruct(&usStatic);
				pApp->visual_view_volume = volSave;
				pApp->visual_view_bounds_rect = rectSave;
			}
		}
		CIndexedSet__Destruct(&isGridSection);
	}
	CIndexedSet__Destruct(&isGridSections);
	turok_grassbake_tour_report(g, nStat < 0 ? 1 : nStat, nStat < 0 ? 0 : nDrawn);
	return 1;
}
#endif

#ifdef PLATFORM_PORT
/* The water's mirror image (turok_fx.h seam 2b): the opaque static scenery above the water at height h, as the camera
 * mirrored at the surface sees it. Render-only, so cache neutral like the far translucent draws: resident blocks are only looked
 * at, and one the main view did not load comes from the far store, one a frame (its piece joins the image then). */
static void CScene__DrawMirrored(CScene *pThis, Gfx **ppDLP, float h, const float *pRect)
{
	CEngineApp			*pApp = GetApp();
	const CVector3		*pC = CEngineApp__FarBand() ? pApp->m_vTCornersVisual : pApp->m_vTCorners;	/* eye, then the far plane's up left, up right, low left, low right */
	CVector3			vC[5];
	CBoundsRect			rect;
	CViewVolume			vol;
	CGameGridBounds		**pGrids;
	CGameStaticInstance	*pStat;
	CIndexedSet			isGridSections, isGridSection;
	CCacheEntry			*pceGridSection;
	CUnindexedSet		us;
	ROMAddress			*rp;
	DWORD				size;
	int					*indices, nGrids, cGrid, c, n;

	if (s_SkyMirror.n >= 3)		/* first: the image starts as fog, as the view does, and everything stands before the sky */
	{
		TUROK_MATRIX(ppDLP, &mtx_identity, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
		tgfx_native_stage_dyn_state(s_SkyMirror.v, s_SkyMirror.n, &s_SkyMirror.mat, TGFX_PRIM_TRIS, &s_SkyMirror.ds);
	}
	g_cartPeekOnly = TRUE;		/* reading a block's address is a use of it, too */
	/* the view through the water: the mirrored camera's, narrowed to the part of the screen the water covers */
	vC[0] = pC[0];
	for (c=1; c<5; c++)
	{
		const float	u = 0.5f + 0.5f*pRect[(c & 1) ? 0 : 2], v = 0.5f - 0.5f*pRect[(c < 3) ? 3 : 1];
		const float	ul = (1.0f-u)*(1.0f-v), ur = u*(1.0f-v), ll = (1.0f-u)*v, lr = u*v;
		vC[c].x = ul*pC[1].x + ur*pC[2].x + ll*pC[3].x + lr*pC[4].x;
		vC[c].y = ul*pC[1].y + ur*pC[2].y + ll*pC[3].y + lr*pC[4].y;
		vC[c].z = ul*pC[1].z + ur*pC[2].z + ll*pC[3].z + lr*pC[4].z;
	}
	CBoundsRect__EncloseVectors(&rect, 5, vC);
	for (c=0; c<5; c++)
		vC[c].y = 2.0f*h - vC[c].y;
	CViewVolume__BuildFromVectors(&vol, &vC[0], &vC[2], &vC[1], &vC[4], &vC[3]);	/* mirrored: left and right swap */
	CScene__GetGridSections(pThis, &rect, &pGrids, &indices, &nGrids);
	CIndexedSet__ConstructFromRawData(&isGridSections, CCacheEntry__GetData(pThis->m_pceGridSectionsIndex), FALSE);
	for (cGrid=0; cGrid<nGrids; cGrid++)
	{
		rp = CIndexedSet__GetROMAddressAndSize(&isGridSections, pThis->m_rpGridSectionsAddress, indices[cGrid], &size);
		pceGridSection = NULL;
		CCartCache__RequestBlock(&pThis->m_Cache, pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
										 &pceGridSection, rp, size, "Grid Section (mirror)");
		if (!pceGridSection)
			continue;
		CIndexedSet__ConstructFromRawData(&isGridSection, CCacheEntry__GetData(pceGridSection), FALSE);
		if (CIndexedSet__GetBlockCount(&isGridSection))
		{
			CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&isGridSection, 0), FALSE);
			pStat = (CGameStaticInstance*) CUnindexedSet__GetBasePtr(&us);
			n = CUnindexedSet__GetBlockCount(&us);
			for (c=0; c<n; c++, pStat++)
				if (		!(pStat->m_dwFlags & STATIC_INSTANCE_TRANSPARENCY) && pStat->m_Bounds.m_vMax.y > h + 4.0f
						&&	CBoundsRect__IsOverlappingBounds(&rect, &pStat->m_Bounds) && CViewVolume__IsOverlappingBounds(&vol, &pStat->m_Bounds)
						&&	CScene__IsActive(pThis, pStat) )
					CScene__DrawFarTransparentOne(pThis, ppDLP, (CInstanceHdr*) pStat);	/* cache neutral */
			CUnindexedSet__Destruct(&us);
		}
		CIndexedSet__Destruct(&isGridSection);
	}
	CIndexedSet__Destruct(&isGridSections);
	g_cartPeekOnly = FALSE;
}
#endif

void CScene__DrawEnvironment(CScene *pThis, Gfx **ppDLP)
{
	CUnindexedSet			usStaticInstances,
								usSimpleInstances;
	CIndexedSet				isGridSections, isGridSection;
	void						*pbStaticInstances,
								*pbSimpleInstances;
	int						cGrid, nGrids,
								cStatInst, nStatInsts;
	CGameGridBounds		**pGridBounds, *pBounds;
	ROMAddress				*rpGridSectionAddress;
	DWORD						gridSectionSize;
	CGameStaticInstance	*staticInstances, *pInstance;
	CGameSimpleInstance	*simpleInstances, *pSimple;
	int						*gridIndices;
	int						cVisible,
								cVisInst, nVisInsts,
								cSimpleInst, nSimpleInsts,
								*indices;
	float						xCenter2, yCenter2, zCenter2,
								xPos2, yPos2, zPos2;
	SortStruct				*sorts, *pSort;
	int						nSortCap;
	CEngineApp				*pApp;

#ifdef TUROK_GRASSBAKE_HOST
	if (turok_grassbake_on() && CScene__GrassBakeTour(pThis, ppDLP))
		return;
#endif
	pThis->m_nTransparentInstances = 0;
#ifdef PLATFORM_PORT
	s_nFarT = s_nFarTCand[0] = s_nFarTCand[1] = 0;
	SCENE_DIAG(s_fvFarTranspCut[0] = s_fvFarTranspCut[1] = -1.0f);
#endif

	CScene__GetGridSections(pThis, &view_bounds_rect,
									&pGridBounds, &indices, &nGrids);

	/* #09: the grid sort and the per-grid static sort used to live in a 16 KiB stack array of MAX_SORT (2048)
	 * entries and the per-grid list was filled with an unchecked `sorts[nVisInsts++]`. Both now use one
	 * reusable scratch array sized to the larger of the grid count and the grid's own static count. */
	if (!CScene__EnvScratchReserve(nGrids, 0, &sorts, &gridIndices, &nSortCap))
		return;

	CIndexedSet__ConstructFromRawData(&isGridSections,
												 CCacheEntry__GetData(pThis->m_pceGridSectionsIndex),
												 FALSE);

	pApp = GetApp();

	xPos2 = -2*CEngineApp__GetEyePos(pApp).x;
	yPos2 = -2*CEngineApp__GetEyePos(pApp).y;
	zPos2 = -2*CEngineApp__GetEyePos(pApp).z;

	// make list of visible grid rects
	for (cGrid=0; cGrid<nGrids; cGrid++)
	{
		pBounds = pGridBounds[cGrid];
		pSort = &sorts[cGrid];

		xCenter2 = pBounds->m_BoundsRect.m_MinX + pBounds->m_BoundsRect.m_MaxX + xPos2;
		zCenter2 = pBounds->m_BoundsRect.m_MinZ + pBounds->m_BoundsRect.m_MaxZ + zPos2;

		pSort->p = (void*) cGrid;
		pSort->dist = xCenter2*xCenter2 + zCenter2*zCenter2;
	}

	qsort(sorts, nGrids, sizeof(SortStruct), RevSortCompare, SortSwap);

	for (cGrid=0; cGrid<nGrids; cGrid++)
		gridIndices[cGrid] = (int) sorts[cGrid].p;

	if (CTMove__IsClimbing(&CTurokMovement))
	{
		TUROK_CLIP(*ppDLP, FRUSTRATIO_1);
	}
	else
	{
		// performance tuned
		TUROK_CLIP(*ppDLP, FRUSTRATIO_2);
	}

	// draw
	for (cVisible=0; cVisible<nGrids; cVisible++)
	{
		cGrid = gridIndices[cVisible];

		pBounds = pGridBounds[cGrid];

		rpGridSectionAddress = CIndexedSet__GetROMAddressAndSize(&isGridSections, pThis->m_rpGridSectionsAddress,
																					indices[cGrid], &gridSectionSize);

		// make sure we use current cache entry
		pBounds->m_pceGridSection = NULL;

		CCartCache__RequestBlock(&pThis->m_Cache,
										 pThis, (pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
                        		 &pBounds->m_pceGridSection,
                        		 rpGridSectionAddress, gridSectionSize,
                        		 "Grid Section");

		if (pBounds->m_pceGridSection)
		{
			CIndexedSet__ConstructFromRawData(&isGridSection,
														 CCacheEntry__GetData(pBounds->m_pceGridSection),
														 FALSE);

			// there are zero blocks in an empty grid section
			if (CIndexedSet__GetBlockCount(&isGridSection))
			{
				pbStaticInstances = CIndexedSet__GetBlock(&isGridSection, 0);

				CUnindexedSet__ConstructFromRawData(&usStaticInstances, pbStaticInstances, FALSE);

				staticInstances = CUnindexedSet__GetBasePtr(&usStaticInstances);
				nStatInsts = CUnindexedSet__GetBlockCount(&usStaticInstances);
#ifdef PLATFORM_PORT
#endif

				/* reserve against this section's validated count before collecting (can only grow) */
				if (nStatInsts > nSortCap)
					(void) CScene__EnvScratchReserve(nGrids, nStatInsts, &sorts, &gridIndices, &nSortCap);

				// make list of visible instances
				nVisInsts = 0;
				for (cStatInst=0; cStatInst<nStatInsts; cStatInst++)
				{
					pInstance = &staticInstances[cStatInst];

					// bounds check against view rect
					if (CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &pInstance->m_Bounds))
					{
						// bounds check against view volume
						if (CViewVolume__IsOverlappingBounds(&view_volume, &pInstance->m_Bounds) && CScene__IsActive(pThis, pInstance))
						{
							if (pInstance->m_dwFlags & STATIC_INSTANCE_TRANSPARENCY)
							{
								/* full list: draw now (out of depth order) rather than lose the object */
								if (!CScene__TryAddTransparentInstance(pThis, &pInstance->ih))
									CGameStaticInstance__Draw(pInstance, ppDLP,
																	  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
							}
							else if (nVisInsts < nSortCap)
							{
								pSort = &sorts[nVisInsts++];

								xCenter2 = pInstance->m_Bounds.m_vMin.x + pInstance->m_Bounds.m_vMax.x + xPos2;
								yCenter2 = pInstance->m_Bounds.m_vMin.y + pInstance->m_Bounds.m_vMax.y + yPos2;
								zCenter2 = pInstance->m_Bounds.m_vMin.z + pInstance->m_Bounds.m_vMax.z + zPos2;

								pSort->p = pInstance;
								pSort->dist = xCenter2*xCenter2 + yCenter2*yCenter2 + zCenter2*zCenter2;
							}
							else
							{
								/* scratch could not grow (allocation failure): draw now, unsorted, rather
								 * than lose a visible object */
								g_nEnvSortOverflow++;
								CGameStaticInstance__Draw(pInstance, ppDLP,
																  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
							}
						}
					}
				}
				if (nVisInsts > g_nEnvSortHigh)
					g_nEnvSortHigh = nVisInsts;

				qsort(sorts, nVisInsts, sizeof(SortStruct), RevSortCompare, SortSwap);

				// draw
				for (cVisInst=0; cVisInst<nVisInsts; cVisInst++)
				{
					CGameStaticInstance__Draw((CGameStaticInstance*) sorts[cVisInst].p, ppDLP,
										  			  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
				}

				// draw simple instances
				pbSimpleInstances = CIndexedSet__GetBlock(&isGridSection, 1);

				CUnindexedSet__ConstructFromRawData(&usSimpleInstances, pbSimpleInstances, FALSE);

				simpleInstances = CUnindexedSet__GetBasePtr(&usSimpleInstances);
				nSimpleInsts = CUnindexedSet__GetBlockCount(&usSimpleInstances);

				for (cSimpleInst=0; cSimpleInst<nSimpleInsts; cSimpleInst++)
				{
					pSimple = &simpleInstances[cSimpleInst];

					if (!(pSimple->m_wFlags & SIMPLE_FLAG_GONE) && CScene__IsActive(pThis, pSimple))
					{
						if (pSimple->m_wFlags & SIMPLE_FLAG_TRANSPARENCY)
						{
							/* full list: a simple's Draw also advances it (pickup/warp/morph); run it now */
							if (!CScene__TryAddTransparentInstance(pThis, &pSimple->ah.ih))
								CGameSimpleInstance__Draw(pSimple, ppDLP,
																  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
						}
						else
						{
							CGameSimpleInstance__Draw(pSimple, ppDLP,
															  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
						}
					}
				}

				CUnindexedSet__Destruct(&usStaticInstances);
				CUnindexedSet__Destruct(&usSimpleInstances);
				CIndexedSet__Destruct(&isGridSection);
			}
		}
	}

#ifdef PLATFORM_PORT
	/* ---- scenery-only extra band (split policy) -----------------------------------------------
	 * When the split policy is active and the slider is above 1x, the VISUAL far clip reaches grids
	 * beyond the gameplay rect. Draw static scenery from those extra-band grids: statics are
	 * side-effect free (CGameStaticInstance__Draw emits geometry only). Simple instances (pickups/warps)
	 * go through CGameSimpleInstance__DrawFarBand, which draws without advancing them (their normal
	 * draw advances them), so gameplay state is unchanged. Grids that overlap the gameplay rect are skipped
	 * (already walked by the loop above), so every near object is accepted by exactly one test and drawn
	 * exactly once; extra-band statics are drawn once. The gameplay loop above is byte-identical to
	 * baseline, so at drawdist 1 (visual == gameplay) this whole block is skipped and nothing changes. */
	if (CEngineApp__FarBand())
	{
		CGameGridBounds	**pGridsV;
		int				*indicesV;
		int				 nGridsV, cGridV, cStatV, nStatV;
		CIndexedSet		 isGridSectionsV, isGridSectionV;
		void			*pbStaticV;
		CGameStaticInstance *staticsV, *pInstV;
		CGameSimpleInstance *simplesV, *pSimpV;
		int				 cSimpV, nSimpV;
		CBoundsRect		*pBR;
		float			 xc2, yc2, zc2;

		CScene__GetGridSections(pThis, &GetApp()->visual_view_bounds_rect, &pGridsV, &indicesV, &nGridsV);

		/* The sort/permutation scratch above was sized for the NEAR query (nGrids). The visual rect returns more
		 * grids, so grow it for nGridsV before it is indexed (an overrun here corrupted the heap: realloc() invalid
		 * next size at ~frame 64 on warp 4002). Growing reallocates and the near pass is finished with both arrays;
		 * on failure skip the band rather than overrun. */
		if (!CScene__EnvScratchReserve(nGridsV, 0, &sorts, &gridIndices, &nSortCap))
			nGridsV = 0;

		CIndexedSet__ConstructFromRawData(&isGridSectionsV,
						CCacheEntry__GetData(pThis->m_pceGridSectionsIndex), FALSE);

		/* sort extra-band grids far->near (near->near under the z-buffer), same as the gameplay pass */
		for (cGridV=0; cGridV<nGridsV; cGridV++)
		{
			pBR = &pGridsV[cGridV]->m_BoundsRect;
			xc2 = pBR->m_MinX + pBR->m_MaxX + xPos2;
			zc2 = pBR->m_MinZ + pBR->m_MaxZ + zPos2;
			sorts[cGridV].p = (void*) cGridV;
			sorts[cGridV].dist = xc2*xc2 + zc2*zc2;
		}
		qsort(sorts, nGridsV, sizeof(SortStruct), RevSortCompare, SortSwap);
		for (cVisible=0; cVisible<nGridsV; cVisible++)
			gridIndices[cVisible] = (int) sorts[cVisible].p;

		for (cVisible=0; cVisible<nGridsV; cVisible++)
		{
			cGridV = gridIndices[cVisible];
			pBounds = pGridsV[cGridV];

			/* NOTE: grids that overlap the gameplay rect are NOT skipped. The near pass admits a static by its own
			 * rect + frustum tests, so a boundary grid holds statics the near pass rejected (beyond the gameplay
			 * far plane) that the visual volume accepts; skipping the grid left a ring of missing scenery. The
			 * exclusion is per INSTANCE below, using the near pass's exact admission test. */
			rpGridSectionAddress = CIndexedSet__GetROMAddressAndSize(&isGridSectionsV,
							pThis->m_rpGridSectionsAddress, indicesV[cGridV], &gridSectionSize);

			pBounds->m_pceGridSection = NULL;
			CCartCache__RequestBlock(&pThis->m_Cache, pThis,
							(pfnCACHENOTIFY) CScene__DecompressGridSection, NULL,
							&pBounds->m_pceGridSection, rpGridSectionAddress, gridSectionSize,
							"Grid Section");

			if (!pBounds->m_pceGridSection)
				continue;

			CIndexedSet__ConstructFromRawData(&isGridSectionV,
							CCacheEntry__GetData(pBounds->m_pceGridSection), FALSE);

			if (CIndexedSet__GetBlockCount(&isGridSectionV))
			{
				pbStaticV = CIndexedSet__GetBlock(&isGridSectionV, 0);
				CUnindexedSet__ConstructFromRawData(&usStaticInstances, pbStaticV, FALSE);
				staticsV = CUnindexedSet__GetBasePtr(&usStaticInstances);
				nStatV = CUnindexedSet__GetBlockCount(&usStaticInstances);

				for (cStatV=0; cStatV<nStatV; cStatV++)
				{
					pInstV = &staticsV[cStatV];
					/* exactly-once: the near pass drew (or queued) this static iff its grid was in the gameplay
					 * query AND it passed these three tests; anything it admitted is not drawn again here */
					if (    CBoundsRect__IsOverlapping(&pBounds->m_BoundsRect, &view_bounds_rect)
						 && CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &pInstV->m_Bounds)
						 && CViewVolume__IsOverlappingBounds(&view_volume, &pInstV->m_Bounds)
						 && CScene__IsActive(pThis, pInstV))
						continue;
					if (CEngineApp__FarVisibleBounds(&pInstV->m_Bounds) && CScene__IsActive(pThis, pInstV))
					{
						/* an emitter beyond the anim rect sends no events, so its flame does not exist: draw a still one */
						if ((pInstV->m_dwFlags & STATIC_INSTANCE_HASEVENTS) && !CBoundsRect__IsOverlappingBounds(&anim_bounds_rect, &pInstV->m_Bounds))
							CParticleSystem__FarEmitterConsider(pInstV);
						if (pInstV->m_dwFlags & STATIC_INSTANCE_TRANSPARENCY)
						{
							/* the gameplay list takes it as before (game state); else the far list (see FAR TRANSLUCENT SCENERY) */
							if (pThis->m_nTransparentInstances < FARVIS_STOCK_TRANSP_ROOM)
								(void) CScene__TryAddTransparentInstance(pThis, &pInstV->ih);
							else if (!CEngineApp__FarFoggedOut(&pInstV->m_Bounds))
							{
								xc2 = pInstV->m_Bounds.m_vMin.x + pInstV->m_Bounds.m_vMax.x + xPos2;
								yc2 = pInstV->m_Bounds.m_vMin.y + pInstV->m_Bounds.m_vMax.y + yPos2;
								zc2 = pInstV->m_Bounds.m_vMin.z + pInstV->m_Bounds.m_vMax.z + zPos2;
								CScene__FarTranspConsider(&pInstV->ih, xc2*xc2 + yc2*yc2 + zc2*zc2);
							}
						}
						else
							CGameStaticInstance__Draw(pInstV, ppDLP,
									&pThis->m_Cache, pThis->m_pceTextureSetsIndex);
					}
				}
				CUnindexedSet__Destruct(&usStaticInstances);

				/* Simple instances (pickups, warps, morphs) through the no-advance far draw, which tests the visual
				 * frustum itself. Exactly-once: skipped when the near pass's draw admitted it (grid in the gameplay
				 * query AND the anim rect, view rect and view volume tests of CGameSimpleInstance__Draw). A translucent
				 * one goes to the far translucent simples' list, drawn cache neutral in depth order. */
				CUnindexedSet__ConstructFromRawData(&usSimpleInstances, CIndexedSet__GetBlock(&isGridSectionV, 1), FALSE);
				simplesV = CUnindexedSet__GetBasePtr(&usSimpleInstances);
				nSimpV = CUnindexedSet__GetBlockCount(&usSimpleInstances);
				for (cSimpV=0; cSimpV<nSimpV; cSimpV++)
				{
					pSimpV = &simplesV[cSimpV];
					if ((pSimpV->m_wFlags & SIMPLE_FLAG_GONE) || !CScene__IsActive(pThis, pSimpV))
						continue;
					if (    CBoundsRect__IsOverlapping(&pBounds->m_BoundsRect, &view_bounds_rect)
						 && CBoundsRect__IsOverlappingBounds(&anim_bounds_rect, &pSimpV->m_Bounds)
						 && CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &pSimpV->m_Bounds)
						 && CViewVolume__IsOverlappingBounds(&view_volume, &pSimpV->m_Bounds))
						continue;
					if (!(pSimpV->m_wFlags & SIMPLE_FLAG_TRANSPARENCY))
						CGameSimpleInstance__DrawFarBand(pSimpV, ppDLP, &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
					else if (    (pSimpV->m_wFlags & SIMPLE_FLAG_VISIBLE) && CEngineApp__FarVisibleBounds(&pSimpV->m_Bounds)
							  && !CEngineApp__FarFoggedOut(&pSimpV->m_Bounds))
					{
						xc2 = 2*pSimpV->ah.ih.m_vPos.x + xPos2;
						yc2 = 2*pSimpV->ah.ih.m_vPos.y + yPos2;
						zc2 = 2*pSimpV->ah.ih.m_vPos.z + zPos2;
						CScene__FarTranspConsider(&pSimpV->ah.ih, xc2*xc2 + yc2*yc2 + zc2*zc2);
					}
				}
				CUnindexedSet__Destruct(&usSimpleInstances);
			}
			CIndexedSet__Destruct(&isGridSectionV);
		}

		CIndexedSet__Destruct(&isGridSectionsV);
	}
#endif

	CIndexedSet__Destruct(&isGridSections);
}

#ifdef PLATFORM_PORT
/* Transparent-list census (owner decision: drops are bounded and VISIBLE). One line per ~600 presents on the 3DS
 * boot log / stderr on host, only when something changed: high-water mark, actors/statics that took the
 * immediate-dispatch overflow path, and the farthest far translucent entries the full far list left out. */
static void CScene__ListCapReport(void)
{
	static unsigned s_lastKey;
	unsigned key = g_lcsColl.att * 3u + g_lcsColl.high * 7u + g_lcsEvents.high * 11u + g_lcsAnim.high * 13u + g_lcsColl.firstDrop + g_lcsEvents.firstDrop + g_lcsAnim.firstDrop + (g_lcsColl.att - g_lcsColl.acc) + (g_lcsEvents.att - g_lcsEvents.acc) + (g_lcsAnim.att - g_lcsAnim.acc);
	if (key == s_lastKey) return;
	s_lastKey = key;
#ifdef PLATFORM_3DS
	{ extern void plat3dsLogv(const char *, ...);
	  plat3dsLogv("[listcap] coll att=%u acc=%u high=%u/%d firstDrop=%u | events att=%u acc=%u high=%u/%d firstDrop=%u | anim att=%u acc=%u high=%u/%d firstDrop=%u",
	              g_lcsColl.att, g_lcsColl.acc, g_lcsColl.high, COLLISION_MAX_INSTANCES, g_lcsColl.firstDrop,
	              g_lcsEvents.att, g_lcsEvents.acc, g_lcsEvents.high, STATICEVENTS_MAX_INSTANCES, g_lcsEvents.firstDrop,
	              g_lcsAnim.att, g_lcsAnim.acc, g_lcsAnim.high, MAX_ACTIVE_ANIM_INSTANCES, g_lcsAnim.firstDrop); }
#else
	{ extern int fprintf(void *, const char *, ...); extern void *stderr;
	  fprintf(stderr, "[listcap] coll att=%u acc=%u high=%u/%d firstDrop=%u | events att=%u acc=%u high=%u/%d firstDrop=%u | anim att=%u acc=%u high=%u/%d firstDrop=%u\n",
	              g_lcsColl.att, g_lcsColl.acc, g_lcsColl.high, COLLISION_MAX_INSTANCES, g_lcsColl.firstDrop,
	              g_lcsEvents.att, g_lcsEvents.acc, g_lcsEvents.high, STATICEVENTS_MAX_INSTANCES, g_lcsEvents.firstDrop,
	              g_lcsAnim.att, g_lcsAnim.acc, g_lcsAnim.high, MAX_ACTIVE_ANIM_INSTANCES, g_lcsAnim.firstDrop); }
#endif
}

/* The once-per-600-presents report body is out of line: it was being inlined into CScene__DrawTransparentInstances,
 * doubling that function's code size for a path that runs 0.17% of the time. */
static __attribute__((noinline)) void CScene__TransparentDropReportBody(void)
{
	static unsigned s_lastHigh, s_lastOv, s_lastDrop;
	CScene__ListCapReport();
	if ((unsigned) s_nTransparentHigh == s_lastHigh && (unsigned) s_nTransparentOverflow == s_lastOv && g_nFarTranspDrops == s_lastDrop)
		return;
	s_lastHigh = (unsigned) s_nTransparentHigh; s_lastOv = (unsigned) s_nTransparentOverflow; s_lastDrop = g_nFarTranspDrops;
#ifdef PLATFORM_3DS
	{ extern void plat3dsLogv(const char *, ...);
	  plat3dsLogv("[transp] high=%u/%d overflow=%u farDrops=%u", s_lastHigh, MAX_TRANSPARENT_INSTANCES, s_lastOv, s_lastDrop); }
#else
	{ extern int fprintf(void *, const char *, ...); extern void *stderr;
	  fprintf(stderr, "[transp] high=%u/%d overflow=%u farDrops=%u\n", s_lastHigh, MAX_TRANSPARENT_INSTANCES, s_lastOv, s_lastDrop); }
#endif
}

static void CScene__TransparentDropReport(void)
{
	static unsigned s_n;
	if ((++s_n % 600) != 0) return;
	CScene__TransparentDropReportBody();
}
#endif

void CScene__DrawTransparentInstances(CScene *pThis, Gfx **ppDLP)
{
#ifdef PLATFORM_PORT
	CScene__TransparentDropReport();
	CScene__FarTranspAdmit(pThis);
#endif
	CInstanceHdr			*pInstance;
	CGameStaticInstance	*pStatic;
	int						cInst, nInsts;
	float						xCenter2, yCenter2, zCenter2,
								xPos2, yPos2, zPos2;
	SortStruct				sorts[MAX_SORT], *pSort;
	CEngineApp				*pApp;

	TUROK_CLIP(*ppDLP, FRUSTRATIO_1);

	pApp = GetApp();

	xPos2 = -2*CEngineApp__GetEyePos(pApp).x;
	yPos2 = -2*CEngineApp__GetEyePos(pApp).y;
	zPos2 = -2*CEngineApp__GetEyePos(pApp).z;

	nInsts = pThis->m_nTransparentInstances;
	for (cInst=0; cInst<nInsts; cInst++)
	{
		pInstance = pThis->m_pTransparentInstances[cInst];
		pSort = &sorts[cInst];

		switch (pInstance->m_Type)
		{
			case I_STATIC:
				pStatic = (CGameStaticInstance*) pInstance;

				xCenter2 = pStatic->m_Bounds.m_vMin.x + pStatic->m_Bounds.m_vMax.x + xPos2;
				yCenter2 = pStatic->m_Bounds.m_vMin.y + pStatic->m_Bounds.m_vMax.y + yPos2;
				zCenter2 = pStatic->m_Bounds.m_vMin.z + pStatic->m_Bounds.m_vMax.z + zPos2;
				break;

			case I_SIMPLE:
			case I_ANIMATED:
				xCenter2 = 2*pInstance->m_vPos.x + xPos2;
				yCenter2 = 2*pInstance->m_vPos.y + yPos2;
				zCenter2 = 2*pInstance->m_vPos.z + zPos2;
				break;
		}

		pSort->p = pInstance;
		pSort->dist = xCenter2*xCenter2 + yCenter2*yCenter2 + zCenter2*zCenter2;
	}

	qsort(sorts, nInsts, sizeof(SortStruct), SortCompare, SortSwap);

	// draw
	for (cInst=0; cInst<nInsts; cInst++)
	{
		pInstance = (CInstanceHdr*) sorts[cInst].p;
#ifdef PLATFORM_PORT
		CScene__DrawFarTransparent(pThis, ppDLP, sorts[cInst].dist);	/* the far entries behind this one */
#endif

		switch (pInstance->m_Type)
		{
			case I_STATIC:
				CGameStaticInstance__Draw((CGameStaticInstance*) pInstance, ppDLP,
												  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
				break;

			case I_SIMPLE:
				CGameSimpleInstance__Draw((CGameSimpleInstance*) pInstance, ppDLP,
												  &pThis->m_Cache, pThis->m_pceTextureSetsIndex);
				break;

			case I_ANIMATED:
				CGameObjectInstance__Draw((CGameObjectInstance*) pInstance, ppDLP,
												  pThis->m_pceTextureSetsIndex);
				break;
		}
	}
#ifdef PLATFORM_PORT
	CScene__DrawFarTransparent(pThis, ppDLP, -1.0f);	/* the rest, and the list is empty for the next frame */
#endif
}


#define SKY_LEVELS	2
#define SKY_DROP 		13
#define TRACK_HEIGHT_MULT	0.5f
#define SKY_XSPEED	(0.075f*SCALING_FACTOR)
#define SKY_ZSPEED	(0.15f*SCALING_FACTOR)
void CScene__DrawSky(CScene *pThis, Gfx **ppDLP)
{
	static Vtx				fv[2][SKY_LEVELS][5][3];
	int						v, l,
								side;
	Vtx						*pVert;
	float						height,
								offsetX, offsetZ,
								divisor, farClip,
								minX, minZ, maxX, maxZ,
								t;
	CVector3					sv[3], vv[3], vAB, vBC, vCross, vC[5], vA, vB;
	CTextureInfo			textureInfo;
	static float			cFrame = 0;
	int						cAnimFrame;
	int						skyTileShift = 15;   /* the RDP tile shift the sky loads its bitmap with (below) */
	static float			cScrollX = 0;
	static float			cScrollZ = 0;
	BOOL						underWater, lookingUp;
	CROMRegionSet			*pRegionSet;
	float						waterOffset,
								skyDistance,
								opacValue;
	BYTE						nearColor[4], farColor[4];
#ifdef PLATFORM_PORT
	/* GBI-free S6: the fan below is rebuilt every frame from the frustum corners, so it cannot
	 * ride S1's content-hashed static mesh. Accumulate the same 3 vertices per side and stage ONE
	 * dynamic draw (tgfx_native_stage_dyn_state) replayed at a NOOP marker — see findings/
	 * dynamic-staged-draw-transport.md for why the marker (not a direct call) is required. */
	TGfxVtxDyn				skyDyn[2*SKY_LEVELS*4*3];
	int						nSkyDyn = 0, vd, inView;
	BOOL						skyNative;
	/* The sky fan is always built from the GAMEPLAY frustum corners and clipped to the gameplay view_volume. Under the
	 * split policy that is the stock far plane (m_FarClip is not slider-scaled) and the /drawdist corner clamp is
	 * skipped; when the split is off (PC coupled) the clamp applies. The VISUAL corners are not used for the sky (see
	 * the note where skyCorners is chosen). */
	CVector3					*skyCorners;
	CViewVolume				*skyVol;
	int							skyClampDrawdist;
#endif

#ifdef PLATFORM_PORT
	s_SkyMirror.n = 0;
#endif
	if (!pThis->m_pPlayer)
		return;

	if (!pThis->m_SkyTextureReady || !pThis->m_LevelInfoReceived)
		return;

	if (!CTextureLoader__RequestTextureSet(&pThis->m_SkyTextureLoader, &pThis->m_Cache, "Sky Texture Set"))
		return;

	CTextureLoader__GetTextureInfo(&pThis->m_SkyTextureLoader, &textureInfo);
	if (!textureInfo.m_nBitmaps)
		return;

	pRegionSet = CScene__GetRegionAttributes(pThis, pThis->m_pPlayer->ah.ih.m_pCurrentRegion);
	if (!pRegionSet)
		return;

	// is sky present for this region ?
	if (!(pRegionSet->m_dwFlags & REGFLAG_SKY))
		return;


	cFrame += frame_increment;
	if (cFrame >= textureInfo.m_nBitmaps)
		cFrame -= textureInfo.m_nBitmaps;
	cAnimFrame = cFrame/textureInfo.m_pFormat->m_PlaybackSpeed;

	farClip = 200*SCALING_FACTOR;

	divisor = 2.0f*farClip*(SKY_LEVELS+1);
	cScrollX += (frame_increment*sky_speed_scaler*SKY_XSPEED)*GetApp()->m_SkySpeed/100.0f;
	if (cScrollX > divisor)
		cScrollX -= divisor;

	cScrollZ += (frame_increment*sky_speed_scaler*SKY_ZSPEED)*GetApp()->m_SkySpeed/100.0f;
	if (cScrollZ > divisor)
		cScrollZ -= divisor;

	CTextureLoader__LoadTexture(&pThis->m_SkyTextureLoader, ppDLP,
										 cAnimFrame % textureInfo.m_nBitmaps, 0,
										 (1 << textureInfo.m_pFormat->m_WidthShift) * 384,
										 (1 << textureInfo.m_pFormat->m_HeightShift) * 384,
										 G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
										 skyTileShift);

  	TUROK_MATRIX(ppDLP, &mtx_identity, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
#ifdef PLATFORM_PORT
	{
		/* ★ A native draw must never be staged WITHOUT its texture: TGFX_NULL makes the shader
		 * sample t0 = (1,1,1,1), so `(ENV-SHADE)*TEXEL0+SHADE` collapses to ENV and the fan paints a
		 * flat, opaque-ish colour over the whole sky band (this was the iter-36 "the native sky
		 * over-paints" result — see findings/s6-sky-texture-publish.md). If the handle is absent the
		 * GBI fan below keeps the sky correct. */
		extern TGfxTex g_turok_native_tex;
		skyNative = (g_turok_native_tex != TGFX_NULL) ? TRUE : FALSE;
	}
#endif

	// makes sky look better (due to alpha values interpolation)
	TUROK_CLIP(*ppDLP, FRUSTRATIO_1);

	TUROK_GEOM_CLR(*ppDLP, G_FOG);
   TUROK_CYCLE(*ppDLP, G_CYC_1CYCLE);

	CGeometry__SetRenderMode(ppDLP, G_RM_ZB_CLD_SURF__G_RM_ZB_CLD_SURF2);


	switch (textureInfo.m_pFormat->m_Format)
	{
		case TEXTURE_FORMAT_CI4_IA:
			CGeometry__SetCombineMode(ppDLP, G_CC_ROB_PSEUDOCOLOR_SHADEALPHA__G_CC_ROB_PSEUDOCOLOR_SHADEALPHA);

			nearColor[0] = pThis->m_LevelInfo.m_BlackColor[0];
			nearColor[1] = pThis->m_LevelInfo.m_BlackColor[1];
			nearColor[2] = pThis->m_LevelInfo.m_BlackColor[2];

			farColor[0] = pThis->m_LevelInfo.m_BlackColor[0];
			farColor[1] = pThis->m_LevelInfo.m_BlackColor[1];
			farColor[2] = pThis->m_LevelInfo.m_BlackColor[2];
			break;

		case TEXTURE_FORMAT_CI4_RGBA:
		case TEXTURE_FORMAT_CI8_RGBA:
			CGeometry__SetCombineMode(ppDLP, G_CC_MODULATERGB__G_CC_MODULATERGB);

			nearColor[0] = 255;
			nearColor[1] = 255;
			nearColor[2] = 255;

			farColor[0] = 255;
			farColor[1] = 255;
			farColor[2] = 255;

			break;

		default:
			break;
	}


  	TUROK_GEOM_CLR(*ppDLP, G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN);
  	TUROK_GEOM_SET(*ppDLP, G_SHADE | G_SHADING_SMOOTH);

	underWater = FALSE;
	if (pRegionSet)
	{
		if (pRegionSet->m_dwFlags & REGFLAG_HASWATER)
		{
			waterOffset = min(2*SCALING_FACTOR, (pRegionSet->m_WaterElevation - (CEngineApp__GetEyePos(GetApp()).y))/2);

			underWater = (CEngineApp__GetEyePos(GetApp()).y < pRegionSet->m_WaterElevation);
		}
	}
	
	// Set sky height, (leave the same in cinema modes)
	if ((!CCamera__InCinemaMode(&GetApp()->m_Camera)) || (!pThis->m_SkyHeightSet))
	{
		pThis->m_SkyHeightSet = TRUE ;

		if (underWater)
			pThis->m_SkyHeight = pRegionSet->m_WaterElevation + ((SKY_LEVELS-1)*SKY_DROP*SCALING_FACTOR) - waterOffset;
		else
			pThis->m_SkyHeight = (TUROK_EYE_HEIGHT + GetApp()->m_SkyElevation)*SCALING_FACTOR + GetApp()->m_YPos*TRACK_HEIGHT_MULT;
	}


	lookingUp = (GetApp()->m_vTCorners[1].y + GetApp()->m_vTCorners[2].y + GetApp()->m_vTCorners[3].y + GetApp()->m_vTCorners[4].y)*0.25f > GetApp()->m_vTCorners[0].y;

#ifdef PLATFORM_PORT
	skyCorners = GetApp()->m_vTCorners; skyVol = &view_volume; skyClampDrawdist = 1;
	/* Split: m_FarClip is already the stock value, so the gameplay corners + view_volume reproduce the 1x sky
	 * exactly (the sky's texcoord span is the fixed 200*SCALING_FACTOR, so a visual-far fan would shear). The
	 * world still extends to the visual far; the sky is depth-tested behind it. The drawdist clamp is off because
	 * m_FarClip is not slider-scaled here. */
	if (turok_far_split()) skyClampDrawdist = 0;
#endif

	for (l=0; l<SKY_LEVELS; l++)
	{
		// copy corners to vC
		for (v=0; v<5; v++)
#ifdef PLATFORM_PORT
			vC[v] = skyCorners[v];
#else
			vC[v] = GetApp()->m_vTCorners[v];
#endif

#ifdef PLATFORM_PORT
		/* DRAW-DISTANCE SLIDER must NOT distort the sky. The sky fan is built from the frustum far-corners
		 * (m_vTCorners), then each corner is clipped to the view-volume FAR plane below. The slider multiplies
		 * the region far clip (m_FarClip) by g_cfg_drawdist (tengine.c), which pushes that far plane out — so
		 * at 3x the sky corners are clipped 3x farther, and the flat sky plane's texcoords (fixed farClip
		 * below) no longer match the 3x-larger span, shearing the sky into a warped "ceiling". Clamp each sky
		 * corner to the STOCK far distance from the eye (m_FarClip / drawdist) so the sky is built as if the
		 * slider were at 1x; the WORLD geometry still extends to the full far clip. vC[0] is the eye/center.
		 * On the split policy this clamp is skipped (skyClampDrawdist==0): m_FarClip is already the stock
		 * gameplay value there, and the sky is built from the VISUAL corners + clipped to the VISUAL far plane. */
		{ extern float g_cfg_drawdist;
		  if (skyClampDrawdist && g_cfg_drawdist > 1.0f) { float maxd = GetApp()->m_FarClip / g_cfg_drawdist; int q;
		    for (q = 1; q < 5; q++) {
		      float dx = vC[q].x - vC[0].x, dy = vC[q].y - vC[0].y, dz = vC[q].z - vC[0].z;
		      float d = (float)sqrt(dx*dx + dy*dy + dz*dz);
		      if (d > maxd) { float s = maxd / d;
		        vC[q].x = vC[0].x + dx*s; vC[q].y = vC[0].y + dy*s; vC[q].z = vC[0].z + dz*s; } } } }
#endif

		height = pThis->m_SkyHeight - (l*SKY_DROP*SCALING_FACTOR);

		// don't let sides go thorough far clip

		vA.x = vC[0].x;
		vA.y = height;
		vA.z = vC[0].z;

		for (v=1; v<5; v++)
		{
			vB.x = vC[v].x;
			vB.y = height;
			vB.z = vC[v].z;

#ifdef PLATFORM_PORT
			t = CViewVolume__Intersect(skyVol, VOLUME_FAR_PLANE, &vA, &vB);
#else
			t = CViewVolume__Intersect(&view_volume, VOLUME_FAR_PLANE, &vA, &vB);
#endif
			if ((t >= 0) && (t < 1.01f))
			{
				vC[v].x = BlendFLOAT(t, vC[0].x, vC[v].x);
				vC[v].y = height;
				vC[v].z = BlendFLOAT(t, vC[0].z, vC[v].z);
			}
		}


		for (side=0; side<4; side++)
		{
			switch (side)
			{
				case 0:
					vv[0] = sv[0] = vC[0];
					vv[1] = sv[1] = vC[1];
					vv[2] = sv[2] = vC[3];
					break;

				case 1:
					vv[0] = sv[0] = vC[0];
					vv[1] = sv[1] = vC[3];
					vv[2] = sv[2] = vC[4];
					break;

				case 2:
					vv[0] = sv[0] = vC[0];
					vv[1] = sv[1] = vC[4];
					vv[2] = sv[2] = vC[2];
					break;

				case 3:
					vv[0] = sv[0] = vC[0];
					vv[1] = sv[1] = vC[2];
					vv[2] = sv[2] = vC[1];
					break;
			}

			for (v=0; v<3; v++)
			{
				// slow down sky movement
				sv[v].x -= 0.5f*vv[0].x;
				sv[v].z -= 0.5f*vv[0].z;

				sv[v].x += cScrollX;
				sv[v].z += cScrollZ;
			}

			CVector3__Subtract(&vAB, &vv[1], &vv[0]);
			CVector3__Subtract(&vBC, &vv[2], &vv[1]);
			CVector3__Cross(&vCross, &vAB, &vBC);

#ifdef PLATFORM_PORT
			/* the side the view does not see is the one a camera mirrored at the water does */
			inView = lookingUp ^ (vCross.y <= 0);
			if (inView || g_cfg_fx_water == TURFX_WATER_MIRROR)
#else
			if (lookingUp ^ (vCross.y <= 0))
#endif
			{
				maxX = max(sv[0].x, max(sv[1].x, sv[2].x));
				minX = min(sv[0].x, min(sv[1].x, sv[2].x));
				maxZ = max(sv[0].z, max(sv[1].z, sv[2].z));
				minZ = min(sv[0].z, min(sv[1].z, sv[2].z));

				divisor = 2.0f*farClip*(l+1);
				if (maxX >= divisor)
					offsetX = ((int) (maxX/divisor)) * -divisor;
				else if (minX <= -divisor)
					offsetX = ((int) (minX/divisor)) * divisor;
				else
					offsetX = 0;

				if (maxZ >= divisor)
					offsetZ = ((int) (maxZ/divisor)) * -divisor;
				else if (minZ <= -divisor)
					offsetZ = ((int) (minZ/divisor)) * divisor;
				else
					offsetZ = 0;

				for (v=0; v<3; v++)
				{
					pVert = &fv[even_odd][l][side][v];

					pVert->v.ob[0] = (short) vv[v].x;
					pVert->v.ob[1] = (short) height;
					pVert->v.ob[2] = (short) vv[v].z;

					pVert->v.flag = 0;

					/* These run past the 16-bit range (the negative wrap offset above moves them away from
					 * zero) and rely on the conversion wrapping, which repeats the texture seamlessly. */
					pVert->v.tc[0] = TUROK_F2S16((sv[v].x + offsetX) * (16384.0f/((l+1)*farClip)));
					pVert->v.tc[1] = TUROK_F2S16((sv[v].z + offsetZ) * (16384.0f/((l+1)*farClip)));

					if (v)
					{
						pVert->v.cn[0] = farColor[0];
						pVert->v.cn[1] = farColor[1];
						pVert->v.cn[2] = farColor[2];

						pVert->v.cn[3] = 0;
					}
					else
					{
						pVert->v.cn[0] = nearColor[0];
						pVert->v.cn[1] = nearColor[1];
						pVert->v.cn[2] = nearColor[2];

#define BOTTOM_OPAC	127
#define TOP_OPAC		200

						if (l)
							opacValue = BOTTOM_OPAC;
						else
							opacValue = TOP_OPAC;

						skyDistance = fabs(vv[0].y - height);

#define SKY_FADE_DISTANCE			(6*SCALING_FACTOR)
#define SKY_FADE_GONE_FRACTION	0.25f
						if (skyDistance < SKY_FADE_DISTANCE)
						{
							opacValue = max(0, skyDistance - (SKY_FADE_GONE_FRACTION*SKY_FADE_DISTANCE))
											* opacValue / ((1.0 - SKY_FADE_GONE_FRACTION)*SKY_FADE_DISTANCE);
						}

						pVert->v.cn[3] = (BYTE) opacValue;

					}
				}

#ifdef PLATFORM_PORT
				if (skyNative && ((inView ? nSkyDyn : s_SkyMirror.n) + 3 <= (int) (sizeof(skyDyn)/sizeof(skyDyn[0]))))
				{
					/* the same 3 vertices the gSPVertex below hands the RSP cache, as WORLD floats:
					 * the sky's modelview is the identity (`mtx_identity`), so ob[] == world space. */
					for (vd=0; vd<3; vd++)
					{
						Vtx			*pv = &fv[even_odd][l][side][vd];
						TGfxVtxDyn	*pd = inView ? &skyDyn[nSkyDyn++] : &s_SkyMirror.v[s_SkyMirror.n++];

						pd->x = (float) pv->v.ob[0];
						pd->y = (float) pv->v.ob[1];
						pd->z = (float) pv->v.ob[2];
						/* raw 10.5 texcoord; the material's tex_scale carries the RSP multiplier
						 * (the gSPTexture in CTextureLoader__LoadTexture uses width*384 for the sky). */
						pd->u = (float) pv->v.tc[0];
						pd->v = (float) pv->v.tc[1];
						pd->rgba[0] = pv->v.cn[0];
						pd->rgba[1] = pv->v.cn[1];
						pd->rgba[2] = pv->v.cn[2];
						pd->rgba[3] = pv->v.cn[3];
					}
				}
				else
#endif
				{
					/* ★ P5 (`TUROK_GBI_DL`): this is one of the only two DRAW emits in scene.c (the
					 * other is the staging-failure fan below); everything else the file emits is state
					 * AUTHORITY (clip ratio, G_FOG clear, cycle type, env colour, the identity matrix) that
					 * a native draw still reads through the interpreter at its marker, so it stays. */
				}
			}
		}
	}

#ifdef PLATFORM_PORT
	/* ONE staged draw replaces every sky triangle of this frame: they all share the state set
	 * above (texture, combine/render mode, cleared G_FOG, identity modelview) and the marker sits
	 * exactly where the fan was in the DL, so the replay keeps DL order. */
	if (skyNative && (nSkyDyn >= 3 || s_SkyMirror.n >= 3))
	{
		extern TGfxTex	g_turok_native_tex;
		TGfxMaterial	mat;
		TGfxDrawState	ds;
		DWORD			multU, multV;
		float			texW, texH, shiftScale;
		int				i;

		multU = ((DWORD) 1 << textureInfo.m_pFormat->m_WidthShift) * 384;
		multV = ((DWORD) 1 << textureInfo.m_pFormat->m_HeightShift) * 384;
		texW  = (float) (1 << textureInfo.m_pFormat->m_WidthShift);
		texH  = (float) (1 << textureInfo.m_pFormat->m_HeightShift);

		mat.key.combine = (uint16_t) current_combine_mode;
		mat.key.render  = (uint16_t) current_render_mode;
		mat.key.flags   = 0;   /* unlit, unfogged (G_FOG cleared above), wrapping, two sided */
		mat.tex         = (pThis->m_SkyTextureLoader.m_rpTextureSet) ? g_turok_native_tex : TGFX_NULL;
		mat.prim[0] = mat.prim[1] = mat.prim[2] = mat.prim[3] = 255;
		for (i = 0; i < 3; i++)
			mat.env[i] = (textureInfo.m_pFormat->m_Format == TEXTURE_FORMAT_CI4_IA)
			             ? pThis->m_LevelInfo.m_WhiteColor[i] : 255;
		mat.env[3]      = 255;
		mat.prim_lod    = (BYTE) textureInfo.m_pFormat->m_Effect;
		/* ★ S6 TILE SHIFT. Fast3D applies the RDP tile's 4-bit `shift` to the texel coordinate
		 * (port/fast3d/gfx_pc.cpp:2046-2062): shifts>10 behaves as a LEFT shift by (16-shifts)
		 * (= a negative shift in two's complement), else a right shift. The sky is the ONLY
		 * Turok caller that passes a non-zero shift (15 here; geometry.c:1094 / particle.c:2769
		 * pass G_TX_NOLOD=0), so before this the native fan sampled the sky bitmap at HALF the
		 * reference's texel rate — same screen position, different texels, which is exactly the
		 * pitch-1.0 residual (findings/s6-sky-residual-is-the-tile-shift.md). Applied to the
		 * texel-space quantities (tex_scale + tex_q), so both the plain and the quantized UV
		 * path and BOTH backends (tgfx_gl / tgfx_c3d) pick it up from the same field. */
		shiftScale = (skyTileShift > 10) ? (float) (1 << (16 - skyTileShift))
		                                : 1.0f / (float) (1 << skyTileShift);
		mat.tex_scale_s = ((float) multU / 65536.0f) / 32.0f / texW * shiftScale;
		mat.tex_scale_t = ((float) multV / 65536.0f) / 32.0f / texH * shiftScale;
		mat.tex_q_s     = (float) multU / 65536.0f * shiftScale;
		mat.tex_q_t     = (float) multV / 65536.0f * shiftScale;

		/* T3: this draw owns its state. The frame base supplies fog colour/mul/off, the aspect
		 * triple and dsp (the depth-source bit the frame feeds track); the sky's own state block
		 * above supplies the rest. */
		ds = *tgfx_drawstate_get_frame();
		/* cy2: the sky's reference cycle op at the G_FOG clear above was G_CYC_1CYCLE (its
		 * TUROK_CYCLE walk feed was removed in T6) -> index 0 -> off. */
		ds.cy2 = 0;
		/* df/du/dc/zm: the sky's own CGeometry__SetRenderMode immediately after the clear. The
		 * mirror holds the RESOLVED emit word (geometry.c translates the ZB_CLD_SURF request to
		 * G_RM_PASS|G_RM_ZB_CLD_SURF2, and QUACKMODE swaps the tail to ZB_OPA_SURF2), which is
		 * exactly the word the walk holds. No render-mode emit runs between that call and this
		 * stage (the fan loop only fills vertices; the only later mode emits are geometry), so
		 * the global mirror still holds the sky's word. */
		tgfx_drawstate_apply_rendermode(&ds, tgfx_drawstate_last_rendermode());
		/* gf: the sky's own TUROK_GEOM_CLR(G_FOG) above cleared it -> 0. The GEOM_CLR/SET pair that
		 * follows at the texture-format switch does not touch G_FOG, so the funnel mirror stays 0. */
		ds.gf = tgfx_drawstate_last_geomfog() ? 1 : 0;
		/* dt = ((zbuf || dsp) && cycle in {0,1}) ? 1 : 0; cycle is 0 (1-cycle) and zbuf is
		 * rspinit_dl's G_ZBUFFER (the sky never clears it) -> 1 regardless of dsp. */
		ds.dt = ((tgfx_drawstate_last_zbuf() != 0) || (ds.dsp != 0)) ? 1 : 0;
		if (nSkyDyn >= 3)
			tgfx_native_stage_dyn_state(skyDyn, nSkyDyn, &mat, TGFX_PRIM_TRIS, &ds);
		s_SkyMirror.mat = mat;
		s_SkyMirror.ds = ds;
		if (g_cfg_fx_water)		/* graphics effects: the sky plane the water reflects (turok_fx.h) */
			turok_fx_sky_publish(&mat, cScrollX, cScrollZ, pThis->m_SkyHeight, 200*SCALING_FACTOR);
	}
#endif
}

#ifdef PLATFORM_PORT
/* SEQ-PRELOAD (perf item 12): request every music tune this level can play (distinct m_MusicID of the
 * level's region sets, plus MUSIC_UNDERWATER) through the normal cart-cache path so its DMA + RNC unpack
 * happens now (level start) rather than on the region-crossing frame. pfnStore(pNotifyPtr = tune id,
 * &pce) copies the decompressed bytes into a private per-tune slot (audio.c), because the cart cache is
 * LRU and streaming evicts old entries long before the first crossing. Only WHEN the decompress happens
 * moves, never which data plays or when. Skipped when the pool is tight so level data is never evicted. */
#define SEQPRELOAD_MIN_FREE		(128*1024)
void CScene__PreloadMusic(CScene *pThis, pfnCACHENOTIFY pfnStore)
{
	CIndexedSet		isCollision;
	CUnindexedSet	usAttr;
	CROMRegionSet	*rs;
	CCacheEntry		*pceWarm = NULL;
	unsigned char	seen[256];
	int				i, n, total, largest;

	if (!cache_is_valid || !pThis->m_pceCollision)
		return;

	CIndexedSet__ConstructFromRawData(&isCollision, CCacheEntry__GetData(pThis->m_pceCollision), FALSE);
	CUnindexedSet__ConstructFromRawData(&usAttr,
		CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegionAttributes), FALSE);
	n  = CUnindexedSet__GetBlockCount(&usAttr);
	rs = (CROMRegionSet*) CUnindexedSet__GetBasePtr(&usAttr);

	memset(seen, 0, sizeof(seen));
	seen[MUSIC_UNDERWATER] = 1;
	for (i = 0; i < n; i++)
		seen[rs[i].m_MusicID] = 1;

	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usAttr);

	for (i = 0; i < 256; i++)
	{
		if (!seen[i])
			continue;
		FreeMem(&total, &largest);
		if (largest < SEQPRELOAD_MIN_FREE)
			break;
		CScene__RequestBinaryBlock(pThis, i, &pceWarm, (void*)(size_t) i, pfnStore);
	}
}
#endif

CROMRegionSet* CScene__GetRegionAttributes(CScene *pThis, CGameRegion *pRegion)
{
	CIndexedSet				isCollision;
	CUnindexedSet			usRegionAttributes;
	CROMRegionSet			*regionSets, *pRegionSet;
	void						*pbRegionAttributes;

	if (!cache_is_valid)
		return NULL;

	if (!pRegion)
		return NULL;

	if (!pThis->m_pceCollision)
		return NULL;

	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE);

	pbRegionAttributes = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegionAttributes);

	CUnindexedSet__ConstructFromRawData(&usRegionAttributes, pbRegionAttributes, FALSE);

	regionSets = (CROMRegionSet*) CUnindexedSet__GetBasePtr(&usRegionAttributes);

	pRegionSet = &regionSets[pRegion->m_nRegionSet];

	CIndexedSet__Destruct(&isCollision);
	CUnindexedSet__Destruct(&usRegionAttributes);

	return pRegionSet;
}


/*****************************************************************************
*
*	Function:		CScene__GeneratePickup()
*
******************************************************************************
*
*	Description:	Creates pickup
*
*	Inputs:			*pThis	-	Ptr to scene
*						*pRegion	-	Ptr to region start position is in
*						vPos		-	Required start position
*						Type		-	Pickup id type (see "aistruct.h")
*
*	Outputs:			Ptr to pickup that was created, or NULL if it failed
*
*****************************************************************************/
CDynamicSimple *CScene__GeneratePickup(CScene *pThis, CGameRegion *pRegion, 
													CVector3 vPos, int nType, FLOAT Time)
{
	CVector3 vVel ;

	// Setup start velocity
	vVel.x = 0 ;
	vVel.y = 0 ;
	vVel.z = 0 ;

	return CSimplePool__CreateSimpleInstance(&pThis->m_SimplePool, nType,
														 vVel,
														 vPos, pRegion, Time) ;
}


/*****************************************************************************
*
*	Function:		CScene__NearestRegion()
*
******************************************************************************
*
*	Description:	Returns closest region to given position
*
*	Inputs:			*pThis	-	Ptr to scene
*						*pvPos	-	Ptr to position
*
*	Outputs:			Ptr to region closest to specified position, or NULL if none
*
*****************************************************************************/
CGameRegion* CScene__NearestRegion(CScene *pThis, CVector3 *pvPos)
{
	float				groundHeight,
						distance, closestDistance ;

	int				cRegion, nRegions ;

	CGameRegion		*pDesired,
						*regions, *pRegion ;
	void				*pbRegions ;
	CIndexedSet		isCollision ;
	CUnindexedSet	usRegions ;

	TUROK_TRACE("A: NearestRegion enter");
	// Collision data should already be in RAM when this is called

	// Set up collision data for parsing
	CIndexedSet__ConstructFromRawData(&isCollision,
												 CCacheEntry__GetData(pThis->m_pceCollision),
												 FALSE) ;

	pbRegions = CIndexedSet__GetBlock(&isCollision, CART_COLLISION_usRegions) ;

	CUnindexedSet__ConstructFromRawData(&usRegions, pbRegions, FALSE) ;

	regions = (CGameRegion*) CUnindexedSet__GetBasePtr(&usRegions) ;
	nRegions = CUnindexedSet__GetBlockCount(&usRegions) ;

	// Search regions
	pDesired = NULL ;
	closestDistance = 0 ;
	for (cRegion=0 ; cRegion < nRegions ; cRegion++)
	{
		pRegion = &regions[cRegion] ;

		// Position in this region?
		if (CGameRegion__InRegion(pRegion, pvPos->x, pvPos->z))
		{
			// Get y distance
			groundHeight = CGameRegion__GetGroundHeight(pRegion, pvPos->x, pvPos->z) ;
			distance = abs(pvPos->y - groundHeight) ;
			if (pDesired)
			{
				// Is this the closest on the y axis?
				if (distance < closestDistance)
				{
					pDesired = pRegion ;
					closestDistance = distance ;
				}
			}
			else
			{
				pDesired = pRegion ;
				closestDistance = distance ;
			}
		}
	}

	CUnindexedSet__Destruct(&usRegions) ;
	CIndexedSet__Destruct(&isCollision) ;

	TUROK_TRACE("A: NearestRegion exit");
	return pDesired ;
}
