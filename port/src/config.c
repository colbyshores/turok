/*
 * config.c -- settings persistence, shared by every platform.
 *
 * Two plain `key value` text files:
 *   turok.cfg      the player's settings and binds. The options menu rewrites it (turokConfigSave).
 *   turok.dev.cfg  developer and diagnostic keys. Read after turok.cfg, never written, absent on a
 *                  player's card.
 * The key table (s_keys) classifies every key as PLAYER or DEV; only PLAYER rows are saved.
 *
 * Path: PC = $TUROK_CFG or ./turok.cfg ; 3DS = sdmc:/3ds/turok/turok.cfg. The developer file is the same
 * path with `.cfg` replaced by `.dev.cfg`.
 */
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "turok_binds.h"             /* PC-only key/mouse bind table + capture seam (empty on 3DS/N64) */
#include "turok_padbinds.h"          /* 3DS+PC gamepad button-remap table + capture seam (empty on N64) */
#include "turok_hwinstr.h"           /* TUROK_HW_INSTRUMENTED (never the raw harness define) */
#include "turok_voice.h"             /* TUROK_VOICE_DEFAULT: the platform default of cfg audio_voices */
#ifdef PLATFORM_3DS
#include <3ds.h>                     /* APT_CheckNew3DS for the draw-distance ceiling */
#include <stdbool.h>
#endif

extern char *getenv(const char *);
extern int   atoi(const char *);
extern int   g_turok_walk_mode;      /* input.c — seeded from walk_default at load */

/* Live settings. Each has a row in s_keys below, which says whether it is a player key (saved to turok.cfg)
 * or a developer key (read from turok.dev.cfg, never saved). */
float g_cfg_mouse_sens   = 6.0f;     /* PC mouse-look sensitivity; env TUROK_MOUSE_SENS overrides */
int   g_cfg_mouse_invert = 0;        /* PC: 1 = invert mouse pitch; env TUROK_MOUSE_INVERT overrides */
int   g_cfg_walk_default = 0;        /* 0 = run, 1 = walk  */
int   g_cfg_win_w        = 1600;     /* PC window size, 16:9 for widescreen; env TUROK_WIN_W/H override */
int   g_cfg_win_h        = 900;
int   g_cfg_audio_3ds    = 1;        /* 3DS: 1 = ndspInit and play audio (retail hardware always has
                                      * dspfirm.cdc). 0 only for an emulator without the firmware, where
                                      * ndspInit hangs. PC ignores it (SDL sink). */
int   g_cfg_music        = 1;        /* 1 = music (CSP sequence player) on, 0 = off. */
int   g_cfg_warp         = -1;       /* warp-to-level id at boot (0, 1000..8000); -1 = legal-screen boot */
int   g_cfg_debug        = 0;        /* 1 = 3DS boot.log / svcOutputDebugString trace logging */
int   g_cfg_capture_frame = -1;      /* 3DS: render frame index at which turokGfxEndFrame writes a top-screen
                                      * PPM to sdmc:/3ds/turok/frame_capture.ppm; -1 = off. A frame-locked
                                      * capture pins both A/B arms to the same game state, which a wall-clock
                                      * screenshot cannot.
                                      * (vault: turok/findings/3ds6-frame-locked-device-capture) */
int   g_cfg_fakeinput    = 0;        /* QA: synthetic controller input on 3DS, the cfg twin of PC
                                      * TUROK_FAKEINPUT. The modes are those of inputReadController (input.c).
                                      * 0 = real HID. */
int   g_cfg_forcemap     = 0;        /* QA: 1 = hold the automap open so a capture has the map on screen.
                                      * The 3DS harness injects no HID, so this is the only way the device
                                      * arm stages the map. It forces the overlay only, never a rendering
                                      * detail. */
int   g_cfg_forcetint    = 0;        /* QA: force a full-screen tint every frame through
                                      * CEngineApp__RenderTint, the same display position a damage flash,
                                      * underwater or warp fade uses. The cfg twin of PC TUROK_QA_TINT, which
                                      * the 3DS cannot read. Value "r,g,b,a" (0..255; a == 0 = inert), parsed
                                      * into g_cfg_forcetint_rgba. */
unsigned char g_cfg_forcetint_rgba[4] = { 0, 0, 0, 0 };
int   g_cfg_fps          = 0;        /* present-rate cap (3DS); -1 = platform default (0 on 3DS = uncapped),
                                      * 0 = uncapped/vsync, 30/60 = locked caps. */
int   g_cfg_realstep     = -1;       /* N64 field accounting: 1 = feed the real elapsed vblank count of each
                                      * logic step into n_fields (what the N64 scheduler did), so
                                      * frame_increment grows when a frame runs long and the game keeps real
                                      * speed below 30 fps instead of running in slow motion. 0 = fixed
                                      * 2-field (1/30 s) step per logic tick. -1 = platform default (1 on 3DS,
                                      * 0 on PC, so host goldens stay frame-deterministic). */
int   g_cfg_tick         = 30;       /* logic tick rate (3DS); -1 = platform default (30 on 3DS), 0 = logic
                                      * every present, 30 = 30Hz logic + interp. The unlocked present rate
                                      * needs the 30Hz gate to keep game speed correct. */
int   g_cfg_renderstub   = 0;        /* 3DS: 1 = suppress all GPU work (vertex and texture upload, draws)
                                      * while the game logic keeps running. Profiling once with and once
                                      * without it measures the renderer's cost and the game-sim floor.
                                      * Forced back to 0 in a non-harness 3DS build so a stale cfg can never
                                      * black the screen in normal play.
                                      * (vault: turok/findings/3ds-render-stub-prof-instrument) */
int   g_cfg_diagperf     = 0;        /* 1 = log present-interval summaries to boot.log (test consoles). */
/* 3DS: 1 = the audio thread holds the synth lock only to build the frame (alAudioFrame) and releases it for
 * the mix (turokAudioMixer); 0 = the lock spans the whole audio frame, kept for A/B.
 * (vault: turok/findings/synth-lock-scope-was-the-3ds-frame-time-bottleneck) */
int   g_cfg_synth_unlock_mix = 1;
int   g_cfg_audio_voices = TUROK_VOICE_DEFAULT; /* 1 = the synthesizer drives voices from the DSP-ADPCM voice pack
                                      * (software backend on PC) instead of the Acmd mixer; needs the pack
                                      * (TUROK_VOICEPACK / voices.pak). */
