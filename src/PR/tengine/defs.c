// defs.cpp

#include "cppu64.h"
#include "tengine.h"

// globals
int			trap_line;
const char	*trap_file = NULL;
const char	*trap_expr;
int			trap_thread = -1;

void igAssert(const char *szFile, int nLine, const char *szExpr)
{

}

void romcpy(const char *src, const char *dest, const int len)
{

    OSIoMesg dmaIoMesgBuf;
    OSMesg dummyMesg;
    
    osInvalDCache((void *)dest, (s32) len);
    osPiStartDma(&dmaIoMesgBuf, OS_MESG_PRI_NORMAL, OS_READ,
                 (u32)src, (void *)dest, (u32)len, &dmaMessageQ);
    (void) osRecvMesg(&dmaMessageQ, &dummyMesg, OS_MESG_BLOCK);


}


int BinarySearch(DWORD Keys[], int nItems, DWORD SearchKey)
{
	unsigned int	left, right, mid;
	
	if (nItems)
	{
		left = 0;
		right = ((unsigned int) nItems) - 1;

		while (left < right)
		{
			mid = (left + right) >> 1;

			/* PORT: Keys[] is a big-endian DWORD key table (object anim types, particle/sound/binary
			 * type tables) read RAW; swap each key so the magnitude/equality compares match the native
			 * SearchKey and the array stays monotonic in native value. ORDERBYTES = identity off-port. */
			if (ORDERBYTES(Keys[mid]) < SearchKey)
				left = mid + 1;
			else
				right = mid;
		}

		if (ORDERBYTES(Keys[left]) == SearchKey)
			return (int) left;
		else
			return -1;
	}
	else
	{
		return -1;
	}
}

BOOL BinaryRange(DWORD Keys[], int nItems, DWORD SearchKey, int *pFirst, int *pLast)
{
	int	pos, first, last;

	pos = BinarySearch(Keys, nItems, SearchKey);
	if (pos == -1)
		return FALSE;

	first = pos;
	while (first--)
		if (ORDERBYTES(Keys[first]) != SearchKey)	/* PORT: big-endian key — see BinarySearch */
			break;
	*pFirst = first + 1;

	last = pos;
	while (++last < nItems)
		if (ORDERBYTES(Keys[last]) != SearchKey)	/* PORT: big-endian key */
			break;
	*pLast = last - 1;

	return TRUE;
}

int GetBitStreamSize(int nBits)
{
	return (nBits + 7)/8;
}

BOOL GetBitStreamFlag(BYTE Bits[], int nBit)
{
	int	nByte, nByteBit;
	BYTE	mask;
	
	nByte		= nBit/8;
	nByteBit	= nBit%8;

	mask = 1 << nByteBit;

	return Bits[nByte] & mask;
}

void SetBitStreamFlag(BYTE Bits[], int nBit, BOOL Set)
{
	int	nByte, nByteBit;
	BYTE	mask;
	
	nByte		= nBit/8;
	nByteBit	= nBit%8;

	mask = 1 << nByteBit;

	if (Set)
		Bits[nByte] |= mask;
	else
		Bits[nByte] &= ~mask;
}
