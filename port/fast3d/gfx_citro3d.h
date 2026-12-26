#ifndef GFX_CITRO3D_H
#define GFX_CITRO3D_H

#include "gfx_rendering_api.h"

#ifdef __cplusplus
extern "C" {
#endif

extern struct GfxRenderingAPI gfx_citro3d_api;

/* What the native backend (port/src/tgfx_c3d.c) asks of the renderer that queues and replays its draws. */

/* One draw into the queue. `flags`: TGFX3DS_NATF_*; `vf`: TGFX3DS_VF_*; `matIdx`: the material retained for it.
 * _retained: the vertices stand in the linear heap already, from index `first` on. 0 = the queue is full. */
int  gfx_citro3d_native_queue(const void *v, int vf, int nverts, const float *mp, uint32_t color, uint32_t flags,
                              int vpX, int vpY, int vpW, int vpH, const int *sc, int matIdx);
int  gfx_citro3d_native_queue_retained(uint32_t first, int nverts, const float *mp, uint32_t color, uint32_t flags,
                              int vpX, int vpY, int vpW, int vpH, const int *sc, int matIdx);
uint32_t    gfx_citro3d_native_last_first(void);         /* the first vertex of the span the last queued draw reads */
uint32_t    gfx_citro3d_lin_first(const void *p);        /* linear heap pointer -> TGFX3DS_VF_MESH index, 0xFFFFFFFF = none */
const void *gfx_citro3d_lin_ptr(uint32_t first);         /* ... and back */

/* the frame's own steps, recorded in the order they are called */
void gfx_citro3d_native_frame_clear_color(uint32_t rgba8);
void gfx_citro3d_native_depth_clear(void);
void gfx_citro3d_native_scene_copy(int row0, int row1);
void gfx_citro3d_native_sun_probe(const float (*ndc)[2], int n);
int  gfx_citro3d_sun_probe_take(uint32_t *mask);

/* images of the running frame (C3D_Tex), NULL = none */
const void *gfx_citro3d_scene_copy_tex(void);            /* the copy this eye took */
const void *gfx_citro3d_mirror_tex(void);                /* the water's mirror image */
const void *gfx_citro3d_sil_tex(int i);                  /* the outline of shaped shadow i */

/* the bottom screen */
void gfx_citro3d_set_bottom_recording(int on);
int  gfx_citro3d_bottom_keep(void);
int  gfx_citro3d_bottom_lit(void);
void gfx_citro3d_bottom_lost(void);

/* the window's side (gfx_3ds.c) and the rest */
int  gfx_citro3d_in_frame(void);
void gfx_citro3d_top_targets_lost(void);                 /* the top targets were made again */
int  gfx_citro3d_eye_shear(float *dz, float *dw, int gun);   /* the right eye's shear; 0 = mono */
void turok3dsRefreshStereo(void);                        /* the stereo settings changed ... */
void turok3dsLatchStereoCfg(void);                       /* ... and are taken over, once per frame */
unsigned char *gfx_citro3d_frame_output(unsigned short *w, unsigned short *h);

#ifdef __cplusplus
}
#endif

#endif