int   g_cfg_audio_prof   = 0;        /* 3DS: 1 = per-opcode mix timing in the [audio] line. */
int   g_cfg_audio_core1_pct = 50;    /* Old 3DS: syscore share for the audio thread (APT_SetAppCpuTimeLimit,
                                      * clamped 5..80). Default raised 30 -> 50 (#30): at 30% the software mixer got 46-72% of its
                                      * audio frames out on time at warps 4002/8491 (138-142 underruns per 150 frames), 50% removed the
                                      * underruns (87-96% on time, 0 starved) with no change in main-thread frame time; 80% starves the OS
                                      * side (GPU bucket +6.7 ms, p99 +10 ms). With audio_voices 1 (voice pack, not the default) the same scenes ran 100% on time at 30%: see docs/perf. */
int   g_cfg_amix_selftest = 0;       /* 3DS: 1 = test the optimized mixer against the original, bit for bit,
                                      * at audio start; logs [amixtest]. */
int   g_cfg_selftest     = 0;        /* 3DS: 1 = run the renderer self-tests at boot (also run whenever
                                      * `debug 1`); implies `debug 1` so the results reach boot.log. */
int   g_cfg_nocensus     = 0;        /* No-op. Nothing reads it; the variable and the `nocensus` key stay
                                      * because the hardware-harness overlay assigns the variable. */
#ifdef PLATFORM_3DS
int   g_cfg_c3ddiet = 7;            /* Never saved. The mode word of the vendored citro3d's submission diet
                                     * (lib/citro3d/gdx/c3d_gdx.h). 7 = the diet (default: the same command
                                     * words as stock, less CPU per draw); 0 = the stock citro3d draw path;
                                     * +256 runs stock and diet for every draw and compares words and state
                                     * (263), +2048 adds the comparer's self-test (2311); 512 = per-section
                                     * profile of the stock path; 1024 = whole-call profile of stock, 1031 of
                                     * the diet. */
#endif
#ifdef TUROK_CMDDUMP
int   g_cfg_gpuprobe = 0;           /* Never saved. 1 = write the left-eye GPU command list of render frame
                                     * `capture_frame` to sdmc:/3ds/turok/cmdlist_<n>.log. Exists only in a
                                     * build with Makefile.3ds CMDDUMP=1. */
#endif
int   g_cfg_linstress    = 0;        /* 3DS: N > 0 = run the two-thread linear-heap churn test for N
                                      * seconds at boot (tgfx_linheap_stress) and log a CLEAN/CORRUPT
                                      * verdict; 0 = off. */
float g_cfg_stereo_z     = -1.0f;    /* 3DS stereo shear depth term (compiled default 0.10); -1 = use compiled
                                      * default. On-device tuning, real-HW only. */
float g_cfg_stereo_w     = -1.0f;    /* 3DS stereo shear convergence term (compiled default 0.006); -1 = use
                                      * compiled default. Raise = screen plane nearer. */
float g_cfg_stereo_strength = 3.0f;  /* 3DS stereo depth multiplier: scales both shear terms together, so the
                                      * convergence plane stays put. 3.0 = the options menu's "3d depth max";
                                      * 1.0 = the compiled look. */
/* 3DS stereo eye sign: 0 = correct depth; 1 = the inverted sign of the original convention, which reads
 * pseudoscopic (far looks near). Mandarine is mono, so only real hardware shows it.
 * (vault: turok/findings/3ds-stereo-and-bottom-backlight-porting-spec) */
int   g_cfg_stereo_swap  = 0;
int   g_cfg_bottom_backlight = 0;    /* 3DS: 0 = power off the unused bottom-screen backlight to save battery;
                                      * 1 = keep it lit. */
int   g_cfg_gamepad      = 1;        /* PC: 1 = use a connected game controller; 0 = ignore it (for a drifting
                                      * pad). Env TUROK_GAMEPAD overrides. */
int   g_cfg_fullscreen   = 0;        /* PC: 1 = borderless desktop fullscreen; 0 = windowed. */
int   g_cfg_swap_sticks  = 0;        /* New 3DS: 0 = the C-stick nub is the analog move stick and the Circle
                                      * Pad keeps the classic move+turn; 1 = swapped. An Old 3DS (no nub)
                                      * ignores it. */
int   g_cfg_recenter_look = 1;       /* 3DS vertical look: 1 = releasing the look stick eases the view back to
                                      * the horizon; 0 = the pitch holds. */
int   g_cfg_invert_look  = 1;        /* 3DS vertical look: 1 = inverted (push up = look down); 0 = normal. */

/* PC live-window requests. The options menu (options.c) sets them when the player changes the resolution or
 * fullscreen row; the SDL2 backend (gfx_sdl2.cpp) applies them once per frame at the top of its event loop,
 * the game-thread frame boundary where Alt-Enter is safe. They live in this always-compiled file so options.c
 * links with every PC backend; the headless EGL/OSMesa builds never read them. */
int   g_turok_req_win_w      = 0;    /* >0 = set the windowed size to exactly this; -1 = DESKTOP. */
int   g_turok_req_win_h      = 0;
int   g_turok_req_fullscreen = -1;   /* -1 = no change; 0 = windowed; 1 = fullscreen. */
int   g_turok_req_dirty      = 0;    /* set by options.c; the backend clears it after applying. */
/* Internal render resolution while fullscreen. Fullscreen is always borderless SDL_WINDOW_FULLSCREEN_DESKTOP
 * at the desktop's own mode: no monitor mode switch, so a crash cannot strand the display at another
 * resolution. A resolution preset picked while fullscreen therefore cannot resize the output; gfx_sdl2.cpp
 * mirrors it here, and gfx_start_frame / gfx_end_frame (tgfx_frame.c) render the scene offscreen at this
 * size, then scale and letterbox it (aspect kept) onto the native backbuffer. 0 = render 1:1 at the window
 * size (windowed, or the DESKTOP preset), with no extra blit. */
int   g_turok_internal_w     = 0;
int   g_turok_internal_h     = 0;
/* Draw distance. One slider: the engine's fog is normalized to the projection far plane, so it recedes with
 * it. The defaults are stock Turok. */
float g_cfg_drawdist     = 1.0f;     /* far-clip multiplier. 1 = stock; up to turok_drawdist_max() pushes the
                                      * far plane out so the fog thins and reveals the vista it hid. */
