/* turok_env.h -- the environment switches the port reads, behind one table.
 *
 * The table is read once, on the first turokEnv() call. turokEnv() returns the variable's value or
 * NULL when it is unset; an empty value is returned as "". On 3DS no variable is ever set, so every
 * lookup returns NULL. */
#ifndef TUROK_ENV_H
#define TUROK_ENV_H

typedef enum TurokEnvId {
    TENV_TEX_CENSUS,            /* TUROK_TEX_CENSUS: log every texture create with a content sum */
    TENV_NATIVE_MESHLOG,        /* TUROK_NATIVE_MESHLOG: mesh indices to log per draw ("-1" = all) */
    TENV_NATIVE_MESHLOG_FRAME,  /* TUROK_NATIVE_MESHLOG_FRAME: restrict MESHLOG to one native frame */
    TENV_NATIVE_IDBUF,          /* TUROK_NATIVE_IDBUF: paint each native draw with its mesh handle */
    TENV_NATIVE_WATCH,          /* TUROK_NATIVE_WATCH: "x,y" pixel to trace */
    TENV_NATIVE_WATCH_FRAME,    /* TUROK_NATIVE_WATCH_FRAME: frame the watch fires on */
    TENV_NATIVE_WATCH_SIZE,     /* TUROK_NATIVE_WATCH_SIZE: "WxH" capture size of the watch */
    TENV_NATIVE_WATCH_ALL,      /* TUROK_NATIVE_WATCH_ALL: cover-probe every mesh */
    TENV_NATIVE_SKIPMESH,       /* TUROK_NATIVE_SKIPMESH: mesh handles to skip */
    TENV_NATIVE_ONLYMESH,       /* TUROK_NATIVE_ONLYMESH: draw only these mesh handles */
    TENV_NATIVE_DYNLOG,         /* TUROK_NATIVE_DYNLOG: log dynamic draws */
    TENV_NATIVE_DYNFRAME,       /* TUROK_NATIVE_DYNFRAME: "N" or "N-": frame gate of DYNLOG */
    TENV_AUDIO_LOCKSTEP,        /* TUROK_AUDIO_LOCKSTEP: PC: N synth frames per presented frame, no audio thread */
    TENV_VOICEPACK,             /* TUROK_VOICEPACK: path of the voice pack (PC; 3DS uses romfs/sdmc) */
    TENV_WAVEDUMP,              /* TUROK_WAVEDUMP: directory to dump decoded voice waves into */
    TENV_DRAWSTATS,             /* TUROK_DRAWSTATS: one [drawstats] line per replayed frame */
    TENV_STAGEHASH,             /* TUROK_STAGEHASH: one [stagehash] line per replayed frame (host) */
    TENV_NATIVE_RANGE,          /* TUROK_NATIVE_RANGE: "a,b" replays only staged records [a,b) */
    TENV_SELFTEST,              /* TUROK_SELFTEST: comma list of renderer self-tests to run: clip,frame,owner */
    TENV_P1VERIFY,              /* TUROK_P1VERIFY: re-run the in-stage cull test and report any disagreement
                                 * with the hoisted one (item 1, docs/merge-evidence/p1-hoisted-cull.md) */
    TENV_TEXDUMP,               /* TUROK_TEXDUMP: directory to write every decoded texture into */
    TENV_TEXDUMP_RAW,           /* TUROK_TEXDUMP_RAW: with TEXDUMP, also write each texture's raw inputs */
    TENV_CAPTURE_FRAME,         /* TUROK_CAPTURE_FRAME: N = save render frame N as a PNG, then exit */
    TENV_CAPTURE_PATH,          /* TUROK_CAPTURE_PATH: the CAPTURE_FRAME PNG path (default turok_frame.png) */
    TENV_CAPTURE_ALL,           /* TUROK_CAPTURE_ALL: directory to save every render frame into */
    TENV_BANNER_DUMP,           /* TUROK_BANNER_DUMP: directory for the HOME banner scene dump (banner/) */
    TENV_SFXLOG,                /* TUROK_SFXLOG: 1 = log every sound trigger (banner/) */
    TENV_SFX_ONLY,              /* TUROK_SFX_ONLY: sound id: only that sound plays (banner/) */
    TENV_SFX_FORCE,             /* TUROK_SFX_FORCE: sound id played in place of any trigger (banner/) */
    TENV_FAR_SPLIT,             /* TUROK_FAR_SPLIT: 1 = the 3DS far-clip split policy on the PC host */
    TENV_MAP_BOTTOM,            /* TUROK_MAP_BOTTOM: 1 = the 3DS bottom-screen map path on the PC host (drawn nowhere) */
    TENV_MAP_TOUCH,             /* TUROK_MAP_TOUCH: "frame:x,y,down;..." touch samples for the bottom map (host) */
    TENV_STATEHASH,             /* TUROK_STATEHASH: >0 = a [statehash] line per logic tick (dettick_ab) */
    TENV_DEATHTEST,             /* TUROK_DEATHTEST: seed[,kind[,trials]]: the death-flow oracle */
    TENV_FARVIS_CENSUS,         /* TUROK_FARVIS_CENSUS: 1 = a [farvis] line per present: what in the visual frustum drew */
    TENV_FARVIS_PATH,           /* TUROK_FARVIS_PATH: "x0,y0,z0,x1,y1,z1,yaw,pitch,f0,f1": the render camera's path */
    TENV_GRASS_BAKE,            /* TUROK_GRASS_BAKE: the ground-detail bake: tour the level, write its GRB2 file here, exit (dev host) */
    TENV_FXW_BAKE,              /* TUROK_FXW_BAKE: the water cube bake's capture dump path (tools/water_cube_bake.py) */
    TENV_FXW_BAKE_FRAME,        /* TUROK_FXW_BAKE_FRAME: the render frame the bake capture is taken at */
    TENV_FXW_REGIONS,           /* TUROK_FXW_REGIONS: write the level's water regions to this path (the cube bake's census) */
    TENV_FXW_CENSUS,            /* TUROK_FXW_CENSUS: log every water group mesh built (sections, triangles, vertices) */
    TENV_WARP,                  /* TUROK_WARP: start in this level (0, 1000, ... 8000) instead of the legal screen */
    TENV_HUD,                   /* TUROK_HUD: 0 = draw no HUD */
    TENV_MUSIC,                 /* TUROK_MUSIC: 0 = no music (PC) */
    TENV_SAVE,                  /* TUROK_SAVE: path of the quick save file (PC, default turok_save.bin) */
    TENV_QA_YAW,                /* TUROK_QA_YAW, TUROK_QA_PITCH: radians, turn the drawn camera (qa_dev.c) */
    TENV_QA_PITCH,
    TENV_QA_SUN,                /* TUROK_QA_SUN: 1 = the player always stands in the sun */
    TENV_QA_TINT,               /* TUROK_QA_TINT: "r,g,b,a": a full screen tint */
    TENV_FXFORCE,               /* TUROK_FXFORCE: 1..7: one object effect (FXMODE_*) on every section */
    TENV_COUNT
} TurokEnvId;

const char *turokEnv(TurokEnvId id);

/* 1 when `name` is one of the comma-separated words of the variable's value, else 0. */
int turokEnvHasWord(TurokEnvId id, const char *name);

#endif
