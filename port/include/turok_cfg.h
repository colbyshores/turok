/* turok_cfg.h -- the settings the engine reads (config.c has the whole table and what each value means). */
#ifndef TUROK_CFG_H
#define TUROK_CFG_H

#ifdef __cplusplus
extern "C" {
#endif

/* picture */
extern float g_cfg_drawdist;			/* draw distance, 1 = the original's */
float turok_drawdist_sanitize(float v);
float turok_drawdist_max(void);
extern float g_cfg_nearclip;
extern int   g_cfg_fog, g_cfg_widescreen, g_cfg_antialias, g_cfg_framecap30;
extern float g_cfg_stereo_strength;		/* 3DS */
extern int   g_cfg_stereo_deep;
void turok3dsRefreshStereo(void);		/* after a change of the two */

/* screen */
extern int   g_cfg_crosshair, g_cfg_hud_bottom, g_cfg_map_style, g_cfg_map_zoom;

/* actors */
extern int   g_cfg_actor_skin;
extern float g_cfg_model_lod_close, g_cfg_model_lod_mid;	/* least height on screen, as a share of its height */
extern int   g_cfg_model_lod_max;		/* actors at the close level at once */

/* controls */
extern int   g_cfg_swap_sticks, g_cfg_recenter_look, g_cfg_invert_look;
extern int   g_cfg_touch_aim, g_cfg_touch_sensitivity, g_cfg_gyro_aim, g_cfg_gyro_sensitivity;	/* 3DS */

/* sound */
extern int   g_cfg_audio_3ds, g_cfg_music;

/* developer keys */
extern int   g_cfg_debug, g_cfg_warp;
extern int   g_cfg_qa_weapon, g_cfg_qa_pos;		/* qa_dev.c */
extern float g_cfg_qa_pos_x, g_cfg_qa_pos_z, g_cfg_qa_pos_yaw;

void turokConfigSave(void);

#ifdef __cplusplus
}
#endif
#endif
