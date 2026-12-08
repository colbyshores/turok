// texwarm.c — roadmap M2b: warm the textures THIS LEVEL draws, nearest first, time-boxed.
//
// docs/TEXTURE_CACHE_WARMING_ROADMAP.md, M2b. Port-only (PLATFORM_PORT); the N64 build never
// compiles any of it. Replaces M2's walk of the GLOBAL texture-sets index, which measured worse
// than no warm at warp 2000 (index order spent the budget on sets the level never uses).
//
// WHAT IS WARMED, AND IN WHAT ORDER (measured offline first: tools/texwarm_census.py, commit
// "texwarm M2b-0"):
//   * the level's own population: every graphic object placed by the level (the dynamic
//     usInstances + each grid section's efficient-static / static / simple instances), each
//     object's geometry sections' CROMSection.m_nTextureSet (global set index), plus the
//     level-embedded sky set. On the retail cart this covers every texture a 3000-frame patrol
//     decodes except the held weapon (loaded by type at runtime) and particle effects (spawned
//     at runtime; 10 MB globally, not warmable blind).
//   * ordered by each object's nearest instance FOOTPRINT (XZ AABB) distance from the player at
//     warm start; sky first. A level's population (~9.3 MB at warps 0/2000) exceeds the default
//     8 MB budget, and the order decides what the budget buys: footprint order covered 90% of a
//     patrol's in-level textures within the first ~1.1 MB, index order needed 3.3-4.7 MB.
//
// HOW (all through code paths that already exist):
//   * the level is walked straight from the in-RAM cart (ROM addresses are host pointers into
//     _staticSegmentRomStart on the port; romdata.c). Compressed blocks are copied to an aligned
//     buffer and RNC-decoded with CMP_DecompressData exactly as the cart cache does - privately,
//     so the walk never allocates from, evicts from, or waits on the cart cache.
//   * each (bitmap, palette) is decoded + created + pinned by CTextureLoader__WarmOne (the
//     native decode path, under the level token; identity-indexed by M2b-2).
//   * one step per drawn frame (CScene__Draw), bounded by `texwarm_step_us` of wall time, so no
//     frame carries more than that budget of warm work (M2's whole-set step measured ~3 s
//     watchdog stalls). Stops at `texwarm_budget_kb` of live GPU texture bytes.
//
// The C walk is gated against the Python model: the "[texwarm] enum" line's n/fnv must equal
//   tools/texwarm_census.py --order <level> <x> <z>
// for the same spawn (same floats, same double arithmetic, same tie-break).

#include "stdafx.h"

#ifdef PLATFORM_PORT

#include <stdio.h>
#include <stdint.h>
#ifdef PLATFORM_3DS
#include <malloc.h>		/* mallinfo: main-heap use beside the [texwarm] lines (10 MB on Old 3DS) */
#endif
#include "scene.h"
#include "textload.h"
#include "cartdir.h"
#include "cart.h"
#include "turok_gfx.h"

extern char *getenv(const char *);
extern unsigned long long turokMonoUs(void);	/* os_shim.c: the frame-pacing clock */
extern u32 turokCartBytes(void);				/* romdata.c */
extern u8 _staticSegmentRomStart[];

#define TW_SCALING_FACTOR	(1024.0 / 100.0)	/* scaling.h SCALING_FAR_CLIP / SCALING_MAX_VISIBLE_DISTANCE */

enum { TW_IDLE, TW_GRID, TW_OBJECTS, TW_WARM, TW_DONE };

/* A cart block in memory: `p` points either into the cart blob (raw, owned=0) or into one of the
 * walk's grow-only scratch buffers (owned=0 too: the scratch outlives the block).
 * ★ Scratch, not malloc-per-block (measured on the Old 3DS appliance, 10 MB main heap): a malloc/
 * free pair per grid section / geometry / set block, interleaved with long-lived allocations,
 * fragments the arena - see the [texwarm] heap lines. Three slots, allocated at walk start with
 * room for the retail cart's largest blocks (36 KB packed, 71 KB decompressed geometry), grown
 * only if a block exceeds them, freed when the warm finishes or the level changes. */
