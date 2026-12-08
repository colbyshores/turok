// textload.cpp
//

#include "stdafx.h"

#include "textload.h"
#include "romstruc.h"
#include "cartdir.h"
#include "dlists.h"

#include "debug.h"

#include "tgfx_texbake.h"    /* Phase 5b: the decoded-texture bake lookup (no-op when inactive) */

// global variables
ROMAddress	*rp_current_textureset = NULL;

// CTextureLoader implementation
/////////////////////////////////////////////////////////////////////////////

// callbacks
void	CTextureLoader__Decompress(CTextureLoader *pThis, CCacheEntry **ppceTarget);

/////////////////////////////////////////////////////////////////////////////

void CTextureLoader__InvalidateTextureCache()
{
	rp_current_textureset = NULL;
#ifdef PLATFORM_PORT
	/* GBI-free S2: the HAL's current native texture is derived from the same cache state;
	 * drop it so a reload re-decodes instead of reusing a stale handle. */
	{ extern TGfxTex g_turok_native_tex; g_turok_native_tex = TGFX_NULL; }
#endif
}

void CTextureLoader__ConstructFromAddressSize(CTextureLoader *pThis, ROMAddress *rpTextureSet, DWORD TextureSetSize)
{
	pThis->m_pceTextureSet = NULL;
	pThis->m_rpTextureSet = rpTextureSet;
	pThis->m_TextureSetSize = TextureSetSize;
}

void CTextureLoader__ConstructFromIndex(CTextureLoader *pThis,
													 CIndexedSet *pisTextureSetsIndex,
													 ROMAddress *rpTextureSets,
													 int nIndex)
{
	ASSERT(pisTextureSetsIndex);
	ASSERT(nIndex < CIndexedSet__GetBlockCount(pisTextureSetsIndex));

	pThis->m_pceTextureSet = NULL;

	pThis->m_rpTextureSet = CIndexedSet__GetROMAddressAndSize(pisTextureSetsIndex,
																				 rpTextureSets,
																				 nIndex,
																				 &pThis->m_TextureSetSize);
}

BOOL CTextureLoader__RequestTextureSet(CTextureLoader *pThis, CCartCache *pCache, char *szDescription)
{
	ASSERT(pThis->m_rpTextureSet);
	ASSERT(pThis->m_TextureSetSize);

	pThis->m_pceTextureSet = NULL;

	pThis->m_pceTextureSet = NULL;
   CCartCache__RequestBlock(pCache,
									 pThis, (pfnCACHENOTIFY) CTextureLoader__Decompress, NULL,
									 &pThis->m_pceTextureSet,
                            pThis->m_rpTextureSet, pThis->m_TextureSetSize,
                            szDescription);
	
	return (pThis->m_pceTextureSet != NULL);
}

void CTextureLoader__Decompress(CTextureLoader *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet			isTextureSet,
							isPalettes;
	void					*pbPalettes, *pbPalette;
	CROMTextureFormat	*pFormat;
	int					cPalette, nPalettes,
							cColor, nColors;
	DWORD					paletteSize;
	WORD					*colors, *pColor;
	unsigned int		r, g, b, a;

	ASSERT(pThis->m_pceTextureSet == *ppceTarget);

	if (!CCacheEntry__Decompress(pThis->m_pceTextureSet))
		return;

	if (CACHE_BLOCK_GETVERSION(CCacheEntry__GetRequestedAddress(pThis->m_pceTextureSet)))
	{
		// swap red and blue colors
		CIndexedSet__ConstructFromRawData(&isTextureSet,
													 CCacheEntry__GetData(pThis->m_pceTextureSet),
													 FALSE);

		pFormat = (CROMTextureFormat*) CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_format);
		
		switch (pFormat->m_Format)
		{
			// indexed 8 bit RGBA
			case TEXTURE_FORMAT_CI8_RGBA:
			// indexed 4 bit RGBA
			case TEXTURE_FORMAT_CI4_RGBA:
				pbPalettes = CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isPalettes);
				CIndexedSet__ConstructFromRawData(&isPalettes, pbPalettes, FALSE);
				nPalettes = CIndexedSet__GetBlockCount(&isPalettes);

				for (cPalette=0; cPalette<nPalettes; cPalette++)
				{
					pbPalette = CIndexedSet__GetBlockAndSize(&isPalettes, cPalette, &paletteSize);
					colors = (WORD*) pbPalette;
					nColors = paletteSize/sizeof(WORD);

					for (cColor=0; cColor<nColors; cColor++)
					{
						pColor = &colors[cColor];

						r = ((*pColor) >> 8) & 0xf8;
						g = ((*pColor) >> 3) & 0xf8;
						b = ((*pColor) << 2) & 0xf8;
						a = (*pColor) & 0x01;
						
						*pColor = (WORD) ((g << 8)
											 | (r << 3)
											 | (b >> 2)
											 |  a);
					}
				}

				CIndexedSet__Destruct(&isPalettes);
				
				break;
		}

		CIndexedSet__Destruct(&isTextureSet);
	}
}

void CTextureLoader__GetTextureInfo(CTextureLoader *pThis, CTextureInfo *pInfo)
{
	CIndexedSet		isTextureSet,
						isBitmaps,
						isPalettes;
	void				*pbBitmaps,
						*pbPalettes;

	ASSERT(pThis->m_pceTextureSet);
	ASSERT(pInfo);

	CIndexedSet__ConstructFromRawData(&isTextureSet,
												 CCacheEntry__GetData(pThis->m_pceTextureSet),
												 FALSE);

	if (CIndexedSet__GetBlockCount(&isTextureSet))
	{
		pInfo->m_pFormat = (CROMTextureFormat*) CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_format);

		pbBitmaps = CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isBitmaps);
		CIndexedSet__ConstructFromRawData(&isBitmaps, pbBitmaps, FALSE);
		pInfo->m_nBitmaps = CIndexedSet__GetBlockCount(&isBitmaps);

		pbPalettes = CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isPalettes);
		CIndexedSet__ConstructFromRawData(&isPalettes, pbPalettes, FALSE);
		pInfo->m_nPalettes = CIndexedSet__GetBlockCount(&isPalettes);

		CIndexedSet__Destruct(&isBitmaps);
		CIndexedSet__Destruct(&isPalettes);
	}
	else
	{
		pInfo->m_pFormat = NULL;
		pInfo->m_nBitmaps = 0;
		pInfo->m_nPalettes = 0;
	}

	CIndexedSet__Destruct(&isTextureSet);
}

