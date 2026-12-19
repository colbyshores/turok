/* turok_grassbake.h -- the ground-detail mask bake (port/host/grass_bake.c): host developer builds only.
 *
 * `tools/ground/make_ground_pack.sh` runs the headless host build once per cart level with TUROK_GRASS_BAKE=<file>.
 * The game loads the level and then, instead of the camera's view, TOURS it: every grid section in index order, each
 * for a few frames, with every static instance of the section drawn whatever the camera sees (no view-volume, active
 * flag or section frustum test). The ground detail's own hooks see every draw (their bake side records them), so the
 * masks are made from the whole level, the same meshes, matrices and water classifier the game uses at run time.
 * At the end the bake writes the level's intermediate file and the process exits; tools/ground/build_ground_pack.py
 * merges the levels into grass_masks.pak.
 *
 * Nothing here exists in a 3DS or a TUROK_DEV=0 build: every declaration and every call is behind
 * TUROK_DEV && !PLATFORM_3DS, and the definitions live outside port/src (not in the 3DS build or its alloc census). */
#ifndef TUROK_GRASSBAKE_H
#define TUROK_GRASSBAKE_H
#if TUROK_DEV && !defined(PLATFORM_3DS)
#define TUROK_GRASSBAKE_HOST 1        /* the game tree tests this, never the platform (tools/check_conventions.py C1) */
#include <stdint.h>
#include "turok_gfx.h"
#ifdef __cplusplus
extern "C" {
#endif

int  turok_grassbake_on(void);                /* TUROK_GRASS_BAKE is set (read once) */
int  turok_grassbake_touring(void);           /* the tour is running: the culls step aside */

/* scene.c, the environment pass: the grid section to draw in full this frame (0..ngrids-1), or -1 = draw as usual
 * (not baking, or the level is still settling). Ends the process when the tour is done. */
int  turok_grassbake_tour_grid(int ngrids, int level);
/* scene.c: after drawing grid `grid`, its static instances and how many of them had their geometry this frame */
void turok_grassbake_tour_report(int grid, int nstatic, int ndrawn);
/* scene.c: 1 around the tour's own static-instance draws, 0 after: only those are recorded (an actor, a particle or
 * anything the game logic moves never reaches a mask, so the bake does not depend on what the level's AI does) */
void turok_grassbake_static(int on);

/* the ground detail module (common/09_fxgrass.inc), all render side: */
void turok_grassbake_level(int level);        /* the level being loaded (the cart level index) */
void turok_grassbake_texsets(const void *index, const void *rp_base);    /* the texture-set index (08_hdtex.inc) */
void turok_grassbake_texture(TGfxTex tex, const void *rpset, int bitmap); /* every texture the engine publishes */
/* every decompressed section while baking: its ground mesh, content hash, texture set, its vertices and triangle
 * list, and the module's own floor predicate (the bake keeps the floor triangles: the same test the shells use) */
void turok_grassbake_section(TGfxMesh ground, uint64_t hash, int texset, const TGfxVtxN64 *v, const uint16_t *idx,
                             int ni, int (*is_floor)(const TGfxVtxN64 *, const TGfxVtxN64 *, const TGfxVtxN64 *));
/* every staged world mesh draw (before the cull): the mesh, its material, its object -> world rows (mv rows, as
 * the candidates hold them: world_i = mv[i*4..] . (x, y, z, 1)) and what the grass collect made of it:
 * 0 not a grass set's mesh, 1 a grass identity, 2 a grass set drawn with a non-grass bitmap, 3 a grass set whose
 * texture carries no tag (a coverage miss) */
void turok_grassbake_draw(TGfxMesh m, const TGfxMaterial *mat, const float *mv_rows, int grass_kind);
/* a grass identity instance: its shell mesh's world box (the runtime key), the collision's water height under it
 * (-1e6 = none), its world floor triangles (object floor x mv) and identity */
void turok_grassbake_instance(const float wmn[3], const float wmx[3], float collision_y, TGfxMesh ground,
                              const float *mv_rows, int set, int bitmap);
void turok_grassbake_refused(void);           /* a shell mesh the module could not keep (its map was full) */
int  turok_grassbake_texture_identity(TGfxTex tex, int *set, int *bmp);   /* the set and bitmap the engine published */

#ifdef __cplusplus
}
#endif
#endif
#endif
