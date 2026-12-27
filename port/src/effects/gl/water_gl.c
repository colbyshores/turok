/* water_gl.c -- the water in OpenGL: the sky in the game's own water draw, and the draw laid over it (the reflection, the wobble, the glints). */
#include <string.h>
#include "fx_gl.h"

static struct {
    GLint u_on, u_pinv, u_eye, u_sky, u_tint, u_skytex, u_skyon, u_ripple, u_warp, u_sun, u_reach, u_scroll;
    int   on;
    float proj[16], pinv[16];    /* the world projection last seen, and its inverse */
} s_water;

void fx_gl_water_init(GLuint p)
{
    s_water.u_on     = glGetUniformLocation(p, "u_fxw");          /* 0 off, 1 the sky, 2 the overlay */
    s_water.u_pinv   = glGetUniformLocation(p, "u_fxpinv");
    s_water.u_eye    = glGetUniformLocation(p, "u_fxeye");
    s_water.u_sky    = glGetUniformLocation(p, "u_fxsky");
    s_water.u_tint   = glGetUniformLocation(p, "u_fxtint");
    s_water.u_skytex = glGetUniformLocation(p, "u_fxtex");
    s_water.u_skyon  = glGetUniformLocation(p, "u_fxskon");
    s_water.u_ripple = glGetUniformLocation(p, "u_fxpl");
    s_water.u_warp   = glGetUniformLocation(p, "u_fxwp");
    s_water.u_sun    = glGetUniformLocation(p, "u_fxsun");
    s_water.u_reach  = glGetUniformLocation(p, "u_fxwf");
    s_water.u_scroll = glGetUniformLocation(p, "u_fxgs");
}

/* 4x4 inverse of a column-major matrix (cofactors); 0 when singular. Cold: once per projection change. */
static int mat4_inverse(const float m[16], float o[16])
{
    float inv[16], det;
    int i;
    inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    det = m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
    if (det == 0.0f) return 0;
    det = 1.0f / det;
    for (i = 0; i < 16; i++) o[i] = inv[i] * det;
    return 1;
}

/* Clip -> world: the near clipper hands the program clip positions, so the world point is made from those on every path. */
static void set_projection(const float *proj)
{
    if (memcmp(s_water.proj, proj, sizeof s_water.proj) != 0) {
        memcpy(s_water.proj, proj, sizeof s_water.proj);
        if (!mat4_inverse(proj, s_water.pinv)) memset(s_water.pinv, 0, sizeof s_water.pinv);
    }
    glUniformMatrix4fv(s_water.u_pinv, 1, GL_FALSE, s_water.pinv);
}

/* The sky plane, `strength` of it; 0 = there is none. */
static int set_sky(float strength)
{
    const TurokFxFrame *f = &g_turok_fx;
    const int sky = f->sky_valid && tgfx_gl_tex_live(f->sky_tex);
    float aff[4] = { 0, 0, 0, 0 };
    if (sky) {
        turok_fx_sky_affine(1.0f, 1.0f, 0, aff);
        tgfx_gl_tex_bind(FX_GL_SKY_UNIT, f->sky_tex, GL_REPEAT);
    }
    glUniform4f(s_water.u_eye, f->eye[0], f->eye[1], f->eye[2], f->sky_h);
    glUniform4f(s_water.u_sky, aff[0], aff[1], aff[2], aff[3]);
    glUniform3f(s_water.u_tint, strength * f->sky_tint[0], strength * f->sky_tint[1], strength * f->sky_tint[2]);
    glUniform1i(s_water.u_skytex, FX_GL_SKY_UNIT);
    return sky;
}

void fx_gl_water_sky(void)
{
    if (!set_sky(TURFX_WATER_STRENGTH)) { fx_gl_water_off(); return; }
    set_projection(g_turok_fx_water_cur->proj);
    glUniform1i(s_water.u_on, 1);
    s_water.on = 1;
}

void fx_gl_water_overlay(void)
{
    const TurokFxWaterOverlay *e = g_turok_fx_water_over;
    const float wobble = fx_gl_copy_live() ? e->wobble : 0.0f;       /* none without a copy */
    if (!e->w) return;
    glUniform4f(s_water.u_warp, wobble, e->method == TURFX_OVER_MIRROR ? 1.0f : 0.0f, e->glint, e->phase[0]);
    glUniform4fv(s_water.u_sun, 1, e->sun);
    glUniform4f(s_water.u_reach, e->reach[0], e->reach[1], e->phase[2], 0.0f);
    glUniform3fv(s_water.u_scroll, 1, e->scroll);
    glUniform3f(s_water.u_ripple, e->phase[1], e->ripple, e->phase[0]);
    fx_gl_copy_rows();
    if (wobble > 0.0f) fx_gl_copy_bind();
    if (e->glint > 0.0f && tgfx_gl_tex_live(turok_fx_heat_noise_tex())) fx_gl_noise_bind();
    set_projection(e->w->proj);
    glUniform1f(s_water.u_skyon, set_sky(1.0f) ? 1.0f : 0.0f);
    fx_gl_mirror_use(e->method == TURFX_OVER_MIRROR ? &e->of.mirror : NULL);
    fx_gl_cube_use(e->method == TURFX_OVER_CUBE ? &e->of.cube : NULL);
    glUniform1i(s_water.u_on, 2);
    s_water.on = 1;
}

void fx_gl_water_off(void)
{
    if (s_water.on) glUniform1i(s_water.u_on, 0);
    s_water.on = 0;
}
