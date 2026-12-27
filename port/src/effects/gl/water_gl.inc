/* === water_gl.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The water in OpenGL: the mirror's image and the overlay draws' uniforms.
 * Not a header; the include order in the host file is load-bearing. */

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

/* the mirror image: half the target's size, colour + depth. It starts as the fog, and alpha stays 1. */
#define FX_GL_MIRROR_UNIT 8
static GLuint s_mir_fb, s_mir_tex, s_mir_z;
static int    s_mir_w, s_mir_h;
static GLint  s_mir_prev_fb;
void tgfx_mirror_on(const float clip[4], const uint8_t fog[3])
{
    int tw, th;
    GLint at = 0;
    if (!s_inited) tgfx_init();
    tgfx_target_size(&tw, &th);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s_mir_prev_fb);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    if (!s_mir_fb) { glGenFramebuffers(1, &s_mir_fb); glGenTextures(1, &s_mir_tex); glGenRenderbuffers(1, &s_mir_z); }
    glBindFramebuffer(GL_FRAMEBUFFER, s_mir_fb);
    if (s_mir_w != tw / 2 || s_mir_h != th / 2) {
        s_mir_w = tw / 2; s_mir_h = th / 2;
        glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT);
        glBindTexture(GL_TEXTURE_2D, s_mir_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, s_mir_w, s_mir_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindRenderbuffer(GL_RENDERBUFFER, s_mir_z);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, s_mir_w, s_mir_h);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_mir_tex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_mir_z);
        glActiveTexture((GLenum) at);
    }
    glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE); glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(fog[0] / 255.0f, fog[1] / 255.0f, fog[2] / 255.0f, 1); glClearDepth(1.0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glUseProgram(s_prog); s_native_prog_bound = 1;
    if (s_u_clipp >= 0) glUniform4fv(s_u_clipp, 1, clip);
    glEnable(GL_CLIP_DISTANCE0);
    s_mirror_on = 1;
}
int tgfx_mirror_available(void) { return 1; }
void tgfx_mirror_off(void)
{
    glDisable(GL_CLIP_DISTANCE0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_mir_prev_fb);
    s_mirror_on = 0;
}