#ifdef PLATFORM_PORT
/* ============================================================================
 * GBI-free S2 texture seam (see docs/gbi-free/findings/native-texture-seam.md).
 *
 * Fast3D uploads textures itself (import_texture_* in gfx_pc.cpp). The native HAL needs
 * its own upload, so the resolved texture set is decoded here to RGBA8 and handed to
 * tgfx_tex_create, which content-hash-dedups. The decode mirrors gfx_pc.cpp EXACTLY so the
 * native texels equal the interpreter's:
 *   palette : rdp.palette[i] = PD_BE16(src)  (gfx_dp_load_tlut)  -> turokSwap16 here
 *   CI8     : idx = bitmap[y*w+x]
 *   CI4     : linear i = y*w+x; byte = bitmap[i>>1]; nibble = (i&1)?low:high
 *   IA16    : low byte = intensity, high byte = alpha (palette_to_rgba32 G_TT_IA16)
 *   32RGBA  : 4 bytes copied verbatim (N64 RGBA32 is [R,G,B,A])
 *   MM16RGBA: base level RGBA16 (gDPSetTextureImage siz=2), big-endian 16-bit per texel
 *   5->8 scale = (v*255)/31  (SCALE_5_8)
 *
 * Called from CTextureLoader__LoadTexture only when the engine's own texture cache says the
 * bitmap/palette changed (the loadBitmap/loadPalette gate), so it runs once per texture change,
 * not per section per frame. The result is published through g_turok_native_tex and read by
 * CGeometry__DrawSection immediately after its own load.
 * ============================================================================ */
TGfxTex g_turok_native_tex = TGFX_NULL;

