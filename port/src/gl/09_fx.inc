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
static int   s_fx_gl_stencil;              /* a flame's light left its stencil test on (seam 9) */
/* The water's scene reflection (seam 2b): the mirror image on unit 8 (unit 7 is the grass mask's), the baked cube on unit 9
 * (two sampler types on one unit make every draw GL_INVALID_OPERATION). */
#define FX_GL_CUBE_UNIT 9
static GLint s_u_fxcube = -1, s_u_fxbox = -1, s_u_fxcap = -1, s_u_fxlid = -1, s_u_fxclear = -1;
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
    s_u_fxcube = glGetUniformLocation(p, "u_fxcube");
    /* the cube sampler gets its own unit now: left on unit 0 beside the sampler2Ds there, no draw of the program is valid */
    {   GLint prev = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &prev);
        glUseProgram(p);
        if (s_u_fxcube >= 0) glUniform1i(s_u_fxcube, FX_GL_CUBE_UNIT);
        glUseProgram((GLuint) prev); }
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

/* The GL viewport a native draw is drawn with (the stored game viewport, else the whole target). */
static void fx_gl_viewport(int vp[4], int *tw, int *th)
{
    tgfx_target_size(tw, th);
    if (s_vp[2] > 0 && s_vp[3] > 0) { vp[0] = s_vp[0]; vp[1] = s_vp[1]; vp[2] = s_vp[2]; vp[3] = s_vp[3]; }
    else { vp[0] = 0; vp[1] = 0; vp[2] = *tw; vp[3] = *th; }
}

/* turok_fx.h seam 2b -- the mirror image: half the target's size, colour + depth, alpha = something was drawn. */
#define FX_GL_MIRROR_UNIT 8
static GLuint s_mir_fb, s_mir_tex, s_mir_z;
static int    s_mir_w, s_mir_h;
static GLint  s_mir_prev_fb;
void tgfx_mirror_on(const float clip[4])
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
    glClearColor(0, 0, 0, 0); glClearDepth(1.0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(s_prog); s_native_prog_bound = 1;
    if (s_u_clipp >= 0) glUniform4fv(s_u_clipp, 1, clip);
    glEnable(GL_CLIP_DISTANCE0);
    s_mirror_on = 1;
}
int tgfx_mirror_available(void) { return 1; }
void tgfx_mirror_off(void)
{
    glDisable(GL_CLIP_DISTANCE0);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_mir_prev_fb);
    s_mirror_on = 0;
}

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
    glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
    s_sil_on = 1;
}
void tgfx_sil_off(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s_mir_prev_fb);
    s_sil_on = 0;
}

/* turok_fx.h seam 8 -- the sun's light shafts. All at the draw op: the depth still holds the world there. The mask (open
 * sky, brightest at the sun, gone one screen height away) goes into a small image, three passes of three samples smear
 * it along the lines to the sun (27 samples), and the result is laid over the picture. */
