/* heat_gl.c -- the heat warp in OpenGL: the scene copy, sampled a little beside itself. */
#include "fx_gl.h"

static struct { GLint u_on, u_wave, u_disp, u_ramp, u_noise; int on; } s_heat;

void fx_gl_heat_init(GLuint p)
{
    s_heat.u_on    = glGetUniformLocation(p, "u_fxh");
    s_heat.u_wave  = glGetUniformLocation(p, "u_fxhw[0]");
    s_heat.u_disp  = glGetUniformLocation(p, "u_fxhd");
    s_heat.u_ramp  = glGetUniformLocation(p, "u_fxhr");
    s_heat.u_noise = glGetUniformLocation(p, "u_fxhn");
}

void fx_gl_heat(void)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    float d[4];
    int vp[4], tw, th;
    if (!h || !fx_gl_copy_live() || !tgfx_gl_tex_live(turok_fx_heat_noise_tex())) { fx_gl_heat_off(); return; }
    fx_gl_viewport(vp, &tw, &th);
    /* screen units -> texture units: right = +s over the viewport width, up = +t over its height */
    d[0] = h->disp[1] * (float) vp[2] / (float) tw; d[1] = h->disp[0] * (float) vp[3] / (float) th;
    d[2] = h->disp[3] * (float) vp[2] / (float) tw; d[3] = h->disp[2] * (float) vp[3] / (float) th;
    glUniform4fv(s_heat.u_wave, 2, &h->wave[0][0]);
    glUniform4fv(s_heat.u_disp, 1, d);
    glUniform4fv(s_heat.u_ramp, 1, h->ramp);
    glUniform4fv(s_heat.u_noise, 1, h->noise);
    fx_gl_noise_bind();
    fx_gl_copy_rows();
    fx_gl_copy_bind();
    glUniform1i(s_heat.u_on, 1);
    s_heat.on = 1;
}
void fx_gl_heat_off(void)
{
    if (s_heat.on) glUniform1i(s_heat.u_on, 0);
    s_heat.on = 0;
}
