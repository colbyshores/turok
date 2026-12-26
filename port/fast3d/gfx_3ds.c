/*
 * gfx_3ds.c — Perfect Dark window manager for the Nintendo 3DS (libctru +
 * Citro3D). Implements `struct GfxWindowManagerAPI`, replacing gfx_sdl2.cpp.
 *
 * Owns C3D init, the three render targets (top-left, top-right for stereo, and
 * the bottom screen), the 3D-slider read, the APT main-loop / event handling,
 * and frame timing. The actual C3D_FrameBegin/End live in the renderer
 * (gfx_citro3d.cpp) which performs the per-eye replay; the swap hooks here are
 * intentionally no-ops. See CLAUDE.md §6.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <3ds.h>
#include <citro3d.h>

#include "gfx_window_manager_api.h"
#include "gfx_3ds.h"
#include "turok_dev.h"

#define DISPLAY_TRANSFER_FLAGS(scaling) \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(scaling))

static C3D_RenderTarget *sTopLeft  = NULL;
static C3D_RenderTarget *sTopRight = NULL;
static int sTopScale = 1;
static int sTopColScale = 1;
static C3D_RenderTarget *sBottom   = NULL;

static bool  sStereoActive = false;
static float sStereoLevel  = 0.0f;
static bool  sStereoEnabled = true;   // master toggle (config/arg)

static int   sTargetFps = 60;

// ── Bottom-screen backlight (battery) ──────────────────────────────────────
// The bottom screen shows the map, the HUD if the player moved it there, or the pad-rebind buttons, and is lit only while
// it shows something (gfx_3ds_handle_events). ★ Leaving the game (HOME menu: ONSUSPEND, sleep: ONSLEEP) powers it back on, or the
// HOME menu's bottom screen would stay dark; on return it is decided again.
static aptHookCookie s_lcd_hook;
static void lcd_set_bottom(int on) {
    if (R_SUCCEEDED(gspLcdInit())) {                       // transient gsp::Lcd session (standard idiom)
        if (on) GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
        else    GSPLCD_PowerOffBacklight(GSPLCD_SCREEN_BOTTOM);
        gspLcdExit();
    }
}
// What the panel was last lit for: 1 = content, 0 = none (off), -1 = decide again at the next frame.
static int s_bl_content = -1;
extern void gfx_citro3d_bottom_lost(void);
static void lcd_apt_hook(APT_HookType hook, void *param) {
    (void)param;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP)    // HOME menu / sleep → give the bottom screen back
        lcd_set_bottom(1);
    else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {  // back in the game
        lcd_set_bottom(0);
        gfx_citro3d_bottom_lost();   // the panel's retained picture is not trusted after the HOME menu: redraw it
        s_bl_content = -1;           // and re-light it at the next frame if it has content
    }
}

// ---------------------------------------------------------------------------

void *gfx3dsTopTarget(int eye) {
    return eye == 0 ? sTopLeft : sTopRight;
}
int gfx3dsTopScale(void) {
    return sTopScale;
}
int gfx3dsTopColScale(void) {
    return sTopColScale;
}
void *gfx3dsBottomTarget(void) {
    return sBottom;
}
float gfx3dsStereoLevel(void) {
    return sStereoLevel;
}
int gfx3dsStereoActive(void) {
    return sStereoActive ? 1 : 0;
}
static bool sWideModel;   // every console but the Old 2DS has the 800-column mode
int gfx3dsWideOffered(void) {
    return sWideModel && sStereoLevel <= 0.0f;
}

// ---------------------------------------------------------------------------

// The eyes' targets: 240 x 400 (portrait; the vertex program turns the picture). 2x ANTIALIASING, as in ../t2k and
// ../mdk-sdl: they are twice as wide, and the display transfer that brings a finished eye to the screen averages each
// pair of samples into one pixel (SCALE_X). That axis is the panel's 240 lines. The CPU does nothing for it; the GPU
// fills twice the samples. VRAM: 750 KB per eye for colour and as much for depth. Not inside a citro3d frame.
// 800 PIXELS (turok.cfg `wide800`, slider down): the panel's other axis has 800 columns when it shows one picture instead
// of two (gfxSetWide). One target of 800 rows takes the place of the two eyes', so the VRAM is the same.
static bool topTargetsMake(int scale, bool wide) {
    const u32 flags = DISPLAY_TRANSFER_FLAGS(scale > 1 ? GX_TRANSFER_SCALE_X : GX_TRANSFER_SCALE_NO);
    const int rows = wide ? 800 : 400;
    sTopLeft  = C3D_RenderTargetCreate(240 * scale, rows, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    sTopRight = wide ? NULL : C3D_RenderTargetCreate(240 * scale, rows, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if ((scale > 1 || wide) && (!sTopLeft || (!wide && !sTopRight))) {
        if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);
        if (sTopRight) C3D_RenderTargetDelete(sTopRight);
        sTopLeft = sTopRight = NULL;
        return false;
    }
    sTopScale = scale;
    sTopColScale = wide ? 2 : 1;
    if (sTopLeft)  C3D_RenderTargetSetOutput(sTopLeft,  GFX_TOP, GFX_LEFT,  flags);
    if (sTopRight) C3D_RenderTargetSetOutput(sTopRight, GFX_TOP, GFX_RIGHT, flags);
    plat3dsLogv("[tgfx3ds] top targets %dx%d, VRAM free %u KB", 240 * scale, rows, (unsigned)(vramSpaceFree() >> 10));
    return true;
}
static bool sTopWants2x, sTopWantsWide;   // the settings the targets were last made for
static void topTargetsMakeWanted(void) {  // short of VRAM: without the antialiasing, then without the 800 columns
    if (topTargetsMake(sTopWants2x ? 2 : 1, sTopWantsWide)) return;
    if (sTopWantsWide && topTargetsMake(1, true)) return;
    topTargetsMake(1, false);
}
static void topTargetsFollowSetting(void) {
    extern int g_cfg_antialias, g_cfg_wide800;
    extern int gfx_citro3d_in_frame(void);
    extern void gfx_citro3d_top_targets_lost(void);
    const bool want2x = g_cfg_antialias != 0, wantWide = g_cfg_wide800 && gfx3dsWideOffered();
    if ((want2x == sTopWants2x && wantWide == sTopWantsWide) || gfx_citro3d_in_frame()) return;
    sTopWants2x = want2x;
    sTopWantsWide = wantWide;
    if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);     // waits for the GPU and the last picture's swap
    if (sTopRight) C3D_RenderTargetDelete(sTopRight);
    sTopLeft = sTopRight = NULL;
    gfx_citro3d_top_targets_lost();
    topTargetsMakeWanted();
}

static void gfx_3ds_init(const struct GfxWindowInitSettings *settings) {
    (void)settings;

    // Run the New 3DS at full clock + extra L2 cache if available (no-op on O3DS).
    osSetSpeedupEnable(true);

    // gfxInit(..., true) puts the screen framebuffers in VRAM (0x1F000000+),
    // NOT at the start of the linear heap. gfxInitDefault() uses the linear heap
    // WITHOUT registering the buffers with linearAlloc's bookkeeping, so
    // citro3d's linearAlloc calls (13 sites in gfx_citro3d) return overlapping
    // addresses and the GPU's display transfer overwrites them with the screen
    // image — a hardware-only corruption (emulators don't model the overlap).
    // (Rosetta: the Forsaken 3DS port hit and fixed exactly this.)
    plat3dsBootLog("[tgfx3ds] gfxInit: enter");
    gfxInit(GSP_BGR8_OES, GSP_BGR8_OES, true);
    plat3dsBootLog("[tgfx3ds] gfxInit: done");
    gfxSet3D(true); // enable the stereo display; per-frame we toggle via gfxSet3D
    plat3dsBootLog("[tgfx3ds] C3D_Init: enter");
    /* Command-buffer sizing is the stereo crash bound. Citro3d accumulates a whole eye
     * replay into one GPU command segment, and C3D_FrameSplit only SUBDIVIDES that buffer
     * at the current offset (measured: a split at 112054 of 119120 words left a 7056-word
     * remainder for the next segment). Stereo therefore needs the TOTAL of both eyes'
     * commands inside one allocation: ~112K words/eye on the legal screen (measured
     * segOff at cmd 290), ~230K/eye in the dense temple cinematic. *4 gave a ~119K-word
     * segment — one eye — which is why stereo died in GPUCMD_Add (Luma dumps 00000045/46:
     * svcBreak at GPUCMD_AddInternal from replayRange) while mono passed. *16 gives a
     * ~500K-word segment; both eyes fit with headroom, and the mid-replay backstop splits
     * never fire (0 measured across legal + temple stereo cycles). Cost: +3MB of linear
     * heap (linFree after tex init 4087KB -> 1015KB), the budget the texture arena shares —
     * watched via the MEM log line; no texture upload failures at this size. */
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 16)) {
        plat3dsBootLog("[tgfx3ds] C3D_Init FAILED at the x16 command-buffer size");
    }
    plat3dsBootLog("[tgfx3ds] C3D_Init: done");

    // Top screen GPU framebuffers are 240 wide x 400 tall (portrait). We render
    // rotated (see the vertex-shader transform). Depth+stencil per target.
    /* DIAGNOSTIC ORDER: the BOTTOM target is created FIRST. The bottom screen is not the stereo
     * top and is always powered, so if the bottom target succeeds and the TOP one hangs, the
     * blocker is the top-screen path (the display being blanked / the stereo top), not the
     * allocation itself. The heap has room (linFree > want), so exhaustion is already ruled out. */
    { char b[160];
      snprintf(b, sizeof b, "[tgfx3ds] RT create: enter linFree=%u want=%u",
               (unsigned) linearSpaceFree(),
               (unsigned)(240*400*4 + 240*400*4 + 240*320*4 + 240*320*4));
      plat3dsBootLog(b); }
    sBottom   = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    plat3dsBootLog("[tgfx3ds] RT create: bottom done");

    /* DIAGNOSTIC: the display-transfer setup is bracketed. C3D_RenderTargetSetOutput drives the
     * GPU's display transfer for a screen; on a console whose top screen is BLANKED (the ATM
     * reports lid closed_blanked) the top screen's transfer may never signal completion. The
     * bottom screen is always powered, so it is set first: if the bottom completes and a top one
     * hangs, the blocker is the blanked top screen's display transfer, not the allocation. */
    plat3dsBootLog("[tgfx3ds] setoutput: bottom enter");
    C3D_RenderTargetSetOutput(sBottom,   GFX_BOTTOM, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS(GX_TRANSFER_SCALE_NO));
    plat3dsBootLog("[tgfx3ds] setoutput: bottom done");
    { extern int g_cfg_antialias; sTopWants2x = g_cfg_antialias != 0; }
    topTargetsMakeWanted();          // 400 columns: the slider is not read yet
    { u8 model = CFG_MODEL_2DS;
      if (R_SUCCEEDED(cfguInit())) { CFGU_GetSystemModel(&model); cfguExit(); }
      sWideModel = model != CFG_MODEL_2DS; }
    plat3dsBootLog("[tgfx3ds] setoutput: top done");

    plat3dsBootLog("[tgfx3ds] init: RTs created");

    // Nothing on the bottom screen yet: its backlight is off (battery).
    plat3dsBootLog("[tgfx3ds] init: backlight enter");
    lcd_set_bottom(0);
    plat3dsBootLog("[tgfx3ds] init: backlight done");
    plat3dsBootLog("[tgfx3ds] init: aptHook enter");
    aptHook(&s_lcd_hook, lcd_apt_hook, NULL);
    plat3dsBootLog("[tgfx3ds] init: aptHook done");
}

