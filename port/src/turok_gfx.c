/* turok_gfx.c — the video seam between the libultra shim and the native renderer.
 *
 * gfx_init / gfx_start_frame / gfx_end_frame (tgfx_frame.c) drive the window manager and rendering backend
 * chosen at build time: Citro3D on 3DS; on PC an OpenGL backend under SDL2, surfaceless EGL or OSMesa.
 *
 * The seam (see os_shim.c):
 *   - osSpTaskStartGo(M_GFXTASK) -> turokGfxRun         [replay the frame's staged native draws]
 *   - osViSwapBuffer()           -> turokGfxEndFrame (present), then turokGfxStartFrame for the next frame
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <PR/mbi.h>          /* _SHIFTL (gbi.h's macros need it) */
#include <PR/gbi.h>          /* Gfx */
#include "gfx_api.h"         /* GfxInitSettings, gfx_init, gfx_start_frame, gfx_end_frame */
#include "turok_env.h"
#include "turok_gfx.h"       /* native HAL: tgfx_native_init, tgfx_init */
#include "turok_hwinstr.h"
#include "turok_dev.h"
#include "turok_perf.h"      /* the frame readout (turok_perf_*, end of this file) */
#include "turok_perfstats.h" /* ... and its statistics */
#if defined(PLATFORM_3DS)
#include "gfx_3ds.h"         /* libctru window manager (top/bottom screens, aptMainLoop) */
#include "gfx_citro3d.h"     /* PICA200 Citro3D renderer */
#define TUROK_WM         gfx_3ds
#define TUROK_RAPI       gfx_citro3d_api
#define TUROK_SAVEPNG(p) (-1)            /* no headless PNG capture on hardware */
#elif defined(GFX_USE_EGL)
#include "gfx_egl.h"         /* surfaceless EGL (hardware GL, headless) */
#define TUROK_WM         gfx_egl_wm
#define TUROK_RAPI       gfx_opengl_api
#define TUROK_SAVEPNG(p) gfx_egl_save_png(p)
#elif defined(GFX_USE_SDL2)
#include "gfx_sdl.h"         /* SDL2 window, hardware GL (the default PC build) */
extern int gfx_glreadpixels_png(const char *path, int w, int h);
#define TUROK_WM         gfx_sdl
#define TUROK_RAPI       gfx_opengl_api
#define TUROK_SAVEPNG(p) gfx_glreadpixels_png(p, s_w, s_h)
#else
#include "gfx_osmesa.h"      /* software OSMesa (slow) */
#define TUROK_WM         gfx_osmesa_wm
#define TUROK_RAPI       gfx_opengl_api
#define TUROK_SAVEPNG(p) gfx_osmesa_save_png(p)
#endif

extern struct GfxWindowManagerAPI TUROK_WM;        /* gfx_3ds / gfx_sdl2 / gfx_egl / gfx_osmesa */
extern struct GfxRenderingAPI     TUROK_RAPI;      /* gfx_citro3d_api / gfx_opengl.cpp */
/* Declared ahead of its definition so the capture hook in turokGfxEndFrame calls it through a real
 * prototype, never an implicit-int declaration. */
int turokGfxSavePng(const char *path);

static void turok_perf_frame(void);

static int s_inited = 0;
static int s_w = 320, s_h = 240;      /* Turok renders 320x240 */
static int s_frame_open = 0;          /* a gfx frame is in progress (start..end) */

void turokGfxInit(int w, int h)
{
    struct GfxInitSettings settings;
    if (s_inited) return;
    if (w > 0) s_w = w;
    if (h > 0) s_h = h;

    tgfx_native_init();   /* boot-time HAL self-tests */

    for (size_t i = 0; i < sizeof(settings); i++) ((char*)&settings)[i] = 0;
    settings.wapi = &TUROK_WM;
    settings.rapi = &TUROK_RAPI;
    settings.window_settings.title = "turok";
    settings.window_settings.width = (uint32_t)s_w;
    settings.window_settings.height = (uint32_t)s_h;

#ifdef PLATFORM_3DS
    plat3dsBootLog("[tgfx] gfx_init: enter");
#endif
    gfx_init(&settings);
#ifdef PLATFORM_3DS
    plat3dsBootLog("[tgfx] gfx_init: done");
#endif
    s_inited = 1;
    /* HAL init is eager, right after gfx_init() has created the backend context, so a backend
     * that fails to build its program (a picasso error baked into the .shbin, a renamed PICA
     * uniform, a missing GL uniform) is a boot-log line rather than a failure at the first level
     * load. tgfx_init only allocates programs/buffers. */
    tgfx_init();
    /* The resource-ownership contract self-test (TUROK_SELFTEST=owner) needs the backend context, which
     * gfx_init just created. (vault: turok/findings/pd-revision-4-resource-ownership) */
#if TUROK_DEV
    if (turokEnvHasWord(TENV_SELFTEST, "owner")) tgfx_owner_selftest();
#endif
    gfx_start_frame();        /* open the first frame so the first gfx task has a frame */
    s_frame_open = 1;
    /* The native-draw staging list starts empty (static zero) and is rewound in turokGfxEndFrame after
     * each present (tgfx_native_end_frame). */
}

