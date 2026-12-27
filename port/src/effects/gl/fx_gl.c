/* fx_gl.c -- what the effects share in OpenGL: which effect a draw's material belongs to, the scene copy, the stencil. */
#include <math.h>
#include "fx_gl.h"

static struct {
    GLint  u_rows, u_copy, u_noise;
    GLuint copy;                 /* the scene copy: one texture the size of the target */
    int    w, h, copied;
    int    stencil;              /* a light, a shadow or the grass left its test on */
} s_fx;

void fx_gl_init(GLuint p)
{
    s_fx.u_rows  = glGetUniformLocation(p, "u_fxhc[0]");
    s_fx.u_copy  = glGetUniformLocation(p, "u_fxhcopy");
    s_fx.u_noise = glGetUniformLocation(p, "u_fxhnoise");
    fx_gl_ground_init(p);
    fx_gl_heat_init(p);
    fx_gl_water_init(p);
    fx_gl_mirror_init(p);
    fx_gl_cube_init(p);
}

void fx_gl_viewport(int vp[4], int *tw, int *th)
{
    const int *g = tgfx_gl_game_viewport();
    int i;
    tgfx_target_size(tw, th);
    vp[0] = 0; vp[1] = 0; vp[2] = *tw; vp[3] = *th;
    if (g[2] > 0 && g[3] > 0) for (i = 0; i < 4; i++) vp[i] = g[i];
}

void fx_gl_image(GLuint tex, GLint fmt, int w, int h, GLenum pf, GLenum pt, GLint filter)
{
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, pf, pt, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/* ============================ the scene copy ============================
 * At its staged step: the target's columns the effects will sample (x0..x1, NDC of the world viewport), full height. */
void tgfx_scene_copy_apply(float x0, float x1)
{
    GLint dfb = 0, rfb = 0, at = 0;
    int vp[4], tw, th, px0, px1;
    tgfx_gl_ready();
    fx_gl_viewport(vp, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    glActiveTexture(GL_TEXTURE0 + FX_GL_COPY_UNIT);
    if (!s_fx.copy || s_fx.w != tw || s_fx.h != th) {
        if (!s_fx.copy) glGenTextures(1, &s_fx.copy);
        fx_gl_image(s_fx.copy, GL_RGBA8, tw, th, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        s_fx.w = tw; s_fx.h = th;
        x0 = -1.0f; x1 = 1.0f;                   /* a new texture: fill it whole once */
    } else {
        glBindTexture(GL_TEXTURE_2D, s_fx.copy);
    }
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    if (rfb != dfb) glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) dfb);
    px0 = vp[0] + (int) floorf((x0 * 0.5f + 0.5f) * (float) vp[2]);
    px1 = vp[0] + (int) ceilf((x1 * 0.5f + 0.5f) * (float) vp[2]);
    if (x0 <= -1.0f) px0 = 0;
    if (x1 >= 1.0f) px1 = tw;
    if (px0 < 0) px0 = 0;
    if (px1 > tw) px1 = tw;
    if (px1 > px0) glCopyTexSubImage2D(GL_TEXTURE_2D, 0, px0, 0, px0, 0, px1 - px0, th);
    if (rfb != dfb) glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) rfb);
    glActiveTexture((GLenum) at);
    s_fx.copied = 1;
}
int  fx_gl_copy_live(void) { return s_fx.copied; }
void fx_gl_copy_bind(void)
{
    glActiveTexture(GL_TEXTURE0 + FX_GL_COPY_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_fx.copy);
    glActiveTexture(GL_TEXTURE0);
}
/* Homogeneous: s*w = x * (vpW/2)/W + w * (vpX + vpW/2)/W, t likewise. */
void fx_gl_copy_rows(void)
{
    float c[8] = { 0 };
    int vp[4], tw, th;
    fx_gl_viewport(vp, &tw, &th);
    c[0] = 0.5f * (float) vp[2] / (float) tw; c[3] = ((float) vp[0] + 0.5f * (float) vp[2]) / (float) tw;
    c[5] = 0.5f * (float) vp[3] / (float) th; c[7] = ((float) vp[1] + 0.5f * (float) vp[3]) / (float) th;
    glUniform4fv(s_fx.u_rows, 2, c);
    glUniform1i(s_fx.u_copy, FX_GL_COPY_UNIT);
}
void fx_gl_noise_bind(void)
{
    tgfx_gl_tex_bind(FX_GL_NOISE_UNIT, turok_fx_heat_noise_tex(), GL_REPEAT);
    glUniform1i(s_fx.u_noise, FX_GL_NOISE_UNIT);
}

/* ============================ the stencil ============================ */
void fx_gl_stencil_on(GLuint bits)
{
    if (turok_fx_stencil_first()) {
        const GLboolean sc = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glStencilMask(0xFF); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
        if (sc) glEnable(GL_SCISSOR_TEST);
    }
    glEnable(GL_STENCIL_TEST);
    glStencilMask(bits);
    s_fx.stencil = 1;
}

/* ============================ per draw ============================ */
void fx_gl_material(const TGfxMaterial *m)
{
    const uint32_t f = m->key.flags;
    if (s_fx.stencil && !(f & TGFX_MF_GLOWLIGHT)) { glDisable(GL_STENCIL_TEST); glStencilMask(0xFF); s_fx.stencil = 0; }
    if ((f & TGFX_MF_GLOWLIGHT) && g_turok_fx_light_cur) {
        fx_gl_piece();
        if (g_turok_fx_light_cur->reach) return;
    } else if (f & TGFX_MF_GRASS) fx_gl_grass(m);
    else fx_gl_ground_off();
    if (f & TGFX_MF_HEAT) fx_gl_heat();
    else fx_gl_heat_off();
    if ((f & TGFX_MF_WREFL) && g_turok_fx_water_over) fx_gl_water_overlay();
    else if ((f & TGFX_MF_WATER) && g_turok_fx_water_cur) fx_gl_water_sky();
    else fx_gl_water_off();
}