static void gfx_3ds_close(void) {
    // Restore the bottom backlight before we exit — the HOME menu / Homebrew Launcher needs it lit, and a
    // direct exit() (pause-menu "quit game") does NOT fire APTHOOK_ONSUSPEND, so we must power it on here.
    // Covers every teardown path (HOME-close AND pause-quit, which both call gfx_3ds_close).
    lcd_set_bottom(1);
    aptUnhook(&s_lcd_hook);
    C3D_Fini();
    gfxExit();
}

static int gfx_3ds_get_display_mode(int modenum, int *w, int *h) {
    (void)modenum;
    *w = 400; *h = 240;
    return 1;
}
static int gfx_3ds_get_current_display_mode(int *w, int *h) {
    *w = 400; *h = 240;
    return 1;
}
static int gfx_3ds_get_num_display_modes(void) { return 1; }

static int32_t gfx_3ds_get_fullscreen_state(void) { return 1; }
static void gfx_3ds_set_fullscreen_changed_callback(void (*cb)(bool)) { (void)cb; }
static void gfx_3ds_set_fullscreen(bool enable) { (void)enable; }
static void gfx_3ds_set_fullscreen_exclusive(bool exc) { (void)exc; }
static void gfx_3ds_set_fullscreen_flag(int32_t mode) { (void)mode; }
static int32_t gfx_3ds_get_fullscreen_flag_mode(void) { return 1; }
static int32_t gfx_3ds_get_maximized_state(void) { return 0; }
static void gfx_3ds_set_maximize(bool enable) { (void)enable; }
static void gfx_3ds_get_active_window_refresh_rate(uint32_t *rr) { if (rr) *rr = 60; }
static void gfx_3ds_set_cursor_visibility(bool v) { (void)v; }
static void gfx_3ds_set_closest_resolution(int32_t w, int32_t h, bool c) { (void)w; (void)h; (void)c; }
static void gfx_3ds_set_dimensions(uint32_t w, uint32_t h, int32_t x, int32_t y) { (void)w; (void)h; (void)x; (void)y; }
static void gfx_3ds_get_dimensions(uint32_t *w, uint32_t *h, int32_t *x, int32_t *y) {
    if (w) *w = 400; if (h) *h = 240; if (x) *x = 0; if (y) *y = 0;
}
static void gfx_3ds_get_centered_positions(int32_t w, int32_t h, int32_t *x, int32_t *y) {
    (void)w; (void)h; if (x) *x = 0; if (y) *y = 0;
}