/* The game never builds a display list: it stages its draws directly into the
 * native command stream during the build phase. The native frame glue
 * (tgfx_frame.c) opens the frame (target bind, clear, native wash) and the
 * staged list replays in stage order. */
void turokGfxRun(void *dl)
{
    if (!s_inited || !dl) return;
    if (!s_frame_open) { gfx_start_frame(); s_frame_open = 1; }
    (void) dl;
    tgfx_native_frame_open();
    tgfx_native_replay_all();
}

/* Finish and present the current frame (osViSwapBuffer). A capture of render frame N is taken here. */
static int s_frame_no = 0;             /* RENDER frame counter (real presents only) */
static int s_cap_render = -2;          /* TUROK_CAPTURE_FRAME = which RENDER frame to PNG */
void turokGfxEndFrame(void)
{
    if (!s_inited) return;
    HWI_MARK(end, 0);
    if (s_frame_open) { gfx_end_frame(); s_frame_open = 0; }   /* buffer now holds this render frame */
    /* Rewind the per-frame native-draw staging list after the frame is submitted and replayed. The 3DS
     * stereo replay reads every slot twice (once per eye) inside gfx_end_frame, so a rewind at start of
     * frame is unsafe. (vault: turok/findings/pd-revision-2-end-of-frame-rewind) */
    tgfx_native_end_frame();
    { extern void turokHdFrame(void); turokHdFrame(); }   /* HD pack: finished reads reach the next frame */

#if defined(PLATFORM_3DS)
#if TUROK_DEVLOG
    /* Frame-locked device capture. The 3DS has no env vars, so the frame index comes from turok.cfg
     * `capture_frame`. Like PC TUROK_CAPTURE_FRAME it is keyed to real render frames, not frame-pump
     * ticks, and written once. The game keeps running after the write only so the guest stays healthy.
     * plat3dsCaptureTopFB waits one VBlank, then writes a P6 PPM; the host harness copies it out.
     * (vault: turok/findings/3ds6-frame-locked-device-capture) */
    {
        extern int g_cfg_capture_frame;
        static int s_cap_3ds = -2;
        static int s_cap_3ds_done = 0;
        if (s_cap_3ds == -2) s_cap_3ds = g_cfg_capture_frame;
        if (!s_cap_3ds_done && s_cap_3ds >= 0 && s_frame_no == s_cap_3ds) {
            int rc = plat3dsCaptureTopFB("sdmc:/3ds/turok/frame_capture.ppm");
            fprintf(stderr, "[gfx] frame-locked capture at RENDER frame %d (rc=%d)\n", s_frame_no, rc);
            s_cap_3ds_done = 1;
        }
    }
#endif
#else
    if (s_cap_render == -2) { const char *e = turokEnv(TENV_CAPTURE_FRAME); s_cap_render = e ? atoi(e) : -1; }
    /* Capture keys off real render frames, not the osRecvMesg frame-pump ticks. */
    if (s_cap_render >= 0 && s_frame_no == s_cap_render) {
        const char *p = turokEnv(TENV_CAPTURE_PATH); if (!p) p = "turok_frame.png";
        int rc = turokGfxSavePng(p);
        fprintf(stderr, "[gfx] captured RENDER frame %d -> %s (rc=%d)\n", s_frame_no, p, rc);
        exit(0);   /* got the requested render frame — done */
    }
    {   /* TUROK_CAPTURE_ALL=<dir>: every render frame to <dir>/cap_NNNNN.png, numbered like
         * TUROK_CAPTURE_FRAME and like TUROK_BANNER_DUMP's frame files (banner/). */
        static const char *s_cap_all = (const char *) 1;
        if (s_cap_all == (const char *) 1) s_cap_all = turokEnv(TENV_CAPTURE_ALL);
        if (s_cap_all && *s_cap_all) {
            char p[1024];
            snprintf(p, sizeof p, "%s/cap_%05d.png", s_cap_all, s_frame_no);
            (void) turokGfxSavePng(p);
        }
    }
#endif
    s_frame_no++;
}

