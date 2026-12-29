/* turok_config.h -- the settings of turok.cfg and turok.dev.cfg, and what config.c offers beside them. What each
 * setting means stands with its definition in port/src/config.c; the key binds are in turok_binds.h and
 * turok_padbinds.h. No includes, so the game tree and libctru files can take it. */
#ifndef TUROK_CONFIG_H
#define TUROK_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* the picture */
extern int   g_cfg_win_w, g_cfg_win_h, g_cfg_fullscreen;
extern int   g_cfg_widescreen, g_cfg_antialias, g_cfg_framecap30;
extern int   g_cfg_wide;                  /* 3DS: the 800px wide top-screen mode, switched by the 3D slider (issue #8) */
extern float g_cfg_drawdist, g_cfg_nearclip;
extern int   g_cfg_fog, g_cfg_hdtex, g_cfg_perf_readout;
extern int   g_cfg_actor_skin, g_cfg_new_models;
extern float g_cfg_model_lod_close, g_cfg_model_lod_mid;
extern int   g_cfg_model_lod_max;
extern float g_cfg_stereo_strength;
extern int   g_cfg_stereo_deep;
void  turok3dsRefreshStereo(void);       /* 3DS: after a change of the two */
extern int   g_cfg_fx_water, g_cfg_fx_water_warp, g_cfg_fx_glow, g_cfg_fx_lights, g_cfg_fx_rays;
extern int   g_cfg_fx_shadows, g_cfg_fx_sunlight, g_cfg_fx_heat, g_cfg_fx_grass;

/* what stands on the screens */
extern int   g_cfg_music_volume, g_cfg_sfx_volume, g_cfg_hud_opacity, g_cfg_look_sensitivity, g_cfg_move_sensitivity;
extern int   g_cfg_right_handed, g_cfg_blood, g_cfg_difficulty;
extern int   g_cfg_crosshair, g_cfg_hud_bottom, g_cfg_map_style, g_cfg_map_zoom, g_cfg_language;

/* the controls */
extern float g_cfg_mouse_sens;
extern int   g_cfg_mouse_invert, g_cfg_walk_default, g_cfg_gamepad;
extern int   g_cfg_swap_sticks, g_cfg_recenter_look, g_cfg_invert_look;
extern int   g_cfg_touch_aim, g_cfg_touch_sensitivity, g_cfg_gyro_aim, g_cfg_gyro_sensitivity;

/* the sound */
extern int   g_cfg_audio_3ds, g_cfg_music, g_cfg_audio_voices;

/* instruments and test levers (developer builds) */
extern int   g_cfg_debug, g_cfg_memlog, g_cfg_diagperf, g_cfg_audio_prof;
extern int   g_cfg_warp, g_cfg_fakeinput, g_cfg_capture_frame, g_cfg_gpuprobe;
extern int   g_cfg_fps, g_cfg_tick, g_cfg_realstep;
extern int   g_cfg_stagecull, g_cfg_sectcull;
extern int   g_cfg_force_slider;      /* 3DS dev: -1 = read the real 3D slider; 0 = force it DOWN (mono;
                                      * with `wide 1` the 800px single-eye target); 1 = force it UP (stereo) */
extern int   g_cfg_qa_weapon, g_cfg_qa_pos;
extern float g_cfg_qa_pos_x, g_cfg_qa_pos_z, g_cfg_qa_pos_yaw;

/* The PC window: what the options menu asks for (gfx_sdl2.cpp applies it), and the size a fullscreen picture is drawn at. */
extern int   g_turok_req_win_w, g_turok_req_win_h, g_turok_req_fullscreen, g_turok_req_dirty;
extern int   g_turok_internal_w, g_turok_internal_h;

void  turokConfigLoad(void);
void  turokConfigSave(void);
float turok_drawdist_max(void);
float turok_drawdist_sanitize(float v);
int   turok_far_split(void);             /* 1 = the draw distance slider moves the picture's far end only */
float turok_gameplay_drawdist(void);
int   turok_map_bottom(void);            /* 1 = the automap is drawn on the second screen */

#ifdef __cplusplus
}
#endif

#endif /* TUROK_CONFIG_H */
