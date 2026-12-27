/* water_cube_gl.c -- the water's baked surroundings in OpenGL, and the picture they are baked from. */
#include <stdio.h>
#include <stdlib.h>
#include "fx_gl.h"

static struct { GLint u_map, u_box, u_cap, u_lid, u_clear; } s_cube;

void fx_gl_cube_init(GLuint p)
{
    s_cube.u_map   = glGetUniformLocation(p, "u_fxmap");
    s_cube.u_box   = glGetUniformLocation(p, "u_fxbox");
    s_cube.u_cap   = glGetUniformLocation(p, "u_fxcap");
    s_cube.u_lid   = glGetUniformLocation(p, "u_fxlid");
    s_cube.u_clear = glGetUniformLocation(p, "u_fxclear");
}

void fx_gl_cube_use(const TurokFxWaterCube *q)
{
    const int on = q && tgfx_gl_tex_live(q->map);
    if (on) {
        tgfx_gl_tex_bind(FX_GL_WMAP_UNIT, q->map, GL_CLAMP_TO_EDGE);
        glUniform1i(s_cube.u_map, FX_GL_WMAP_UNIT);
        glUniform4fv(s_cube.u_box, 1, q->box);
        glUniform2fv(s_cube.u_lid, 1, q->lid);
        glUniform2fv(s_cube.u_clear, 1, q->clear);
    }
    glUniform4f(s_cube.u_cap, q ? q->cap[0] : 0.0f, q ? q->cap[1] : 0.0f, q ? q->cap[2] : 0.0f, on ? 1.0f : 0.0f);
}

/* Build time (water_bake.c): the picture, its depth and the world projection. */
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