typedef struct { BYTE *p; DWORD n; int owned; } TwBlock;
enum { TW_SLOT_PACKED, TW_SLOT_GRID, TW_SLOT_WORK, TW_NSLOTS };
static struct { BYTE *p; DWORD cap; } twScratch[TW_NSLOTS];
static const DWORD twScratchInit[TW_NSLOTS] = { 40u * 1024u, 16u * 1024u, 80u * 1024u };

static BYTE *twSlot(int slot, DWORD need)
{
	if (need > twScratch[slot].cap)
	{
		DWORD cap = twScratch[slot].cap ? twScratch[slot].cap : twScratchInit[slot];
		BYTE *np;
		while (cap < need) cap *= 2;
		free(twScratch[slot].p);	/* contents are never carried over: free first, no realloc copy */
		twScratch[slot].p = NULL; twScratch[slot].cap = 0;
		np = (BYTE *) malloc(cap);
		if (!np) return NULL;
		twScratch[slot].p = np; twScratch[slot].cap = cap;
	}
	return twScratch[slot].p;
}
static void twScratchFree(void)
{
	int i;
	for (i = 0; i < TW_NSLOTS; i++) { free(twScratch[i].p); twScratch[i].p = NULL; twScratch[i].cap = 0; }
}

static struct
{
	int			phase, level;
	double		sx, sz;			/* spawn XZ the order is measured from */
	float		gridDistance;
	/* enumeration */
	TwBlock		grid;			/* the level's grid-sections index */
	int			nGrid, iGrid;
	double		*best;			/* per graphic object: nearest footprint d^2 (< 0 = unseen) */
	int			nObjs;
	int			*objOrder, nOrder, iObj;
	BYTE		*seen;			/* per global set: already in the warm list */
	int			nSets;
	int			*list, nList;	/* warm order: global set index, or -1 = the sky set */
	unsigned	fnv;
	/* warm */
	int			iList, bmp, pal, nBmp, nPal;
	TwBlock		set;
	const void	*setId;
	unsigned	tex, sets, budgetStop;
	unsigned	fail, setfail;	/* WarmOne left no live texture / a set block could not be loaded (alloc/bounds) */
	unsigned long long t0, workUs, maxStepUs;
	unsigned	frames;
} tw;

static void twLog(const char *line);
/* Main-heap state (3DS): newlib arena from sbrk, bytes in use, free inside the arena. */
static void twHeapLog(const char *when)
{
#ifdef PLATFORM_3DS
	struct mallinfo mi = mallinfo();
	char lb[128];
	snprintf(lb, sizeof lb, "[texwarm] heap %s: arena=%u inuse=%u free=%u", when,
			 (unsigned) mi.arena, (unsigned) mi.uordblks, (unsigned) mi.fordblks);
	twLog(lb);
#else
	(void) when;
#endif
}

static void twLog(const char *line)
{
#ifdef PLATFORM_3DS
	extern int g_cfg_debug; extern void plat3dsBootLog(const char *msg);
	if (g_cfg_debug) plat3dsBootLog(line);
#else
	static int s_on = -1;
	if (s_on < 0) s_on = getenv("TUROK_TEXSTATS") != NULL;
	if (s_on) fprintf(stderr, "%s\n", line);
#endif
}

/* ---- big-endian readers over cart bytes (byte-wise: alignment-safe on ARM11) ---- */
static DWORD twBE32(const BYTE *p) { return ((DWORD) p[0] << 24) | ((DWORD) p[1] << 16) | ((DWORD) p[2] << 8) | p[3]; }
static WORD twBE16(const BYTE *p) { return (WORD) ((p[0] << 8) | p[1]); }
static float twBEf(const BYTE *p) { DWORD v = twBE32(p); float f; memcpy(&f, &v, 4); return f; }