static uint16_t turokSwap16(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static BYTE     turokScale5to8(int v)   { return (BYTE)((v * 255) / 31); }

/* ----------------------------------------------------------------------------------------
 * Phase 5b bake-equality instrument (see
 * docs/gbi-free/findings/phase5b-the-texture-bake-ships-keyed-on-raw-inputs-34mb.md).
 *
 * TUROK_BAKE_DUMP=<dir> writes the decoded RGBA8 of every texture this run decodes, named by
 * the SAME input-identity FNV the offline bake uses (tools/bake_3ds.py:texture_key — FNV-1a 64
 * over the 6-byte format word, then the exact raw bitmap bytes the decoder reads, then the
 * palette block). That makes "the bake matches the runtime byte for byte" a file compare
 * instead of an argument. Inert unless the variable is set.
 * -------------------------------------------------------------------------------------- */
/* The engine headers `#define abs(n)` collide with <stdio.h>, so the port idiom (see fx.c:991)
 * is explicit externs rather than an include. */
extern char *getenv(const char*) ;
extern int sprintf(char*, const char*, ...) ;
extern int snprintf(char*, unsigned, const char*, ...) ;
extern void *fopen(const char*, const char*) ;
extern int fclose(void*) ;
extern unsigned int fwrite(const void*, unsigned int, unsigned int, void*) ;
extern int fprintf(void*, const char*, ...) ;
extern void *stderr ;
static unsigned long long turokFnv1a64(unsigned long long h, const void *pv, int n)
{
	const unsigned char *p = (const unsigned char*) pv;
	int i;

	for (i = 0; i < n; i++)
	{
		h ^= (unsigned long long) p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

/* Bytes of bitmap data the decoder reads for `n` texels of `nFormat`, mirroring
 * tools/bake_3ds.py:bitmap_nbytes — the runtime bake key and the offline key must hash the
 * SAME slice. Identical to n/2, n, 2n, 4n for every n >= 2 (the four formats in this cart are
 * all power-of-two sized); the ceil form only differs for a 1-texel CI4 texture, where the C
 * decoder's own n/2 read would be zero bytes. */
static int turokNativeBitmapBytes(int nFormat, int n)
{
	switch (nFormat)
	{
		case TEXTURE_FORMAT_CI4_RGBA:
		case TEXTURE_FORMAT_CI4_IA:   return (n + 1) / 2;
		case TEXTURE_FORMAT_32_RGBA:  return n * 4;
		case TEXTURE_FORMAT_MM16RGBA: return n * 2;
		default:                      return n;      /* CI8_RGBA */
	}
}

/* The bake key prefix: format word + bitmap/palette indices, packed exactly as
 * tools/bake_3ds.py:texture_key's `struct.pack(">BBBBBB", ...)`. */
static void turokNativeTexKeyPrefix(int nFormat, int nWidthShift, int nHeightShift,
                                    int nBitmapIndex, int nPaletteIndex, unsigned char key[6])
{
	key[0] = (unsigned char) nFormat;
	key[1] = (unsigned char) nWidthShift;
	key[2] = (unsigned char) nHeightShift;
	key[3] = (unsigned char) (nBitmapIndex & 0xff);
	key[4] = (unsigned char) (nPaletteIndex & 0xff);
	key[5] = 0;
}

/* Input identity: FNV-1a 64 over the prefix then the exact raw bytes the decoder reads. NOT
 * the runtime content hash (that is over the DECODED bytes, i.e. after the work the bake
 * skips). The same key names the dump instrument below and the offline bake, so a hit is a
 * file compare (tools/bake_check.py). */
static unsigned long long turokNativeTexKey(int nFormat, int nWidthShift, int nHeightShift,
                                            int nBitmapIndex, int nPaletteIndex,
                                            const BYTE *pBitmap, int nBitmapBytes,
                                            const BYTE *pPalette, DWORD nPaletteBytes)
{
	unsigned char      key[6];
	unsigned long long h;

	turokNativeTexKeyPrefix(nFormat, nWidthShift, nHeightShift, nBitmapIndex, nPaletteIndex, key);
	h = turokFnv1a64(1469598103934665603ULL, key, 6);
	h = turokFnv1a64(h, pBitmap, nBitmapBytes);
	if (pPalette && nPaletteBytes > 0)
		h = turokFnv1a64(h, pPalette, (int) nPaletteBytes);
	return h;
}

static void turokNativeBakeDump(const char *pDir,
                                unsigned long long h,
                                int nFormat, int nWidthShift, int nHeightShift,
                                int nBitmapIndex, int nPaletteIndex,
                                const BYTE *pBitmap, int nBitmapBytes,
                                const BYTE *pPalette, int nPaletteBytes,
                                const BYTE *pRgba, int nRgbaBytes,
                                int nNumBitmaps, int nNumPalettes)
{
	char path[512];
	void *fp;
	unsigned char key[6];
	static int sDumped = 0;

	turokNativeTexKeyPrefix(nFormat, nWidthShift, nHeightShift, nBitmapIndex, nPaletteIndex, key);

	sprintf(path, "%s/%016llx.bin", pDir, h);
	fp = fopen(path, "rb");
	if (fp)
	{
		fclose(fp);
		return;                     /* byte-identical inputs already dumped */
	}

	fp = fopen(path, "wb");
	if (!fp)
		return;
	fwrite(pRgba, 1, (size_t) nRgbaBytes, fp);
	fclose(fp);

	/* TUROK_BAKE_DUMP_RAW: also write the exact raw inputs the key covers, so a bake miss can
	 * be located in the cartridge by byte search (which root/block it came from). */
	if (getenv("TUROK_BAKE_DUMP_RAW"))
	{
		char rpath[512];

		sprintf(rpath, "%s/%016llx.raw", pDir, h);
		fp = fopen(rpath, "wb");
		if (fp)
		{
			fwrite(key, 1, 6, fp);
			fwrite(pBitmap, 1, (size_t) nBitmapBytes, fp);
			if (pPalette && nPaletteBytes > 0)
				fwrite(pPalette, 1, (size_t) nPaletteBytes, fp);
			fclose(fp);
		}
	}

	sDumped++;
	fprintf(stderr, "[bakedump] %d key=0x%016llx fmt=%d %dx%d bmp=%d/%dB pal=%d/%dB nb=%d np=%d\n",
	        sDumped, h, nFormat, 1 << nWidthShift, 1 << nHeightShift,
	        nBitmapIndex, nBitmapBytes, nPaletteIndex, nPaletteBytes,
	        nNumBitmaps, nNumPalettes);
}

/* Identity decode cache (exp/game-split step 2): the ROM content behind
 * (textureSet, bitmap, palette) is static — animation cycles bitmap INDICES,
 * never mutates bytes in place (the palette R/B version-swap runs once inside
 * Decompress, before the first decode). So the RGBA this function produces is
 * a pure function of its inputs, and re-decoding it ~200x/frame is pure waste.
 * The cache is keyed by ROM identity (survives cart-cache evict+reload, since
 * the bytes are the same); a miss re-decodes and stores. Eviction only costs
 * a re-decode — never correctness. 256-entry ring (~2-4MB live; the full
 * population does not need to fit). Byte-identical output by construction. */
#define TUROK_TXIDC_N 256
typedef struct { const void *set; int bmp, pal, w, h, fmt; BYTE *rgba; unsigned nbytes; uint64_t hash; } TurokTxidcEntry;
static TurokTxidcEntry s_txidc[TUROK_TXIDC_N];
static unsigned s_txidc_next = 0;
/* hit rate probe (dev only): logged once per mapping run. */
static unsigned s_txidc_hit, s_txidc_miss, s_txidc_calls, s_texCalls;
/* M2b instrument: ring misses whose decoded content was ALREADY GPU-resident (registry hit).
 * Each one is a full decode + content hash spent to rediscover an image the GPU still holds -
 * the work an identity -> resident-image index would remove. */
static unsigned s_txidc_resident;
/* Decode-path allocation failures ([txidc] nomem=): the RGBA scratch of a decode (the texture is then
 * not published) and the ring's copy (the decode survives, only the identity-cache entry is lost).
 * Both are silent otherwise; on the Old 3DS the main heap is 10 MB (sys_3ds.c [heap] line). */
static unsigned s_dec_nomem, s_ring_nomem;

/* Texture residency M1 (docs/TEXTURE_CACHE_WARMING_ROADMAP.md): with `texwarm 1`,
 * every decoded texture is ALSO adopted under this token — a level-lifetime
 * owner independent of the cart-cache entry that produced it. Cart eviction
 * then drops only the cart owner's reference; the GPU image survives until
 * CTextureLoader__ReleaseWarmedTextures() runs at a level boundary, so the
 * decode+upload first-use cost is paid once per level instead of once per
 * eviction. The token is an address: its identity is all that matters.
 * ★ The pin must COUNT its reference (tgfx_tex_retain_as), not merely record it: the M1
 * original used a bare tgfx_owner_adopt_as, so the creating cart owner's eviction still
 * dropped refs 1 -> 0 and freed the "pinned" image, and the level release later decremented
 * whatever texture had reused the slot. Stationary appliance runs never evict, so it went
 * unseen; ownertest clause 4 reproduces it (FAIL before, PASS after). */
static char s_texwarm_token;
static unsigned s_texwarm_pins;

/* M2b-2 — identity -> resident index for PINNED textures.
 * A pinned texture's GPU image lives for the whole level, but its decoded bytes live only in
 * the 256-entry identity ring. Once a level's pinned population outgrows the ring (a warm is
 * ~1000+ textures), a later re-select of a pinned texture misses the ring and pays a full
 * decode + content hash only to find the image already resident. M2b-0 measured it: [txidc]
 * res=134 in a 3000-frame warp-0 patrol with the M2 warm (0 without warm).
 * So every pin also records ring identity -> content hash here. On a ring miss the decode path
 * asks this index first and, if the hash still names a live GPU image, re-selects it with no
 * decode. Validity is never assumed: the image is re-checked alive on every hit, and the index
 * is cleared with the pin it describes (CTextureLoader__ReleaseWarmedTextures). The identity is
 * the ring's own key (set ROM pointer incl. version bits, bitmap, palette, dims, format), whose
 * decode is a pure function of immutable cart bytes - the property the ring already relies on. */
typedef struct { const void *set; uint64_t hash; short bmp, pal, w, h; unsigned char fmt, used; } TurokTexIdEntry;
static TurokTexIdEntry *s_texid;
static unsigned s_texid_cap, s_texid_n;
static unsigned s_texid_hit;	/* [txidc] ihit= : ring misses served by this index */
static int s_texid_bad;		/* latched when the index failed to grow: decodes go back into the ring */
/* identity + hash of the most recent texture turokNativeDecodeTexture published (any path) -
 * what turokTexWarmPin records, since the pin always follows its decode. */
static struct { const void *set; uint64_t hash; int bmp, pal, w, h, fmt, valid; } s_lastdec;

static unsigned turokTexIdSlot(const void *set, int bmp, int pal, int w, int h, int fmt)
{
	uint32_t k = 2166136261u;
	uintptr_t p = (uintptr_t) set;
	unsigned i;
	for (i = 0; i < sizeof p; i++) { k ^= (uint32_t) ((p >> (8 * i)) & 0xff); k *= 16777619u; }
	k ^= (uint32_t) bmp; k *= 16777619u; k ^= (uint32_t) pal; k *= 16777619u;
	k ^= (uint32_t) ((w << 16) | (h << 4) | fmt); k *= 16777619u;
	return k;
}
static TurokTexIdEntry *turokTexIdFind(const void *set, int bmp, int pal, int w, int h, int fmt)
{
	unsigned i, m;
	if (!s_texid_cap) return NULL;
	m = s_texid_cap - 1;
	for (i = turokTexIdSlot(set, bmp, pal, w, h, fmt) & m; s_texid[i].used; i = (i + 1) & m)
		if (s_texid[i].set == set && s_texid[i].bmp == bmp && s_texid[i].pal == pal &&
		    s_texid[i].w == w && s_texid[i].h == h && s_texid[i].fmt == fmt)
			return &s_texid[i];
	return NULL;
}
static void turokTexIdPut(const void *set, int bmp, int pal, int w, int h, int fmt, uint64_t hash)
{
	TurokTexIdEntry *e;
	unsigned i, m;
	if ((s_texid_n + 1) * 2 > s_texid_cap)
	{	/* grow x2 (load <= 1/2); on OOM keep the old table - the index is an optimisation */
		unsigned nc = s_texid_cap ? s_texid_cap * 2 : 1024, k;
		TurokTexIdEntry *nt = (TurokTexIdEntry *) calloc(nc, sizeof *nt);
		if (!nt) { s_texid_bad = 1; return; }
		for (k = 0; k < s_texid_cap; k++)
			if (s_texid[k].used)
			{
				for (i = turokTexIdSlot(s_texid[k].set, s_texid[k].bmp, s_texid[k].pal, s_texid[k].w,
				                        s_texid[k].h, s_texid[k].fmt) & (nc - 1);
				     nt[i].used; i = (i + 1) & (nc - 1)) ;
				nt[i] = s_texid[k];
			}
		free(s_texid);
		s_texid = nt; s_texid_cap = nc;
	}
	e = turokTexIdFind(set, bmp, pal, w, h, fmt);
	if (e) { e->hash = hash; return; }
	m = s_texid_cap - 1;
	for (i = turokTexIdSlot(set, bmp, pal, w, h, fmt) & m; s_texid[i].used; i = (i + 1) & m) ;
	e = &s_texid[i];
	e->set = set; e->bmp = (short) bmp; e->pal = (short) pal; e->w = (short) w; e->h = (short) h;
	e->fmt = (unsigned char) fmt; e->hash = hash; e->used = 1;
	s_texid_n++;
}
static void turokTexIdClear(void)
{
	free(s_texid);
	s_texid = NULL; s_texid_cap = s_texid_n = 0;
}

static void turokTexWarmPin(TGfxTex h)
{
	if (h == TGFX_NULL)
		return;
	if (tgfx_tex_retain_as(&s_texwarm_token, h))
		s_texwarm_pins++;
	/* M2b-2: the pinned image is now level-lifetime; make its identity resolvable without a
	 * decode. Also recorded when the token already held it (the warm creates under it). */
	if (s_lastdec.valid && tgfx_tex_lookup(s_lastdec.hash) == h)
		turokTexIdPut(s_lastdec.set, s_lastdec.bmp, s_lastdec.pal, s_lastdec.w, s_lastdec.h,
		              s_lastdec.fmt, s_lastdec.hash);
}
static void turokNativeDecodeTexture(CIndexedSet *pisTextureSet, int nBitmap, int nPalette, const void *setId);	/* defined below */

/* Roadmap M2b warm primitive (driven by texwarm.c): decode + create ONE (bitmap, palette) of a
 * texture set the caller holds in memory (decompressed privately, not through the cart cache),
 * with the level token as the CURRENT owner (so the creation reference is the token's ledgered
 * one), then pin it (identity index record). `setId` must be the ROM address the draw path uses
 * as m_rpTextureSet, so the ring/identity keys match what gameplay later asks for.
 * The engine's published texture (g_turok_native_tex) is saved and restored: the warm runs in
 * the middle of CScene__Draw, and a later draw whose texture-cache statics say "unchanged" would
 * otherwise publish the warm's texture instead of its own.
 * Returns 1 when the texture is GPU-resident afterwards. */
int CTextureLoader__WarmOne(void *pSetData, int nBitmap, int nPalette, const void *setId)
{
#ifdef PLATFORM_PORT
	CIndexedSet	isTextureSet;
	TGfxTex		saved = g_turok_native_tex, h;

	CIndexedSet__ConstructFromRawData(&isTextureSet, pSetData, FALSE);
	tgfx_owner_begin(&s_texwarm_token);
	turokNativeDecodeTexture(&isTextureSet, nBitmap, nPalette, setId);
	tgfx_owner_end();
	h = g_turok_native_tex;
	turokTexWarmPin(h);
	CIndexedSet__Destruct(&isTextureSet);
	g_turok_native_tex = saved;
	return tgfx_tex_alive(h);
#else
	(void) pSetData; (void) nBitmap; (void) nPalette; (void) setId;
	return 0;
#endif
}

/* Bitmap / palette counts of a texture set held in memory - the same reads
 * CTextureLoader__GetTextureInfo makes. Returns 0 for a set without a format block. */
int CTextureLoader__WarmSetCounts(void *pSetData, int *pnBitmaps, int *pnPalettes)
{
	CIndexedSet	isTextureSet, isBitmaps, isPalettes;
	int			ok = 0;

	*pnBitmaps = *pnPalettes = 0;
	CIndexedSet__ConstructFromRawData(&isTextureSet, pSetData, FALSE);
	if (CIndexedSet__GetBlockCount(&isTextureSet) > CART_TEXTURESET_isPalettes
		&& CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_format))
	{
		CIndexedSet__ConstructFromRawData(&isBitmaps,
										  CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isBitmaps), FALSE);
		CIndexedSet__ConstructFromRawData(&isPalettes,
										  CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isPalettes), FALSE);
		*pnBitmaps = CIndexedSet__GetBlockCount(&isBitmaps);
		*pnPalettes = CIndexedSet__GetBlockCount(&isPalettes);
		CIndexedSet__Destruct(&isBitmaps);
		CIndexedSet__Destruct(&isPalettes);
		ok = 1;
	}
	CIndexedSet__Destruct(&isTextureSet);
	return ok;
}

