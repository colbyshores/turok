// cart.c
//


#include "stdafx.h"
#include "cart.h"
#include "pp.h"

#include "debug.h"
#include "turok_hwinstr.h"

#include "tengine.h"

#ifdef PLATFORM_PORT
_Static_assert(CARTCACHE_CACHEENTRY_COUNT >= MEMORY_POOL_SIZE / 2048,
					"cart.h: one cache entry per 2 KB of pool, so the pool fills before the entry table");
#endif

// TEMP

/////////////////////////////////////////////////////////////////////////////
// CIndexedSet

void CIndexedSet__Construct(CIndexedSet *pThis)
{
	int newSize;


	newSize = IS_INDEX_SIZE(0);
   pThis->m_pData = ALLOC(newSize);

   CIndexedSet__SetBlockCount(pThis, 0);
   CIndexedSet__SetNextOffset(pThis, newSize);
   pThis->m_AutoDeleteData = TRUE;
}

void CIndexedSet__ConstructFromRawData(CIndexedSet *pThis, void *pData, BOOL AutoDeleteData /*=FALSE*/)
{

   pThis->m_pData 			= pData;
   pThis->m_AutoDeleteData = AutoDeleteData;
}

DWORD CIndexedSet__GetOffsetAndSize(CIndexedSet *pThis, const int nBlock, DWORD *pLength)
{
	DWORD *offsets;


   offsets = (DWORD*) (((BYTE*) pThis->m_pData) + IS_HEADER_SIZE);

   *pLength = ORDERBYTES(offsets[nBlock+1]) - ORDERBYTES(offsets[nBlock]);

   return ORDERBYTES(offsets[nBlock]);
}

void CIndexedSet__GetRawData(CIndexedSet *pThis, void **ppData, DWORD *pSize)
{

   *ppData  = (void*) pThis->m_pData;
   *pSize   = CIndexedSet__GetNextOffset(pThis);
}

void CIndexedSet__AttatchRawData(CIndexedSet *pThis, void *pData, BOOL AutoDeleteData /*=FALSE*/)
{
   if (pThis->m_pData && pThis->m_AutoDeleteData)
      DEALLOC(pThis->m_pData);

   pThis->m_pData 			= pData;
   pThis->m_AutoDeleteData = AutoDeleteData;
}

void CIndexedSet__DetatchRawData(CIndexedSet *pThis, void **ppData, DWORD *pSize)
{
	CIndexedSet__GetRawData(pThis, ppData, pSize);

	pThis->m_AutoDeleteData = FALSE;
}

void* CIndexedSet__GetAddress(CIndexedSet *pThis, void *pBaseAddress, int nBlock)
{
   DWORD offset;

   offset = CIndexedSet__GetOffset(pThis, nBlock);
   return (void*) (((DWORD) pBaseAddress) + offset);
}

void* CIndexedSet__GetAddressAndSize(CIndexedSet *pThis, void *pBaseAddress, int nBlock, DWORD *pLength)
{
   DWORD offset;

   offset = CIndexedSet__GetOffsetAndSize(pThis, nBlock, pLength);
   return (void*) (((DWORD) pBaseAddress) + offset);
}

ROMAddress* CIndexedSet__GetROMAddress(CIndexedSet *pThis,
                                       ROMAddress *rpBaseAddress, int nBlock)
{
   DWORD offset;

   offset = CIndexedSet__GetOffset(pThis, nBlock);
   return (ROMAddress*) (((DWORD) rpBaseAddress) + offset);
}

ROMAddress* CIndexedSet__GetROMAddressAndSize(CIndexedSet *pThis,
                                              ROMAddress *rpBaseAddress, int nBlock, DWORD *pLength)
{
   DWORD offset;

   offset = CIndexedSet__GetOffsetAndSize(pThis, nBlock, pLength);
   return (ROMAddress*) (((DWORD) rpBaseAddress) + offset);
}

// CStreamSet implelementation
/////////////////////////////////////////////////////////////////////////////

void 		CStreamSet__SetSize(CStreamSet *pThis, DWORD Size);
DWORD 	CStreamSet__GetSize(CStreamSet *pThis);
#define 	CStreamSet__GetSize(pThis) ( (DWORD) ORDERBYTES(((DWORD*) (pThis)->m_pData)[SS_SIZE]) )

/////////////////////////////////////////////////////////////////////////////
// CStreamSet

// CUnindexedSet implelementation
/////////////////////////////////////////////////////////////////////////////

void 		CUnindexedSet__SetBlockSize(CUnindexedSet *pThis, DWORD BlockSize);
void 		CUnindexedSet__SetBlockCount(CUnindexedSet *pThis, DWORD BlockSize);
DWORD 	CUnindexedSet__GetSize(CUnindexedSet *pThis);

/////////////////////////////////////////////////////////////////////////////
// CUnindexedSet

void CUnindexedSet__Construct(CUnindexedSet *pThis)
{
   int newSize;


	newSize = US_HEADER_SIZE;
   pThis->m_pData = ALLOC(newSize);
   CUnindexedSet__SetBlockSize(pThis, 0);
   CUnindexedSet__SetBlockCount(pThis, 0);
   pThis->m_CurrentAllocSize = newSize;
   pThis->m_AutoDeleteData = TRUE;
}

void CUnindexedSet__ConstructWithSize(CUnindexedSet *pThis,
												  int BlockSize, int BlockCount, BOOL AutoDeleteData /*=TRUE*/)
{
   int newSize;


	newSize = US_TOTAL_SIZE(BlockSize, BlockCount);
   pThis->m_pData = ALLOC(newSize);
   CUnindexedSet__SetBlockSize(pThis, BlockSize);
   CUnindexedSet__SetBlockCount(pThis, BlockCount);
   pThis->m_CurrentAllocSize = newSize;
   pThis->m_AutoDeleteData = AutoDeleteData;
}

