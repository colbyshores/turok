/* rays_gl.c -- the sun's light shafts in OpenGL. All at the draw step: the depth still holds the world there. The mask (open sky, brightest at the
 * sun, gone one screen height away) goes into a small image, three passes of three samples smear it along the lines to the sun (27 samples), and
 * the result is laid over the picture. */
#include "fx_gl.h"

#define FX_RAYS_W 100
#define FX_RAYS_H 60
static struct {
    GLuint prog, vao, depth, tex[2], fb[2];
    GLint  u_mode, u_map, u_sun, u_k, u_col;
    int    w, h;                 /* the depth copy's size */
    float  sun[2];
} s_rays;

static GLuint ray_shader(GLenum kind, const char *src)
{
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    return s;
}

static void ray_init(void)
{
    int i;
    s_rays.prog = glCreateProgram();
    glAttachShader(s_rays.prog, ray_shader(GL_VERTEX_SHADER,
        "#version 330 core\n"
        "out vec2 uv;\n"
        "void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n"));
    glAttachShader(s_rays.prog, ray_shader(GL_FRAGMENT_SHADER,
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
    glLinkProgram(s_rays.prog);
    s_rays.u_map = glGetUniformLocation(s_rays.prog, "map"); s_rays.u_mode = glGetUniformLocation(s_rays.prog, "mode");
    s_rays.u_sun = glGetUniformLocation(s_rays.prog, "sun"); s_rays.u_k = glGetUniformLocation(s_rays.prog, "k");
    s_rays.u_col = glGetUniformLocation(s_rays.prog, "col");
    glGenVertexArrays(1, &s_rays.vao); glGenTextures(1, &s_rays.depth); glGenTextures(2, s_rays.tex); glGenFramebuffers(2, s_rays.fb);
    for (i = 0; i < 2; i++) {
        fx_gl_image(s_rays.tex[i], GL_RGBA8, FX_RAYS_W, FX_RAYS_H, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, s_rays.fb[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_rays.tex[i], 0);
    }
}

void tgfx_rays_mask(const float sun[2]) { s_rays.sun[0] = sun[0]; s_rays.sun[1] = sun[1]; }   /* here the depth is read at the draw */
void tgfx_rays_draw(const float color[3])
{
    static const float step[3] = { 1.0f / 27.0f, 3.0f / 27.0f, 9.0f / 27.0f };
    static const GLenum caps[4] = { GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_DEPTH_TEST };
    GLboolean on[4];
    GLint fb = 0, rfb = 0, at = 0, vao = 0, prog = 0, tex = 0, ovp[4], i;
    int vp[4], tw, th;
    tgfx_gl_ready();
    fx_gl_viewport(vp, &tw, &th);
    if (vp[2] <= 0 || vp[3] <= 0) return;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_VIEWPORT, ovp);
    for (i = 0; i < 4; i++) on[i] = glIsEnabled(caps[i]);
    glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (!s_rays.prog) ray_init();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) fb);
    if (s_rays.w != vp[2] || s_rays.h != vp[3]) {
        s_rays.w = vp[2]; s_rays.h = vp[3];
        fx_gl_image(s_rays.depth, GL_DEPTH_COMPONENT24, vp[2], vp[3], GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, s_rays.depth);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp[0], vp[1], vp[2], vp[3]);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(s_rays.prog); glBindVertexArray(s_rays.vao);
    glUniform1i(s_rays.u_map, 0);
    glUniform2f(s_rays.u_sun, 0.5f + 0.5f * s_rays.sun[0], 0.5f + 0.5f * s_rays.sun[1]);
    glViewport(0, 0, FX_RAYS_W, FX_RAYS_H);
    for (i = 0; i < 4; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, s_rays.fb[i & 1]);
        if (i) glBindTexture(GL_TEXTURE_2D, s_rays.tex[(i & 1) ^ 1]);
        glUniform1i(s_rays.u_mode, i ? 1 : 0);
        glUniform1f(s_rays.u_k, i ? 0.84f * step[i - 1] : (float) vp[2] / (float) vp[3]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) fb); glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) rfb);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glBindTexture(GL_TEXTURE_2D, s_rays.tex[1]);
    glUniform1i(s_rays.u_mode, 2); glUniform3fv(s_rays.u_col, 1, color);
    glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, (GLuint) tex); glActiveTexture((GLenum) at);
    glBindVertexArray((GLuint) vao); glUseProgram((GLuint) prog);
    glViewport(ovp[0], ovp[1], ovp[2], ovp[3]);
    for (i = 0; i < 4; i++) { if (on[i]) glEnable(caps[i]); else glDisable(caps[i]); }
    tgfx_gl_material_changed();      /* the blend function changed: the next draw binds its material again */
}
