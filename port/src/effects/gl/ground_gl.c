/* ground_gl.c -- the ground detail in OpenGL. The draw loop is the mesh's own (gl/07_draw_mesh.inc). */
#include "fx_gl.h"

static struct { GLint u_mode, u_rows, u_ramp, u_ref, u_masked, u_mask; int on; } s_ground;

void fx_gl_ground_init(GLuint p)
{
    s_ground.u_mode   = glGetUniformLocation(p, "u_fxg");      /* 0 off, 1 the grass, 2.. a world piece (worldpiece_gl.c) */
    s_ground.u_rows   = glGetUniformLocation(p, "u_fxgv[0]");
    s_ground.u_ramp   = glGetUniformLocation(p, "u_fxgramp");
    s_ground.u_ref    = glGetUniformLocation(p, "u_fxgref");
    s_ground.u_masked = glGetUniformLocation(p, "u_fxgm");
    s_ground.u_mask   = glGetUniformLocation(p, "u_fxgmask");
}

void fx_gl_ground_rows(int mode, const float rows[8][4])
{
    glUniform4fv(s_ground.u_rows, 8, &rows[0][0]);
    glUniform1i(s_ground.u_mode, mode);
    s_ground.on = 1;
}
void fx_gl_ground_off(void)
{
    if (s_ground.on) glUniform1i(s_ground.u_mode, 0);
    s_ground.on = 0;
}

/* The noise is the material's own texture. */
void fx_gl_grass(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    int masked;
    if (!g || !tgfx_gl_tex_live(turok_fx_grass_ramp_tex())) { fx_gl_ground_off(); return; }
    masked = (m->key.flags & TGFX_MF_GRASSMASK) && tgfx_gl_tex_live(g->mask);
    if (masked) {
        tgfx_gl_tex_bind(FX_GL_MASK_UNIT, g->mask, GL_CLAMP_TO_EDGE);
        glUniform1i(s_ground.u_mask, FX_GL_MASK_UNIT);
    }
    glUniform1i(s_ground.u_masked, masked);
    tgfx_gl_tex_bind(FX_GL_RAMP_UNIT, turok_fx_grass_ramp_tex(), GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0 + FX_GL_RAMP_UNIT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(s_ground.u_ramp, FX_GL_RAMP_UNIT);
    fx_gl_ground_rows(1, g->fx);
    if (turok_fx_grass_marks() && g_tgfx_gl_target != TGFX_GL_MIRROR) {
        fx_gl_stencil_on(TURFX_GRASS_BIT);
        glStencilFunc(GL_ALWAYS, TURFX_GRASS_BIT, TURFX_GRASS_BIT); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }
}
void fx_gl_grass_shell(const float row[4])
{
    glUniform4fv(s_ground.u_rows + 6, 1, row);
    glUniform1f(s_ground.u_ref, row[3]);
}
