/* === shadows_gl.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The shaped shadows' outline images in OpenGL.
 * Not a header; the include order in the host file is load-bearing. */

/* turok_fx.h seam 10 -- the shaped shadows' outline images. */
#define FX_SIL_SIZE 128
static GLuint s_sil_fb, s_sil_tex[TURFX_SIL_MAX];
void tgfx_sil_on(int i)
{
    GLint at = 0;
    if (!s_inited) tgfx_init();
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s_mir_prev_fb);
    if (!s_sil_fb) {
        int k;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
        glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT);
        glGenFramebuffers(1, &s_sil_fb); glGenTextures(TURFX_SIL_MAX, s_sil_tex);
        for (k = 0; k < TURFX_SIL_MAX; k++) {
            glBindTexture(GL_TEXTURE_2D, s_sil_tex[k]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, FX_SIL_SIZE, FX_SIL_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        if (s_mir_tex) glBindTexture(GL_TEXTURE_2D, s_mir_tex);
        glActiveTexture((GLenum) at);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_sil_fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_sil_tex[i], 0);
    glDisable(GL_SCISSOR_TEST); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);      /* no outline; the light goes on for ever */
    s_sil_on = 1;
}
void tgfx_sil_off(void)
{
    glBlendEquation(GL_FUNC_ADD);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_mir_prev_fb);
    s_sil_on = 0;
}