/* The cube bake's capture (host build tool): the picture, its depth and the world projection. */
void tgfx_fx_bake_dump(const char *path, const float proj[16], const float eye[4])
{
    int vp[4], tw, th;
    uint8_t *rgba;
    float *dep;
    FILE *fp;
    fx_gl_viewport(vp, &tw, &th);
    rgba = (uint8_t *) malloc((size_t) vp[2] * vp[3] * 4);
    dep = (float *) malloc((size_t) vp[2] * vp[3] * 4);
    if (!rgba || !dep || !path) { free(rgba); free(dep); return; }
    glFinish();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(vp[0], vp[1], vp[2], vp[3], GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glReadPixels(vp[0], vp[1], vp[2], vp[3], GL_DEPTH_COMPONENT, GL_FLOAT, dep);
    fp = fopen(path, "wb");
    if (fp) {
        int32_t hd[2] = { vp[2], vp[3] };
        fwrite("TWB2", 1, 4, fp);
        fwrite(hd, sizeof hd, 1, fp);
        fwrite(proj, sizeof(float), 16, fp);
        fwrite(eye, sizeof(float), 4, fp);   /* the eye and the sky plane's height */
        fwrite(rgba, 1, (size_t) vp[2] * vp[3] * 4, fp);
        fwrite(dep, 4, (size_t) vp[2] * vp[3], fp);
        fclose(fp);
        fprintf(stderr, "[fxw-bake] %s %dx%d eye %.1f %.1f %.1f\n", path, vp[2], vp[3], eye[0], eye[1], eye[2]);
    }
    free(rgba); free(dep);
}

static int s_fx_gl_wrefl_last;
static void fx_gl_wrefl(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterOverlay *e = g_turok_fx_water_over;
    const TurokFxWaterCube *q = e && e->method == TURFX_OVER_CUBE ? &e->of.cube : NULL;
    int ti = (int) f->sky_tex - 1, sky = 0, baked;
    float c[8], aff[4] = { 0, 0, 0, 0 };
    if (!e || !e->w || s_u_fxw < 0) return;
    {   /* the wobble (none without a copy), whether the mirror's own picture lies under it, the glints, the phase */
        const float wp[4] = { s_fx_gl_copy_ok ? e->wobble : 0.0f, e->method == TURFX_OVER_MIRROR ? 1.0f : 0.0f, e->glint, e->phase };
        if (s_u_fxwp >= 0) glUniform4fv(s_u_fxwp, 1, wp);
        if (s_u_fxsun >= 0) glUniform4fv(s_u_fxsun, 1, e->sun);
        if (s_u_fxwf >= 0) glUniform4f(s_u_fxwf, e->reach[0], e->reach[1], 0.0f, 0.0f);
        if (wp[0] > 0.0f) { glActiveTexture(GL_TEXTURE0 + FX_GL_COPY_UNIT); glBindTexture(GL_TEXTURE_2D, s_fx_gl_copy); }
        if (wp[2] > 0.0f) {
            const int ni = (int) turok_fx_heat_noise_tex() - 1;
            if (ni >= 0 && ni < s_ntex && s_textures[ni].used) {
                glActiveTexture(GL_TEXTURE0 + FX_GL_NOISE_UNIT);
                glBindTexture(GL_TEXTURE_2D, s_textures[ni].tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                if (s_u_fxhnoise >= 0) glUniform1i(s_u_fxhnoise, FX_GL_NOISE_UNIT);
            }
        } }
    if (memcmp(s_fx_gl_projseen, e->w->proj, sizeof s_fx_gl_projseen) != 0) {
        memcpy(s_fx_gl_projseen, e->w->proj, sizeof s_fx_gl_projseen);
        if (!fx_gl_inv4(e->w->proj, s_fx_gl_pinv)) memset(s_fx_gl_pinv, 0, sizeof s_fx_gl_pinv);
    }
    if (f->sky_valid && ti >= 0 && ti < s_ntex && s_textures[ti].used) {
        sky = 1;
        turok_fx_sky_affine(1.0f, 1.0f, 0, aff);
        glActiveTexture(GL_TEXTURE0 + FX_GL_SKY_UNIT);
        glBindTexture(GL_TEXTURE_2D, s_textures[ti].tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    fx_gl_copy_rows(c);
    glActiveTexture(GL_TEXTURE0);
    glUniformMatrix4fv(s_u_fxpinv, 1, GL_FALSE, s_fx_gl_pinv);
    glUniform4f(s_u_fxeye, f->eye[0], f->eye[1], f->eye[2], f->sky_h);
    glUniform4f(s_u_fxsky, aff[0], aff[1], aff[2], aff[3]);
    glUniform3f(s_u_fxtint, f->sky_tint[0], f->sky_tint[1], f->sky_tint[2]);
    if (s_u_fxskon >= 0) glUniform1f(s_u_fxskon, sky ? 1.0f : 0.0f);
    if (s_u_fxpl >= 0) glUniform3f(s_u_fxpl, 0.0f, e->ripple, e->phase);
    ti = q ? (int) q->map - 1 : -1;
    baked = ti >= 0 && ti < s_ntex && s_textures[ti].used;
    if (baked) {
        glActiveTexture(GL_TEXTURE0 + FX_GL_WMAP_UNIT);
        glBindTexture(GL_TEXTURE_2D, s_textures[ti].tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glActiveTexture(GL_TEXTURE0);
        if (s_u_fxmap >= 0) glUniform1i(s_u_fxmap, FX_GL_WMAP_UNIT);
        if (s_u_fxbox >= 0) glUniform4fv(s_u_fxbox, 1, q->box);
        if (s_u_fxlid >= 0) glUniform2fv(s_u_fxlid, 1, q->lid);
        if (s_u_fxclear >= 0) glUniform2fv(s_u_fxclear, 1, q->clear);
    }
    if (s_u_fxcap >= 0) glUniform4f(s_u_fxcap, q ? q->cap[0] : 0.0f, q ? q->cap[1] : 0.0f, q ? q->cap[2] : 0.0f, baked ? 1.0f : 0.0f);
    if (s_u_fxhc >= 0) glUniform4fv(s_u_fxhc, 2, c);
    if (s_u_fxtex >= 0) glUniform1i(s_u_fxtex, FX_GL_SKY_UNIT);
    if (s_mir_tex) { glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT); glBindTexture(GL_TEXTURE_2D, s_mir_tex); glActiveTexture(GL_TEXTURE0); }
    if (s_u_fxmir >= 0) glUniform1i(s_u_fxmir, FX_GL_MIRROR_UNIT);
    if (s_u_fxmiron >= 0) glUniform1i(s_u_fxmiron, e->method == TURFX_OVER_MIRROR && e->of.mirror.image && s_mir_tex);
    if (s_u_fxhcopy >= 0) glUniform1i(s_u_fxhcopy, FX_GL_COPY_UNIT);
    glUniform1i(s_u_fxw, 2);
    s_fx_gl_water_last = 1;
    s_fx_gl_wrefl_last = 1;
}