static void gfx_3ds_handle_events(void) {
    extern int g_turok_quit_requested;   // pause-menu "quit game" → clean exit to HOME (same path as HOME-close)
    if (!aptMainLoop() || g_turok_quit_requested) {
        // HOME-menu close / power / pause-menu quit → return to the homebrew menu. videoShutdown() does NOT call
        // wmAPI->close, so C3D/gfx were never torn down on exit: the GSP event thread kept running and
        // faulted (gspWaitForAnyEvent → syncArbitrateAddress) when svcExitProcess unmapped its stack —
        // the quit crash (Luma data-abort, far≈sp). The standard teardown (C3D_Fini + gfxExit) stops the
        // GSP thread cleanly before exit. (Do NOT C3D_FrameSync here — after HOME-close no new frame is
        // submitted, so it blocks forever → the "closing software" hang.)
        extern void audioThreadStop(void);  // join OUR audio worker (no-op if PD_AUDIO_THREAD=0); it is
        audioThreadStop();                  // JOINABLE, so left running it would also crash on svcExitProcess
        extern void turokHdShutdown(void);  // join the HD pack reader for the same reason
        turokHdShutdown();
#ifdef THREEDS_UPDATER
        extern void turokUpdaterShutdown(void);  // and the self-updater's worker (a check, a download, or the
        turokUpdaterShutdown();                  // idle worker of an installed update waiting for this restart)
#endif
        // ★ THEN stop libctru's OWN internal ndsp thread via ndspExit() (audioClose): ndspInit() spawns it,
        // and if it's still running its update loop when svcExitProcess unmaps memory it data-aborts on its
        // own stack (Luma quit dump: DFSR=0x805 write/translation, PC in ndspiReadChnState←ndspUpdateCapture,
        // far≈sp — the exact crash the user hit). audioThreadStop() only joins OUR producer, not this
        // library-internal thread; audioClose() is idempotent (sReady) and must run AFTER it so we're not
        // feeding ndsp during teardown. Mirrors ../perfect_dark's §36.5 fix.
        extern void audioClose(void);
        audioClose();
        gfx_3ds_close();   // C3D_Fini() + gfxExit() — joins/stops the GSP event thread before we exit
        exit(0);
    }

    { extern void input3dsScan(void); input3dsScan(); }   // poll HID -> the inputSetState seam each frame

    // The bottom backlight is lit ONLY while the bottom screen shows something: the gamepad-rebind touch buttons
    // while a capture is armed (the "press a button" window), or any content the last frame presented or kept on
    // the second screen (the bottom-screen map). Edge-only so we don't hit gspLcdInit/Exit every frame.
    { extern int g_padbind_capture_action;
      extern int gfx_citro3d_bottom_lit(void);
      int active = (g_padbind_capture_action >= 0 || gfx_citro3d_bottom_lit()) ? 1 : 0;
      if (active != s_bl_content) {
          lcd_set_bottom(active);
          s_bl_content = active;
          plat3dsLogv("[bottom] backlight %s", active ? "on" : "off");
      }
    }

    // 3D slider: osGet3DSliderState() returns garbage in Mandarine, so clamp.
    float s = osGet3DSliderState();
    if (s < 0.0f || s > 1.0f || s != s /* NaN */) s = 0.0f;
#if TUROK_DEV
    // turok.dev.cfg `wide_flip N`: every N seconds the next of 400, 800, 400, 3D slider up, then the four with antialiasing
    { extern int g_cfg_wide_flip, g_cfg_wide800, g_cfg_antialias;
      if (g_cfg_wide_flip > 0) {
          const u32 k = (u32)(svcGetSystemTick() / SYSCLOCK_ARM11) / (u32)g_cfg_wide_flip & 7;
          g_cfg_wide800 = k & 1;
          g_cfg_antialias = k >> 2;
          s = (k & 3) == 3 ? 0.7f : 0.0f;
      } }
#endif
    sStereoLevel = s;
    topTargetsFollowSetting();
    sStereoActive = sStereoEnabled && (s > 0.0f) && (sTopRight != NULL);
    { extern void turok3dsLatchStereoCfg(void); turok3dsLatchStereoCfg(); }

    // Toggle the parallax barrier each frame: off when mono so we only draw the
    // left target once (the single-pass fast path), on when the slider is up.
    // gfxSetWide and gfxSet3D write the same mode, so only the one that applies is called.
    if (sTopColScale > 1) gfxSetWide(true);
    else gfxSet3D(sStereoActive);
}