/* The render frame index the harness's captures are keyed to (0-based, incremented only on a real
 * present). A per-frame instrument reports it so its line names the frame that was captured.
 * (vault: turok/findings/3ds6-census-cadence-and-the-shade-lane) */
int turokGfxRenderFrame(void) { return s_frame_no; }

/* Open the next frame. */
void turokGfxStartFrame(void)
{
    if (!s_inited) return;
    if (!s_frame_open) {
        gfx_start_frame();
        s_frame_open = 1;
        if (g_cfg_perf_readout || g_turok_perf_on) turok_perf_frame();   /* the frame readout: a frame starts */
    }
    /* The staging list was rewound at the end of the previous frame (turokGfxEndFrame). Do not reset it
     * here: the 3DS stereo replay consumes it during gfx_end_frame. */
}

int turokGfxSavePng(const char *path)
{
    if (!s_inited) return -1;
    return TUROK_SAVEPNG(path);
}

int turokGfxInited(void) { return s_inited; }

/* ---- The frame readout (OPTIONS > DISPLAY "frame stats", turok.cfg perf_readout) ----------------------------
 * A frame starts when gfx_start_frame returns: on the 3DS that is the end of citro3d's frame-begin wait (the
 * next VBlank, and the GPU finishing the frame before), on the PC the end of the buffer swap. Per frame:
 *   interval = this frame start - the previous one (what the frame cost on screen)
 *   wait     = time the main thread spent blocked in between (turok_perf_wait_begin/end around the
 *              frame-begin wait and the 30 fps cap on the 3DS, the swap on the PC, and every pacing sleep)
 *   cpu      = interval - wait: the main thread's work for the frame
 *   gpu      = 3DS only: the frame's C3D_FrameEnd to the GPU queue's completion, the span C3D_GetDrawingTime
 *              measures. C3D_GetDrawingTime itself goes through libctru's double-precision osTickCounterRead,
 *              so the span is measured in integer ticks by the queue callback c3d_ctx_gpu_watch chains in
 *              (c3d_ctx_3ds.c). A span that arrives late is counted at the next frame start.
 * The per-frame work is a clock read, a few adds and compares (turok_perfstats.h). The text is rebuilt when a
 * half-second window closes. In mode 2 a line every 5 s goes to a RAM buffer that is written to perf.log when
 * the game pauses (and at each line while it stays paused), the warp changes, the buffer fills or the game
 * exits; a write's own time is taken out of the frame it lands in, and the next line reports it (wr=,
 * microseconds). */
#if defined(PLATFORM_3DS)
extern unsigned long long svcGetSystemTick(void);
extern void c3d_ctx_gpu_watch(int on);
extern int c3d_ctx_gpu_span(uint32_t *seq, uint32_t *span);
extern int32_t APT_CheckNew3DS(_Bool *out);
#define PERF_TPS       16756991u              /* SYSCLOCK_ARM11 / 16: the tick below */
#define PERF_LOG_PATH  "sdmc:/3ds/turok/perf.log"
#define PERF_LOG_OLD   "sdmc:/3ds/turok/perf.log.1"
static uint32_t perf_now(void) { return (uint32_t) (svcGetSystemTick() >> 4); }   /* wraps after 256 s */
static uint32_t perf_uptime_s(void) { return (uint32_t) (svcGetSystemTick() / 268111856ULL); }
#else
#include <time.h>
#define PERF_TPS       1000000u               /* microseconds */
#define PERF_LOG_PATH  "perf.log"             /* the working directory, beside the default turok.cfg */
#define PERF_LOG_OLD   "perf.log.1"
static uint32_t perf_now(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t) ((uint64_t) t.tv_sec * 1000000u + (uint64_t) t.tv_nsec / 1000u);
}
static uint32_t perf_uptime_s(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t) t.tv_sec;
}
#endif
#define PERF_LOG_WINS   10                    /* a perf.log line every 10 windows: 5 s */
#define PERF_LOG_MAX    (256u * 1024u)        /* perf.log rolls over to perf.log.1 past this */
#define PERF_BUF        4096                  /* buffered perf.log text: about 25 lines, two minutes */

