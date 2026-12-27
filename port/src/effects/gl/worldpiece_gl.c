/* worldpiece_gl.c -- a world piece under a flame's light or an enemy's shadow in OpenGL. */
#include "fx_gl.h"

void fx_gl_piece(void)
{
    const TurokFxLightDraw *d = g_turok_fx_light_cur;
    const GLuint bit = d->bit;
    fx_gl_ground_rows(d->reach ? 4 : (d->sil ? 3 : 2), d->fx);
    tgfx_gl_material_changed();              /* the rows are this draw's own: no de-dup against the next one */
    if (d->reach) return;                    /* into the outline image: no stencil there */
    fx_gl_stencil_on(bit);                   /* each pixel once by it; over the grass: where a blade is */
    if (d->over) { glStencilFunc(GL_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit); glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT); }
    else { glStencilFunc(GL_NOTEQUAL, (GLint) bit, bit); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); }
    if (d->sil) fx_gl_outline_bind(d->sil - 1);
}
