/* turok_skin.h -- GPU skinned actors: one draw per material, the bones as vertex uniforms.
 *
 * An actor's draw used to be one draw per section, each under its node's own matrix. A skinned mesh holds the vertices of many
 * nodes and names, per vertex, two bones and the share of the second; the vertex program blends their matrices. The actor's
 * orientation matrix stays the modelview, so the lights, look-at axes and fog of the staged record are the actor's own and a
 * bone is a rigid node-to-actor transform.
 *
 * Staging: tgfx_skin_actor_begin tests the actor's box once; then for each material tgfx_skin_next arms the skinned mesh and the
 * engine draws one section of that material as it always does. The record that section stages carries the skinned mesh. So the
 * game's own code still decides the material, the fades, the lighting and the animated textures. */
#ifndef TUROK_SKIN_H
#define TUROK_SKIN_H
#include "turok_gfx.h"

/* Bones one draw can name: what the PICA program's float registers leave (shaders/tgfx_native.v.pica, `fx`). */
#define TGFX_SKIN_BONES 19

/* TGfxVtxN64.flag of a skinned vertex: bone a, bone b, and b's share in 1/62 steps (0..31, so b is never the larger one). */
#define TGFX_SKIN_CODE(a, b, w) ((uint16_t) ((a) | ((b) << 5) | ((w) << 10)))

/* A bone, as rows: actor point i = r[i] . (x, y, z, 1). */
typedef struct { float r[3][4]; } TGfxBone;

int  tgfx_skin_actor_begin(const float mn[3], const float mx[3]);   /* 0 = the box is outside the view: draw nothing, do not end */
int  tgfx_skin_next(TGfxMesh m, const TGfxBone *bones, const uint8_t *index, int n);   /* bone k is bones[index[k]], or with bones NULL
                                                                                        * the previous draw's bones; 0 = no memory */
int  tgfx_skin_box_visible(const float mn[3], const float mx[3]);       /* the same test for one draw of the actor, before tgfx_skin_next */
float tgfx_skin_screen_height(const float mn[3], const float mx[3]);    /* of the box, as a share of the view's; 9 = it reaches the eye */
/* The next draw samples this texture instead of its section's, with vertex texcoords of 1/32767ths (the model pack). */
void tgfx_skin_texture(TGfxTex tex);
void tgfx_skin_actor_end(void);

/* Replay to backend: the rows of the draw that follows, n * 3 of them; NULL = not skinned. */
extern const float (*g_tgfx_skin_rows)[4];
extern int g_tgfx_skin_nrows;
extern int g_tgfx_skin_clip;                  /* PC: the draw's box crosses the near plane */
/* The same rows for a backend that draws after the replay (the 3DS, once per eye): keep the position, not the pointer, since
 * the pool moves when a later task of the frame stages more. It is rewound when the frame has been submitted. */
extern int g_tgfx_skin_at;
const float (*tgfx_skin_rows(int at))[4];
#endif
