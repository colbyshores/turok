/* tgfx_c3d.h -- what the native 3DS backend (port/src/tgfx_c3d.c) offers the renderer that replays its draws
 * (port/fast3d/gfx_citro3d.cpp). The way back is gfx_citro3d.h. */
#ifndef TGFX_C3D_H
#define TGFX_C3D_H

#include <citro3d.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the frame */
void tgfx_c3d_native_frame_reset(void);          /* drop the frame's material records */
void tgfx_c3d_retire_drain(void);                /* free what the GPU no longer reads */

/* one draw of the queue */
int  tgfx_c3d_apply_native_draw(int matIdx, const float *mp, const void *tfm);   /* 0 = do not draw (a texture has no image) */
void tgfx_c3d_native_draw_2d(int on);            /* the next draw is a 2-D one: no half-texel bias; the apply clears it */
void tgfx_c3d_native_draw_arrays(uint32_t first, uint32_t count);

/* one list of draws */
int  tgfx_c3d_native_list_begin(void);           /* drop every shadow and select the native program */
void tgfx_c3d_native_eye(float dz, float dw);    /* the shader's shift of this eye */
void tgfx_c3d_native_squeeze(int on, float a, float b);   /* the next draws' z' is a z' + b w: undo it in fog and depth */
void tgfx_c3d_mirror_pass(int on);               /* the draws that follow go into the water's mirror image */
void tgfx_c3d_stencil_off(void);                 /* no flame's or shadow's stencil test on a draw of gfx_citro3d.cpp's own */
void tgfx_mat_invalidate_stencil(void);          /* the stencil state was written behind the backend's back */

C3D_Tex *tgfx_c3d_white_tex(void);
void tgfx_c3d_set_screen(int screen);

#ifdef __cplusplus
}
#endif

#endif /* TGFX_C3D_H */