void CTextureLoader__ReleaseWarmedTextures(void)
{
	tgfx_owner_release(&s_texwarm_token);
	turokTexIdClear();	/* M2b-2: the identities described images this pin held */
#if defined(PLATFORM_3DS)
	{ extern int g_cfg_debug; extern void plat3dsBootLog(const char *msg);
	  if (g_cfg_debug && s_texwarm_pins) {
		int ml = 0, tl = 0; char lb[128];
		tgfx_resource_stats(&ml, &tl);
		snprintf(lb, sizeof lb, "[texwarm] level pin released: pins=%u liveTex(pre-flush)=%d", s_texwarm_pins, tl);
		plat3dsBootLog(lb);
	  } }
#endif
	s_texwarm_pins = 0;
}
static TurokTxidcEntry *turokTxidcLookup(const void *set, int bmp, int pal, int w, int h, int fmt)
{
    unsigned i;
    for (i = 0; i < TUROK_TXIDC_N; i++)
        if (s_txidc[i].rgba && s_txidc[i].set == set && s_txidc[i].bmp == bmp &&
            s_txidc[i].pal == pal && s_txidc[i].w == w && s_txidc[i].h == h &&
            s_txidc[i].fmt == fmt)
            return &s_txidc[i];
    return 0;
}
static void turokTxidcStore(const void *set, int bmp, int pal, int w, int h, int fmt, const BYTE *rgba, unsigned nbytes, uint64_t hash)
{
    unsigned i = s_txidc_next % TUROK_TXIDC_N;
    s_txidc_next++;
    if (s_txidc[i].rgba) free(s_txidc[i].rgba);
    s_txidc[i].rgba = 0;
    s_txidc[i].set = set; s_txidc[i].bmp = bmp; s_txidc[i].pal = pal;
    s_txidc[i].w = w; s_txidc[i].h = h; s_txidc[i].fmt = fmt; s_txidc[i].hash = hash;
    s_txidc[i].rgba = (BYTE *)malloc(nbytes ? nbytes : 1);
    if (!s_txidc[i].rgba) { s_ring_nomem++; return; }
    { unsigned k; for (k = 0; k < nbytes; k++) s_txidc[i].rgba[k] = rgba[k]; }
    s_txidc[i].nbytes = nbytes;
}