void CUnindexedSet__PreAllocate(CUnindexedSet *pThis, int BlockSize, int BlockCount)
{
   int newSize;



	if (pThis->m_pData)
		DEALLOC(pThis->m_pData);

	newSize = US_TOTAL_SIZE(BlockSize, BlockCount);
   pThis->m_pData = ALLOC(newSize);
   CUnindexedSet__SetBlockSize(pThis, BlockSize);
   CUnindexedSet__SetBlockCount(pThis, 0);
   pThis->m_CurrentAllocSize = newSize;
}

void CUnindexedSet__ConstructFromRawData(CUnindexedSet *pThis,
													  void *pData, BOOL AutoDeleteData /*=FALSE*/)
{

   pThis->m_pData 				= pData;
   pThis->m_CurrentAllocSize 	= 0;
   pThis->m_AutoDeleteData 	= AutoDeleteData;
}

void CUnindexedSet__ConstructWithAllocatedBlock(CUnindexedSet *pThis,
																void *pData, int BlockSize, int BlockCount, BOOL AutoDeleteData /*=FALSE*/)
{
   pThis->m_AutoDeleteData = FALSE;
   CUnindexedSet__AttatchRawData(pThis, pData, AutoDeleteData);
   CUnindexedSet__SetBlockSize(pThis, BlockSize);
   CUnindexedSet__SetBlockCount(pThis, BlockCount);
}

void CUnindexedSet__SetBlockSize(CUnindexedSet *pThis, DWORD BlockSize)
{
   DWORD *pdwData;

	pdwData = (DWORD*) pThis->m_pData;
   pdwData[US_BLOCKSIZE] = ORDERBYTES(BlockSize);
}

void CUnindexedSet__SetBlockCount(CUnindexedSet *pThis, DWORD BlockSize)
{
   DWORD *pdwData;

	pdwData = (DWORD*) pThis->m_pData;
   pdwData[US_BLOCKCOUNT] = ORDERBYTES(BlockSize);
}

DWORD CUnindexedSet__GetSize(CUnindexedSet *pThis)
{
	return US_HEADER_SIZE + CUnindexedSet__GetBlockSize(pThis)*CUnindexedSet__GetBlockCount(pThis);
}

void CUnindexedSet__GetRawData(CUnindexedSet *pThis, void **ppData, DWORD *pSize)
{

   *ppData  = (void*) pThis->m_pData;
   *pSize = CUnindexedSet__GetSize(pThis);
}

void CUnindexedSet__AttatchRawData(CUnindexedSet *pThis, void *pData, BOOL AutoDeleteData /*=FALSE*/)
{
   if (pThis->m_pData && pThis->m_AutoDeleteData)
      DEALLOC(pThis->m_pData);

   pThis->m_pData = pData;
   pThis->m_CurrentAllocSize = 0;
   pThis->m_AutoDeleteData = AutoDeleteData;
}

void* CUnindexedSet__GetBasePtrAndSize(CUnindexedSet *pThis, DWORD *pSize)
{

   *pSize = CUnindexedSet__GetSize(pThis) - US_HEADER_SIZE;
   return ((BYTE*)pThis->m_pData) + US_HEADER_SIZE;
}

void CUnindexedSet__DeinterleaveCopy(CUnindexedSet *pThis, void *pDest, BOOL CopyBack)
{
	BYTE	*inBytes, *pOutPlace;
	int	blockSize, blockCount,
			cSize, cBlock;


	inBytes = (BYTE*) CUnindexedSet__GetBasePtr(pThis);
	pOutPlace = (BYTE*) pDest;

	// copy header
	memcpy(pDest, pThis->m_pData, US_HEADER_SIZE);
	pOutPlace += US_HEADER_SIZE;

	// deinterleave and copy data
	blockSize = CUnindexedSet__GetBlockSize(pThis);
	blockCount = CUnindexedSet__GetBlockCount(pThis);

	for (cBlock=0; cBlock<blockCount; cBlock++)
	{
		for (cSize=0; cSize<blockSize; cSize++)
		{
			*pOutPlace = inBytes[cSize*blockCount + cBlock];
			pOutPlace++;
		}
	}

	if (CopyBack)
		memcpy(pThis->m_pData, pDest, US_HEADER_SIZE + blockCount*blockSize);
}

///////////////////////////////////////////////////////////////////////////////////

// CCartCache implelementation (gives CCacheEntry friend access)
/////////////////////////////////////////////////////////////////////////////

void 				CCartCache__BlockReceived(CCartCache *pThis,
											  		  ROMAddress *rpRequestedAddress, DWORD rLength,
											  		  void *pData);
CCacheEntry* 	CCartCache__AllocCacheEntry(CCartCache *pThis);
void 				CCartCache__DeallocCacheEntry(CCartCache *pThis, CCacheEntry *pEntry);
CNotifyEntry* 	CCartCache__AllocNotifyEntry(CCartCache *pThis);
void 				CCartCache__DeallocNotifyEntry(CCartCache *pThis, CNotifyEntry *pEntry);
void 				CCartCache__DeleteCacheEntry(CCartCache *pThis, CCacheEntry *pCacheEntry);
void 				CCartCache__DeleteNotifyEntry(CCartCache *pThis, CNotifyEntry *pNotify);
CCacheEntry* 	CCartCache__FindNextLowestCacheEntry(CCartCache *pThis, CCacheEntry *pLastLowest);
BOOL 				CCartCache__DiscardCacheEntry(CCartCache *pThis);
void* 			CCartCache__Alloc(CCartCache *pThis, DWORD Size, BOOL AllocTop);
void BrokenUpDMA(void *pRAM, ROMAddress *rpROM, DWORD Length);

