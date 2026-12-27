/* tgfx_gl.h -- what the effects' draw parts (effects/gl/) ask of the OpenGL backend (tgfx_gl.c), and what it asks of them. */
#ifndef TGFX_GL_H
#define TGFX_GL_H
#include "glad/glad.h"
#include "turok_gfx.h"

void       tgfx_gl_ready(void);                            /* the program and the buffers exist from here on */
void       tgfx_gl_use_program(void);                      /* bind the program of the world draws */
void       tgfx_gl_material_changed(void);                 /* state a material sets was changed: the next draw sets its own again */
const int *tgfx_gl_game_viewport(void);                    /* x, y, w, h; w = 0: the game has set none */
int        tgfx_gl_tex_live(TGfxTex t);
void       tgfx_gl_tex_bind(int unit, TGfxTex t, GLint wrap);   /* a live one; unit 0 stays the active one */
/* What the world draws go into. */
enum { TGFX_GL_FRAME, TGFX_GL_MIRROR /* half size, the winding turned */, TGFX_GL_OUTLINE /* TURFX_SIL_SIZE square, its rim left empty */ };
extern int g_tgfx_gl_target;

/* effects/gl/fx_gl.c */
void fx_gl_init(GLuint prog);
void fx_gl_material(const TGfxMaterial *m);                /* per draw: its effect's uniforms, or what the last effect left is cleared */
void fx_gl_grass_shell(const float row[4]);                /* one shell of a grass draw */

#endif /* TGFX_GL_H */