#define FX_RAYS_W 100
#define FX_RAYS_H 60
static GLuint s_ray_prog, s_ray_vao, s_ray_depth, s_ray_tex[2], s_ray_fb[2];
static GLint  s_ray_mode, s_ray_map, s_ray_sun, s_ray_k, s_ray_col;
static int    s_ray_dw, s_ray_dh;
static GLuint fx_ray_shader(GLenum kind, const char *src)
{
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    return s;
}
static void fx_ray_texture(GLuint t, GLint fmt, int w, int h, GLenum pf, GLenum pt, GLint filter)
{
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, pf, pt, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
static void fx_ray_init(void)
{
    int i;
    s_ray_prog = glCreateProgram();
    glAttachShader(s_ray_prog, fx_ray_shader(GL_VERTEX_SHADER,
        "#version 330 core\n"
        "out vec2 uv;\n"
        "void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n"));
    glAttachShader(s_ray_prog, fx_ray_shader(GL_FRAGMENT_SHADER,
        "#version 330 core\n"
        "uniform sampler2D map; uniform int mode; uniform vec2 sun; uniform float k; uniform vec3 col;\n"
        "in vec2 uv; out vec4 o;\n"
        "void main() {\n"
        "  if (mode == 0) {\n"                               /* the mask: k = one screen height in width units */
        "    float a = 0.0;\n"
        "    for (int i = 0; i < 4; i++) {\n"
        "      vec2 q = (vec2(float(i & 1), float(i >> 1)) - 0.5) * 0.5 / vec2(100.0, 60.0);\n"
        "      a += step(0.99999, texture(map, uv + q).r); }\n"
        "    float r = length((uv - sun) * vec2(k, 1.0));\n"
        "    o = vec4(vec3(0.25 * a * pow(clamp(1.0 - r, 0.0, 1.0), 1.5)), 1.0);\n"
        "  } else if (mode == 1) {\n"                        /* one smear pass: samples 0, k and 2k of the way to the sun */
        "    vec2 d = (sun - uv) * k;\n"
        "    o = vec4((texture(map, uv).rgb + texture(map, uv + d).rgb + texture(map, uv + 2.0 * d).rgb) / 3.0, 1.0);\n"
        "  } else o = vec4(texture(map, uv).r * col, 1.0);\n"
        "}\n"));
    glLinkProgram(s_ray_prog);
    s_ray_map = glGetUniformLocation(s_ray_prog, "map"); s_ray_mode = glGetUniformLocation(s_ray_prog, "mode");
    s_ray_sun = glGetUniformLocation(s_ray_prog, "sun"); s_ray_k = glGetUniformLocation(s_ray_prog, "k");
    s_ray_col = glGetUniformLocation(s_ray_prog, "col");
    glGenVertexArrays(1, &s_ray_vao); glGenTextures(1, &s_ray_depth); glGenTextures(2, s_ray_tex); glGenFramebuffers(2, s_ray_fb);
    for (i = 0; i < 2; i++) {
        fx_ray_texture(s_ray_tex[i], GL_RGBA8, FX_RAYS_W, FX_RAYS_H, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, s_ray_fb[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_ray_tex[i], 0);
    }
}
static float s_ray_at[2];
void tgfx_rays_mask(const float sun[2]) { s_ray_at[0] = sun[0]; s_ray_at[1] = sun[1]; }   /* here the depth is read at the draw */
void tgfx_rays_draw(const float color[3])
{
    static const float step[3] = { 1.0f / 27.0f, 3.0f / 27.0f, 9.0f / 27.0f };
    static const GLenum caps[4] = { GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_DEPTH_TEST };
    GLboolean on[4];
    GLint fb = 0, rfb = 0, at = 0, vao = 0, prog = 0, tex = 0, ovp[4], i;
    int vp[4], tw, th;
    if (!s_inited) tgfx_init();
    if (!tgfx_frame_owned()) return;
    fx_gl_viewport(vp, &tw, &th);
    if (vp[2] <= 0 || vp[3] <= 0) return;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_VIEWPORT, ovp);
    for (i = 0; i < 4; i++) on[i] = glIsEnabled(caps[i]);
    glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (!s_ray_prog) fx_ray_init();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) fb);
    if (s_ray_dw != vp[2] || s_ray_dh != vp[3]) {
        s_ray_dw = vp[2]; s_ray_dh = vp[3];
        fx_ray_texture(s_ray_depth, GL_DEPTH_COMPONENT24, vp[2], vp[3], GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, s_ray_depth);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp[0], vp[1], vp[2], vp[3]);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(s_ray_prog); glBindVertexArray(s_ray_vao);
    glUniform1i(s_ray_map, 0);
    glUniform2f(s_ray_sun, 0.5f + 0.5f * s_ray_at[0], 0.5f + 0.5f * s_ray_at[1]);
    glViewport(0, 0, FX_RAYS_W, FX_RAYS_H);
    for (i = 0; i < 4; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, s_ray_fb[i & 1]);
        if (i) glBindTexture(GL_TEXTURE_2D, s_ray_tex[(i & 1) ^ 1]);
        glUniform1i(s_ray_mode, i ? 1 : 0);
        glUniform1f(s_ray_k, i ? 0.84f * step[i - 1] : (float) vp[2] / (float) vp[3]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) fb); glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) rfb);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glBindTexture(GL_TEXTURE_2D, s_ray_tex[1]);
    glUniform1i(s_ray_mode, 2); glUniform3fv(s_ray_col, 1, color);
    glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, (GLuint) tex); glActiveTexture((GLenum) at);
    glBindVertexArray((GLuint) vao); glUseProgram((GLuint) prog);
    glViewport(ovp[0], ovp[1], ovp[2], ovp[3]);
    for (i = 0; i < 4; i++) { if (on[i]) glEnable(caps[i]); else glDisable(caps[i]); }
    s_bound_valid = 0;               /* the blend function changed: the next draw binds its material again */
}

