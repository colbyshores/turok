#ifndef _IN_INPUT_H
#define _IN_INPUT_H

#ifdef __cplusplus
extern "C" {
#endif

/* The pad: the window backend (gfx_sdl2.cpp, input_3ds.c) pushes its mapped state here and the libultra shim
 * (os_shim.c) reads it. No libultra type in this header, so C++ and libctru files can take it. */

/* The N64 controller's button bits (PR/os_cont.h, which a C++ or libctru file cannot include). */
#define N64_A     0x8000u
#define N64_B     0x4000u
#define N64_Z     0x2000u
#define N64_START 0x1000u
#define N64_DU    0x0800u
#define N64_DD    0x0400u
#define N64_DL    0x0200u
#define N64_DR    0x0100u
#define N64_L     0x0020u
#define N64_R     0x0010u
#define N64_CU    0x0008u
#define N64_CD    0x0004u
#define N64_CL    0x0002u
#define N64_CR    0x0001u

/* Fill controller `idx`'s pad: an OSContPad. Returns 0. */
int  inputReadController(int idx, void *npad);

/* The backend's side: the current state of controller 0. */
void inputSetState(unsigned short button, signed char stick_x, signed char stick_y);

/* What the backends hand to the game beside the pad; each is explained at its definition in port/src/input.c. */
extern int   g_turok_walk_mode, g_turok_walk_toggled;
void         turokWalkToggle(void);
extern float g_look_yaw, g_look_pitch, g_look_yaw_rate, g_look_pitch_rate, g_turok_look_sens;
extern float g_turok_forward, g_turok_strafe;
extern int   g_weapon_cycle, g_ammo_toggle;
extern int   g_turok_menu_cancel, g_turok_quit_requested;
#if !defined(PLATFORM_3DS)
extern int   g_quicksave_req, g_quickload_req;
#endif
#ifdef PLATFORM_3DS
void         input3dsScan(void);                 /* input_3ds.c: once per frame */
#endif

#ifdef __cplusplus
}
#endif

#endif
