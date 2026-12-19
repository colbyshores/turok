/* === 09_fx.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The GL realisation of the graphics effects (port/include/turok_fx.h): the water draw's uniforms and its
 * sky texture binding. Included after 04_resources (it reads the texture table) and before 05_material
 * (whose per-draw upload calls it). Nothing here runs while the effect toggles are 0: a draw without
 * TGFX_MF_WATER after a draw without it issues no GL call.
 * Not a header; the include order in the host file is load-bearing. */
#include "turok_fx.h"

/* The sky texture rides texture unit 3; units 0 and 1 are the material's two tiles. */
#define FX_GL_SKY_UNIT 3
static GLint s_u_fxw = -1, s_u_fxpinv = -1, s_u_fxeye = -1, s_u_fxsky = -1, s_u_fxtint = -1, s_u_fxtex = -1;
static int   s_fx_gl_water_last;           /* the previous draw set u_fxw = 1 */
static float s_fx_gl_projseen[16], s_fx_gl_pinv[16];

static void fx_gl_init(GLuint p)
{
    s_u_fxw    = glGetUniformLocation(p, "u_fxw");
    s_u_fxpinv = glGetUniformLocation(p, "u_fxpinv");
    s_u_fxeye  = glGetUniformLocation(p, "u_fxeye");
    s_u_fxsky  = glGetUniformLocation(p, "u_fxsky");
    s_u_fxtint = glGetUniformLocation(p, "u_fxtint");
    s_u_fxtex  = glGetUniformLocation(p, "u_fxtex");
}

/* 4x4 inverse of a column-major matrix (cofactors); 0 when singular. Cold: once per projection change. */
static int fx_gl_inv4(const float m[16], float o[16])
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

/* Per draw, from upload_material_uniforms. A water draw takes the reflection when the sky was published
 * this frame and its texture is live; every other draw only clears the flag the previous water draw set. */
static void fx_gl_material(const TGfxMaterial *m)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    int ti;
    if (!(m->key.flags & TGFX_MF_WATER) || !w || !f->sky_valid) {
        if (s_fx_gl_water_last) {
            if (s_u_fxw >= 0) glUniform1i(s_u_fxw, 0);
            s_fx_gl_water_last = 0;
        }
        return;
    }
    ti = (int) f->sky_tex - 1;
    if (ti < 0 || ti >= s_ntex || !s_textures[ti].used) {
        if (s_fx_gl_water_last && s_u_fxw >= 0) glUniform1i(s_u_fxw, 0);
        s_fx_gl_water_last = 0;
        return;
    }
    /* clip -> world: the inverse of the world projection this section was staged with. The near-clip
     * path hands the program clip-space positions, so the reconstruction starts from the clip position
     * on every path. */
    if (memcmp(s_fx_gl_projseen, w->proj, sizeof s_fx_gl_projseen) != 0) {
        memcpy(s_fx_gl_projseen, w->proj, sizeof s_fx_gl_projseen);
        if (!fx_gl_inv4(w->proj, s_fx_gl_pinv)) memset(s_fx_gl_pinv, 0, sizeof s_fx_gl_pinv);
    }
    {   float aff[4];
        turok_fx_sky_affine(1.0f, 1.0f, 0, aff);
        if (s_u_fxpinv >= 0) glUniformMatrix4fv(s_u_fxpinv, 1, GL_FALSE, s_fx_gl_pinv);
        if (s_u_fxeye >= 0) glUniform4f(s_u_fxeye, f->eye[0], f->eye[1], f->eye[2], f->sky_h);
        if (s_u_fxsky >= 0) glUniform4f(s_u_fxsky, aff[0], aff[1], aff[2], aff[3]);
        if (s_u_fxtint >= 0) glUniform3f(s_u_fxtint, TURFX_WATER_STRENGTH * f->sky_tint[0],
                                         TURFX_WATER_STRENGTH * f->sky_tint[1], TURFX_WATER_STRENGTH * f->sky_tint[2]);
    }
    glActiveTexture(GL_TEXTURE0 + FX_GL_SKY_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_textures[ti].tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glActiveTexture(GL_TEXTURE0);
    if (s_u_fxtex >= 0) glUniform1i(s_u_fxtex, FX_GL_SKY_UNIT);
    if (s_u_fxw >= 0) glUniform1i(s_u_fxw, 1);
    s_fx_gl_water_last = 1;
}
