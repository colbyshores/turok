/* === ground_gl.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The ground detail in OpenGL.
 * Not a header; the include order in the host file is load-bearing. */

/* The grass draw's per-draw block and its ramp (shell 0's row; the draw loop writes the others). */
static int fx_gl_grass(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    const int ri = (int) turok_fx_grass_ramp_tex() - 1;
    if (!(m->key.flags & TGFX_MF_GRASS) || !g || ri < 0 || ri >= s_ntex || !s_textures[ri].used || s_u_fxg < 0) {
        if (s_fx_gl_grass_last && s_u_fxg >= 0) glUniform1i(s_u_fxg, 0);
        s_fx_gl_grass_last = 0;
        return 0;
    }
    glUniform4fv(s_u_fxgv, 8, &g->fx[0][0]);
    {   /* the baked mask (optional pack): unit 7, clamped */
        const int mi = (int) g->mask - 1;
        const int on = (m->key.flags & TGFX_MF_GRASSMASK) && mi >= 0 && mi < s_ntex && s_textures[mi].used;
        if (on) {
            glActiveTexture(GL_TEXTURE0 + FX_GL_MASK_UNIT);
            glBindTexture(GL_TEXTURE_2D, s_textures[mi].tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (s_u_fxgmask >= 0) glUniform1i(s_u_fxgmask, FX_GL_MASK_UNIT);
        }
        if (s_u_fxgm >= 0) glUniform1i(s_u_fxgm, on);
    }
    glActiveTexture(GL_TEXTURE0 + FX_GL_RAMP_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_textures[ri].tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glActiveTexture(GL_TEXTURE0);
    if (s_u_fxgramp >= 0) glUniform1i(s_u_fxgramp, FX_GL_RAMP_UNIT);
    glUniform1i(s_u_fxg, 1);
    s_fx_gl_grass_last = 1;
    if (turok_fx_grass_marks() && !s_mirror_on) {
        fx_gl_stencil_on(TURFX_GRASS_BIT);
        glStencilFunc(GL_ALWAYS, TURFX_GRASS_BIT, TURFX_GRASS_BIT); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }
    return 1;
}
/* One shell: its row (fx[6]) and its alpha reference. */
static void fx_gl_grass_shell(const float row[4])
{
    if (s_u_fxgv >= 0) glUniform4fv(s_u_fxgv + 6, 1, row);
    if (s_u_fxgref >= 0) glUniform1f(s_u_fxgref, row[3]);
}