/* CIndexedSet child i of a block: [offs[i], offs[i+1]) relative to the block. 0 = absent. */
static int twChild(const BYTE *blk, DWORD n, int i, const BYTE **pc, DWORD *pn)
{
	DWORD cnt, a, b;
	if (n < 8) return 0;
	cnt = twBE32(blk);
	if ((DWORD) i >= cnt || 4 + 4 * (cnt + 1) > n) return 0;
	a = twBE32(blk + 4 + 4 * i);
	b = twBE32(blk + 8 + 4 * i);
	if (a > b || b > n) return 0;
	*pc = blk + a; *pn = b - a;
	return 1;
}

static int twInCart(const BYTE *p, DWORD n)
{
	uintptr_t base = (uintptr_t) _staticSegmentRomStart, a = (uintptr_t) p;
	return a >= base && a + n <= base + turokCartBytes();
}

static void twFree(TwBlock *b)
{
	if (b->owned) free(b->p);
	b->p = NULL; b->n = 0; b->owned = 0;
}

/* Load a block the way the cart cache would hand it to its decompress callback: "RNC" -> copy to
 * an aligned buffer and decompress (CCacheEntry__DoDecompress); otherwise the bytes as they are.
 * `slot` = the scratch the result lives in (valid until the next load into that slot).
 * `copyRaw` = also copy a raw block into the slot (the texture-set data handed to the engine's
 * CIndexedSet readers must be aligned). Returns 0 on any bound/alloc failure. */
static int twLoad(TwBlock *out, const BYTE *src, DWORD n, int copyRaw, int slot)
{
	out->p = NULL; out->n = 0; out->owned = 0;
	if (!src || !twInCart(src, n)) return 0;
	if (n >= 12 && src[0] == 'R' && src[1] == 'N' && src[2] == 'C')
	{
		BYTE *packed = twSlot(TW_SLOT_PACKED, n), *dst;
		DWORD un;
		if (!packed) return 0;
		memcpy(packed, src, n);
		un = CMP_GetDecompressedSize(packed);
		dst = (un && un < 0x1000000u) ? twSlot(slot, un) : NULL;
		if (!dst || !CMP_DecompressData(packed, dst)) return 0;
		out->p = dst; out->n = un;
		return 1;
	}
	if (copyRaw)
	{
		out->p = twSlot(slot, n ? n : 1);
		if (!out->p) return 0;
		memcpy(out->p, src, n);
		out->n = n;
		return 1;
	}
	out->p = (BYTE *) src; out->n = n;
	return 1;
}

/* ---- instance footprints (romstruc.h layouts; byte k of block b at data[k*count + b]) ---- */
static BYTE twIB(const BYTE *us, DWORD cnt, int k, DWORD b) { return us[8 + k * cnt + b]; }
static WORD twIW(const BYTE *us, DWORD cnt, int k, DWORD b) { return (WORD) ((twIB(us, cnt, k, b) << 8) | twIB(us, cnt, k + 1, b)); }
static float twIF(const BYTE *us, DWORD cnt, int k, DWORD b)
{
	BYTE v[4]; int j;
	for (j = 0; j < 4; j++) v[j] = twIB(us, cnt, k + j, b);
	return twBEf(v);
}
static double twSF(WORD w) { DWORD v = (DWORD) w << 16; float f; memcpy(&f, &v, 4); return f; }	/* romstruc.c SF2FLOAT */

static void twTake(int gi, double x0, double x1, double z0, double z1)
{
	double dx, dz, d;
	if (gi < 0 || gi >= tw.nObjs) return;
	dx = x0 - tw.sx; if (0.0 > dx) dx = 0.0; if (tw.sx - x1 > dx) dx = tw.sx - x1;
	dz = z0 - tw.sz; if (0.0 > dz) dz = 0.0; if (tw.sz - z1 > dz) dz = tw.sz - z1;
	d = dx * dx + dz * dz;
	if (tw.best[gi] < 0.0 || d < tw.best[gi]) tw.best[gi] = d;
}