int g_turok_perf_on = 0;
static TPerfStats s_perf;
static char       s_perf_text[3][TPERF_LINE];
static uint32_t   s_perf_last, s_perf_wait, s_perf_wait_t0, s_perf_gpu_seq;
static int        s_perf_primed, s_perf_logwin, s_perf_dbgwin;
static int        s_perf_warp = -1, s_perf_paused, s_perf_flush_req, s_perf_session;
static uint32_t   s_perf_wr_us;               /* the last perf.log write, microseconds */
static char       s_perf_buf[PERF_BUF];
static int        s_perf_buf_n;
static int        s_perf_serial;              /* bumped whenever s_perf_text changes */

void turok_perf_wait_begin(void) { s_perf_wait_t0 = perf_now(); }
void turok_perf_wait_end(void)   { s_perf_wait += perf_now() - s_perf_wait_t0; }

const char *turok_perf_line(int i)
{
    if (!g_turok_perf_on || i < 0 || i > 2 || !s_perf_text[i][0]) return NULL;
    return s_perf_text[i];
}

int turok_perf_serial(void) { return s_perf_serial; }

/* The readout's own text update (raster + texture upload, onscrn.c): perf.log reports the last one (self=). */
static uint32_t s_perf_self_t0, s_perf_self;
void turok_perf_self(int end)
{
    if (!end) s_perf_self_t0 = perf_now();
    else s_perf_self = perf_now() - s_perf_self_t0;
}


/* Append the buffer to perf.log (rolling it over past PERF_LOG_MAX) and empty it. */
static __attribute__((noinline)) void perf_log_flush(void)
{
    FILE *f;
    long size;
    uint32_t t0;
    if (s_perf_buf_n <= 0) return;
    t0 = perf_now();
    f = fopen(PERF_LOG_PATH, "a");
    if (f) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        if (size > (long) PERF_LOG_MAX) {
            fclose(f);
            remove(PERF_LOG_OLD);
            rename(PERF_LOG_PATH, PERF_LOG_OLD);
            f = fopen(PERF_LOG_PATH, "w");
        }
    }
    if (f) {
        fwrite(s_perf_buf, 1, (size_t) s_perf_buf_n, f);
        fclose(f);
    }
    s_perf_buf_n = 0;   /* a failed open drops the text: the log is best effort, the game never waits on it */
    s_perf_wr_us = (uint32_t) (((uint64_t) (perf_now() - t0) * 1000000u) / PERF_TPS);
}

static void perf_log_append(const char *line)
{
    int n = (int) strlen(line);
    if (s_perf_buf_n + n + 1 > PERF_BUF) perf_log_flush();
    if (n + 1 > PERF_BUF) return;
    memcpy(s_perf_buf + s_perf_buf_n, line, (size_t) n);
    s_perf_buf_n += n;
    s_perf_buf[s_perf_buf_n++] = '\n';
}

/* The settings a perf.log line carries, so two runs can be compared setting by setting. */
static void perf_settings(char *out, size_t len)
{
    extern int g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows, g_cfg_fx_sunlight, g_cfg_fx_heat;
    extern int g_cfg_fx_water_warp, g_cfg_fx_grass;
    extern int g_cfg_hdtex, g_cfg_framecap30, g_cfg_fog, g_cfg_widescreen;
    extern float g_cfg_drawdist;
    int stereo = 0, n3ds = -1;
    const int dd10 = (int) (g_cfg_drawdist * 10.0f + 0.5f);   /* once per log line, never per frame */
#if defined(PLATFORM_3DS)
    static int s_n3ds = -1;
    if (s_n3ds < 0) { _Bool b = 0; APT_CheckNew3DS(&b); s_n3ds = b ? 1 : 0; }
    n3ds = s_n3ds;
    stereo = gfx3dsStereoActive();
#endif
    /* fx: water, glow, shadows, sunlight, heat, then p = the water ripple (fx_water_warp) and d = ground
     * detail (fx_ground). The rays field (r) left with the sun streaks (2026-12-22): a perf.log line reads
     * w g s l h p d from here on. */
    snprintf(out, len, "dd=%d.%d stereo=%d n3ds=%d fx=w%dg%ds%dl%dh%dp%dd%d hd=%d cap30=%d fog=%d ws=%d",
             dd10 / 10, dd10 % 10, stereo, n3ds, g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_shadows,
             g_cfg_fx_sunlight, g_cfg_fx_heat, g_cfg_fx_water_warp, g_cfg_fx_grass, g_cfg_hdtex, g_cfg_framecap30,
             g_cfg_fog, g_cfg_widescreen);
}