float g_cfg_drawdist_max_override = 1.0f;   /* dev-only (turok.dev.cfg `drawdistmax`): 3DS draw-distance ceiling, 1..2 */
int   g_cfg_fog          = 1;        /* fog master. 1 = on (stock haze); 0 = off. */

/* Widescreen (Hor+). gfx_start_frame publishes g_turok_aspect each frame as the real output aspect (PC
 * window, 3DS 400x240); camera.c projects the world at it, so the horizontal FOV widens with no stretch. The
 * HUD stays 4:3-centred. */
float g_turok_aspect     = 1.3333f;  /* 4:3 until the first frame publishes it. */
int   g_cfg_widescreen   = 1;        /* 1 = Hor+ widescreen (project at the output aspect); 0 = stock 4:3. */

/* Near clip distance. Stock Turok uses SCALING_NEAR_CLIP = far/64 = 16 units, a large near plane sized for
 * the N64's 16-bit z-buffer. With the eye within 16 units of a wall, the wall lies behind the near plane and
 * the camera sees through it. 4 units keeps the eye from clipping a wall in normal play and still leaves
 * far-plane precision well above the N64's on a 24-bit depth buffer. Tune on 3DS hardware: lower (2) if a
 * wall still clips, higher (8) if distant z-fighting appears. turokConfigLoad clamps it to 0.5..16. */
float g_cfg_nearclip     = 4.0f;
int   g_cfg_memlog       = 0;        /* 3DS: 1 = per-second MEM heartbeat (linFreeKB/linMinKB/texOOM) to
                                      * boot.log (needs `debug 1`), for linear-heap pressure. */
int   g_cfg_natfog       = 0;        /* 3DS fog gate (A/B lever): 0 = the G_FOG geometry bit only, a stable
                                      * per-draw enable (default); 1 = geom || draw, which fogs unfogged-blend
                                      * draws (blue over-tint); 2 = geom && draw, the GL expression, but on
                                      * 3DS the blend-derived draw bit is unstable for terrain and 0 for the
                                      * shadow decal.
                                      * (vault: turok/findings/blend-derived-fog-gate-and-trilerp-collapse) */
int   g_cfg_sectcull     = 1;        /* section frustum cull at native stage time (turok_native_mesh_culled;
                                      * exact, render-only): 0 = off, every section drawn; 1 = every mesh
                                      * (default); 2 = only meshes of more than 24 vertices, the set the N64's
                                      * gSPCullDisplayList covered. */
int   g_cfg_nodecull     = 0;        /* node/part union-AABB pre-cull (A/B lever, SPEC_HOTLOOP_NEXT item 2):
                                      * 1 = at CGeometry__DrawPart / retain-replay entry, test the union AABB of
                                      * the part's (or captured) section meshes with the shipped section
                                      * predicate; when wholly outside, run the replay's side effects (texture
                                      * ResetAge, engine trackers) without the per-section hash checks or the
                                      * stage. Exact on all TUROK_NODECENSUS warps (viol=0). Default 0 = off. */
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
/* ── User-remappable input bindings (PC only) ──────────────────────────────────────────────────────────
 * The raw tokens, persisted in turok.cfg, are the source of truth. config.c is SDL-free, so it only stores
 * and serializes tokens; gfx_sdl2.cpp resolves them to SDL scancodes and buttons. See turok_binds.h. */
char g_cfg_bind[BIND_MAX][TUROK_BIND_SLOTS][TUROK_BIND_TOKLEN];
int  g_cfg_bind_dirty      = 0;

/* Capture seam (the options menu arms; gfx_sdl2 fills). */
int  g_bind_capture_action = -1;
int  g_bind_capture_done   = 0;
int  g_bind_capture_cancel = 0;
char g_bind_capture_result[TUROK_BIND_TOKLEN];

/* cfg key stem <-> action id (the file keys are `bind_<name>` primary, `bind_<name>2` alt). */
static const struct { const char *name; int action; } s_bind_keys[] = {
    {"forward",     BIND_FORWARD},  {"back",        BIND_BACK},
    {"strafe_left", BIND_STRAFE_L}, {"strafe_right",BIND_STRAFE_R},
    {"fire",        BIND_FIRE},     {"jump",        BIND_JUMP},
    {"map",         BIND_MAP},      {"pause",       BIND_PAUSE},
    {"weapon_next", BIND_WEAP_NEXT},{"weapon_prev", BIND_WEAP_PREV},
    {"walk",        BIND_WALK},     {"quicksave",   BIND_QUICKSAVE},
    {"quickload",   BIND_QUICKLOAD},
};
#define N_BIND_KEYS ((int)(sizeof s_bind_keys / sizeof s_bind_keys[0]))

/* Reset the whole table to the stock PC scheme. */
void turokBindsSetDefaults(void)
{
    static const char *def[BIND_MAX][2] = {
        {"key:w","none"},   {"key:s","none"},   {"key:a","none"},   {"key:d","none"},
        {"mouse1","key:left_ctrl"}, {"mouse3","key:space"}, {"key:tab","key:m"}, {"key:return","none"},
        {"wheelup","none"}, {"wheeldown","none"},
        {"key:e","none"},   {"key:f5","none"},  {"key:f9","none"},
    };
    int a, s;
    for (a = 0; a < BIND_MAX; a++)
        for (s = 0; s < TUROK_BIND_SLOTS; s++) {
            strncpy(g_cfg_bind[a][s], def[a][s], TUROK_BIND_TOKLEN - 1);
            g_cfg_bind[a][s][TUROK_BIND_TOKLEN - 1] = 0;
        }
}

const char *turokBindActionLabel(int action)
{
    switch (action) {
        case BIND_FORWARD:   return "forward";
        case BIND_BACK:      return "back";
        case BIND_STRAFE_L:  return "strafe l";
        case BIND_STRAFE_R:  return "strafe r";
        case BIND_FIRE:      return "fire";
        case BIND_JUMP:      return "jump";
        case BIND_MAP:       return "map";
        case BIND_PAUSE:     return "pause";
        case BIND_WEAP_NEXT: return "weap next";
        case BIND_WEAP_PREV: return "weap prev";
        case BIND_WALK:      return "walk";
        case BIND_QUICKSAVE: return "quicksave";
        case BIND_QUICKLOAD: return "quickload";
    }
    return "?";
}

/* Token -> menu display name (LARGE_FONT-safe: lowercase letters + digits + space; anything else -> space,
 * so ':' / '-' / '#' can't alias to the Z/M glyphs). Drops the "key:" prefix, underscores become spaces. */
