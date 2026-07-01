/* Minimal self-contained header for standalone RNC (Rob Northen ProPack) decode.
   Types + macros extracted from src/PR/tengine/pp.h; host is little-endian so
   the WIN32/PLATFORM_PORT byte-swap branch is used. */
#include <string.h>
#include <limits.h>

typedef unsigned char  BYTE;   /* 8  */
typedef unsigned short WORD;   /* 16 */
typedef unsigned int   ULONG;  /* 32 (host int is 32-bit; original used long) */

#define RNCERROR_OK             0
#define RNCERROR_BADFILEID      -1
#define RNCERROR_UNKNOWNMETHOD  -2

/* little-endian host: RNC big-endian sizes need swapping */
#define BIGENDIANW(n)  (((n&0xFF)<<8)+((n&0xFF00)>>8))
#define BIGENDIANL(n)  ((BIGENDIANW(n)<<16)+BIGENDIANW((n>>16)))

typedef struct rncfile {
    BYTE Id[3];
    BYTE Method;
    ULONG UncompressedSize;
    ULONG CompressedSize;
    BYTE Reserved[6];
    BYTE Data[];
} rncfile;

typedef struct huffman {
    ULONG Frequency;
    WORD  EntryPtr;
    ULONG Code;
    WORD  CodeLen;
} huffman;

typedef struct rncfile  *RNC_fileptr;
typedef struct huffman  *HUFFMAN_tableptr;

extern huffman RawHuffmanTable[], PosHuffmanTable[], LenHuffmanTable[];
extern void InitHuffmanTable(HUFFMAN_tableptr, BYTE);
extern void MakeHuffmanCodes(HUFFMAN_tableptr, BYTE);
extern void MakeHuffmanTable(HUFFMAN_tableptr, BYTE);
extern WORD FindLowest(HUFFMAN_tableptr, BYTE);
extern ULONG SwapBits(ULONG, BYTE);
extern BYTE BitBuffBits, *InputPtr, *OutputPtr;

/* unaligned u32 read (host tolerates; keep parity with unpack.c PLATFORM_PORT path) */
static inline unsigned int turok_rd_u32(const void *p){ unsigned int v; memcpy(&v,p,4); return v; }