static void perf_log_line(void)
{
    char num[112], set[112], line[288];
    if (!s_perf_session) {
        snprintf(line, sizeof line, "# perf.log session t=%u unix=%ld: fps/worst/cpu/gpu in ms over the line's span; "
                 "over33 = frames over 35 ms; wr = the previous write, self = the readout's last text update, in us",
                 perf_uptime_s(), (long) time(NULL));
        perf_log_append(line);
        s_perf_session = 1;
    }
    tperf_logfields(&s_perf, PERF_LOG_WINS, num, sizeof num);
    perf_settings(set, sizeof set);
    snprintf(line, sizeof line, "t=%u unix=%ld warp=%d paused=%d %s %s wr=%u self=%u", perf_uptime_s(),
             (long) time(NULL), s_perf_warp, s_perf_paused, num, set, s_perf_wr_us,
             (unsigned) (((uint64_t) s_perf_self * 1000000u) / PERF_TPS));
    perf_log_append(line);
}

void turok_perf_game(int warp_id, int paused)
{
    if (g_turok_perf_on != 2) return;
    if (warp_id != s_perf_warp && s_perf_warp != -1) s_perf_flush_req = 1;
    if (paused && !s_perf_paused) s_perf_flush_req = 1;
    s_perf_warp = warp_id;
    s_perf_paused = paused;
}

static void perf_log_exit(void) { if (g_turok_perf_on == 2) perf_log_flush(); }

/* Twice a second, when a window closes: the readout text, and in its turn a perf.log line (mode 2) and the
 * 10 s boot.log line (cfg debug). The divides and the formatting live here, off the per-frame path. */
static __attribute__((noinline)) void perf_window_closed(void)
{
    tperf_lines(&s_perf, s_perf_text);
    s_perf_serial++;
    if (g_turok_perf_on == 2 && ++s_perf_logwin >= PERF_LOG_WINS) {
        s_perf_logwin = 0;
        perf_log_line();
        if (s_perf_paused) s_perf_flush_req = 1;   /* nothing to disturb while paused: write it now */
    }
    if (++s_perf_dbgwin >= TPERF_WINDOWS) {
        extern int g_cfg_debug;
        char num[112];
        s_perf_dbgwin = 0;
        if (g_cfg_debug) {
            tperf_logfields(&s_perf, TPERF_WINDOWS, num, sizeof num);
#if defined(PLATFORM_3DS)
            plat3dsLogv("[perf] %s", num);
#else
            fprintf(stderr, "[perf] %s\n", num);
#endif
        }
    }
}

/* The player changed the setting (or it was loaded on): reset on the way on, flush perf.log on the way off. */
static __attribute__((noinline)) void perf_switch(int mode)
{
    static int s_atexit;
    if (g_turok_perf_on == 2) perf_log_flush();
    if (!g_turok_perf_on) {
        tperf_init(&s_perf, PERF_TPS);
        memset(s_perf_text, 0, sizeof s_perf_text);
        s_perf_primed = 0;
        s_perf_logwin = s_perf_dbgwin = 0;
    }
#if defined(PLATFORM_3DS)
    c3d_ctx_gpu_watch(mode != 0);
#endif
    if (mode == 2 && !s_atexit) { atexit(perf_log_exit); s_atexit = 1; }
    g_turok_perf_on = mode;
}

/* Once per frame start while the readout is on (or being switched): integer adds and compares only. */
static __attribute__((noinline)) void turok_perf_frame(void)
{
    uint32_t now, gpu = TPERF_NONE;
    const int mode = (g_cfg_perf_readout >= 0 && g_cfg_perf_readout <= 2) ? g_cfg_perf_readout : 0;

    if (mode != g_turok_perf_on) {
        perf_switch(mode);
        if (!mode) return;
    }

    now = perf_now();
#if defined(PLATFORM_3DS)
    {   uint32_t span;   /* the GPU span the queue callback measured since the last frame start, if any */
        if (c3d_ctx_gpu_span(&s_perf_gpu_seq, &span)) gpu = span;
    }
#endif
    if (s_perf_primed && tperf_feed(&s_perf, now - s_perf_last, s_perf_wait, gpu)) perf_window_closed();
    if (g_turok_perf_on == 2 && s_perf_flush_req) {
        s_perf_flush_req = 0;
        perf_log_flush();
    }
    s_perf_last = perf_now();   /* the readout's own text and log work is not charged to the next frame */
    s_perf_wait = 0;
    s_perf_primed = 1;
}
