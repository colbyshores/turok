/* fx_c3d.h -- what the effects' draw parts for the PICA (effects/c3d/) and the native backend (tgfx_c3d.c) give each other.
 *
 * A draw of an effect is staged: its vertex rows and its textures go into a record of the frame, and the draw keeps the record's number. At the
 * replay the backend applies the draw's plan, then the effect its record. The combiner plans are the backend's (c3d/05_combiner_plan.inc). */
#ifndef FX_C3D_H
#define FX_C3D_H
#include <string.h>
#include <3ds.h>
#include <citro3d.h>
#include "../fx_draw.h"
#include "gfx_citro3d.h"     /* the scene copy, the mirror image, the outlines */
#include "tgfx_c3d.h"

/* ============================ the backend (c3d/12_fx.inc, 08_draw.inc, 09_retained_material.inc) ============================ */
#define C3D_FX_ROWS 9        /* the vertex program's fx block (tgfx_native.v.pica) */
typedef float C3dFxRows[C3D_FX_ROWS][4];
/* The programs that read it: the sky in the water, the heat warp, the ground's shells (and a world piece), the water's overlay with the mirror
 * image or the sky alone, with the baked map, and the wobble under it. */
enum { C3D_FX_NONE, C3D_FX_SKY, C3D_FX_HEAT, C3D_FX_SHELLS, C3D_FX_MIRROR, C3D_FX_CUBE, C3D_FX_WOBBLE };
void c3d_fx_upload(int program, const float fx[C3D_FX_ROWS][4]);
void c3d_fx_bind0(const void *tex);                              /* a render image instead of the material's own texture */
void c3d_fx_bind1(const void *tex, GPU_TEXTURE_WRAP_PARAM wrap); /* linear; a small white one takes its place after the run */
void c3d_fx_unit1_used(void);                                    /* ... likewise for one the material bound itself */
void c3d_fx_bind2(const void *tex);                              /* clamped, linear */
void c3d_fx_stencil_on(int bit, int over);
void c3d_fx_stencil_off(void);
void c3d_fx_alpha_ref(int ref);
/* The rows that map the screen onto the scene copy, and the viewport's size on the panel (`lines` of 240, `columns` of 400). */
void c3d_fx_screen_rows(float s[4], float t[4], float *lines, float *columns);
int  tgfx_c3d_tex_gpu(TGfxTex h, const void **tex, float *us, float *vs);   /* a texture's C3D_Tex and the used share of its size; 0 = no image */
void c3d_tex_hold(TGfxTex h);                                    /* a queued draw names it: resident until the frame is drawn */
/* The draw packets of the draw being replayed: one whole, then more that differ in the first triangle and the count. */
void c3d_native_draw_one(uint32_t first, uint32_t count);
void c3d_native_draw_again(uint32_t first, uint32_t count);
void c3d_native_draw_slow(uint32_t first, uint32_t count);       /* through citro3d, with what it has pending */
int  c3d_fx_next_shell(const float row[4], int ref);             /* row 6 and the alpha reference between two packets; 0 = _slow from here on */
void c3d_fx_last_shell(int ref);                                 /* the reference citro3d's record says, put back */

/* ============================ the effects ============================
 * _stage: the draw's record, -1 = it cannot be drawn. _ready: this eye has the images it reads. */
void     c3d_fx_water_reset(void);                               /* a new frame */
int      c3d_fx_water_admit(void);                               /* a water draw can take the sky now */
int      c3d_fx_water_stage(uint32_t shade);                     /* the draw's own shade (ABGR), a constant of its plan (C3D_S_WLIT) */
uint32_t c3d_fx_water_shade(int i);
void     c3d_fx_water_apply(int i);
int      c3d_fx_wrefl_stage(const TGfxMaterial *m);              /* the overlay */
int      c3d_fx_wrefl_ready(int i);
void     c3d_fx_wrefl_apply(int i, const C3D_Mtx *tf);
void     c3d_fx_heat_reset(void);
int      c3d_fx_heat_stage(void);
void     c3d_fx_heat_apply(int i);
void     c3d_fx_grass_reset(void);
int      c3d_fx_grass_stage(const TGfxMaterial *m);
void     c3d_fx_grass_apply(int i);
extern int g_c3d_fx_shells;                                      /* a grass draw is applied: its packets are the effect's to make */
void     c3d_fx_grass_draws(uint32_t first);                     /* `first` = where its mesh starts */
void     c3d_fx_light_reset(void);
int      c3d_fx_light_stage(void);
int      c3d_fx_light_ready(int i);
void     c3d_fx_light_apply(int i);

#endif /* FX_C3D_H */