/* kind: 0 estatic, 1 static, 2 simple, 3 dynamic (CART_GRIDSECTION_* order, then usInstances) */
static void twScanInstances(const BYTE *us, DWORD n, int kind)
{
	DWORD size, cnt, b;
	if (n < 8) return;
	size = twBE32(us); cnt = twBE32(us + 4);
	if (!cnt || 8 + (unsigned long long) size * cnt > n) return;
	for (b = 0; b < cnt; b++)
	{
		if (kind == 0)
		{	/* CROMEfficientStaticInstance: m_nObjType @4, m_bFlags @14, m_nPosX @16, m_nPosZ @17,
			 * extents s8 @18..23 (CGameStaticInstance__TakeFromROMEfficientStaticInstance) */
			BYTE f = twIB(us, cnt, 14, b);
			double px = (double) twIB(us, cnt, 16, b) * (double) tw.gridDistance;
			double pz = (double) twIB(us, cnt, 17, b) * (double) tw.gridDistance;
			if (f & 0x10) px = -px;
			if (f & 0x20) pz = -pz;
			twTake(twIW(us, cnt, 4, b),
				   px + (double) (signed char) twIB(us, cnt, 18, b) * TW_SCALING_FACTOR,
				   px + (double) (signed char) twIB(us, cnt, 19, b) * TW_SCALING_FACTOR,
				   pz + (double) (signed char) twIB(us, cnt, 22, b) * TW_SCALING_FACTOR,
				   pz + (double) (signed char) twIB(us, cnt, 23, b) * TW_SCALING_FACTOR);
		}
		else if (kind == 1)
		{	/* CROMStaticInstance: m_vPos @0, SF bounds @24..35, m_nObjType @36 */
			double x = twIF(us, cnt, 0, b), z = twIF(us, cnt, 8, b);
			twTake(twIW(us, cnt, 36, b),
				   x + twSF(twIW(us, cnt, 24, b)), x + twSF(twIW(us, cnt, 30, b)),
				   z + twSF(twIW(us, cnt, 28, b)), z + twSF(twIW(us, cnt, 34, b)));
		}
		else
		{	/* simple: m_vPos @0, m_nObjType @16; dynamic CROMObjectInstance: m_nObjType @0, m_vPos @12 */
			int po = (kind == 2) ? 0 : 12, oo = (kind == 2) ? 16 : 0;
			double x = twIF(us, cnt, po, b), z = twIF(us, cnt, po + 8, b);
			twTake(twIW(us, cnt, oo, b), x, x, z, z);
		}
	}
}

/* Append graphic object gi's section texture sets, ascending, unseen only. */
static void twObjectSets(CScene *pThis, int gi)
{
	const BYTE *gos = (const BYTE *) pThis->m_rpObjectsAddress, *gob, *geomRaw, *nodes, *node, *parts, *part, *sec, *rs;
	DWORD gosN, gobN, geomN, nodesN, nodeN, partsN, partN, secN, rsN, nNodes, nParts, nSecs, ni, pi, si;
	TwBlock geom;
	int *found = NULL, nFound = 0, capFound = 0, k, j;

	/* the objects root child spans to the next root child; bound it by the index header */
	if (!gos || !twInCart(gos, 8)) return;
	gosN = turokCartBytes() - (DWORD) ((uintptr_t) gos - (uintptr_t) _staticSegmentRomStart);
	if (!twChild(gos, gosN, gi, &gob, &gobN)) return;
	if (!twChild(gob, gobN, CART_GRAPHOBJ_isGeometry, &geomRaw, &geomN)) return;
	if (!twLoad(&geom, geomRaw, geomN, 0, TW_SLOT_WORK)) return;
	if (twChild(geom.p, geom.n, CART_GEOMETRY_isNodes, &nodes, &nodesN))
	{
		nNodes = twBE32(nodes);
		for (ni = 0; ni < nNodes; ni++)
		{
			if (!twChild(nodes, nodesN, ni, &node, &nodeN)) continue;
			if (!twChild(node, nodeN, CART_NODE_isParts, &parts, &partsN)) continue;
			nParts = twBE32(parts);
			for (pi = 0; pi < nParts; pi++)
			{
				if (!twChild(parts, partsN, pi, &part, &partN)) continue;
				nSecs = twBE32(part);
				for (si = 0; si < nSecs; si++)
				{
					DWORD ts;
					if (!twChild(part, partN, si, &sec, &secN)) continue;
					if (!twChild(sec, secN, CART_SECTION_section, &rs, &rsN) || rsN < 4) continue;
					ts = twBE32(rs);	/* CROMSection.m_nTextureSet (romstruc.c:5107) */
					if (ts == 0xFFFFFFFFu || ts >= (DWORD) tw.nSets || tw.seen[ts]) continue;
					for (k = 0; k < nFound && found[k] != (int) ts; k++) ;
					if (k < nFound) continue;
					if (nFound == capFound)
					{
						int *nf = (int *) realloc(found, (capFound ? capFound * 2 : 16) * sizeof *nf);
						if (!nf) continue;
						found = nf; capFound = capFound ? capFound * 2 : 16;
					}
					found[nFound++] = (int) ts;
				}
			}
		}
	}
	twFree(&geom);
	/* ascending (the census's `sorted(object_sets(gi))`) */
	for (k = 1; k < nFound; k++)
		for (j = k; j > 0 && found[j - 1] > found[j]; j--) { int t = found[j]; found[j] = found[j - 1]; found[j - 1] = t; }
	for (k = 0; k < nFound; k++)
	{
		tw.seen[found[k]] = 1;
		tw.list[tw.nList++] = found[k];
	}
	free(found);
}

