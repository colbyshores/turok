/* turok_frame.h -- the clock of the frame: what the port and the engine tell each other on every frame. The input
 * levels are in input.h. */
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
/* What is left of the N64's scheduler: draws what the game staged, shows it, then sends the game's queue `done`
 * (OSMesg) and the message of a retrace. */
struct OSMesgQueue_s;
void  scSendCommand(struct OSMesgQueue_s *msgQ, void *done);
int   turokGfxRenderFrame(void);			/* presents so far */
extern volatile const char *g_turok_phase;	/* what the main thread is doing, for the report of a freeze */
extern float         g_turok_aspect;		/* width / height of the picture */

#ifdef __cplusplus
}
#endif
#endif
