/* === rays_gl.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * The sun's light shafts in OpenGL.
 * Not a header; the include order in the host file is load-bearing. */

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