static void turokNativeDecodeTexture(CIndexedSet *pisTextureSet, int nBitmap, int nPalette, const void *setId)
{
	CIndexedSet			isBitmaps, isPalettes;
	CROMTextureFormat	*pFormat;
	void					*pbBitmaps, *pbPalettes;
	const BYTE			*pBitmap = NULL;
	const WORD			*pPalette = NULL;
	DWORD					nPaletteBytes = 0;
	BYTE					*rgba;
	int					nPalettes, w, h, n, i, nBitmapBytes;
	static int			s_swzwant = -1;	/* Phase 5b: the pre-swizzled bake's own one-shot probe */
	unsigned long long	bakeKey;
	uint64_t				hash;

	g_turok_native_tex = TGFX_NULL;
	s_lastdec.valid = 0;

	pFormat = (CROMTextureFormat*) CIndexedSet__GetBlock(pisTextureSet, CART_TEXTURESET_format);
	if (!pFormat)
		return;

	pbBitmaps = CIndexedSet__GetBlock(pisTextureSet, CART_TEXTURESET_isBitmaps);
	CIndexedSet__ConstructFromRawData(&isBitmaps, pbBitmaps, FALSE);
	if (nBitmap < 0 || nBitmap >= CIndexedSet__GetBlockCount(&isBitmaps))
	{
		CIndexedSet__Destruct(&isBitmaps);
		return;
	}
	pBitmap = (const BYTE*) CIndexedSet__GetBlock(&isBitmaps, nBitmap);

	pbPalettes = CIndexedSet__GetBlock(pisTextureSet, CART_TEXTURESET_isPalettes);
	CIndexedSet__ConstructFromRawData(&isPalettes, pbPalettes, FALSE);
	nPalettes = CIndexedSet__GetBlockCount(&isPalettes);
	if (nPalettes > 0 && nPalette >= 0 && nPalette < nPalettes)
		pPalette = (const WORD*) CIndexedSet__GetBlockAndSize(&isPalettes, nPalette, &nPaletteBytes);

	w = 1 << pFormat->m_WidthShift;
	h = 1 << pFormat->m_HeightShift;
	n = w * h;
	if (n <= 0 || !pBitmap)
	{
		CIndexedSet__Destruct(&isPalettes);
		CIndexedSet__Destruct(&isBitmaps);
		return;
	}

	/* Identity fast path: the ROM content behind this key never changes, so a
	 * hit hands the cached decode straight to create — no malloc, no memcpy,
	 * no re-hash. Byte-identical to decoding (verified by the PC golden
	 * ablation: 16/16 scenes identical). */
	{ TurokTxidcEntry *e = NULL;
	  s_txidc_calls++;
	  /* [txidc] line, 1 per 100 render frames. 3DS: boot.log (always, as before). Host:
	   * stderr when TUROK_TEXSTATS is set (roadmap M2b instrument — host runs need the same
	   * counters to A/B the warm pass without the appliance). scan= is the cumulative
	   * registry-lookup slot visits (tgfx_tex_scan_steps), tex=/bytes= the live GPU set. */
	  { extern int turokGfxRenderFrame(void);
	    static int lastRf = -1; int rf = turokGfxRenderFrame();
#ifndef PLATFORM_3DS
	    static int s_hoststats = -1;
	    if (s_hoststats < 0) s_hoststats = getenv("TUROK_TEXSTATS") != NULL;
	    if (s_hoststats)
#endif
	    if (rf >= 0 && (rf % 100) == 0 && rf != lastRf) {
	        char lb[192]; int ml = 0, tl = 0; lastRf = rf;
	        tgfx_resource_stats(&ml, &tl);
	        /* %u for uint32 counts (bounded: 1 line per 100 render frames) */
	        snprintf(lb, sizeof lb, "[txidc] rf=%d calls=%u hit=%u miss=%u res=%u ihit=%u totalLT=%u scan=%u ixfix=%u tex=%d bytes=%u nomem=%u/%u",
	                 rf, s_txidc_calls, s_txidc_hit, s_txidc_miss, s_txidc_resident, s_texid_hit, s_texCalls,
	                 tgfx_tex_scan_steps(), tgfx_tex_ixfix(), tl, tgfx_tex_bytes_live(),
	                 s_dec_nomem, s_ring_nomem);
#ifdef PLATFORM_3DS
	        { extern void plat3dsBootLog(const char *msg); plat3dsBootLog(lb); }
#else
	        fprintf(stderr, "%s\n", lb);
#endif
	    } }
	  /* M2b-2: a PINNED texture re-selects its live image through the identity index - O(1),
	   * no decode, and ahead of the ring's linear 256-entry scan (with `texwarm 1` every pinned
	   * texture is indexed, and an index hit does not refresh the FIFO ring, so asking the ring
	   * first would make every pinned re-select pay a full ring miss). Empty index (texwarm 0)
	   * = skipped: the default path is the ring exactly as before. Re-checked alive on every
	   * hit (the pin could have been released since). The create with NULL texels only
	   * adopts/refcounts the existing slot under the current owner, exactly as the ring-hit
	   * create below does for a resident image. */
	  if (s_texid_n)
	  {
	      TurokTexIdEntry *ie = turokTexIdFind(setId, nBitmap, nPalette, w, h, (int)pFormat->m_Format);
	      if (ie && tgfx_tex_alive(tgfx_tex_lookup(ie->hash)))
	      {
	          s_texid_hit++;
	          g_turok_native_tex = tgfx_tex_create(w, h, TGFX_TF_RGBA32, NULL, ie->hash);
	          s_lastdec.set = setId; s_lastdec.bmp = nBitmap; s_lastdec.pal = nPalette;
	          s_lastdec.w = w; s_lastdec.h = h; s_lastdec.fmt = (int)pFormat->m_Format;
	          s_lastdec.hash = ie->hash; s_lastdec.valid = 1;
	          CIndexedSet__Destruct(&isPalettes);
	          CIndexedSet__Destruct(&isBitmaps);
	          return;
	      }
	  }
#ifndef TUROK_HW_TXIDC_OFF
	  e = turokTxidcLookup(setId, nBitmap, nPalette, w, h, (int)pFormat->m_Format);
#endif
	  if (e && e->nbytes == (unsigned)(n * 4)) {
	      s_txidc_hit++;
	      g_turok_native_tex = tgfx_tex_create(w, h, TGFX_TF_RGBA32, e->rgba, e->hash);
	      s_lastdec.set = setId; s_lastdec.bmp = nBitmap; s_lastdec.pal = nPalette;
	      s_lastdec.w = w; s_lastdec.h = h; s_lastdec.fmt = (int)pFormat->m_Format;
	      s_lastdec.hash = e->hash; s_lastdec.valid = 1;
	      CIndexedSet__Destruct(&isPalettes);
	      CIndexedSet__Destruct(&isBitmaps);
	      return;
	  }
	  s_txidc_miss++;
	}
	rgba = (BYTE*) malloc((size_t) n * 4);
	if (!rgba)
	{
		s_dec_nomem++;
		CIndexedSet__Destruct(&isPalettes);
		CIndexedSet__Destruct(&isBitmaps);
		return;
	}
	for (i = 0; i < n * 4; i++)
		rgba[i] = 0;

	nBitmapBytes = 0;
	bakeKey = 0;

	/* Phase 5b: a baked payload IS the byte sequence the switch below produces — the equality
	 * gate (tools/bake_check.py) compared this function's own dump against the bake on 292 of
	 * the 295 textures a five-level run decodes, 0 mismatches, all four formats. So a hit skips
	 * the palette resolve + the whole per-texel decode (+ the 3DS 16-bit repack / Morton swizzle,
	 * which happens inside tgfx_tex_create). A MISS — the three stale-block decodes whose inputs
	 * are not in the cart, or no bake installed — falls through to the C decode.
	 * ★ The key is hashed INSIDE the enabled branch only: it walks the raw bitmap bytes, so
	 * computing it unconditionally would add a per-decode hash to the DEFAULT path (and this
	 * decode runs ~200 times per rendered frame — see the finding). */
	{
		static int s_wanted = -1;
		int        nBaked = 0;

		if (s_wanted < 0)
		{
			/* env wins over turok.cfg (the port's env-over-config idiom). */
			const char *env  = getenv("TUROK_BAKE_TEXTURES");
			extern int  g_cfg_bake_textures;
			int        want = env ? (env[0] != '0') : (g_cfg_bake_textures != 0);

			if (want)
				tgfx_bake_textures_open(NULL);
			s_wanted = tgfx_bake_textures_active() ? 1 : 0;
			if (s_wanted)
				fprintf(stderr, "[texbake] texture bake lookup ON\n");
		}
		/* Phase 5b (wiring step 3): the PRE-SWIZZLED bake is a SEPARATE table holding the same
		 * image in PICA's own layout (a hit is C3D_TexInit(fmt) + memcpy inside the 3DS upload,
		 * instead of the upload's decode->tile pass). It needs the SAME input-identity key, so it
		 * is opened and hashed here — the only site that has the raw cart bytes — and the key is
		 * handed to the backend through `g_tgfx_pending_bake_key` (see tgfx_texbake.h: the two
		 * hashes in play are not derivable from each other). */
		if (s_swzwant < 0)
		{
			const char *env  = getenv("TUROK_BAKE_SWZ");
			extern int  g_cfg_bake_swz;
			int        want = env ? (env[0] != '0') : (g_cfg_bake_swz != 0);

			if (want)
				tgfx_bake_textures_open_swz(NULL);
			s_swzwant = tgfx_bake_textures_swz_active() ? 1 : 0;
			if (s_swzwant)
				fprintf(stderr, "[texbake] pre-swizzled lookup ON\n");
		}
		if (s_wanted || s_swzwant)
		{
			nBitmapBytes = turokNativeBitmapBytes(pFormat->m_Format, n);
			bakeKey = turokNativeTexKey(pFormat->m_Format, pFormat->m_WidthShift,
			                            pFormat->m_HeightShift, nBitmap, nPalette,
			                            pBitmap, nBitmapBytes,
			                            (const BYTE*) pPalette, nPaletteBytes);
			if (s_wanted)
				nBaked = (tgfx_bake_textures_read(bakeKey, rgba, n * 4) == n * 4);
		}

		if (!nBaked)
		switch (pFormat->m_Format)
	{
		case TEXTURE_FORMAT_CI8_RGBA:
			for (i = 0; i < n; i++)
			{
				uint16_t	pe = pPalette ? turokSwap16(pPalette[pBitmap[i]]) : 0;
				int a = pe & 1, r = pe >> 11, g = (pe >> 6) & 0x1f, b = (pe >> 1) & 0x1f;
				rgba[4*i+0] = turokScale5to8(r);
				rgba[4*i+1] = turokScale5to8(g);
				rgba[4*i+2] = turokScale5to8(b);
				rgba[4*i+3] = a ? 255 : 0;
			}
			break;

		case TEXTURE_FORMAT_CI4_RGBA:
		case TEXTURE_FORMAT_CI4_IA:
			for (i = 0; i < n; i++)
			{
				BYTE		byte = pBitmap[i >> 1];
				int		idx = (i & 1) ? (byte & 0x0f) : (byte >> 4);
				uint16_t	pe = pPalette ? turokSwap16(pPalette[idx]) : 0;

				if (pFormat->m_Format == TEXTURE_FORMAT_CI4_IA)
				{
					BYTE intensity = (BYTE)(pe & 0xff), alpha = (BYTE)(pe >> 8);
					rgba[4*i+0] = intensity; rgba[4*i+1] = intensity;
					rgba[4*i+2] = intensity; rgba[4*i+3] = alpha;
				}
				else
				{
					int a = pe & 1, r = pe >> 11, g = (pe >> 6) & 0x1f, b = (pe >> 1) & 0x1f;
					rgba[4*i+0] = turokScale5to8(r);
					rgba[4*i+1] = turokScale5to8(g);
					rgba[4*i+2] = turokScale5to8(b);
					rgba[4*i+3] = a ? 255 : 0;
				}
			}
			break;

		case TEXTURE_FORMAT_32_RGBA:
			for (i = 0; i < n * 4; i++)
				rgba[i] = pBitmap[i];
			break;

		case TEXTURE_FORMAT_MM16RGBA:
			for (i = 0; i < n; i++)
			{
				uint16_t	col16 = (uint16_t)((pBitmap[2*i] << 8) | pBitmap[2*i+1]);
				int a = col16 & 1, r = col16 >> 11, g = (col16 >> 6) & 0x1f, b = (col16 >> 1) & 0x1f;
				rgba[4*i+0] = turokScale5to8(r);
				rgba[4*i+1] = turokScale5to8(g);
				rgba[4*i+2] = turokScale5to8(b);
				rgba[4*i+3] = a ? 255 : 0;
			}
			break;

		default:
			free(rgba);
			CIndexedSet__Destruct(&isPalettes);
			CIndexedSet__Destruct(&isBitmaps);
			return;
	}
	}

	{
		static const char *sBakeDumpDir = NULL;
		static int sBakeDumpInit = 0;

		if (!sBakeDumpInit)
		{
			sBakeDumpDir = getenv("TUROK_BAKE_DUMP");
			sBakeDumpInit = 1;
		}
		if (sBakeDumpDir)
		{
			nBitmapBytes = turokNativeBitmapBytes(pFormat->m_Format, n);
			bakeKey = turokNativeTexKey(pFormat->m_Format, pFormat->m_WidthShift,
			                            pFormat->m_HeightShift, nBitmap, nPalette,
			                            pBitmap, nBitmapBytes,
			                            (const BYTE*) pPalette, nPaletteBytes);
			turokNativeBakeDump(sBakeDumpDir, bakeKey,
			                    pFormat->m_Format, pFormat->m_WidthShift, pFormat->m_HeightShift,
			                    nBitmap, nPalette,
			                    pBitmap, nBitmapBytes,
			                    (const BYTE*) pPalette, (int) nPaletteBytes,
			                    rgba, n * 4,
			                    CIndexedSet__GetBlockCount(&isBitmaps),
			                    CIndexedSet__GetBlockCount(&isPalettes));
		}
	}

	/* content hash: format/dims + the DECODED bytes (stable across cart-cache relocation) */
	hash = 1469598103934665603ULL;
	{
		BYTE key[8];
		key[0] = pFormat->m_Format; key[1] = pFormat->m_WidthShift;
		key[2] = pFormat->m_HeightShift; key[3] = (BYTE) nBitmap;
		key[4] = (BYTE) nPalette; key[5] = key[6] = key[7] = 0;
		for (i = 0; i < 8; i++) { hash ^= key[i]; hash *= 1099511628211ULL; }
		for (i = 0; i < n * 4; i++) { hash ^= rgba[i]; hash *= 1099511628211ULL; }
	}

	/* Store the fresh decode for identity hits (bake or C path — same bytes).
	 * M2b: NOT with `texwarm 1` (unless the identity index has failed to grow). Every decode is
	 * then pinned and identity-indexed by its caller (LoadTexture / WarmOne are the only two), and
	 * the index answers BEFORE the ring, so a ring copy of a pinned texture is never read again -
	 * it only occupies main heap. Measured on the Old 3DS appliance (10 MB main heap), warp 0
	 * patrol: the warm's ~1000 ring stores, interleaved with transient buffers, grew the newlib
	 * arena 3.4 -> 8.4 MB with 3.85 MB free-but-fragmented inside it, and 55 decode scratch
	 * mallocs + 39 ring copies then failed ([txidc] nomem=55/39, [texwarm] fail=55). */
	{ extern int g_cfg_texwarm;
	  if (!g_cfg_texwarm || s_texid_bad)
		turokTxidcStore(setId, nBitmap, nPalette, w, h, (int)pFormat->m_Format, rgba, (unsigned)(n * 4), hash); }

	/* The pre-swizzled key is armed only for the duration of this create (the upload consumes it,
	 * and it is cleared here too so a later create can never inherit a stale key). */
	if (tgfx_tex_alive(tgfx_tex_lookup(hash)))
		s_txidc_resident++;	/* M2b instrument (see s_txidc_resident) */
	g_tgfx_pending_bake_key = s_swzwant ? (unsigned long long) bakeKey : 0ULL;
	g_turok_native_tex = tgfx_tex_create(w, h, TGFX_TF_RGBA32, rgba, hash);
	g_tgfx_pending_bake_key = 0;
	s_lastdec.set = setId; s_lastdec.bmp = nBitmap; s_lastdec.pal = nPalette;
	s_lastdec.w = w; s_lastdec.h = h; s_lastdec.fmt = (int)pFormat->m_Format;
	s_lastdec.hash = hash; s_lastdec.valid = 1;

	free(rgba);
	CIndexedSet__Destruct(&isPalettes);
	CIndexedSet__Destruct(&isBitmaps);
}
#endif /* PLATFORM_PORT */

