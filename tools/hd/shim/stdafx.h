/* Host-tool shim for the in-tree RNC decoder (src/PR/tengine/unpack.c + huffman.c).
 * The game's stdafx.h drags in the whole engine; the decoder needs only these. */
#ifndef TOOLS_HD_SHIM_STDAFX_H
#define TOOLS_HD_SHIM_STDAFX_H
#include <string.h>
typedef unsigned char  BYTE;
typedef unsigned short WORD;
static __inline__ unsigned int turok_rd_u32(const void *p) { unsigned int v; memcpy(&v, p, 4); return v; }
#endif
