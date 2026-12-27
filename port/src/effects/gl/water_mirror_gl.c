/* water_mirror_gl.c -- the water's mirror image in OpenGL: half the target's size, colour and depth. */
#include "fx_gl.h"

static struct {
    GLint  u_clip, u_map, u_on;
    GLuint fb, tex, z;
    int    w, h;
    GLint  outer;                /* the framebuffer to go back to */
} s_mirror;

void fx_gl_mirror_init(GLuint p)
{
    s_mirror.u_clip = glGetUniformLocation(p, "u_clipp");
    s_mirror.u_map  = glGetUniformLocation(p, "u_fxmir");
    s_mirror.u_on   = glGetUniformLocation(p, "u_fxmiron");
}

/* It starts as the fog; alpha stays 1. */
void tgfx_mirror_on(const float clip[4], const uint8_t fog[3])
{
    int tw, th;
    tgfx_gl_ready();
    tgfx_target_size(&tw, &th);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s_mirror.outer);
    if (!s_mirror.fb) { glGenFramebuffers(1, &s_mirror.fb); glGenTextures(1, &s_mirror.tex); glGenRenderbuffers(1, &s_mirror.z); }
    glBindFramebuffer(GL_FRAMEBUFFER, s_mirror.fb);
    if (s_mirror.w != tw / 2 || s_mirror.h != th / 2) {
        GLint at = 0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
        s_mirror.w = tw / 2; s_mirror.h = th / 2;
        glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT);
        fx_gl_image(s_mirror.tex, GL_RGBA8, s_mirror.w, s_mirror.h, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        glBindRenderbuffer(GL_RENDERBUFFER, s_mirror.z);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, s_mirror.w, s_mirror.h);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_mirror.tex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_mirror.z);
        glActiveTexture((GLenum) at);
    }
    glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(fog[0] / 255.0f, fog[1] / 255.0f, fog[2] / 255.0f, 1); glClearDepth(1.0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    tgfx_gl_use_program();
    glUniform4fv(s_mirror.u_clip, 1, clip);
    glEnable(GL_CLIP_DISTANCE0);
    g_tgfx_gl_target = TGFX_GL_MIRROR;
}
void tgfx_mirror_off(void)
{
    static const float everything[4];

    /* Mesa's software renderer (26.1) clips by gl_ClipDistance although it is disabled, so the plane goes too: a
     * distance of 0 keeps everything. */
    glDisable(GL_CLIP_DISTANCE0);
    tgfx_gl_use_program();
    glUniform4fv(s_mirror.u_clip, 1, everything);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_mirror.outer);
    g_tgfx_gl_target = TGFX_GL_FRAME;
}
int tgfx_mirror_available(void) { return 1; }
void tgfx_mirror_scale(const float water[2], float ripple, float k[2]) { (void) water; (void) ripple; k[0] = k[1] = 1.0f; }

void fx_gl_mirror_use(const TurokFxWaterMirror *m)
{
    if (s_mirror.tex) { glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT); glBindTexture(GL_TEXTURE_2D, s_mirror.tex); glActiveTexture(GL_TEXTURE0); }
    glUniform1i(s_mirror.u_map, FX_GL_MIRROR_UNIT);
    glUniform1i(s_mirror.u_on, m && m->image && s_mirror.tex);
}