void CTextureLoader__LoadTexture(CTextureLoader *pThis, Gfx **ppDLP,
											int nBitmap, int nPalette,
											int MultU, int MultV,
											unsigned int TileFlagsU, unsigned int TileFlagsV,
											unsigned int Shift)
{
	{ extern unsigned s_texCalls; s_texCalls++; }
	CIndexedSet				isTextureSet,
								isBitmaps,
								isPalettes;
	CROMTextureFormat		*pFormat;
	void						*pbBitmaps, *pBitmap,
								*pbPalettes, *pPalette;
	int						nPalettes, detail;
	Gfx						*pDL;
	unsigned int			tileU, tileV;
	BOOL						loadBitmap, loadPalette;
	static int				currentBitmap;
	static int				currentPalette;
	static unsigned int	currentTileFlagsU;
	static unsigned int	currentTileFlagsV;

	// texture hasn't been requested or isn't here yet
	ASSERT(pThis->m_pceTextureSet);

	CIndexedSet__ConstructFromRawData(&isTextureSet,
												 CCacheEntry__GetData(pThis->m_pceTextureSet),
												 FALSE);

	pFormat = (CROMTextureFormat*) CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_format);

	pbBitmaps = CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isBitmaps);
	CIndexedSet__ConstructFromRawData(&isBitmaps, pbBitmaps, FALSE);
	ASSERT(nBitmap < CIndexedSet__GetBlockCount(&isBitmaps));
	pBitmap = CIndexedSet__GetBlock(&isBitmaps, nBitmap);

	pbPalettes = CIndexedSet__GetBlock(&isTextureSet, CART_TEXTURESET_isPalettes);
	CIndexedSet__ConstructFromRawData(&isPalettes, pbPalettes, FALSE);
	nPalettes = CIndexedSet__GetBlockCount(&isPalettes);
	if (nPalettes)
	{
		ASSERT(nPalette < nPalettes);
		pPalette = CIndexedSet__GetBlock(&isPalettes, nPalette);
	}

	loadBitmap  = (	(rp_current_textureset != pThis->m_rpTextureSet)
						|| (currentBitmap != nBitmap)
						|| (currentTileFlagsU != TileFlagsU)
						|| (currentTileFlagsV != TileFlagsV) );

	loadPalette = (	(rp_current_textureset != pThis->m_rpTextureSet)
						|| (currentPalette != nPalette) );

