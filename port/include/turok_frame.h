/* turok_frame.h -- the clock of the frame and the input levels: what the port and the engine tell each other on
 * every frame. */
#ifndef TUROK_FRAME_H
#define TUROK_FRAME_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 on a frame that advances the game, 0 on one that only draws (more presents than logic ticks). Everything
 * that changes game state asks it: input, AI, animation, events, particles, random numbers. One value for the
 * whole frame (os_shim.c), so the game plays the same at any frame rate. */
extern int           g_turok_logic_tick;
void  turok_logic_tick_begin_frame(void);
void  turok_force_logic_tick(void);			/* the next frame is a logic frame */
int   turok_tick_step_fields(void);			/* fields in one logic tick, 0 with real steps */
extern unsigned long g_turok_step_fields;	/* fields the engine stepped in this frame */
float turok_render_alpha(void);				/* how far this frame lies between the last two ticks, 0..1 */
extern float         g_turok_anim_step;		/* the last logic step's frame_increment */
extern int           g_turok_tex_anim_frame;	/* logic ticks so far: the clock of the animated textures */
int   turokGfxRenderFrame(void);			/* presents so far */

/* input (input.c, input_3ds.c, gfx_sdl2.cpp) */
extern float g_turok_forward, g_turok_strafe;	/* the move stick, -1..1 */
extern float g_turok_look_sens;				/* the look slider, 1 = default */
extern int   g_turok_walk_mode, g_turok_walk_toggled;
extern int   g_turok_menu_cancel;			/* B pressed in a menu */
extern int   g_turok_quit_requested;		/* the player chose to quit */
extern float g_turok_aspect;				/* width / height of the picture */

#ifdef __cplusplus
}
#endif
#endif