/* turok_fx.h seam 6 -- the scene-colour copy, executed at its staged op: the target's columns the heat draws
 * will sample (x0..x1, NDC of the world viewport), full height, into a texture the size of the target. */
void tgfx_scene_copy_apply(float x0, float x1)
{
    GLint dfb = 0, rfb = 0, at = 0;
    int vp[4], tw, th, px0, px1;
    if (!s_inited) tgfx_init();
    if (!tgfx_frame_owned()) return;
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
static void fx_gl_heat(const TGfxMaterial *m)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    const TGfxTex noise = turok_fx_heat_noise_tex();
    const int ni = (int) noise - 1;
    float c[8], d[4];
    int vp[4], tw, th;
    (void) m;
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

/* ============================ the scene reflection (seam 2b) ============================ */
static GLuint s_fx_gl_cube[TURFX_CUBE_MAX];   /* the baked cubes, handle = index + 1 */
/* A cube from six ETC1A4 mip chains (the pack's PICA layout, n down to 8): decoded to RGBA8 per level, rows turned
 * back to GL's (the pack stores the face's t = 1 row first, the PICA's memory order). Cold (level load). */
int tgfx_fx_cube_create(int n, int levels, const uint8_t *const chain[6])
{
    int i, k, l;
    GLint at = 0;
    uint32_t *rgba, *flip;
    if (!s_inited) tgfx_init();
    for (i = 0; i < TURFX_CUBE_MAX && s_fx_gl_cube[i]; i++) {}
    if (i == TURFX_CUBE_MAX || n < 8) return 0;
    rgba = (uint32_t *) malloc((size_t) n * n * 4);
    flip = (uint32_t *) malloc((size_t) n * n * 4);
    if (!rgba || !flip) { free(rgba); free(flip); return 0; }
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at);
    glActiveTexture(GL_TEXTURE0 + FX_GL_CUBE_UNIT);
    glGenTextures(1, &s_fx_gl_cube[i]);
    glBindTexture(GL_TEXTURE_CUBE_MAP, s_fx_gl_cube[i]);
    for (k = 0; k < 6; k++) {
        const uint8_t *src = chain[k];
        int sz = n;
        for (l = 0; l < levels && sz >= 8; l++, sz >>= 1) {
            int y;
            tgfx_etc1_decode(src, rgba, (uint32_t) sz, (uint32_t) sz, 1);
            for (y = 0; y < sz; y++) memcpy(flip + (size_t) y * sz, rgba + (size_t) (sz - 1 - y) * sz, (size_t) sz * 4);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + k, l, GL_RGBA8, sz, sz, 0, GL_RGBA, GL_UNSIGNED_BYTE, flip);
            src += tgfx_etc1_level_bytes((uint32_t) sz, (uint32_t) sz, 1);
        }
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glActiveTexture((GLenum) at);
    free(rgba); free(flip);
    return i + 1;
}
void tgfx_fx_cube_release(int cube)
{
    if (cube < 1 || cube > TURFX_CUBE_MAX || !s_fx_gl_cube[cube - 1]) return;
    glDeleteTextures(1, &s_fx_gl_cube[cube - 1]);
    s_fx_gl_cube[cube - 1] = 0;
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

/* The copy's texcoord rows (homogeneous): s*w = x * (vpW/2)/W + w * (vpX + vpW/2)/W, t likewise. */
static void fx_gl_copy_rows(float c[8])
{
    int vp[4], tw, th;
    fx_gl_viewport(vp, &tw, &th);
    c[0] = 0.5f * (float) vp[2] / (float) tw; c[1] = 0.0f; c[2] = 0.0f; c[3] = ((float) vp[0] + 0.5f * (float) vp[2]) / (float) tw;
    c[4] = 0.0f; c[5] = 0.5f * (float) vp[3] / (float) th; c[6] = 0.0f; c[7] = ((float) vp[1] + 0.5f * (float) vp[3]) / (float) th;
}

static int s_fx_gl_wrefl_last;
static void fx_gl_wrefl(const TGfxMaterial *m)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWreflDraw *e = g_turok_fx_wrefl_cur;
    int ti = (int) f->sky_tex - 1, sky = 0;
    float c[8], aff[4] = { 0, 0, 0, 0 };
    (void) m;
    if (!e || !e->w || s_u_fxw < 0) return;
    {   float wp[4]; memcpy(wp, e->warp, sizeof wp);
        if (!s_fx_gl_copy_ok) wp[0] = 0.0f;                   /* no copy this eye: no refraction */
        if (s_u_fxwp >= 0) glUniform4fv(s_u_fxwp, 1, wp);
        if (s_u_fxsun >= 0) glUniform4fv(s_u_fxsun, 1, e->sun);
        if (s_u_fxwf >= 0) glUniform4fv(s_u_fxwf, 1, e->wfade);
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
    if (s_u_fxpl >= 0) glUniform3fv(s_u_fxpl, 1, e->plane);
    if (e->cube) {
        glActiveTexture(GL_TEXTURE0 + FX_GL_CUBE_UNIT);
        glBindTexture(GL_TEXTURE_CUBE_MAP, s_fx_gl_cube[e->cube - 1]);
        glActiveTexture(GL_TEXTURE0);
        if (s_u_fxbox >= 0) glUniform4fv(s_u_fxbox, 1, e->box);
        if (s_u_fxlid >= 0) glUniform2fv(s_u_fxlid, 1, e->lid);
        if (s_u_fxclear >= 0) glUniform2fv(s_u_fxclear, 1, e->clear);
    }
    if (s_u_fxcap >= 0) glUniform4f(s_u_fxcap, e->cap[0], e->cap[1], e->cap[2], e->cube ? 1.0f : 0.0f);
    if (s_u_fxhc >= 0) glUniform4fv(s_u_fxhc, 2, c);
    if (s_u_fxtex >= 0) glUniform1i(s_u_fxtex, FX_GL_SKY_UNIT);
    if (s_mir_tex) { glActiveTexture(GL_TEXTURE0 + FX_GL_MIRROR_UNIT); glBindTexture(GL_TEXTURE_2D, s_mir_tex); glActiveTexture(GL_TEXTURE0); }
    if (s_u_fxmir >= 0) glUniform1i(s_u_fxmir, FX_GL_MIRROR_UNIT);
    if (s_u_fxmiron >= 0) glUniform1i(s_u_fxmiron, e->mirror && s_mir_tex);
    if (s_u_fxhcopy >= 0) glUniform1i(s_u_fxhcopy, FX_GL_COPY_UNIT);
    glUniform1i(s_u_fxw, 2);
    s_fx_gl_water_last = 1;
    s_fx_gl_wrefl_last = 1;
}

/* Per draw, from upload_material_uniforms. A water draw takes the reflection when the sky was published
 * this frame and its texture is live; every other draw only clears the flag the previous water draw set. */
/* The grass draw's per-draw block and its ramp (shell 0's row; the draw loop writes the others). */
static int fx_gl_grass(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    const int ri = (int) turok_fx_grass_ramp_tex() - 1;
    if (!(m->key.flags & TGFX_MF_GRASS) || !g || ri < 0 || ri >= s_ntex || !s_textures[ri].used || s_u_fxg < 0) {
        if (s_fx_gl_grass_last && s_u_fxg >= 0) glUniform1i(s_u_fxg, 0);
        s_fx_gl_grass_last = 0;
        return 0;
    }
    glUniform4fv(s_u_fxgv, 8, &g->fx[0][0]);
    {   /* the baked mask (optional pack): unit 7, clamped */
        const int mi = (int) g->mask - 1;
        const int on = (m->key.flags & TGFX_MF_GRASSMASK) && mi >= 0 && mi < s_ntex && s_textures[mi].used;
        if (on) {
            glActiveTexture(GL_TEXTURE0 + FX_GL_MASK_UNIT);
            glBindTexture(GL_TEXTURE_2D, s_textures[mi].tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (s_u_fxgmask >= 0) glUniform1i(s_u_fxgmask, FX_GL_MASK_UNIT);
        }
        if (s_u_fxgm >= 0) glUniform1i(s_u_fxgm, on);
    }
    glActiveTexture(GL_TEXTURE0 + FX_GL_RAMP_UNIT);
    glBindTexture(GL_TEXTURE_2D, s_textures[ri].tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glActiveTexture(GL_TEXTURE0);
    if (s_u_fxgramp >= 0) glUniform1i(s_u_fxgramp, FX_GL_RAMP_UNIT);
    glUniform1i(s_u_fxg, 1);
    s_fx_gl_grass_last = 1;
    return 1;
}
/* One shell: its row (fx[6]) and its alpha reference. */
static void fx_gl_grass_shell(const float row[4])
{
    if (s_u_fxgv >= 0) glUniform4fv(s_u_fxgv + 6, 1, row);
    if (s_u_fxgref >= 0) glUniform1f(s_u_fxgref, row[3]);
}

static void fx_gl_material(const TGfxMaterial *m)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    int ti;
    if (s_fx_gl_stencil && !(m->key.flags & TGFX_MF_GLOWLIGHT)) { glDisable(GL_STENCIL_TEST); glStencilMask(0xFF); s_fx_gl_stencil = 0; }
    if ((m->key.flags & TGFX_MF_GLOWLIGHT) && g_turok_fx_light_cur && s_u_fxg >= 0) {   /* seam 9 */
        glUniform4fv(s_u_fxgv, 8, &g_turok_fx_light_cur->fx[0][0]);
        glUniform1i(s_u_fxg, 2);
        s_fx_gl_grass_last = 1;
        if (g_turok_fx_light_cur->first) {
            const GLboolean sc = glIsEnabled(GL_SCISSOR_TEST);
            glDisable(GL_SCISSOR_TEST);
            glStencilMask(0xFF); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
            if (sc) glEnable(GL_SCISSOR_TEST);
        }
        glEnable(GL_STENCIL_TEST);
        glStencilMask(g_turok_fx_light_cur->bit);
        glStencilFunc(GL_NOTEQUAL, g_turok_fx_light_cur->bit, g_turok_fx_light_cur->bit);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        s_fx_gl_stencil = 1;
        if (g_turok_fx_light_cur->sil) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, s_sil_tex[g_turok_fx_light_cur->sil - 1]); }
        s_bound_valid = 0;       /* the rows are this draw's own: no de-dup against the next one */
    } else if (m->key.flags & TGFX_MF_GRASS) fx_gl_grass(m);
    else if (s_fx_gl_grass_last) { if (s_u_fxg >= 0) glUniform1i(s_u_fxg, 0); s_fx_gl_grass_last = 0; }
    if (m->key.flags & TGFX_MF_HEAT) fx_gl_heat(m);
    else if (s_fx_gl_heat_last) { if (s_u_fxh >= 0) glUniform1i(s_u_fxh, 0); s_fx_gl_heat_last = 0; }
    if ((m->key.flags & TGFX_MF_WREFL) && g_turok_fx_wrefl_cur) { fx_gl_wrefl(m); return; }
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