#ifdef PLATFORM_PORT
	/* The statics above are the engine's "current texture" cache: when neither the
	 * bitmap nor the palette changed, the decode below is skipped and the previously
	 * published HAL handle is reused. That handle can outlive its registry slot —
	 * the texture's creating owner can be evicted and the slot freed while sections
	 * sharing this set keep publishing the dead handle, and their draws then sample
	 * nothing (the key-intro black rectangle, ownmat dim=0x0 on a live handle).
	 * Validate the published handle and force the decode when it no longer
	 * resolves; the decode re-creates it under this set's ownership. */
	if ((g_turok_native & TGFX_SEAM_TEXTURE_USERS) && !tgfx_tex_alive(g_turok_native_tex))
		loadBitmap = TRUE;
#endif

	if (loadBitmap || loadPalette)
	{
		// update static variables that keep track of current texture in cache
		rp_current_textureset = pThis->m_rpTextureSet;
		currentBitmap = nBitmap;
		currentPalette = nPalette;
		currentTileFlagsU = TileFlagsU;
		currentTileFlagsV = TileFlagsV;

#ifdef PLATFORM_PORT
		/* ★ 3DS-6 (iter 171) — THE ENGINE-SIDE TEXTURE-CHANGE EVENT CENSUS, and it lives HERE
		 * because this block is the one thing BOTH arms run. The two arm-specific censuses
		 * (`[gbitx]` at the reference upload, `[nattx]` at the native create) count different
		 * populations BY CONSTRUCTION — the reference uploads at DRAW time through its own
		 * source-address cache, the native path creates at this event — so their counts cannot
		 * be compared (findings/3ds6-the-uploaded-texel-bytes-and-the-pica-lane-are-identical.md
		 * §4 read a 36-vs-28 distinct-content gap off them). This line fires on the ENGINE's
		 * decision (`loadBitmap || loadPalette`), which is arm-independent: if the two arms walk
		 * the same sections in the same order, the token sequence and the running hash are
		 * identical, and any divergence is located by its index. `tok` hashes the identity a
		 * comparison needs — format, dims, bitmap/palette INDEX and the first 4 bytes of each
		 * block (NOT the texture-set POINTER: cart addresses differ between arms) — and `h` is
		 * the cumulative FNV so one mismatched token shifts every later line.
		 * Volume is bounded (every event for i<64, then every 8th): boot.log is opened/closed
		 * per line on the 3DS, so an unbounded per-event log would change the very timing the
		 * capture depends on. TUROK_TRACE is a no-op off-3DS and gated on `debug 1` there.
	 * Gated on nocensus==0 (exp/game-split): the attribution work is banked in the
	 * vault; per-event snprintf+log has no place in a pace run.
	 * ★ HARNESS-ONLY: this census writes a boot.log line (SD fflush) per texture switch;
	 * measured on the appliance temple cinematic it cost ~500ms/frame of the ~1500ms
	 * present (texd 500-770ms -> 10-13ms with it muted). A dev instrument has no place
	 * in a release build's inner texture path, whatever the cfg says. */
#ifdef TUROK_HW_HARNESS
		{ extern int g_cfg_nocensus; if (!g_cfg_nocensus) {
			static unsigned int	s_ev_n, s_ev_h = 2166136261u;
			unsigned int		tok, w1 = 0;
			int				i2;

			tok = (unsigned int) pFormat->m_Format
				^ ((unsigned int) pFormat->m_WidthShift << 8)
				^ ((unsigned int) pFormat->m_HeightShift << 12)
				^ ((unsigned int) nBitmap << 16)
				^ ((unsigned int) nPalette << 20)
				^ ((unsigned int) loadBitmap << 24)
				^ ((unsigned int) loadPalette << 25);
			for (i2 = 0; i2 < 4; i2++) w1 = (w1 << 8) | ((const unsigned char *) pBitmap)[i2];
			tok = (tok * 16777619u) ^ w1;
			if (nPalettes)
				for (i2 = 0; i2 < 4; i2++) tok = (tok * 16777619u) ^ ((const unsigned char *) pPalette)[i2];
			s_ev_h = (s_ev_h ^ tok) * 16777619u;
			if (s_ev_n < 64 || (s_ev_n & 7u) == 0)
			{
				char line[112];
				snprintf(line, sizeof line, "[gbitex] i=%u tok=%08x h=%08x bmp=%d pal=%d",
						s_ev_n, tok, s_ev_h, nBitmap, nPalette);
				TUROK_TRACE(line);
			}
			s_ev_n++;
		} }
#endif /* TUROK_HW_HARNESS */

		/* GBI-free S2: the engine's own cache just decided the bitmap/palette changed —
		 * decode to RGBA8 and publish to the HAL. Runs once per texture change.
		 * PD-revision 4: the texture is owned by the texture-set cache entry, so it is
		 * released when that block leaves the cart cache (not leaked for the session). */
		if (g_turok_native & TGFX_SEAM_TEXTURE_USERS) {
			tgfx_owner_begin(pThis->m_pceTextureSet);
#if defined(PLATFORM_3DS) && defined(TUROK_HW_HARNESS)
			{ extern unsigned long long plat3dsTick(void); extern void plat3dsHwTexDecodeAdd(unsigned long long);
			  unsigned long long t0 = plat3dsTick();
			  turokNativeDecodeTexture(&isTextureSet, nBitmap, nPalette, (const void *)pThis->m_rpTextureSet);
			  plat3dsHwTexDecodeAdd(plat3dsTick() - t0); }
#else
			turokNativeDecodeTexture(&isTextureSet, nBitmap, nPalette, (const void *)pThis->m_rpTextureSet);
#endif
			tgfx_owner_end();
			/* M1 pin: keep this texture resident for the level's lifetime
			 * (see s_texwarm_token above). No-op unless `texwarm 1`. */
			{ extern int g_cfg_texwarm; if (g_cfg_texwarm) turokTexWarmPin(g_turok_native_tex); }
		}
#endif

		/* ★ P5 (TUROK_GBI_DL) — everything below is the RDP TEXTURE-UPLOAD half of this call and it is
		 * the FALLBACK arm's only job here: the native arm decoded+published the texture above
		 * (`turokNativeDecodeTexture` under `g_turok_native & TGFX_SEAM_TEXTURE_USERS`, gated by the
		 * engine's own `loadBitmap/loadPalette` decision, which is NOT in this block) and carries its
		 * own tile scale in the material (`tex_scale_s/t`, geometry.c:842-853, computed from the SAME
		 * MultU/MultV this function receives). Nothing in the block below is a DECISION: `tileU/tileV`
		 * feed only these emits, `detail`/`pDL` only the MM16RGBA mip-map DL, and the trailing
		 * `gSPTexture` only the RSP's tile scale. The two cache statics above (`rp_current_textureset`,
		 * `currentBitmap`, …) were already updated for BOTH arms, so the Fast3D texture cache keeps its
		 * hit/miss behaviour and no engine state changes. Hence the emits can be compiled out wholesale
		 * (findings/p5-the-gbi-delete-is-a-compile-time-gate-and-one-file-proves-the-method.md §2). */
		tileU = (TileFlagsU & G_TX_CLAMP) ? G_TX_NOMASK : pFormat->m_WidthShift;
		tileV = (TileFlagsV & G_TX_CLAMP) ? G_TX_NOMASK : pFormat->m_HeightShift;
		
		ASSERT(((1 << pFormat->m_WidthShift) * (1 << pFormat->m_HeightShift)) <= (64*64));
		ASSERT(pFormat->m_WidthShift <= 8);
		ASSERT(pFormat->m_HeightShift <= 8);

	}
	else
	{
	}


	/* Kept UNGATED: these destruct the CIndexedSet views of a cache block that is still the
	 * authority for both arms (the native texture handle is owned by the texture-set cache entry,
	 * PD-revision 4). */
	CIndexedSet__Destruct(&isBitmaps);
	CIndexedSet__Destruct(&isPalettes);
	CIndexedSet__Destruct(&isTextureSet);
}
