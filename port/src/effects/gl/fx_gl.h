/* fx_gl.h -- what the effects' OpenGL files share. */
#ifndef FX_GL_H
#define FX_GL_H
#include "../fx_draw.h"
#include "../../gl/tgfx_gl.h"

/* The texture units; 0 and 1 are the material's own two. */
enum { FX_GL_SKY_UNIT = 3, FX_GL_COPY_UNIT, FX_GL_NOISE_UNIT, FX_GL_RAMP_UNIT, FX_GL_MASK_UNIT, FX_GL_MIRROR_UNIT, FX_GL_WMAP_UNIT };

/* ---- fx_gl.c ---- */
void fx_gl_viewport(int vp[4], int *tw, int *th);          /* a native draw's viewport and the target's size */
void fx_gl_image(GLuint tex, GLint fmt, int w, int h, GLenum pf, GLenum pt, GLint filter);   /* storage for an image, clamped; `tex` is bound */
void fx_gl_stencil_on(GLuint bits);                        /* the stencil test, writing `bits`; off again at the next draw that is no world piece */
int  fx_gl_copy_live(void);                                /* the frame's scene copy exists */
void fx_gl_copy_bind(void);
void fx_gl_copy_rows(void);                                /* its texcoord's rows and its unit */
void fx_gl_noise_bind(void);                               /* the heat warp's noise, live */

/* ---- the effects: their uniforms, their draw's material, and off again ---- */
void fx_gl_water_init(GLuint p);
void fx_gl_water_sky(void);
void fx_gl_water_overlay(void);
void fx_gl_water_off(void);
void fx_gl_mirror_init(GLuint p);
void fx_gl_mirror_use(const TurokFxWaterMirror *m);        /* NULL = the overlay shows something else */
void fx_gl_cube_init(GLuint p);
void fx_gl_cube_use(const TurokFxWaterCube *q);
void fx_gl_heat_init(GLuint p);
void fx_gl_heat(void);
void fx_gl_heat_off(void);
void fx_gl_ground_init(GLuint p);
void fx_gl_grass(const TGfxMaterial *m);
void fx_gl_ground_rows(int mode, const float rows[8][4]);  /* the ground detail's vertex program with these rows (u_fxg = mode) */
void fx_gl_ground_off(void);
void fx_gl_piece(void);                                    /* worldpiece_gl.c */
void fx_gl_outline_bind(int i);                            /* shadows_gl.c: an outline image on unit 0 */

#endif /* FX_GL_H */