/////////////////////////////////////////////////////////////////////////////
// CCacheEntry

void* CCacheEntry__GetData(CCacheEntry *pThis)
{

	// extra debugging info


	CCacheEntry__ResetAge(pThis);

   return pThis->m_pData;
}

void*	CCacheEntry__DoAllocDataForReplacement(CCacheEntry *pThis, DWORD NewSize, BOOL AllocTop)
{
	void *pNewData;

#ifdef PLATFORM_PORT
	if (!pThis->m_pOwner)		/* an entry of the far store (CCartCache__FarStoreBlock): its memory is the heap's */
		return malloc(NewSize);
#endif
	CCacheEntry__ResetAge(pThis);		// don't discard self
	pNewData = CCartCache__Alloc(pThis->m_pOwner, NewSize, AllocTop);

	if (pNewData)
	{
	}
	else
	{
	}

	return pNewData;
}

void CCacheEntry__DeallocAndReplaceData(CCacheEntry *pThis, void *pNewData, DWORD NewLength)
{
#ifdef PLATFORM_PORT
	if (!pThis->m_pOwner)		/* a far store entry */
		free(pThis->m_pData);
	else
#endif
   DEALLOC(pThis->m_pData);
   pThis->m_pData = pNewData;
	pThis->m_DataLength = NewLength;
}

void CCacheEntry__DeallocData(CCacheEntry *pThis)
{
	if (pThis->m_pData)
		DEALLOC(pThis->m_pData);
}

// version that can be used as notify callback
void CCacheEntry__DecompressCallback(void *pVoid, CCacheEntry **ppceTarget)
{
	CCacheEntry__Decompress(*ppceTarget);
}

BOOL CCacheEntry__DoDecompress(CCacheEntry *pThis, BOOL AllocTop)
{

	DWORD				allocSize;
	void				*pCompressedData, *pBytes;
	BOOL				ret;
	BYTE				*headers;

	pCompressedData = CCacheEntry__GetData(pThis);

	headers = (BYTE*) pCompressedData;
	if (		(headers[0] == 'R')
			&& (headers[1] == 'N')
			&& (headers[2] == 'C') )
	{

		// allocate block for decompressed data
		allocSize = CMP_GetDecompressedSize(pCompressedData);
		pBytes = CCacheEntry__DoAllocDataForReplacement(pThis, allocSize, AllocTop);
		if (pBytes)
		{
			HWI_ZONE_BEGIN(unpack);
			ret = CMP_DecompressData(pCompressedData, pBytes);
			HWI_ZONE_END(unpack);
			HWI_COUNT(unpackbytes, allocSize);
		}

		CCacheEntry__DeallocAndReplaceData(pThis, pBytes, allocSize);

		return (pBytes != NULL);
	}
	else
	{
		return TRUE;
	}
}

/////////////////////////////////////////////////////////////////////////////
// CCartCache

void CCartCache__Construct(CCartCache *pThis)
{
	int i;


#ifdef PLATFORM_PORT
   /* A level reset constructs the cache over the previous scene's entries without emptying it; release
    * the native resources those entries own (tgfx_owner_release_span). */
   tgfx_owner_release_span(&pThis->m_CacheEntries[0], &pThis->m_CacheEntries[CARTCACHE_CACHEENTRY_COUNT]);
   CCartCache__FarStoreFlush();
#endif
   pThis->m_DiscardAge = 2;
   pThis->m_pNotifyHead = pThis->m_pNotifyTail = NULL;
   pThis->m_pCacheHead = pThis->m_pCacheTail = NULL;


	// initialize lists of entries in cache
	for (i=1; i<CARTCACHE_CACHEENTRY_COUNT; i++)
		pThis->m_CacheEntries[i-1].m_pNextFree = &pThis->m_CacheEntries[i];

	pThis->m_CacheEntries[CARTCACHE_CACHEENTRY_COUNT-1].m_pNextFree = NULL;
	pThis->m_pCacheFreeHead = &pThis->m_CacheEntries[0];

	for (i=0; i<CARTCACHE_CACHEENTRY_COUNT; i++)
		pThis->m_CacheEntries[i].m_Allocated = CACHEENTRY_UNALLOCATED;

	for (i=1; i<CARTCACHE_NOTIFYENTRY_COUNT; i++)
		pThis->m_NotifyEntries[i-1].m_pNextFree = &pThis->m_NotifyEntries[i];

	pThis->m_NotifyEntries[CARTCACHE_NOTIFYENTRY_COUNT-1].m_pNextFree = NULL;
	pThis->m_pNotifyFreeHead = &pThis->m_NotifyEntries[0];

#ifdef PLATFORM_PORT
	CHashTable__Construct(&pThis->m_HashTable, CARTCACHE_CACHEENTRY_COUNT);
	CHashTable__InitHashTable(&pThis->m_HashTable, CARTCACHE_HASH_BUCKETS, TRUE);
#else
	CHashTable__Construct(&pThis->m_HashTable, HASH_ALLOC_BLOCK);
	CHashTable__InitHashTable(&pThis->m_HashTable, HASH_TABLE_SIZE, TRUE);
#endif

}

void CCartCache__Destruct(CCartCache *pThis)
{
	CCartCache__Empty(pThis);
}

void CCartCache__KeepAroundAnotherFrame(CCartCache *pThis)
{
	CCacheEntry *pEntry;

	pEntry = pThis->m_pCacheHead;
	while (pEntry)
	{
		pEntry->m_LastAccessed++;

		pEntry = pEntry->m_pNext;
	}
}