void turokBindDisplayName(const char *token, char *out, int outsz)
{
    int o = 0, i;
    if (outsz <= 0) return;
    if (!token || !token[0] || !strcmp(token, "none")) { strncpy(out, "none", outsz - 1); out[outsz - 1] = 0; return; }
    if (!strncmp(token, "key:", 4)) token += 4;
    for (i = 0; token[i] && o < outsz - 1; i++) {
        char c = token[i];
        if (c == '_') c = ' ';
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ')) c = ' ';
        out[o++] = c;
    }
    out[o] = 0;
    if (o == 0) { strncpy(out, "none", outsz - 1); out[outsz - 1] = 0; }
}

/* Parse a `bind_<name>[2] <token>` line into g_cfg_bind. */
static void turokConfigParseBind(const char *bkey, const char *bval)
{
    char name[48];
    int  i, L;
    strncpy(name, bkey + 5, sizeof name - 1);   /* skip "bind_" */
    name[sizeof name - 1] = 0;
    for (i = 0; i < N_BIND_KEYS; i++)
        if (!strcmp(name, s_bind_keys[i].name)) {
            strncpy(g_cfg_bind[s_bind_keys[i].action][0], bval, TUROK_BIND_TOKLEN - 1);
            g_cfg_bind[s_bind_keys[i].action][0][TUROK_BIND_TOKLEN - 1] = 0;
            return;
        }
    L = (int)strlen(name);
    if (L > 1 && name[L - 1] == '2') {          /* alt slot: `bind_<name>2` */
        name[L - 1] = 0;
        for (i = 0; i < N_BIND_KEYS; i++)
            if (!strcmp(name, s_bind_keys[i].name)) {
                strncpy(g_cfg_bind[s_bind_keys[i].action][1], bval, TUROK_BIND_TOKLEN - 1);
                g_cfg_bind[s_bind_keys[i].action][1][TUROK_BIND_TOKLEN - 1] = 0;
                return;
            }
    }
}
#endif  /* PLATFORM_PORT && !PLATFORM_3DS */

#ifdef PLATFORM_PORT
/* ── Gamepad button remap (3DS + PC controller) ────────────────────────────────────────────────────────
 * Shared by both platforms (see turok_padbinds.h). config.c stores and serializes the action->button table;
 * the backends (input_3ds.c, gfx_sdl2.cpp) map PADBTN_* to their native buttons and apply the actions. */
int g_cfg_padbind[PADACT_MAX];
int g_cfg_padbind_dirty      = 0;

/* Capture seam (the options pad submenu arms; the active backend fills). */
int g_padbind_capture_action = -1;
int g_padbind_capture_done   = 0;
int g_padbind_capture_cancel = 0;
int g_padbind_capture_result = 0;

/* PADBTN_* <-> cfg/display strings (indexed by the PADBTN enum). Tokens are the whitespace-free words
 * written to turok.cfg; names are the friendlier menu labels (LARGE_FONT-safe: lowercase
 * letters/digits/space only). */
static const char *s_padbtn_token[PADBTN_MAX] = {
    "none", "a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select",
    "dup", "ddown", "dleft", "dright"
};
static const char *s_padbtn_name[PADBTN_MAX] = {
    "none", "a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select",
    "dpad up", "dpad down", "dpad left", "dpad right"
};

/* PADACT_* -> cfg key stem (`pad_<key>`) + short menu label. Indexed by the PADACT enum. */
static const struct { const char *key; const char *label; } s_padact[PADACT_MAX] = {
    {"forward",     "forward"},   {"back",        "back"},
    {"strafe_left", "strafe l"},  {"strafe_right","strafe r"},
    {"fire",        "fire"},      {"jump",        "jump"},
    {"map",         "map"},       {"walk",        "walk"},
    {"weapon_next", "weap next"}, {"weapon_prev", "weap prev"},
};

/* Reset the pad table to the per-platform stock scheme. 3DS puts digital movement on the face buttons
 * (Circle Pad = look); the PC controller puts it on the D-pad (left stick = analog move). */
void turokPadSetDefaults(void)
{
#ifdef PLATFORM_3DS
    g_cfg_padbind[PADACT_FORWARD]   = PADBTN_X;      /* face-button diamond: X=fwd B=back Y=strafeL
                                                      * A=strafeR */
    g_cfg_padbind[PADACT_BACK]      = PADBTN_B;
    g_cfg_padbind[PADACT_STRAFE_L]  = PADBTN_Y;
    g_cfg_padbind[PADACT_STRAFE_R]  = PADBTN_A;
    g_cfg_padbind[PADACT_FIRE]      = PADBTN_R;
    g_cfg_padbind[PADACT_JUMP]      = PADBTN_L;
    g_cfg_padbind[PADACT_MAP]       = PADBTN_NONE;   /* 3DS has no dedicated map button by default (bind
                                                      * ZL/ZR) */
    g_cfg_padbind[PADACT_WALK]      = PADBTN_SELECT;
    g_cfg_padbind[PADACT_WEAP_NEXT] = PADBTN_DUP;
    g_cfg_padbind[PADACT_WEAP_PREV] = PADBTN_DDOWN;
#else /* PC controller */
    g_cfg_padbind[PADACT_FORWARD]   = PADBTN_DUP;    /* D-pad movement; left stick is the analog move stick */
    g_cfg_padbind[PADACT_BACK]      = PADBTN_DDOWN;
    g_cfg_padbind[PADACT_STRAFE_L]  = PADBTN_DLEFT;
    g_cfg_padbind[PADACT_STRAFE_R]  = PADBTN_DRIGHT;
    g_cfg_padbind[PADACT_FIRE]      = PADBTN_ZR;     /* right trigger */
    g_cfg_padbind[PADACT_JUMP]      = PADBTN_A;
    g_cfg_padbind[PADACT_MAP]       = PADBTN_SELECT; /* Back/Select */
    g_cfg_padbind[PADACT_WALK]      = PADBTN_X;
    g_cfg_padbind[PADACT_WEAP_NEXT] = PADBTN_R;      /* shoulders cycle weapons */
    g_cfg_padbind[PADACT_WEAP_PREV] = PADBTN_L;
#endif
}

const char *turokPadActionLabel(int action)
{
    return (action >= 0 && action < PADACT_MAX) ? s_padact[action].label : "";
}
const char *turokPadButtonName(int padbtn)
{
    return (padbtn >= 0 && padbtn < PADBTN_MAX) ? s_padbtn_name[padbtn] : "none";
}

