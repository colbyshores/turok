/* === 09_fx.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The effects' uniforms, and what a draw's material asks of them: every draw goes through fx_gl_material, which sets its
 * effect's uniforms or clears what the last effect left. The effects themselves: effects/gl/.
 * Not a header; the include order in the host file is load-bearing. */

#include "turok_fx.h"

/* The sky texture rides texture unit 3; units 0 and 1 are the material's two tiles. */
#define FX_GL_SKY_UNIT 3
static GLint s_u_fxw = -1, s_u_fxpinv = -1, s_u_fxeye = -1, s_u_fxsky = -1, s_u_fxtint = -1, s_u_fxtex = -1;
static int   s_fx_gl_water_last;           /* the previous draw set u_fxw = 1 */
static float s_fx_gl_projseen[16], s_fx_gl_pinv[16];

/* The heat warp's two units: the scene copy and the noise texture. */
#define FX_GL_COPY_UNIT  4
#define FX_GL_NOISE_UNIT 5
static GLint s_u_fxh = -1, s_u_fxhc = -1, s_u_fxhw = -1, s_u_fxhd = -1, s_u_fxhr = -1, s_u_fxhn = -1;
static GLint s_u_fxhcopy = -1, s_u_fxhnoise = -1;
static int   s_fx_gl_heat_last;
static GLuint s_fx_gl_copy;                /* the scene copy: one texture the size of the target */
static int    s_fx_gl_copy_w, s_fx_gl_copy_h, s_fx_gl_copy_ok;
/* Shell grass: the ramp rides unit 6; the noise is the material's own texture (unit 0). */
#define FX_GL_RAMP_UNIT 6
#define FX_GL_MASK_UNIT 7
static GLint s_u_fxg = -1, s_u_fxgv = -1, s_u_fxgramp = -1, s_u_fxgref = -1, s_u_fxgm = -1, s_u_fxgmask = -1;
static int   s_fx_gl_grass_last;
static int   s_fx_gl_stencil;              /* a flame's light left its stencil test on */
/* The water's overlay draws: the mirror image on unit 8 (unit 7 is the grass mask's), the baked map on unit 9. */
#define FX_GL_WMAP_UNIT 9
static GLint s_u_fxmap = -1, s_u_fxbox = -1, s_u_fxcap = -1, s_u_fxlid = -1, s_u_fxclear = -1;
static GLint s_u_fxpl = -1, s_u_fxskon = -1, s_u_clipp = -1, s_u_fxmir = -1, s_u_fxmiron = -1;
static GLint s_u_fxwp = -1, s_u_fxsun = -1, s_u_fxwf = -1;
static void fx_gl_init(GLuint p)
{
    s_u_fxg      = glGetUniformLocation(p, "u_fxg");
    s_u_fxgv     = glGetUniformLocation(p, "u_fxgv[0]");
    s_u_fxgramp  = glGetUniformLocation(p, "u_fxgramp");
    s_u_fxgref   = glGetUniformLocation(p, "u_fxgref");
    s_u_fxgm     = glGetUniformLocation(p, "u_fxgm");
    s_u_fxgmask  = glGetUniformLocation(p, "u_fxgmask");
    s_u_fxpl   = glGetUniformLocation(p, "u_fxpl");
    s_u_clipp = glGetUniformLocation(p, "u_clipp");
    s_u_fxmir = glGetUniformLocation(p, "u_fxmir");
    s_u_fxmiron = glGetUniformLocation(p, "u_fxmiron");
    s_u_fxskon = glGetUniformLocation(p, "u_fxskon");
    s_u_fxbox  = glGetUniformLocation(p, "u_fxbox");
    s_u_fxcap  = glGetUniformLocation(p, "u_fxcap");
    s_u_fxlid  = glGetUniformLocation(p, "u_fxlid");
    s_u_fxclear = glGetUniformLocation(p, "u_fxclear");
    s_u_fxmap  = glGetUniformLocation(p, "u_fxmap");
    s_u_fxwp   = glGetUniformLocation(p, "u_fxwp");
    s_u_fxsun  = glGetUniformLocation(p, "u_fxsun");
    s_u_fxwf   = glGetUniformLocation(p, "u_fxwf");
    s_u_fxh      = glGetUniformLocation(p, "u_fxh");
    s_u_fxhc     = glGetUniformLocation(p, "u_fxhc[0]");
    s_u_fxhw     = glGetUniformLocation(p, "u_fxhw[0]");
    s_u_fxhd     = glGetUniformLocation(p, "u_fxhd");
    s_u_fxhr     = glGetUniformLocation(p, "u_fxhr");
    s_u_fxhn     = glGetUniformLocation(p, "u_fxhn");
    s_u_fxhcopy  = glGetUniformLocation(p, "u_fxhcopy");
    s_u_fxhnoise = glGetUniformLocation(p, "u_fxhnoise");
    s_u_fxw    = glGetUniformLocation(p, "u_fxw");
    s_u_fxpinv = glGetUniformLocation(p, "u_fxpinv");
    s_u_fxeye  = glGetUniformLocation(p, "u_fxeye");
    s_u_fxsky  = glGetUniformLocation(p, "u_fxsky");
    s_u_fxtint = glGetUniformLocation(p, "u_fxtint");
    s_u_fxtex  = glGetUniformLocation(p, "u_fxtex");
}