void CCartCache__ResetAge(CCartCache *pThis, CCacheEntry *pCacheEntry)
{


	pCacheEntry->m_LastAccessed = frame_number;

	// PERF 23: already the head -> unlink + relink-at-head is the identity on the list
	// (head->m_pLast is already NULL, tail/neighbours untouched). Age was set above.
	if (pThis->m_pCacheHead == pCacheEntry)
		return;

	// remove from linked list
   if (pThis->m_pCacheHead == pCacheEntry)
      pThis->m_pCacheHead = pCacheEntry->m_pNext;
	if (pThis->m_pCacheTail == pCacheEntry)
		pThis->m_pCacheTail = pCacheEntry->m_pLast;
   if (pCacheEntry->m_pLast)
      pCacheEntry->m_pLast->m_pNext = pCacheEntry->m_pNext;
   if (pCacheEntry->m_pNext)
      pCacheEntry->m_pNext->m_pLast = pCacheEntry->m_pLast;

	// add to head of list
   if (pThis->m_pCacheHead)
      pThis->m_pCacheHead->m_pLast = pCacheEntry;
	if (!pThis->m_pCacheTail)
		pThis->m_pCacheTail = pCacheEntry;
   pCacheEntry->m_pLast = NULL;
   pCacheEntry->m_pNext = pThis->m_pCacheHead;
   pThis->m_pCacheHead 	= pCacheEntry;
}