/* Parse a `pad_<action> <buttontoken>` line into g_cfg_padbind. Unknown token -> unbound. */
static void turokConfigParsePad(const char *pkey, const char *pval)
{
    int a, b;
    const char *name = pkey + 4;                    /* skip "pad_" */
    for (a = 0; a < PADACT_MAX; a++)
        if (!strcmp(name, s_padact[a].key)) {
            for (b = 0; b < PADBTN_MAX; b++)
                if (!strcmp(pval, s_padbtn_token[b])) { g_cfg_padbind[a] = b; return; }
            g_cfg_padbind[a] = PADBTN_NONE;
            return;
        }
}
#endif  /* PLATFORM_PORT */

/* Draw-distance ceiling. PC = up to 3x (the slider is a PC feature). 3DS is locked at stock 1x by default
 * (draw distance is framerate-gated there); the options menu hides the slider row when the max is 1x. On 3DS
 * the dev key `drawdistmax` (turok.dev.cfg, clamped 1..2) raises this ceiling so the scenery-only VISUAL far
 * clip can extend while gameplay stays stock — see turok_far_split()/turok_gameplay_drawdist(). */
float turok_drawdist_max(void)
{
#ifdef PLATFORM_3DS
    /* New 3DS: the slider is offered up to 2x (default stays 1x = stock; the slider only moves the VISUAL far
     * clip, see turok_far_split()). Old 3DS: locked at stock 1x (slider row hidden) because its CPU/GPU budget
     * does not hold 33.3 ms at 2x (device measurement, docs/perf); the dev key `drawdistmax` (turok.dev.cfg only,
     * clamped 1..2) raises it for profiling on either model. NOTE: the New 3DS 2x ceiling is NOT measured yet. */
    static int s_new3ds = -1;
    float mx = g_cfg_drawdist_max_override;     /* dev ceiling, default 1.0 */
    if (s_new3ds < 0) { bool n = false; APT_CheckNew3DS(&n); s_new3ds = n ? 1 : 0; }
    if (!(mx >= 1.0f)) mx = 1.0f;               /* also catches NaN */
    if (mx > 2.0f) mx = 2.0f;
    if (s_new3ds && mx < 2.0f) mx = 2.0f;
    return mx;
#else
    return 3.0f;                              /* PC = up to 3x */
#endif
}

/* Far-clip split policy. When ON, the draw-distance slider drives ONLY a scenery-only VISUAL far clip
 * (m_VisualFarClip: projection far plane, fog/sky, and a second scenery frustum/rect); the GAMEPLAY far clip
 * (m_FarClip: animation rect, AI sight/wake, resurrection, movement, hearing, pickups) stays at the stock
 * region target. Always ON on 3DS. On the PC host it is OFF by default (PC keeps its existing coupled policy)
 * and turned ON only by the TUROK_FAR_SPLIT=1 test env so the split path is exercisable headlessly. */
int turok_far_split(void)
{
#ifdef PLATFORM_3DS
    return 1;
#else
    static int s = -1;
    if (s < 0) { const char *e = getenv("TUROK_FAR_SPLIT"); s = (e && atoi(e)) ? 1 : 0; }
    return s;
#endif
}

/* Gameplay draw-distance multiplier. 1.0 (stock) whenever the split policy is ON, so AI sight/wake/resurrection
 * keep their stock limits; the coupled g_cfg_drawdist otherwise (PC default policy unchanged). */
float turok_gameplay_drawdist(void)
{
    return turok_far_split() ? 1.0f : g_cfg_drawdist;
}

/* Host-only diagnostic (TUROK_FARSTATS=1): enables the CScene__DrawEnvironment counters that report whether the
 * wider VISUAL rect reaches the fixed 128-grid / 2048-sort limits. Always off on 3DS (no getenv). */
int turok_farstats(void)
{
#ifdef PLATFORM_3DS
    return 0;
#else
    static int s = -1;
    if (s < 0) { const char *e = getenv("TUROK_FARSTATS"); s = (e && atoi(e)) ? 1 : 0; }
    return s;
#endif
}

/* ---- the key table
 * ------------------------------------------------------------------------------------------- One row per
 * `key value` setting. PLAYER rows are what turokConfigSave writes to turok.cfg. DEV rows are instruments and
 * A/B levers: they are read from turok.dev.cfg (a DEV row in turok.cfg is still honoured, with a warning),
 * and never written. Binds (`bind_*`, `pad_*`) and the string key `forcetint` are parsed separately. */
enum { CK_BOOL, CK_INT, CK_CLAMP, CK_F2, CK_F4 };   /* CK_CLAMP: int clamped to [lo, hi]; CK_F2/F4: float,
                                                     * saved with 2/4 decimals */
enum { CC_PLAYER, CC_DEV };
enum { CP_PC = 1, CP_3DS = 2, CP_ALL = 3 };         /* which platform's turok.cfg carries a PLAYER row */

typedef struct {
    const char *name;
    unsigned char type, cls, plat;
    void *ptr;
    int lo, hi;
} CfgKey;