static void twFnv(unsigned v)
{
	int i;
	for (i = 3; i >= 0; i--) { tw.fnv ^= (v >> (8 * i)) & 0xffu; tw.fnv *= 16777619u; }
}

void TexWarm_LevelReset(void)
{
	twFree(&tw.grid);
	twFree(&tw.set);
	twScratchFree();
	free(tw.best); free(tw.objOrder); free(tw.seen); free(tw.list);
	memset(&tw, 0, sizeof tw);
	tw.phase = TW_IDLE;
}

/* Begin: the level must be indexed, the player placed, and the texture-sets index resident. */
static int twBegin(CScene *pThis)
{
	const BYTE *lv = (const BYTE *) pThis->m_rpLevelAddress, *c;
	DWORD lvN, cN;
	TwBlock b;
	CIndexedSet is;

	if (!lv || !pThis->m_pPlayer || !pThis->m_pceTextureSetsIndex || !pThis->m_rpObjectsAddress
		|| !pThis->m_LevelInfoReceived || !twInCart(lv, 8))
		return 0;
	lvN = turokCartBytes() - (DWORD) ((uintptr_t) lv - (uintptr_t) _staticSegmentRomStart);

	tw.level = pThis->m_nLevel;
	tw.sx = pThis->m_pPlayer->ah.ih.m_vPos.x;
	tw.sz = pThis->m_pPlayer->ah.ih.m_vPos.z;
	tw.gridDistance = pThis->m_LevelInfo.m_GridDistance;	/* host order (scene.c LevelInfoReceived) */
	tw.nObjs = twInCart((const BYTE *) pThis->m_rpObjectsAddress, 4) ? (int) twBE32((const BYTE *) pThis->m_rpObjectsAddress) : 0;
	CIndexedSet__ConstructFromRawData(&is, CCacheEntry__GetData(pThis->m_pceTextureSetsIndex), FALSE);
	tw.nSets = CIndexedSet__GetBlockCount(&is);
	CIndexedSet__Destruct(&is);
	if (tw.nObjs <= 0 || tw.nSets <= 0) return 0;

	tw.best = (double *) malloc(tw.nObjs * sizeof *tw.best);
	tw.objOrder = (int *) malloc(tw.nObjs * sizeof *tw.objOrder);
	tw.seen = (BYTE *) calloc(tw.nSets, 1);
	tw.list = (int *) malloc((tw.nSets + 1) * sizeof *tw.list);
	if (!tw.best || !tw.objOrder || !tw.seen || !tw.list) return -1;
	{ int i; for (i = 0; i < TW_NSLOTS; i++) if (!twSlot(i, twScratchInit[i])) return -1; }
	{ int i; for (i = 0; i < tw.nObjs; i++) tw.best[i] = -1.0; }

	/* dynamic instances (CART_LEVEL_usInstances, decompressed) */
	if (twChild(lv, lvN, CART_LEVEL_usInstances, &c, &cN) && cN && twLoad(&b, c, cN, 0, TW_SLOT_WORK))
	{
		twScanInstances(b.p, b.n, 3);
		twFree(&b);
	}
	/* grid-sections index: walked one section per sub-step */
	if (twChild(lv, lvN, CART_LEVEL_isGridSections, &c, &cN) && twLoad(&tw.grid, c, cN, 0, TW_SLOT_GRID) && tw.grid.n >= 4)
		tw.nGrid = (int) twBE32(tw.grid.p);
	/* sky first (the census's order.insert(0, sky) when the child is present) */
	tw.fnv = 2166136261u;
	if (twChild(lv, lvN, CART_LEVEL_isSkyTextureSet, &c, &cN) && cN > 8 && pThis->m_SkyTextureLoader.m_rpTextureSet)
		tw.list[tw.nList++] = -1;
	return 1;
}

