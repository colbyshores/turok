/* fx_slots_stub.h -- the effects' slots (port/src/common/02_ownership.inc slot_*) for the tools/test_fx_*.py fixtures, over the
 * fixture's own tgfx_*_create and tgfx_*_release. */
static inline void slot_mesh_drop(TGfxMesh *s) { if (*s != TGFX_NULL) { tgfx_mesh_release(*s); *s = TGFX_NULL; } }
static inline void slot_tex_drop(TGfxTex *s)   { if (*s != TGFX_NULL) { tgfx_tex_release(*s); *s = TGFX_NULL; } }
static inline TGfxMesh slot_mesh_create(TGfxMesh *s, const TGfxVtxN64 *v, int nv, const uint16_t *i, int ni, uint64_t h)
{ slot_mesh_drop(s); return *s = tgfx_mesh_create(v, nv, i, ni, h); }
static inline TGfxTex slot_tex_create(TGfxTex *s, int w, int h, const void *px, uint64_t hash)
{ slot_tex_drop(s); return *s = tgfx_tex_create(w, h, TGFX_TF_RGBA32, px, hash); }
#define pinned_tex_create(w, h, px, hash) tgfx_tex_create(w, h, TGFX_TF_RGBA32, px, hash)
#define pinned_tex_create_hd(im, hash)    tgfx_tex_create_hd(im, hash)