static const CfgKey s_keys[] = {
    /* player settings, in file order */
    { "mouse_sensitivity", CK_F2,   CC_PLAYER, CP_PC,  &g_cfg_mouse_sens },
    { "mouse_invert",      CK_BOOL, CC_PLAYER, CP_PC,  &g_cfg_mouse_invert },
    { "walk_default",      CK_BOOL, CC_PLAYER, CP_ALL, &g_cfg_walk_default },
    { "window_width",      CK_INT,  CC_PLAYER, CP_PC,  &g_cfg_win_w },
    { "window_height",     CK_INT,  CC_PLAYER, CP_PC,  &g_cfg_win_h },
    { "fullscreen",        CK_BOOL, CC_PLAYER, CP_PC,  &g_cfg_fullscreen },
    { "gamepad",           CK_BOOL, CC_PLAYER, CP_PC,  &g_cfg_gamepad },
    { "swap_sticks",       CK_BOOL, CC_PLAYER, CP_3DS, &g_cfg_swap_sticks },
    { "recenter_look",     CK_BOOL, CC_PLAYER, CP_ALL, &g_cfg_recenter_look },
    { "invert_look",       CK_BOOL, CC_PLAYER, CP_3DS, &g_cfg_invert_look },
    { "music",             CK_BOOL, CC_PLAYER, CP_ALL, &g_cfg_music },
    { "audio_voices",      CK_BOOL, CC_PLAYER, CP_PC,  &g_cfg_audio_voices },   /* 3DS: not saved; read from turok.dev.cfg only (below) */
    { "stereo_strength",   CK_F4,   CC_PLAYER, CP_3DS, &g_cfg_stereo_strength },
    { "stereo_swap",       CK_BOOL, CC_PLAYER, CP_3DS, &g_cfg_stereo_swap },
    { "bottom_backlight",  CK_BOOL, CC_PLAYER, CP_3DS, &g_cfg_bottom_backlight },
    { "fog",               CK_BOOL, CC_PLAYER, CP_ALL, &g_cfg_fog },
    /* The slider is g_cfg_drawdist on every platform (menu, save, load unchanged). Under the split policy it is
     * VISUAL only: gameplay readers go through turok_gameplay_drawdist() (1.0 under split). */
    { "drawdist",          CK_F4,   CC_PLAYER, CP_ALL, &g_cfg_drawdist },
    { "widescreen",        CK_BOOL, CC_PLAYER, CP_ALL, &g_cfg_widescreen },
    { "nearclip",          CK_F4,   CC_PLAYER, CP_ALL, &g_cfg_nearclip },
    /* run control and harness */
    { "debug",             CK_BOOL, CC_DEV, 0, &g_cfg_debug },
    { "warp",              CK_INT,  CC_DEV, 0, &g_cfg_warp },
    { "fakeinput",         CK_INT,  CC_DEV, 0, &g_cfg_fakeinput },
    { "drawdistmax",       CK_F4,   CC_DEV, 0, &g_cfg_drawdist_max_override },
    { "capture_frame",     CK_INT,  CC_DEV, 0, &g_cfg_capture_frame },
    { "forcemap",          CK_BOOL, CC_DEV, 0, &g_cfg_forcemap },
    { "fps",               CK_INT,  CC_DEV, 0, &g_cfg_fps },
    { "tick",              CK_INT,  CC_DEV, 0, &g_cfg_tick },
    { "realstep",          CK_INT,  CC_DEV, 0, &g_cfg_realstep },
    /* instruments */
    { "renderstub",        CK_BOOL, CC_DEV, 0, &g_cfg_renderstub },
    { "diagperf",          CK_BOOL, CC_DEV, 0, &g_cfg_diagperf },
    { "memlog",            CK_BOOL, CC_DEV, 0, &g_cfg_memlog },
    { "nocensus",          CK_BOOL, CC_DEV, 0, &g_cfg_nocensus },
    { "selftest",          CK_BOOL, CC_DEV, 0, &g_cfg_selftest },
    { "linstress",         CK_INT,  CC_DEV, 0, &g_cfg_linstress },
#ifdef PLATFORM_3DS
    { "c3ddiet",           CK_INT,  CC_DEV, 0, &g_cfg_c3ddiet },
#endif
#ifdef TUROK_CMDDUMP
    { "gpuprobe",          CK_BOOL, CC_DEV, 0, &g_cfg_gpuprobe },
#endif
    /* audio */
    { "audio_3ds",         CK_BOOL, CC_DEV, 0, &g_cfg_audio_3ds },
    { "synth_unlock_mix",  CK_BOOL, CC_DEV, 0, &g_cfg_synth_unlock_mix },
    { "audio_prof",        CK_BOOL, CC_DEV, 0, &g_cfg_audio_prof },
    { "audio_core1_pct",   CK_INT,  CC_DEV, 0, &g_cfg_audio_core1_pct },
    { "amix_selftest",     CK_BOOL, CC_DEV, 0, &g_cfg_amix_selftest },
    /* stereo tuning terms (the menu exposes stereo_strength only) */
    { "stereo_z",          CK_F4,   CC_DEV, 0, &g_cfg_stereo_z },
    { "stereo_w",          CK_F4,   CC_DEV, 0, &g_cfg_stereo_w },
    /* native renderer levers */
    { "sectcull",          CK_CLAMP, CC_DEV, 0, &g_cfg_sectcull, 0, 2 },
    { "nodecull",          CK_BOOL,  CC_DEV, 0, &g_cfg_nodecull },
    { "natfog",            CK_CLAMP, CC_DEV, 0, &g_cfg_natfog, 0, 2 },
};
#define N_KEYS ((int)(sizeof s_keys / sizeof s_keys[0]))

/* Keys whose levers are gone. An old card that still carries one is ignored, with one log line per key. */
static const char *const s_retired[] = {
    "mpflip", "nativepoint", "bake", "fogclamp", "bake_textures", "bake_mesh", "bake_swz",
    "linlock", "natcull", "nativemip", "nativefog", "nativefogpre", "nativefogscale", "nativefogwinv",
    "nativeuvbias", "nativestagepass", "nativeshade", "nativeshadeprev", "nativeaprimshade", "nativefogref",
    "native",
};
#define N_RETIRED ((int)(sizeof s_retired / sizeof s_retired[0]))

#ifdef PLATFORM_3DS
#define CP_HERE CP_3DS
#else
#define CP_HERE CP_PC
#endif

static const char *cfg_path(void)
{
#ifdef PLATFORM_3DS
    return "sdmc:/3ds/turok/turok.cfg";
#else
    const char *e = getenv("TUROK_CFG");
    return (e && *e) ? e : "turok.cfg";
#endif
}

/* The developer file sits beside the player file: `<name>.cfg` -> `<name>.dev.cfg` (turok.cfg ->
 * turok.dev.cfg). */
static const char *dev_cfg_path(void)
{
    static char path[272];
    const char *p = cfg_path();
    size_t n = strlen(p);
    if (n > sizeof path - 8)
        n = sizeof path - 8;
    if (n >= 4 && !strcmp(p + n - 4, ".cfg"))
        n -= 4;
    memcpy(path, p, n);
    strcpy(path + n, ".dev.cfg");
    return path;
}

/* B3: a numeric value must be finite and representable in the key's storage BEFORE any conversion.
 * `(int)val` of a NaN/inf/out-of-range double and `(float)val` of an out-of-range double are undefined or
 * implementation-defined, and a NaN drawdist/nearclip used to slip through every `>`/`<` clamp (all
 * comparisons with NaN are false) into the projection. A rejected entry leaves the previous (default or
 * earlier-file) value untouched; valid values, `-1` sentinels and overlay order are unchanged. */