static void twGridStep(void)
{
	const BYTE *g, *us;
	DWORD gN, usN;
	TwBlock gs;
	int ci;
	if (twChild(tw.grid.p, tw.grid.n, tw.iGrid, &g, &gN) && twLoad(&gs, g, gN, 0, TW_SLOT_WORK))
	{
		if (gs.n >= 8 && twBE32(gs.p))
			for (ci = 0; ci < 3; ci++)	/* usEStaticInstances, usStaticInstances, usSimpleInstances */
				if (twChild(gs.p, gs.n, ci, &us, &usN) && usN)
					twScanInstances(us, usN, ci);
		twFree(&gs);
	}
	tw.iGrid++;
}

static void twSortObjects(void)
{
	int i, j;
	tw.nOrder = 0;
	for (i = 0; i < tw.nObjs; i++)
		if (tw.best[i] >= 0.0) tw.objOrder[tw.nOrder++] = i;
	/* insertion sort by (d^2, object index): the census's sorted(best, key=(d, gi)) */
	for (i = 1; i < tw.nOrder; i++)
		for (j = i; j > 0; j--)
		{
			int a = tw.objOrder[j - 1], b = tw.objOrder[j];
			if (tw.best[a] < tw.best[b] || (tw.best[a] == tw.best[b] && a < b)) break;
			tw.objOrder[j - 1] = b; tw.objOrder[j] = a;
		}
}

/* Open list entry tw.iList: load the set privately; 0 = skip this entry. */
static int twOpenSet(CScene *pThis)
{
	int e = tw.list[tw.iList];
	const BYTE *src;
	DWORD n = 0;
	twFree(&tw.set);
	if (e < 0)
	{	/* the sky set: the exact address/size the scene's sky loader uses */
		src = (const BYTE *) pThis->m_SkyTextureLoader.m_rpTextureSet;
		n = pThis->m_SkyTextureLoader.m_TextureSetSize;
	}
	else
	{	/* a global set: the same computation CGameSection__TakeFromRomSection makes */
		CIndexedSet is;
		CIndexedSet__ConstructFromRawData(&is, CCacheEntry__GetData(pThis->m_pceTextureSetsIndex), FALSE);
		src = (const BYTE *) CIndexedSet__GetROMAddressAndSize(&is,
						CCacheEntry__GetRequestedAddress(pThis->m_pceTextureSetsIndex), e, &n);
		CIndexedSet__Destruct(&is);
	}
	tw.setId = src;
	if (!twLoad(&tw.set, src, n, 1, TW_SLOT_WORK)) { tw.setfail++; return 0; }
	if (!CTextureLoader__WarmSetCounts(tw.set.p, &tw.nBmp, &tw.nPal) || tw.nBmp <= 0) return 0;
	if (tw.nPal <= 0) tw.nPal = 1;
	tw.bmp = tw.pal = 0;
	return 1;
}

