/*
 * turok_hdtex.h — the HD texture pack (hd_textures.pak, tools/hd/build_hd_pack.py): one selection seam,
 * both backends.
 *
 * The pack replaces cart textures by their identity (texture set, bitmap, palette). textload.c asks
 * turokHdTexture() before its N64 decode; a TGFX_NULL answer means "draw the N64 texture", which is always
 * correct, so a missing pack, a texture without an entry, a read that has not landed yet and a failed read
 * all fall back to the original. Pack bytes are read by a worker thread (no file I/O on the frame), the GPU
 * image is made on the main thread at the next use (tgfx_tex_create_hd), and the image lives in the
 * backend's texture pool like any other evictable texture (re-read from the pack after an eviction).
 * Game state never reads any of this: the cart cache, the engine's texture statics and the RNG are
 * untouched, so HD on and off run the same simulation.
 */
#ifndef TUROK_HDTEX_H
#define TUROK_HDTEX_H

#include "turok_gfx.h"

/* Open the pack and start the reader. Call once, after turokConfigLoad and the ROM seam (RomFS mount). */
void    turokHdInit(void);
void    turokHdShutdown(void);
int     turokHdInstalled(void);         /* a valid pack was found */
/* The player option (turok.cfg `hdtex`). Turning it on or off makes the next draw of every texture pick its
 * source again (the engine's current-texture latch is reset); images of the other source age out of the pool. */
int     turokHdEnabled(void);
void    turokHdSetEnabled(int on);

/* scene.c, when the cart's texture-set index arrives: learn which ROM address is which set. */
void    turokHdRegisterTextureSets(const void *pIndexData, const void *rpTextureSets);
/* The running cart's id: the CRC-32 of its texture-set index (what every pack built from a ROM records and is checked
 * against), 0 until turokHdRegisterTextureSets has seen the index. Known whether or not a texture pack is installed. */
uint32_t turokHdCartId(void);

/* textload.c: the HD image for this identity, or TGFX_NULL to decode the N64 texture. Creates or adopts
 * the GPU image under the caller's owner scope (tgfx_owner_begin), like tgfx_tex_create. */
extern int g_turok_hd_active;           /* the HD option is on and the HD pack is installed */
extern int g_turok_pack_active;         /* any pack can answer (HD on, or the baked N64 pack installed): textload.c's one test */
int     turokN64PackInstalled(void);    /* the baked N64 pack (n64_textures.pak) is installed and matches this cart */
TGfxTex turokHdTexture(const void *rpTextureSet, int nBitmap, int nPalette);

/* Main thread, once per presented frame: collect finished reads, drop stale ones. */
void    turokHdFrame(void);

#endif
