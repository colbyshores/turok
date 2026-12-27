/* turok_runtime.c — what the N64 linker and its assembly gave the engine: the place of the cart's data, and the RNC
 * unpackers.
 *
 * _staticSegmentRomStart holds the cart's data; romdata.c fills it at startup. The game uses its address as a cart
 * address, which osPiStartDma gets and romdata.c turns back into a place in this buffer.
 */
#include <ultra64.h>

/* the size of the cart's data (11 root items) */
#define TUROK_CARTDATA_SIZE  6489336

u8 _staticSegmentRomStart[TUROK_CARTDATA_SIZE];

/* ---- RNC (Rob Northen ProPack) decompressor entry points ------------------
 * On the N64 these are hand-written MIPS assembly. The portable C decoder
 * UnpackRNC (unpack.c) reads the method byte from the RNC header and dispatches, so both
 * M1 and M2 wrappers route through it. Needed to decode the cart's RNC assets at runtime. */
extern unsigned short UnpackRNC(void *FilePtr, unsigned char *OutputBuffer);

int Propack_UnpackM1(void *src, void *dst) { return UnpackRNC(src, (unsigned char *)dst); }
int Propack_UnpackM2(void *src, void *dst) { return UnpackRNC(src, (unsigned char *)dst); }