static void twFinish(const char *why)
{
	char lb[192];
	snprintf(lb, sizeof lb, "[texwarm] warm %s: sets=%u/%d tex=%u fail=%u setfail=%u bytes=%u frames=%u workMs=%u maxStepUs=%u",
			 why, tw.sets, tw.nList, tw.tex, tw.fail, tw.setfail, tgfx_tex_bytes_live(), tw.frames,
			 (unsigned) (tw.workUs / 1000), (unsigned) tw.maxStepUs);
	twLog(lb);
	twFree(&tw.set);
	twFree(&tw.grid);
	twScratchFree();
	twHeapLog("at finish");
	tw.phase = TW_DONE;
}

void TexWarm_Step(CScene *pThis)
{
	extern int g_cfg_texwarm_budget_kb, g_cfg_texwarm_step_us;
	unsigned long long start, now, budgetUs;
	unsigned budgetBytes;

	if (tw.phase == TW_DONE || !(g_turok_native & TGFX_SEAM_TEXTURE_USERS))
		return;
	if (tw.phase == TW_IDLE)
	{
		int r = twBegin(pThis);
		if (r == 0) return;			/* not ready yet: retry next frame */
		if (r < 0) { twFinish("oom"); return; }
		tw.phase = TW_GRID;
		tw.t0 = turokMonoUs();
	}
	budgetUs = (unsigned long long) (g_cfg_texwarm_step_us > 0 ? g_cfg_texwarm_step_us : 1);
	budgetBytes = (unsigned) (g_cfg_texwarm_budget_kb > 0 ? g_cfg_texwarm_budget_kb : 0) * 1024u;
	start = turokMonoUs();
	tw.frames++;

	/* at least one sub-step per frame, then until the time box is spent */
	do
	{
		if (tw.phase == TW_GRID)
		{
			if (tw.iGrid < tw.nGrid) twGridStep();
			else { twSortObjects(); tw.phase = TW_OBJECTS; }
		}
		else if (tw.phase == TW_OBJECTS)
		{
			if (tw.iObj < tw.nOrder) twObjectSets(pThis, tw.objOrder[tw.iObj++]);
			else
			{
				char lb[192]; int i;
				for (i = 0; i < tw.nList; i++)
					twFnv(tw.list[i] < 0 ? (0xFF000000u | (unsigned) tw.level) : (unsigned) tw.list[i]);
				snprintf(lb, sizeof lb, "[texwarm] enum level=%d spawn=%.9g,%.9g objs=%d sets=%d n=%d fnv=%08x ms=%u",
						 tw.level, tw.sx, tw.sz, tw.nOrder, tw.nList - (tw.nList && tw.list[0] < 0), tw.nList, tw.fnv,
						 (unsigned) ((turokMonoUs() - tw.t0) / 1000));
				twLog(lb);
				twHeapLog("at enum");
				tw.phase = TW_WARM;
				tw.iList = 0;
				if (tw.nList && !twOpenSet(pThis)) tw.bmp = tw.nBmp = 0;	/* empty: advance below */
			}
		}
		else if (tw.phase == TW_WARM)
		{
			if (tw.iList >= tw.nList) { twFinish("done"); break; }
			if (tw.bmp >= tw.nBmp)
			{	/* set finished (or unopenable): next one */
				if (tw.nBmp) tw.sets++;
				tw.iList++;
				tw.nBmp = 0;
				if (tw.iList < tw.nList && !twOpenSet(pThis)) tw.nBmp = 0;
				continue;
			}
			if (budgetBytes && tgfx_tex_bytes_live() >= budgetBytes) { tw.budgetStop = 1; twFinish("budget stop"); break; }
			if (CTextureLoader__WarmOne(tw.set.p, tw.bmp, tw.pal, tw.setId)) tw.tex++;
			else tw.fail++;
			if (++tw.pal >= tw.nPal) { tw.pal = 0; tw.bmp++; }
		}
		now = turokMonoUs();
	} while (tw.phase != TW_DONE && now - start < budgetUs);

	now = turokMonoUs();
	tw.workUs += now - start;
	if (now - start > tw.maxStepUs) tw.maxStepUs = now - start;
}

#endif /* PLATFORM_PORT */