static int cfg_value_ok(const CfgKey *k, double val)
{
    if (!isfinite(val))
        return 0;
    switch (k->type) {
    case CK_BOOL: case CK_INT: case CK_CLAMP:
        return val > (double)INT_MIN - 1.0 && val < (double)INT_MAX + 1.0;
    default:
        return val >= -(double)FLT_MAX && val <= (double)FLT_MAX;
    }
}

static void cfg_apply(const CfgKey *k, double val)
{
    if (!cfg_value_ok(k, val)) {
        fprintf(stderr, "[config] key '%s': rejected non-finite/out-of-range value\n", k->name);
        return;
    }
    /* The (int) conversion is only defined when val fits an int, which cfg_value_ok guarantees for the integer
     * key types and NOT for float keys (finite up to FLT_MAX): convert inside the integer cases only. */
    switch (k->type) {
    case CK_BOOL:  *(int *)k->ptr = ((int)val) ? 1 : 0; break;
    case CK_INT:   *(int *)k->ptr = (int)val; break;
    case CK_CLAMP: { int i = (int)val; *(int *)k->ptr = (i < k->lo) ? k->lo : ((i > k->hi) ? k->hi : i); break; }
    default:       *(float *)k->ptr = (float)val; break;
    }
}

/* Parse one settings file. `is_dev` is 1 for turok.dev.cfg: a DEV key found in turok.cfg is still honoured,
 * with one log line telling the player to move it. Unknown keys are ignored. */
static void cfg_parse_file(const char *path, int is_dev)
{
    static unsigned char warned[N_KEYS], warned_retired[N_RETIRED];
    FILE *f = fopen(path, "r");
    char  line[160], key[64], sval[64];
    double val;
    int   i;

    if (!f)
        return;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r')
            continue;
        sval[0] = 0;
        if (sscanf(line, "%63s %63s", key, sval) < 2)
            continue;
        /* Bind lines carry STRING values, so they are consumed before the numeric parse (which would skip
         * them). */
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
        if (!strncmp(key, "bind_", 5)) { turokConfigParseBind(key, sval); continue; }
#endif
#ifdef PLATFORM_PORT
        if (!strncmp(key, "pad_", 4))  { turokConfigParsePad(key, sval); continue; }
#endif
        if (!strcmp(key, "forcetint")) {              /* "r,g,b,a" */
            int v[4] = { 0, 0, 0, 0 };
            const char *q = sval;
            for (i = 0; i < 4 && *q; i++) {
                v[i] = atoi(q);
                while (*q && *q != ',') q++;
                if (*q == ',') q++;
            }
            for (i = 0; i < 4; i++)
                g_cfg_forcetint_rgba[i] = (unsigned char) v[i];
            g_cfg_forcetint = g_cfg_forcetint_rgba[3] ? 1 : 0;
            continue;
        }
        for (i = 0; i < N_RETIRED; i++) {
            if (!strcmp(key, s_retired[i])) {
                if (!warned_retired[i])
                    fprintf(stderr, "[config] retired key '%s' ignored\n", key);
                warned_retired[i] = 1;
                break;
            }
        }
        if (i < N_RETIRED)
            continue;
        for (i = 0; i < N_KEYS && strcmp(key, s_keys[i].name); i++)
            ;
        if (i == N_KEYS || sscanf(line, "%*s %lf", &val) != 1)
            continue;
        if (s_keys[i].cls == CC_DEV && !is_dev && !warned[i]) {
            warned[i] = 1;
            fprintf(stderr, "[config] dev key '%s' in turok.cfg: move it to turok.dev.cfg\n", key);
        }
        /* drawdistmax raises the shipping 3DS draw-distance ceiling (a perf/safety lock), so unlike the other dev
         * keys it is honoured ONLY from turok.dev.cfg: a hand-edited player turok.cfg cannot unlock it. */
        if (!is_dev && s_keys[i].ptr == (void *)&g_cfg_drawdist_max_override)
            continue;
#ifdef PLATFORM_3DS
        /* The 3DS default for audio_voices is the DSP voice backend (TUROK_VOICE_DEFAULT). Every turok.cfg this
         * port ever wrote carries `audio_voices 0`, because the key was saved with its old default; honouring it
         * would pin every existing card to the software mixer and the new default would never reach a player.
         * So on the 3DS the key is read from turok.dev.cfg only (the lever to go back to the software mixer) and
         * no longer saved. */
        if (!is_dev && s_keys[i].ptr == (void *)&g_cfg_audio_voices)
            continue;
#endif
        cfg_apply(&s_keys[i], val);
    }
    fclose(f);
}

/* Harness build-time overrides (harness/profile builds only). Split out of the load epilogue so a
 * missing config file cannot skip them: an early return used to drop a baked warp/input knob on a
 * fresh SD image. Applied AFTER the file parse on purpose: the turok.cfg already on the appliance
 * card was auto-created by an earlier boot and the appliance offers no write path to it, so a
 * build-time knob has to win over the stale on-card value. No-ops unless the build passed the knob
 * (Makefile.3ds only emits these under TUROK_HW_HARNESS, which the release target hard-errors on). */
static void turokApplyHarnessOverrides(void)
{
#ifdef TUROK_HW_HARNESS
    /* Boot-log channel: writing sdmc:/3ds/turok/boot.log is gated on g_cfg_debug in sys_3ds.c, and
     * turok_main.c only forces debug=1 when turok.cfg is *missing*. The appliance card has an existing
     * turok.cfg with `debug 0`, so a harness build would write no boot.log at all. Force it on so
     * every profile run is fetchable; TUROK_HW_QUIETLOG keeps the volume down. */
    g_cfg_debug = 1;
#  ifdef TUROK_HW_WARP
    g_cfg_warp            = TUROK_HW_WARP;
#  endif
#  ifdef TUROK_HW_DRAWDIST
    g_cfg_drawdist_max_override = (float) TUROK_HW_DRAWDIST;
    g_cfg_drawdist              = (float) TUROK_HW_DRAWDIST;
#  endif
#  ifdef TUROK_HW_CAPTURE_FRAME
    g_cfg_capture_frame   = TUROK_HW_CAPTURE_FRAME;
#  endif
#  ifdef TUROK_HW_RENDERSTUB
    g_cfg_renderstub      = TUROK_HW_RENDERSTUB ? 1 : 0;
#  endif
#  ifdef TUROK_HW_NODECULL
    g_cfg_nodecull        = TUROK_HW_NODECULL ? 1 : 0;
#  endif
#  ifdef TUROK_HW_NOCENSUS
    g_cfg_nocensus        = TUROK_HW_NOCENSUS ? 1 : 0;
#  endif
#  ifdef TUROK_HW_FAKEINPUT
    g_cfg_fakeinput       = TUROK_HW_FAKEINPUT;
#  endif
#  ifdef TUROK_HW_FPS
    g_cfg_fps             = TUROK_HW_FPS;
#  endif
#  ifdef TUROK_HW_TICK
    g_cfg_tick            = TUROK_HW_TICK;
#  endif
#  ifdef TUROK_HW_REALSTEP
    g_cfg_realstep        = TUROK_HW_REALSTEP;
#  endif
#endif
}