BOOL CCartCache__DiscardCacheEntry(CCartCache *pThis)
{

	if (!pThis->m_pCacheTail)
	{
		return FALSE;
	}

	// +1 allows for time for display processor
	if ((pThis->m_pCacheTail->m_LastAccessed + 1) < frame_number)
	{
		CCartCache__DeleteCacheEntry(pThis, pThis->m_pCacheTail);
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

void* CCartCache__Alloc(CCartCache *pThis, DWORD Size, BOOL AllocTop)
{
	void *pData;

	if (AllocTop)
		pData = ALLOCTOP(Size);
	else
		pData = ALLOC(Size);

	if (pData)
	{
		return pData;
	}
	else
	{

		do
		{
			if (!CCartCache__DiscardCacheEntry(pThis))
				return NULL;

			if (AllocTop)
				pData = ALLOCTOP(Size);
			else
				pData = ALLOC(Size);

		} while (!pData);

		return pData;
	}
}

CCacheEntry* CCartCache__AllocCacheEntry(CCartCache *pThis)
{
	CCacheEntry *pEntry;

	if (!pThis->m_pCacheFreeHead)
	{
		if (CCartCache__DiscardCacheEntry(pThis))
		{
		}
		else
		{
			return NULL;
		}
	}

	pEntry = pThis->m_pCacheFreeHead;

	pThis->m_pCacheFreeHead = pThis->m_pCacheFreeHead->m_pNextFree;

	pEntry->m_Allocated = CACHEENTRY_ALLOCATED;
	pEntry->m_pOwner = pThis;
	pEntry->m_LastAccessed = frame_number;

	return pEntry;
}

void CCartCache__DeallocCacheEntry(CCartCache *pThis, CCacheEntry *pEntry)
{

	pEntry->m_Allocated = CACHEENTRY_UNALLOCATED;

	pEntry->m_pNextFree = pThis->m_pCacheFreeHead;
	pThis->m_pCacheFreeHead = pEntry;

}

CNotifyEntry* CCartCache__AllocNotifyEntry(CCartCache *pThis)
{
	CNotifyEntry *pEntry;

	if (pThis->m_pNotifyFreeHead)
	{
		pEntry = pThis->m_pNotifyFreeHead;

		pThis->m_pNotifyFreeHead = pThis->m_pNotifyFreeHead->m_pNextFree;

		return pEntry;
	}
	else
	{
		return NULL;
	}
}

void CCartCache__DeallocNotifyEntry(CCartCache *pThis, CNotifyEntry *pEntry)
{

	pEntry->m_pNextFree = pThis->m_pNotifyFreeHead;
	pThis->m_pNotifyFreeHead = pEntry;

}

BOOL CCartCache__InCache(CCartCache *pThis, ROMAddress *rpAddress)
{
   CCacheEntry		*pCacheEntry = NULL;	// avoids silly warning

	return CHashTable__Lookup(&pThis->m_HashTable, rpAddress, (void**) &pCacheEntry);
}

#ifdef PLATFORM_PORT
BOOL g_cartPeekOnly = FALSE;   /* see the PEEK block in CCartCache__RequestBlock */

/* FAR STORE: blocks for the render-only far draws (CGameObjectInstance__DrawStill, the far emitter billboards).
 * They run with g_cartPeekOnly set so that nothing in the cart cache changes, and a block that is not resident
 * used to leave them undrawn. A far object is usually not resident on the first approach (its model and texture
 * sets are loaded when it is first drawn near), so far enemies, moving blocks and torch flames still popped in there.
 * A peeked block that is not resident is built here instead: copied from the cart image in RAM (CART_ROM_BYTES,
 * as the DMA would copy it) into the heap, and decompressed by the requester's own callback, exactly as
 * CCartCache__BlockReceived does it. Its entry has no owner (m_pOwner NULL): it is in no cache list or hash table,
 * and CCacheEntry__DoAllocDataForReplacement and CCacheEntry__DeallocAndReplaceData give it heap memory, never
 * the pool's, so the cart cache, its memory pool and its LRU order never see it. A replay cache accepts one of its
 * entries only while peeking (cart.h CCacheEntry__Held), so a gameplay draw never takes one for a cache block.
 *
 * Bounded: FARVIS_STORE_SLOTS blocks and FARVIS_STORE_BYTES of decoded data, one decode a frame (a far object waits a
 * frame per missing block; DrawStill draws an actor only when every block it uses is there), the least recently
 * used slot that was not used this frame is reused first. Its native meshes and textures are owned by its entries,
 * as a cache block's are, and released with them. The level reset (CCartCache__Construct) empties it. */

static struct
{
	CCacheEntry		ce;
	pfnCACHENOTIFY	pfnDecompress;		/* the block as decompressed by this callback */
	DWORD			lastUsed;			/* frame_number */
} s_farStore[FARVIS_STORE_SLOTS];
static DWORD	s_farStoreBytes, s_farStoreDecodeFrame = (DWORD) -1;

static void CCartCache__FarStoreFree(int cSlot)
{
	CCacheEntry	*pEntry = &s_farStore[cSlot].ce;

	tgfx_owner_release(pEntry);
	free(pEntry->m_pData);
	s_farStoreBytes -= pEntry->m_DataLength;
	pEntry->m_pData = NULL;
	pEntry->m_rpAddress = NULL;
}

void CCartCache__FarStoreFlush(void)
{
	int	c;

	for (c=0; c<FARVIS_STORE_SLOTS; c++)
		if (s_farStore[c].ce.m_rpAddress)
			CCartCache__FarStoreFree(c);
}

/* A replay cache's test for a far store entry it kept (cart.h CCacheEntry__Held, peeking only): TRUE while the entry still
 * holds the block at rpAddress. The replay is a use of the block, as the request it stands for would have been, so the
 * block is kept for this frame (a far draw that replays its blocks must not have them evicted by the next far draw's
 * decode). */
BOOL CCartCache__FarStoreHeld(CCacheEntry *pEntry, ROMAddress *rpAddress)
{
	int	c;

	for (c=0; c<FARVIS_STORE_SLOTS; c++)
		if (pEntry == &s_farStore[c].ce)
		{
			if (pEntry->m_rpAddress != rpAddress || !pEntry->m_pData)
				return FALSE;
			s_farStore[c].lastUsed = frame_number;
			return TRUE;
		}
	return FALSE;
}

/* Out of line: CCartCache__RequestBlock runs thousands of times a frame and must not carry this. */
static __attribute__((noinline)) CCacheEntry *CCartCache__FarStoreBlock(void *pNotifyPtr, pfnCACHENOTIFY pfnDecompress,
																						CCacheEntry **ppceTarget,
																						ROMAddress *rpRequestAddress, DWORD rLength)
{
	CCacheEntry	*pEntry;
	int			c, cSlot = -1, cNew;

	for (c=0; c<FARVIS_STORE_SLOTS; c++)
	{
		pEntry = &s_farStore[c].ce;
		if (pEntry->m_rpAddress == rpRequestAddress && pEntry->m_rLength >= rLength && s_farStore[c].pfnDecompress == pfnDecompress)
		{
			s_farStore[c].lastUsed = frame_number;
			return pEntry;
		}
		if (s_farStore[c].lastUsed != frame_number && (cSlot < 0 || s_farStore[c].lastUsed < s_farStore[cSlot].lastUsed))
			cSlot = c;
	}
	if (cSlot < 0 || s_farStoreDecodeFrame == frame_number)
		return NULL;
	s_farStoreDecodeFrame = frame_number;
	if (s_farStore[cSlot].ce.m_rpAddress)
		CCartCache__FarStoreFree(cSlot);

	if (rLength & 0x1)		/* as the DMA reads it */
		rLength++;
	cNew = cSlot;
	pEntry = &s_farStore[cNew].ce;
	memset(pEntry, 0, sizeof(*pEntry));
	pEntry->m_pData = malloc(rLength);
	if (!pEntry->m_pData)
		return NULL;
	memcpy(pEntry->m_pData, CART_ROM_BYTES((DWORD) rpRequestAddress & ~CACHE_BLOCK_VERSION_MASK), rLength);
	pEntry->m_DataLength = rLength;
	pEntry->m_rpAddress = rpRequestAddress;		/* the decompress callbacks read it (a palette version) */
	pEntry->m_rLength = rLength;
	s_farStore[cNew].pfnDecompress = pfnDecompress;
	s_farStore[cNew].lastUsed = frame_number;

	*ppceTarget = pEntry;
	if (pfnDecompress)
		pfnDecompress(pNotifyPtr, ppceTarget);
	if (pEntry->m_pData)
	{
		s_farStoreBytes += pEntry->m_DataLength;
		/* keep the decoded total within budget: the least recently used first, never one in use this frame */
		while (s_farStoreBytes > FARVIS_STORE_BYTES)
		{
			for (c=0, cSlot=-1; c<FARVIS_STORE_SLOTS; c++)
				if (s_farStore[c].ce.m_rpAddress && s_farStore[c].lastUsed != frame_number
						&& (cSlot < 0 || s_farStore[c].lastUsed < s_farStore[cSlot].lastUsed))
					cSlot = c;
			CCartCache__FarStoreFree((cSlot < 0) ? cNew : cSlot);	/* all in use this frame: drop the new one */
			if (!pEntry->m_rpAddress)
				return NULL;
		}
		return pEntry;
	}
	tgfx_owner_release(pEntry);		/* a failed decompress may have built part of it */
	pEntry->m_rpAddress = NULL;
	return NULL;
}
#endif

void CCartCache__RequestBlock(CCartCache *pThis,
										void *pNotifyPtr,
                              pfnCACHENOTIFY pfnDecompress,
                              pfnCACHENOTIFY pfnBlockReceived,
                              CCacheEntry **ppceTarget,
                              ROMAddress *rpRequestAddress, DWORD rLength,
                              const char *szDescription /*=""*/)
{
	BOOL 				found,
						retrieve,
						alreadyRetreiving;
   CCacheEntry		*pCacheEntry;
	CNotifyEntry 	*pNotify,
						*pSearchNotify;
	void				*pData;



	pCacheEntry = NULL;	// not used, just supresses warning;
	found = CHashTable__Lookup(&pThis->m_HashTable, rpRequestAddress, (void**) &pCacheEntry);

   if (found)
      retrieve = (pCacheEntry->m_rLength < rLength); // retrieve if requested length is larger
   else
      retrieve = TRUE;

#ifdef PLATFORM_PORT
	/* PEEK (the render-only far draws: CGameObjectInstance__DrawStill, the far emitters): hand out a block if it is
	 * already resident at the requested length, and change nothing: no age or LRU move, no allocation (so no
	 * discard), no notify callback. The cache's eviction order, and so every later load the game makes, stays
	 * exactly what it would have been without the draw. A miss is served by the far store (outside the cache), or
	 * leaves the target NULL. */
	if (g_cartPeekOnly)
	{
		*ppceTarget = retrieve ? CCartCache__FarStoreBlock(pNotifyPtr, pfnDecompress, ppceTarget, rpRequestAddress, rLength)
									  : pCacheEntry;
		return;
	}
#endif

   if (retrieve)
   {
      // DON'T clear target address pointer!  This way it can continue using
		// old data until new data comes back

		// ROM address and length should be 2 byte aligned for DMA operation
		if (rLength & 0x1)
			rLength++;

		pNotify = CCartCache__AllocNotifyEntry(pThis);

		if (pNotify)
		{
			// don't need to request block from ROM if valid request
			// has already been made
			alreadyRetreiving = FALSE;
			pSearchNotify = pThis->m_pNotifyHead;
			while (pSearchNotify)
			{
				if ((pSearchNotify->m_rpRequestedAddress == rpRequestAddress) && (pSearchNotify->m_rLength >= rLength))
				{
					alreadyRetreiving = TRUE;
					break;
				}

				pSearchNotify = pSearchNotify->m_pNext;
			}

			if (!alreadyRetreiving)
			{
				pData = CCartCache__Alloc(pThis, rLength, pfnDecompress != NULL);
				if (pData)
				{
					// RDRAM address should be 8 byte aligned
				}
				else
				{
					CCartCache__DeallocNotifyEntry(pThis, pNotify);
				}
			}

			if (pData || alreadyRetreiving)
			{
				pNotify->m_pNotifyPtr         = pNotifyPtr;
				pNotify->m_pfnDecompress      = pfnDecompress;
				pNotify->m_pfnBlockReceived   = pfnBlockReceived;
				pNotify->m_ppceTarget         = ppceTarget;
				pNotify->m_rpRequestedAddress = rpRequestAddress;
				pNotify->m_rLength            = rLength;
				pNotify->m_szDescription      = szDescription;

				// insert at tail of notify list
				if (pThis->m_pNotifyTail)
					pThis->m_pNotifyTail->m_pNext = pNotify;
				else
					pThis->m_pNotifyHead  = pNotify;
				pNotify->m_pNext  	= NULL;
				pNotify->m_pLast  	= pThis->m_pNotifyTail;
				pThis->m_pNotifyTail	= pNotify;
			}

			if (pData && (!alreadyRetreiving))
			{

				// FOR NOW, REQUEST IS SYNCHRONOUS
				BrokenUpDMA(pData,
								(ROMAddress*) ((DWORD) rpRequestAddress & ~CACHE_BLOCK_VERSION_MASK),
								rLength);
				CCartCache__BlockReceived(pThis, rpRequestAddress, rLength, pData);
			}
		}
   }
   else
   {
      // ??
#ifdef PLATFORM_PORT
		/* PORT: a hit hands the entry to the caller, so it has to count as used this frame. Left
		 * at its old age it can still be the cache tail, and the caller's NEXT request, on a miss,
		 * discards it and reuses the very same CCacheEntry for the new block: the first pointer now
		 * names the second block. CGameObjectInstance__Draw asks for anims index, object index and
		 * object info back to back and only then resets their ages, so an instance coming back into
		 * view got an "anims index" that was its own object info, and the animation was requested
		 * from that index (Old 3DS crash_dump_00000042). Any miss that has to discard can do this:
		 * a full entry table (the port's, before cart.h sized it to the pool) or a full pool. */
		CCartCache__ResetAge(pThis, pCacheEntry);
#endif

      *ppceTarget = pCacheEntry;
      if (pfnBlockReceived)
         pfnBlockReceived(pNotifyPtr, ppceTarget);
   }
}

// /*
void BrokenUpDMA(void *pRAM, ROMAddress *rpROM, DWORD Length)
{
	DWORD transferLength,
			remainLength;

#define MAX_DMA_SIZE		8192

	osWritebackDCache(pRAM, Length);
	osInvalDCache(dynamic_memory_pool, MEMORY_POOL_SIZE);

	remainLength = Length;
	while (remainLength)
	{
		transferLength = min(MAX_DMA_SIZE, remainLength);

		osPiStartDma(&dmaIOMessageBuf, OS_MESG_PRI_NORMAL, OS_READ,
						 (DWORD)rpROM + Length - remainLength,
						 (void*) ((DWORD) pRAM + Length - remainLength),
						 transferLength,
						 &dmaMessageQ);

		// wait for DMA to finish
		osRecvMesg(&dmaMessageQ, NULL, OS_MESG_BLOCK);

		remainLength -= transferLength;
	}

	osInvalDCache(pRAM, Length);
}
// */

void CCartCache__BlockReceived(CCartCache *pThis,
										 ROMAddress *rpRequestedAddress, DWORD rLength, void *pData)
{
	CCacheEntry 	*pCacheEntry,
      				*pOldCacheEntry,
						*prevPceTarget;
	BOOL				decompressed;

	CNotifyEntry	*pNotify,
						*pDeleteEntry;
	void 				*pNotifyPtr;
	pfnCACHENOTIFY pfnDecompress;
	pfnCACHENOTIFY	pfnBlockReceived;

	CCacheEntry **ppceTarget;

	HWI_ZONE_BEGIN(blk);
	HWI_COUNT(blkrlen, rLength);
	pCacheEntry = CCartCache__AllocCacheEntry(pThis);
   if (pCacheEntry)
   {
      // is there another one already in cache?

		pOldCacheEntry = NULL;	// not used, just supresses warning;
		if (CHashTable__Lookup(&pThis->m_HashTable, rpRequestedAddress, (void**) &pOldCacheEntry))
      {
         // should only happen if old version has smaller length

         // remove from hash table but not linked list (it must age out first)
         CHashTable__RemoveKey(&pThis->m_HashTable, pOldCacheEntry->m_rpAddress);
         pOldCacheEntry->m_InHashTable = FALSE;
      }

      pCacheEntry->m_rpAddress   = rpRequestedAddress;
      pCacheEntry->m_pData       = pData;
      pCacheEntry->m_rLength     = rLength;
		pCacheEntry->m_DataLength	= rLength;
      pCacheEntry->m_InHashTable = TRUE;
		pCacheEntry->m_Compressed	= FALSE;

      // add to cache hash table
      CHashTable__SetAt(&pThis->m_HashTable, rpRequestedAddress, pCacheEntry);

      // add to cache linked list
      if (pThis->m_pCacheHead)
         pThis->m_pCacheHead->m_pLast = pCacheEntry;
		if (!pThis->m_pCacheTail)
			pThis->m_pCacheTail = pCacheEntry;
      pCacheEntry->m_pLast = NULL;
      pCacheEntry->m_pNext = pThis->m_pCacheHead;
      pThis->m_pCacheHead 	= pCacheEntry;


      decompressed = FALSE;
      pNotify = pThis->m_pNotifyHead;
      while (pNotify)
      {
         if ((pNotify->m_rpRequestedAddress == rpRequestedAddress) && (pNotify->m_rLength <= rLength))
         {
            pCacheEntry->m_szDescription = pNotify->m_szDescription;

            // remove from linked list before sending notification messages
            ppceTarget 			= pNotify->m_ppceTarget;

            pNotifyPtr        = pNotify->m_pNotifyPtr;
            pfnDecompress     = pNotify->m_pfnDecompress;
            pfnBlockReceived	= pNotify->m_pfnBlockReceived;
            HWI_MARK(blkdesc, pCacheEntry->m_szDescription);

            pDeleteEntry = pNotify;

            // move on to next entry
            pNotify = pNotify->m_pNext;

            CCartCache__DeleteNotifyEntry(pThis, pDeleteEntry);


				// assign to target address and save previous value
				prevPceTarget = *ppceTarget;
            *ppceTarget = pCacheEntry;

            // send messages
            if (pCacheEntry->m_pData)
            {
               if ((!decompressed) && pfnDecompress)
					{
						HWI_ZONE_BEGIN(blkdec);
						pfnDecompress(pNotifyPtr, ppceTarget);
						HWI_ZONE_END(blkdec);
						decompressed = TRUE;
					}

					if (pCacheEntry->m_pData)
					{
						if (pfnBlockReceived)
						{
							HWI_ZONE_BEGIN(blkrecv);
							pfnBlockReceived(pNotifyPtr, ppceTarget);
							HWI_ZONE_END(blkrecv);
						}
					}
					else
					{
						// restore previous value of *ppceTarget
						*ppceTarget = prevPceTarget;

						// remove from hash table but not linked list
						CHashTable__RemoveKey(&pThis->m_HashTable, pCacheEntry->m_rpAddress);
						pCacheEntry->m_InHashTable = FALSE;
					}

            }
         }
         else
         {
            // move on to next entry
            pNotify = pNotify->m_pNext;
         }
      }

      // memory allocation failed during decompression
      if (!pCacheEntry->m_pData)
         CCartCache__DeleteCacheEntry(pThis, pCacheEntry);
   }
	else
	{
      pNotify = pThis->m_pNotifyHead;
      while (pNotify)
      {
         if ((pNotify->m_rpRequestedAddress == rpRequestedAddress) && (pNotify->m_rLength <= rLength))
         {
            pDeleteEntry = pNotify;

            // move on to next entry
            pNotify = pNotify->m_pNext;

            CCartCache__DeleteNotifyEntry(pThis, pDeleteEntry);
			}
		}
	}
	HWI_ZONE_END(blk);
}

void CCartCache__DeleteNotifyEntry(CCartCache *pThis, CNotifyEntry *pNotify)
{
   // remove from notify linked list
   if (pThis->m_pNotifyHead == pNotify)
      pThis->m_pNotifyHead = pNotify->m_pNext;
   if (pThis->m_pNotifyTail == pNotify)
      pThis->m_pNotifyTail = pNotify->m_pLast;
   if (pNotify->m_pLast)
      pNotify->m_pLast->m_pNext = pNotify->m_pNext;
   if (pNotify->m_pNext)
      pNotify->m_pNext->m_pLast = pNotify->m_pLast;

   // deallocate
	CCartCache__DeallocNotifyEntry(pThis, pNotify);
}

void CCartCache__DeleteCacheEntry(CCartCache *pThis, CCacheEntry *pCacheEntry)
{


   // remove from cache hash table
   if (pCacheEntry->m_InHashTable)
      CHashTable__RemoveKey(&pThis->m_HashTable, pCacheEntry->m_rpAddress);

   // remove from cache linked list
   if (pThis->m_pCacheHead == pCacheEntry)
      pThis->m_pCacheHead = pCacheEntry->m_pNext;
	if (pThis->m_pCacheTail == pCacheEntry)
		pThis->m_pCacheTail = pCacheEntry->m_pLast;
   if (pCacheEntry->m_pLast)
      pCacheEntry->m_pLast->m_pNext = pCacheEntry->m_pNext;
   if (pCacheEntry->m_pNext)
      pCacheEntry->m_pNext->m_pLast = pCacheEntry->m_pLast;

   // deallocate
#ifdef PLATFORM_PORT
   /* GBI-free PD-revision 4: native HAL resources (section meshes / textures) built out of
    * this block's data belong to this entry. The cart cache re-decompresses blocks at a new
    * address by design, so without this every level transition leaked the previous level's
    * VBOs and textures for the rest of the session (on 3DS they are linearAlloc/FCRAM).
    * The HAL only QUEUES them here; it destroys them at end of frame, after the interpreter
    * has replayed the frame's staged native draws (PD: never free a mesh mid-frame —
    * ../perfect_dark/port/fast3d/gfx_pc.cpp:8324). */
   tgfx_owner_release(pCacheEntry);
#endif
   CCacheEntry__DeallocData(pCacheEntry);
	CCartCache__DeallocCacheEntry(pThis, pCacheEntry);
}

void CCartCache__Empty(CCartCache *pThis)
{
	int 				nEntries;
	CCacheEntry 	*pCacheEntry,
						*pDeleteEntry;
	CNotifyEntry	*pNotify,
						*pDeleteNotify;


   nEntries = 0;

   pCacheEntry = pThis->m_pCacheHead;
   while (pCacheEntry)
   {

      pDeleteEntry = pCacheEntry;

      // move on to next entry
      pCacheEntry = pCacheEntry->m_pNext;

      // deallocate
#ifdef PLATFORM_PORT
      /* GBI-free PD-revision 4: same release as CCartCache__DeleteCacheEntry (this is the
       * level-teardown path). */
      tgfx_owner_release(pDeleteEntry);
#endif
      CCacheEntry__DeallocData(pDeleteEntry);
		CCartCache__DeallocCacheEntry(pThis, pDeleteEntry);

      nEntries++;
   }
   pThis->m_pCacheHead = pThis->m_pCacheTail = NULL;

   pNotify = pThis->m_pNotifyHead;
   while (pNotify)
   {
      pDeleteNotify = pNotify;

      // move on to next entry
      pNotify = pNotify->m_pNext;

      // deallocate
		CCartCache__DeallocNotifyEntry(pThis, pDeleteNotify);
   }
   pThis->m_pNotifyHead = pThis->m_pNotifyTail = NULL;

   CHashTable__RemoveAll(&pThis->m_HashTable);

}

CCacheEntry* CCartCache__FindNextLowestCacheEntry(CCartCache *pThis, CCacheEntry *pLastLowest)
{
	CCacheEntry 	*pCacheEntry,
						*pLowest;

	pLowest = NULL;

	pCacheEntry = pThis->m_pCacheHead;
   while (pCacheEntry)
   {
		if (pLowest)
		{
			if (pLastLowest)
			{
				if ( (((DWORD)pCacheEntry->m_pData) > ((DWORD)pLastLowest->m_pData))
			  		&& (((DWORD)pCacheEntry->m_pData) < ((DWORD)pLowest->m_pData))  )
				{
					pLowest = pCacheEntry;
				}
			}
			else
			{
				if (((DWORD)pCacheEntry->m_pData) < ((DWORD)pLowest->m_pData))
				{
					pLowest = pCacheEntry;
				}
			}
		}
		else
		{
			if (pLastLowest)
			{
				if ( ((DWORD)pCacheEntry->m_pData) > ((DWORD)pLastLowest->m_pData))
				{
					pLowest = pCacheEntry;
				}
			}
			else
			{
				pLowest = pCacheEntry;
			}
		}

		// try next entry
      pCacheEntry = pCacheEntry->m_pNext;
	}

	return pLowest;
}

// Compression
/////////////////////////////////////////////////////////////////////////////

DWORD CMP_GetDecompressedSize(void *pCompressedData)
{

#if defined(PLATFORM_PORT)
	/* The RNC unpacked-size field (DWORD at offset 4) is BIG-ENDIAN. On N64 the raw read below is
	 * correct; on a little-endian host it byte-swaps to a multi-GB bogus size → the decompress alloc
	 * fails → the cache entry's "received" callback never fires → the whole level-load streaming chain
	 * stalls (no instances/collision/grid → empty world). Swap to host order. */
	return __builtin_bswap32(((DWORD*)pCompressedData)[1]);
#else
	return ((DWORD*)pCompressedData)[1];
#endif
}

BOOL CMP_DecompressData(void *pCompressedData, void *pOutputBuffer)
{
	BYTE	*bytes = (BYTE*) pCompressedData;


	// assembly version does not return anything


	switch (bytes[3])
	{
		case 1:
			Propack_UnpackM1(pCompressedData, pOutputBuffer);
			break;

		case 2:
			Propack_UnpackM2(pCompressedData, pOutputBuffer);
			break;

		default:
			break;
	}

	return TRUE;

}


// CFastISBuilder
/////////////////////////////////////////////////////////////////////////////
