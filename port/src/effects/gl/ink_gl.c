/* ink_gl.c -- the "pen and ink" cheat in OpenGL.
 *
 * The N64 filled the screen with white in the RDP's "visualize coverage" mode: a pixel became as white as the last surface
 * drawn there had covered it, from 1/8 to all. Inside a surface that is white; along its outline, and along the holes of a
 * cut-out texture, it is dark: a line drawing. Here the depth buffer tells how much of a pixel of the N64's size the nearest
 * surface covers: eight samples round it, each on the plane the middle lies in or off it. */
#include "fx_gl.h"

static struct {
    GLuint prog, vao, depth;
    GLint  u_size, u_over;
    int    w, h;                 /* the depth copy's size */
} s_ink;

static GLuint ink_shader(GLenum kind, const char *src)
{
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    return s;
}

static void ink_init(void)
{
    s_ink.prog = glCreateProgram();
    glAttachShader(s_ink.prog, ink_shader(GL_VERTEX_SHADER,
        "#version 330 core\n"
        "out vec2 uv;\n"
        "void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n"));
    glAttachShader(s_ink.prog, ink_shader(GL_FRAGMENT_SHADER,
        "#version 330 core\n"
        "uniform sampler2D map; uniform vec2 size; uniform bool over;\n"      /* size: half an N64 pixel */
        "in vec2 uv; out vec4 o;\n"
        "float at(float x, float y) { return 1.0 - texture(map, uv + vec2(x, y) * size).r; }\n"  /* 1 / distance, scaled */
        "float slope(float a, float m, float b) { return abs(b - m) < abs(m - a) ? b - m : m - a; }\n"
        "void main() {\n"
        "  float m = at(0.0, 0.0), l = at(-1.0, 0.0), r = at(1.0, 0.0), d = at(0.0, -1.0), u = at(0.0, 1.0);\n"
        "  float gx = slope(l, m, r), gy = slope(d, m, u), off = 0.0, near = m;\n"
        "  for (int i = 0; i < 9; i++) {\n"
        "    if (i == 4) continue;\n"
        "    float x = float(i % 3 - 1), y = float(i / 3 - 1), s = at(x, y), plane = m + gx * x + gy * y;\n"
        "    if (abs(s - plane) > 0.04 * max(s, plane) + 1e-6) off += s > plane ? 1.0 : 1.0 / 256.0;\n"
        "    near = max(near, s);\n"
        "  }\n"
        "  if (over && near <= 0.0) discard;\n"                               /* the depth was cleared: not the weapon */
        "  float nearer = floor(off), farther = fract(off) * 256.0;\n"
        "  if (over && m <= 0.0 && nearer == 0.0) discard;\n"
        /* the middle lies beside a nearer surface that covers `nearer` of the eight, or on one that covers all but `farther` */
        "  float cover = nearer > 0.0 ? nearer / 8.0 : 1.0 - farther / 8.0;\n"
        "  o = vec4(vec3(max(cover, 0.125)), 1.0);\n"
        "}\n"));
    glLinkProgram(s_ink.prog);
    s_ink.u_size = glGetUniformLocation(s_ink.prog, "size");
    s_ink.u_over = glGetUniformLocation(s_ink.prog, "over");
    glGenVertexArrays(1, &s_ink.vao); glGenTextures(1, &s_ink.depth);
}

/* over: only what was drawn since the depth was cleared (the weapon), over the drawing that is there. */
void tgfx_ink_draw(int over)
{
    static const GLenum caps[4] = { GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_DEPTH_TEST };
    GLboolean on[4];
    GLint fb = 0, rfb = 0, at = 0, vao = 0, prog = 0, tex = 0, ovp[4], i;
    int vp[4], tw, th;

    tgfx_gl_ready();
    fx_gl_viewport(vp, &tw, &th);
    if (vp[2] <= 0 || vp[3] <= 0) return;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &at); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao); glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_VIEWPORT, ovp);
    for (i = 0; i < 4; i++) on[i] = glIsEnabled(caps[i]);
    glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (!s_ink.prog) ink_init();

    if (s_ink.w != vp[2] || s_ink.h != vp[3]) {
        s_ink.w = vp[2]; s_ink.h = vp[3];
        fx_gl_image(s_ink.depth, GL_DEPTH_COMPONENT24, vp[2], vp[3], GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, s_ink.depth);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) fb);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp[0], vp[1], vp[2], vp[3]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) rfb);

    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glUseProgram(s_ink.prog); glBindVertexArray(s_ink.vao);
    glUniform2f(s_ink.u_size, 0.5f * (float) vp[3] / (float) vp[2] / TGFX_SCREEN_HT, 0.5f / TGFX_SCREEN_HT);
    glUniform1i(s_ink.u_over, over);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindTexture(GL_TEXTURE_2D, (GLuint) tex); glActiveTexture((GLenum) at);
    glBindVertexArray((GLuint) vao); glUseProgram((GLuint) prog);
    glViewport(ovp[0], ovp[1], ovp[2], ovp[3]);
    for (i = 0; i < 4; i++) { if (on[i]) glEnable(caps[i]); else glDisable(caps[i]); }
    tgfx_gl_material_changed();
}
