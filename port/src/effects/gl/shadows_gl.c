/* shadows_gl.c -- the shaped shadows' outline images in OpenGL. */
#include "fx_gl.h"

static struct { GLuint fb, tex[TURFX_SIL_MAX]; GLint outer; } s_sil;

void tgfx_sil_on(int i)
{
    tgfx_gl_ready();
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s_sil.outer);
    if (!s_sil.fb) {
        GLint at = 0;
        int k;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
        glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT);
        glGenFramebuffers(1, &s_sil.fb); glGenTextures(TURFX_SIL_MAX, s_sil.tex);
        for (k = 0; k < TURFX_SIL_MAX; k++) fx_gl_image(s_sil.tex[k], GL_RGBA8, TURFX_SIL_SIZE, TURFX_SIL_SIZE, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        glActiveTexture((GLenum) at);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_sil.fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_sil.tex[i], 0);
    glDisable(GL_SCISSOR_TEST); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);      /* no outline; the light goes on for ever */
    g_tgfx_gl_target = TGFX_GL_OUTLINE;
}
void tgfx_sil_off(void)
{
    glBlendEquation(GL_FUNC_ADD);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_sil.outer);
    g_tgfx_gl_target = TGFX_GL_FRAME;
}
void fx_gl_outline_bind(int i) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, s_sil.tex[i]); }