/* Load settings from disk (silent no-op if a file is absent). Call once at startup, before gfx/input init. */
void turokConfigLoad(void)
{
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
    turokBindsSetDefaults();          /* stock scheme first, so cfg `bind_*` lines override + an absent file =
                                       * defaults */
#endif
#ifdef PLATFORM_PORT
    turokPadSetDefaults();            /* gamepad remap: stock scheme first, so cfg `pad_*` override + absent =
                                       * defaults */
#endif

    cfg_parse_file(cfg_path(), 0);
    cfg_parse_file(dev_cfg_path(), 1);
    turokApplyHarnessOverrides();   /* build-time knobs win over the (unwritable) SD cfg */

#if defined(PLATFORM_3DS) && !TUROK_HW_INSTRUMENTED
    /* renderstub suppresses every draw, so a value left over from a profiling session (or copied in
     * by hand) turns normal play into a black screen with the game still running. It is a
     * harness-only instrument now: the play build always renders. */
    g_cfg_renderstub = 0;
#endif

#ifdef PLATFORM_PORT
    /* Self-heal an unusable pad-bind table: if EVERY action is unbound, nothing but the
     * hard-wired START works. Restore stock for the session (a single deliberate NONE, e.g.
     * the 3DS default MAP=none, is preserved). Do not rewrite the file here. */
    {   int a, any = 0;
        for (a = 0; a < PADACT_MAX; a++) {
            int b = g_cfg_padbind[a];
            if (b < 0 || b >= PADBTN_MAX) { g_cfg_padbind[a] = PADBTN_NONE; continue; }
            if (b != PADBTN_NONE) any = 1;
        }
        if (!any) { turokPadSetDefaults(); g_cfg_padbind_dirty = 1; }
    }
#endif

    if (g_cfg_selftest)
        g_cfg_debug = 1;                  /* the self-test results are boot.log lines */

    /* Clamp the draw-distance slider to the platform ceiling (PC 3x; 3DS 1x, or the dev ceiling). Under the
     * split policy (always on 3DS) the slider is VISUAL only: gameplay readers use turok_gameplay_drawdist() = 1.0. */
    { float mx = turok_drawdist_max();
      if (!(g_cfg_drawdist >= 1.0f)) g_cfg_drawdist = 1.0f;       /* also catches NaN */
      if (g_cfg_drawdist > mx)       g_cfg_drawdist = mx;
    }

    /* Clamp the near clip to a sane range (0.5..16). 16 = stock; below ~0.5 risks close-up z precision. */
    if (!(g_cfg_nearclip >= 0.5f)) g_cfg_nearclip = 0.5f;   /* also catches NaN */
    if (g_cfg_nearclip > 16.0f)    g_cfg_nearclip = 16.0f;

    g_turok_walk_mode = g_cfg_walk_default;   /* seed the run/walk toggle from the saved default */
    fprintf(stderr, "[config] loaded '%s' (sens=%.2f invert=%d walk=%d win=%dx%d)\n",
            cfg_path(), g_cfg_mouse_sens, g_cfg_mouse_invert, g_cfg_walk_default, g_cfg_win_w, g_cfg_win_h);
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
    fprintf(stderr, "[input] %d binds active, fire=%s forward=%s jump=%s\n",
            (int)BIND_MAX, g_cfg_bind[BIND_FIRE][0], g_cfg_bind[BIND_FORWARD][0], g_cfg_bind[BIND_JUMP][0]);
#endif

}

/* Write the player's settings back to disk (called by the options menu when a setting changes). Only PLAYER
 * rows for this platform and the bind tables are written; DEV keys live in turok.dev.cfg and are never
 * touched. The whole file is rewritten, so every PLAYER key must be emitted. */
void turokConfigSave(void)
{
    int i;
    FILE *f = fopen(cfg_path(), "w");
    if (!f) {
        fprintf(stderr, "[config] could not write '%s'\n", cfg_path());
        return;
    }
    fprintf(f, "# Turok settings. Edit by hand or in the options menu.\n");
    for (i = 0; i < N_KEYS; i++) {
        const CfgKey *k = &s_keys[i];
        if (k->cls != CC_PLAYER || !(k->plat & CP_HERE))
            continue;
        if (k->type == CK_F2)       fprintf(f, "%s %.2f\n", k->name, *(float *)k->ptr);
        else if (k->type == CK_F4)  fprintf(f, "%s %.4f\n", k->name, *(float *)k->ptr);
        else                        fprintf(f, "%s %d\n",   k->name, *(int *)k->ptr);
    }
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)
    {   int i;
        fprintf(f, "# input bindings — key:<sdl name>, mouse1..5, wheelup/wheeldown, none\n");
        for (i = 0; i < N_BIND_KEYS; i++) {
            fprintf(f, "bind_%s %s\n",  s_bind_keys[i].name, g_cfg_bind[s_bind_keys[i].action][0]);
            fprintf(f, "bind_%s2 %s\n", s_bind_keys[i].name, g_cfg_bind[s_bind_keys[i].action][1]);
        }
    }
#endif
#ifdef PLATFORM_PORT
    {   int i;
        fprintf(f, "# gamepad button binds — a b x y l r zl zr start select dup ddown dleft dright none\n");
        for (i = 0; i < PADACT_MAX; i++) {
            int b = g_cfg_padbind[i];
            if (b < 0 || b >= PADBTN_MAX) b = PADBTN_NONE;
            fprintf(f, "pad_%s %s\n", s_padact[i].key, s_padbtn_token[b]);
        }
    }
#endif
    fclose(f);
    fprintf(stderr, "[config] saved '%s' (win=%dx%d fullscreen=%d drawdist=%.2f)\n",
            cfg_path(), g_cfg_win_w, g_cfg_win_h, g_cfg_fullscreen, g_cfg_drawdist);
}
