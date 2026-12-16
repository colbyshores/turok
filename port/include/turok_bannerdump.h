/* turok_bannerdump.h -- host-only scene dump for banner/ (port/src/turok_bannerdump.c).
 * TUROK_BANNER_DUMP=<dir>; every entry point is a no-op when unset. Not part of the 3DS build. */
#ifndef TUROK_BANNERDUMP_H
#define TUROK_BANNERDUMP_H
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
#include "turok_gfx.h"
void tbd_tex(uint64_t hash, int w, int h, int fmt, const void *texels);
void tbd_mesh(uint64_t hash, const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni);
void tbd_draw(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float mv[16],
              const float proj[16], int culled, int nlights, const float (*lcoeff)[3],
              const uint8_t (*lcol)[3], int lookat_en, const float (*lookat)[3]);
void tbd_dyn(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim, const TGfxDrawState *st,
             const float mv[16], const float proj[16]);
#endif
#endif
