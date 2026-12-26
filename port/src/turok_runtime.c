/* turok_runtime.c — symbols the N64 linker (spec/makerom) would have provided.
 *
 * On the N64 these come from the `spec` ROM layout: segment-boundary symbols
 * (_xxxSegmentRomStart/End), the microcode blobs (gspF3DEX_NoN_*), and the RSP/audio
 * ucode. The host has no makerom, so we define them here. See ../../CLAUDE.md §4 (seams).
 *
 *   - _staticSegmentRomStart : the cart data blob (cartdata.dat). This is the REAL one
 *     that matters — every asset DMA resolves against it (CLAUDE.md §1, drift note).
 *     romdata.c fills it at startup. The game only ever uses (u32)_staticSegmentRomStart
 *     as a device address handed to osPiStartDma, so romdata translates back to this
 *     buffer; we never depend on the symbol's actual link address.
 *   - the boot loader's code segments and the microcode blobs: never read or executed, only named.
 */
#include <ultra64.h>

/* Path A: the cart data blob is src/PR/cartdata.dat (6,489,336 bytes, 11 root items).
 * Reserve the exact size; romdataInit() loads the file into it. */
#define TUROK_CARTDATA_SIZE  6489336

u8 _staticSegmentRomStart[TUROK_CARTDATA_SIZE];
u8 _staticSegmentRomEnd[1];               /* cosmetic: only an init-time TRACE size print */

/* Code segments of the N64 boot loader (boot.c), which the host driver skips. */
u8 _codeSegmentStart[1], _codeSegmentEnd[1];
u8 _codeSegmentRomStart[1], _codeSegmentRomEnd[1];
u8 _codeSegmentBssStart[1], _codeSegmentBssEnd[1];
u8 _mempoolSegmentStart[1];

/* Microcode text/data blobs. The host never runs the RSP or the RDP: these only have to be valid pointers for the
 * task set-up code. libultra declares them as `long long int []` (ucode words). */
long long int gspF3DEX_NoN_fifoTextStart[1], gspF3DEX_NoN_fifoDataStart[1];
long long int gspF3DLX_NoN_fifoTextStart[1], gspF3DLX_NoN_fifoDataStart[1];
long long int gspL3DEX_fifoTextStart[1], gspL3DEX_fifoDataStart[1];
long long int aspMainTextStart[1], aspMainDataStart[1];
long long int rspbootTextStart[1], rspbootTextEnd[1];

/* ---- RNC (Rob Northen ProPack) decompressor entry points ------------------
 * On the N64 these are hand-written MIPS assembly. The portable C decoder
 * UnpackRNC (unpack.c) reads the method byte from the RNC header and dispatches, so both
 * M1 and M2 wrappers route through it. Needed to decode the cart's RNC assets at runtime. */
extern unsigned short UnpackRNC(void *FilePtr, unsigned char *OutputBuffer);

int Propack_UnpackM1(void *src, void *dst) { return UnpackRNC(src, (unsigned char *)dst); }
int Propack_UnpackM2(void *src, void *dst) { return UnpackRNC(src, (unsigned char *)dst); }
