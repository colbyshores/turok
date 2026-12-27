/* === heat_gl.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The scene copy and the heat warp in OpenGL.
 * Not a header; the include order in the host file is load-bearing. */

/* turok_fx.h seam 6 -- the scene-colour copy, executed at its staged op: the target's columns the heat draws
 * will sample (x0..x1, NDC of the world viewport), full height, into a texture the size of the target. */
void tgfx_scene_copy_apply(float x0, float x1)
{
    GLint dfb = 0, rfb = 0, at = 0;
    int vp[4], tw, th, px0, px1;
    if (!s_inited) tgfx_init();
    fx_gl_viewport(vp, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    glActiveTexture(GL_TEXTURE0 + FX_GL_COPY_UNIT);
    if (!s_fx_gl_copy || s_fx_gl_copy_w != tw || s_fx_gl_copy_h != th) {
        if (!s_fx_gl_copy) glGenTextures(1, &s_fx_gl_copy);
        glBindTexture(GL_TEXTURE_2D, s_fx_gl_copy);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        s_fx_gl_copy_w = tw; s_fx_gl_copy_h = th;
        x0 = -1.0f; x1 = 1.0f;                   /* a new texture: fill it whole once */
    } else {
        glBindTexture(GL_TEXTURE_2D, s_fx_gl_copy);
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
    s_fx_gl_copy_ok = 1;
}

/* The heat warp's per-draw uniforms (a TGFX_MF_HEAT draw), from the record's side-table entry. */
static void fx_gl_heat(void)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    const TGfxTex noise = turok_fx_heat_noise_tex();
    const int ni = (int) noise - 1;
    float c[8], d[4];
    int vp[4], tw, th;
    if (!h || !s_fx_gl_copy_ok || ni < 0 || ni >= s_ntex || !s_textures[ni].used || s_u_fxh < 0) {
        if (s_fx_gl_heat_last && s_u_fxh >= 0) glUniform1i(s_u_fxh, 0);
        s_fx_gl_heat_last = 0;
        return;
    }
    fx_gl_viewport(vp, &tw, &th);
    /* the copy texcoord, homogeneous: s*w = x * (vpW/2)/W + w * (vpX + vpW/2)/W, t likewise */
    c[0] = 0.5f * (float) vp[2] / (float) tw; c[1] = 0.0f; c[2] = 0.0f; c[3] = ((float) vp[0] + 0.5f * (float) vp[2]) / (float) tw;
    c[4] = 0.0f; c[5] = 0.5f * (float) vp[3] / (float) th; c[6] = 0.0f; c[7] = ((float) vp[1] + 0.5f * (float) vp[3]) / (float) th;
    /* screen units -> texture units: right = +s over the viewport width, up = +t over its height */
    d[0] = h->disp[1] * (float) vp[2] / (float) tw; d[1] = h->disp[0] * (float) vp[3] / (float) th;
    d[2] = h->disp[3] * (float) vp[2] / (float) tw; d[3] = h->disp[2] * (float) vp[3] / (float) th;
    glUniform4fv(s_u_fxhc, 2, c);
    glUniform4fv(s_u_fxhw, 2, &h->wave[0][0]);
    glUniform4fv(s_u_fxhd, 1, d);
    glUniform4fv(s_u_fxhr, 1, h->ramp);
    glUniform4fv(s_u_fxhn, 1, h->noise);
    glActiveTexture(GL_TEXTURE0 + FX_GL_NOISE_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_textures[ni].tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glActiveTexture(GL_TEXTURE0 + FX_GL_COPY_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_fx_gl_copy);
    glActiveTexture(GL_TEXTURE0);
    if (s_u_fxhcopy >= 0) glUniform1i(s_u_fxhcopy, FX_GL_COPY_UNIT);
    if (s_u_fxhnoise >= 0) glUniform1i(s_u_fxhnoise, FX_GL_NOISE_UNIT);
    glUniform1i(s_u_fxh, 1);
    s_fx_gl_heat_last = 1;
}
