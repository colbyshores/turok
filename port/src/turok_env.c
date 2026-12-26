/* turok_env.c -- the table of environment switches (see turok_env.h). The 3DS has no
 * environment, so there turokEnv() is a stub that always returns NULL. */
#include "turok_env.h"

#if !defined(PLATFORM_3DS)

#include <stdlib.h>
#include <string.h>

static const char *const s_names[TENV_COUNT] = {
    [TENV_TEX_CENSUS]           = "TUROK_TEX_CENSUS",
    [TENV_NATIVE_MESHLOG]       = "TUROK_NATIVE_MESHLOG",
    [TENV_NATIVE_MESHLOG_FRAME] = "TUROK_NATIVE_MESHLOG_FRAME",
    [TENV_NATIVE_IDBUF]         = "TUROK_NATIVE_IDBUF",
    [TENV_NATIVE_WATCH]         = "TUROK_NATIVE_WATCH",
    [TENV_NATIVE_WATCH_FRAME]   = "TUROK_NATIVE_WATCH_FRAME",
    [TENV_NATIVE_WATCH_SIZE]    = "TUROK_NATIVE_WATCH_SIZE",
    [TENV_NATIVE_WATCH_ALL]     = "TUROK_NATIVE_WATCH_ALL",
    [TENV_NATIVE_SKIPMESH]      = "TUROK_NATIVE_SKIPMESH",
    [TENV_NATIVE_ONLYMESH]      = "TUROK_NATIVE_ONLYMESH",
    [TENV_NATIVE_DYNLOG]        = "TUROK_NATIVE_DYNLOG",
    [TENV_NATIVE_DYNFRAME]      = "TUROK_NATIVE_DYNFRAME",
    [TENV_AUDIO_LOCKSTEP]     = "TUROK_AUDIO_LOCKSTEP",
    [TENV_VOICEPACK]          = "TUROK_VOICEPACK",
    [TENV_WAVEDUMP]           = "TUROK_WAVEDUMP",
    [TENV_DRAWSTATS]          = "TUROK_DRAWSTATS",
    [TENV_STAGEHASH]          = "TUROK_STAGEHASH",
    [TENV_NATIVE_RANGE]       = "TUROK_NATIVE_RANGE",
    [TENV_SELFTEST]           = "TUROK_SELFTEST",
    [TENV_P1VERIFY]           = "TUROK_P1VERIFY",
    [TENV_TEXDUMP]            = "TUROK_TEXDUMP",
    [TENV_TEXDUMP_RAW]        = "TUROK_TEXDUMP_RAW",
    [TENV_CAPTURE_FRAME]      = "TUROK_CAPTURE_FRAME",
    [TENV_CAPTURE_PATH]       = "TUROK_CAPTURE_PATH",
    [TENV_CAPTURE_ALL]        = "TUROK_CAPTURE_ALL",
    [TENV_BANNER_DUMP]        = "TUROK_BANNER_DUMP",
    [TENV_SFXLOG]             = "TUROK_SFXLOG",
    [TENV_SFX_ONLY]           = "TUROK_SFX_ONLY",
    [TENV_SFX_FORCE]          = "TUROK_SFX_FORCE",
    [TENV_FAR_SPLIT]          = "TUROK_FAR_SPLIT",
    [TENV_MAP_BOTTOM]         = "TUROK_MAP_BOTTOM",
    [TENV_MAP_TOUCH]          = "TUROK_MAP_TOUCH",
    [TENV_STATEHASH]          = "TUROK_STATEHASH",
    [TENV_DEATHTEST]          = "TUROK_DEATHTEST",
    [TENV_FARVIS_CENSUS]      = "TUROK_FARVIS_CENSUS",
    [TENV_FARVIS_PATH]        = "TUROK_FARVIS_PATH",
    [TENV_GRASS_BAKE]         = "TUROK_GRASS_BAKE",
    [TENV_FXW_BAKE]           = "TUROK_FXW_BAKE",
    [TENV_FXW_BAKE_FRAME]     = "TUROK_FXW_BAKE_FRAME",
    [TENV_FXW_REGIONS]        = "TUROK_FXW_REGIONS",
    [TENV_FXW_CENSUS]         = "TUROK_FXW_CENSUS",
    [TENV_WARP]               = "TUROK_WARP",
    [TENV_HUD]                = "TUROK_HUD",
    [TENV_MUSIC]              = "TUROK_MUSIC",
    [TENV_SAVE]               = "TUROK_SAVE",
    [TENV_QA_YAW]             = "TUROK_QA_YAW",
    [TENV_QA_PITCH]           = "TUROK_QA_PITCH",
    [TENV_QA_SUN]             = "TUROK_QA_SUN",
    [TENV_QA_TINT]            = "TUROK_QA_TINT",
    [TENV_FXFORCE]            = "TUROK_FXFORCE",
};

static const char *s_value[TENV_COUNT];
static int s_loaded;

const char *turokEnv(TurokEnvId id)
{
    if (!s_loaded) {
        for (int i = 0; i < TENV_COUNT; i++) s_value[i] = getenv(s_names[i]);
        s_loaded = 1;
    }
    return ((unsigned) id < TENV_COUNT) ? s_value[id] : NULL;
}

int turokEnvHasWord(TurokEnvId id, const char *name)
{
    const char *p = turokEnv(id);
    size_t n = strlen(name);
    while (p && *p) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t) (e - p) : strlen(p);
        if (len == n && strncmp(p, name, n) == 0) return 1;
        p = e ? e + 1 : NULL;
    }
    return 0;
}

#else
/* No environment on the 3DS: every switch reads as unset, with no libc getenv walk. */
const char *turokEnv(TurokEnvId id)
{
    (void) id;
    return (const char *) 0;
}

int turokEnvHasWord(TurokEnvId id, const char *name)
{
    (void) id; (void) name;
    return 0;
}
#endif