static bool gfx_3ds_start_frame(void) {
    return true;
}
static void gfx_3ds_swap_buffers_begin(void) {} // present is C3D_FrameEnd in the renderer
static void gfx_3ds_swap_buffers_end(void) {}

static double gfx_3ds_get_time(void) {
    // Use the CPU tick directly rather than osGetTime() — PD's libultra defines
    // its own osGetTime (which wins at link), so its units aren't libctru's ms.
    // Only used for the FPS-counter delta, so the exact epoch doesn't matter.
    return svcGetSystemTick() / (double)SYSCLOCK_ARM11; // seconds
}
static int32_t gfx_3ds_get_target_fps(void) { return sTargetFps; }
static void gfx_3ds_set_target_fps(int fps) { sTargetFps = fps; }
static bool gfx_3ds_can_disable_vsync(void) { return false; }
static void *gfx_3ds_get_window_handle(void) { return (void *)sTopLeft; }
static void gfx_3ds_set_window_title(const char *title) { (void)title; }
static int gfx_3ds_get_swap_interval(void) { return 1; }
static bool gfx_3ds_set_swap_interval(int interval) { (void)interval; return true; }

// ---------------------------------------------------------------------------

struct GfxWindowManagerAPI gfx_3ds = {
    gfx_3ds_init,
    gfx_3ds_close,
    gfx_3ds_get_display_mode,
    gfx_3ds_get_current_display_mode,
    gfx_3ds_get_num_display_modes,
    gfx_3ds_get_fullscreen_state,
    gfx_3ds_set_fullscreen_changed_callback,
    gfx_3ds_set_fullscreen,
    gfx_3ds_set_fullscreen_exclusive,
    gfx_3ds_set_fullscreen_flag,
    gfx_3ds_get_fullscreen_flag_mode,
    gfx_3ds_get_maximized_state,
    gfx_3ds_set_maximize,
    gfx_3ds_get_active_window_refresh_rate,
    gfx_3ds_set_cursor_visibility,
    gfx_3ds_set_closest_resolution,
    gfx_3ds_set_dimensions,
    gfx_3ds_get_dimensions,
    gfx_3ds_get_centered_positions,
    gfx_3ds_handle_events,
    gfx_3ds_start_frame,
    gfx_3ds_swap_buffers_begin,
    gfx_3ds_swap_buffers_end,
    gfx_3ds_get_time,
    gfx_3ds_get_target_fps,
    gfx_3ds_set_target_fps,
    gfx_3ds_can_disable_vsync,
    gfx_3ds_get_window_handle,
    gfx_3ds_set_window_title,
    gfx_3ds_get_swap_interval,
    gfx_3ds_set_swap_interval,
};