/* The GL viewport a native draw is drawn with (the stored game viewport, else the whole target). */
static void fx_gl_viewport(int vp[4], int *tw, int *th)
{
    tgfx_target_size(tw, th);
    if (s_vp[2] > 0 && s_vp[3] > 0) { vp[0] = s_vp[0]; vp[1] = s_vp[1]; vp[2] = s_vp[2]; vp[3] = s_vp[3]; }
    else { vp[0] = 0; vp[1] = 0; vp[2] = *tw; vp[3] = *th; }
}

/* The copy's texcoord rows (homogeneous): s*w = x * (vpW/2)/W + w * (vpX + vpW/2)/W, t likewise. */
static void fx_gl_copy_rows(float c[8])
{
    int vp[4], tw, th;
    fx_gl_viewport(vp, &tw, &th);
    c[0] = 0.5f * (float) vp[2] / (float) tw; c[1] = 0.0f; c[2] = 0.0f; c[3] = ((float) vp[0] + 0.5f * (float) vp[2]) / (float) tw;
    c[4] = 0.0f; c[5] = 0.5f * (float) vp[3] / (float) th; c[6] = 0.0f; c[7] = ((float) vp[1] + 0.5f * (float) vp[3]) / (float) th;
}

/* The stencil test, writing `bits`. */
static void fx_gl_stencil_on(GLuint bits)
{
    if (turok_fx_stencil_first()) {
        const GLboolean sc = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glStencilMask(0xFF); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
        if (sc) glEnable(GL_SCISSOR_TEST);
    }
    glEnable(GL_STENCIL_TEST);
    glStencilMask(bits);
    s_fx_gl_stencil = 1;
}

#include "../effects/gl/water_gl.inc"
#include "../effects/gl/shadows_gl.inc"
#include "../effects/gl/rays_gl.inc"
#include "../effects/gl/heat_gl.inc"
#include "../effects/gl/ground_gl.inc"

/* Per draw, from upload_material_uniforms. A water draw takes the reflection when the sky was published
 * this frame and its texture is live; every other draw only clears the flag the previous water draw set. */
static void fx_gl_material(const TGfxMaterial *m)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    int ti;
    if (s_fx_gl_stencil && !(m->key.flags & TGFX_MF_GLOWLIGHT)) { glDisable(GL_STENCIL_TEST); glStencilMask(0xFF); s_fx_gl_stencil = 0; }
    if ((m->key.flags & TGFX_MF_GLOWLIGHT) && g_turok_fx_light_cur && s_u_fxg >= 0) {   /* a light or a shadow on a world piece */
        glUniform4fv(s_u_fxgv, 8, &g_turok_fx_light_cur->fx[0][0]);
        glUniform1i(s_u_fxg, g_turok_fx_light_cur->reach ? 4 : (g_turok_fx_light_cur->sil ? 3 : 2));
        s_fx_gl_grass_last = 1;
        s_bound_valid = 0;       /* the rows are this draw's own: no de-dup against the next one */
        if (g_turok_fx_light_cur->reach) return;                /* into the outline image: no stencil there */
        {   const GLuint bit = g_turok_fx_light_cur->bit;        /* each pixel once by it; over the grass: where a blade is */
            fx_gl_stencil_on(bit);
            if (g_turok_fx_light_cur->over) { glStencilFunc(GL_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit); glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT); }
            else { glStencilFunc(GL_NOTEQUAL, (GLint) bit, bit); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); } }
        if (g_turok_fx_light_cur->sil) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, s_sil_tex[g_turok_fx_light_cur->sil - 1]); }
    } else if (m->key.flags & TGFX_MF_GRASS) fx_gl_grass(m);
    else if (s_fx_gl_grass_last) { if (s_u_fxg >= 0) glUniform1i(s_u_fxg, 0); s_fx_gl_grass_last = 0; }
    if (m->key.flags & TGFX_MF_HEAT) fx_gl_heat();
    else if (s_fx_gl_heat_last) { if (s_u_fxh >= 0) glUniform1i(s_u_fxh, 0); s_fx_gl_heat_last = 0; }
    if ((m->key.flags & TGFX_MF_WREFL) && g_turok_fx_water_over) { fx_gl_wrefl(); return; }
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
