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
static C3D_RenderTarget *sBottom   = NULL;

static bool  sStereoActive = false;
static float sStereoLevel  = 0.0f;
static bool  sStereoEnabled = true;   // master toggle (config/arg)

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
void *gfx3dsBottomTarget(void) {
    return sBottom;
}
float gfx3dsStereoLevel(void) {
    return sStereoLevel;
}
int gfx3dsStereoActive(void) {
    return sStereoActive ? 1 : 0;
}

// ---------------------------------------------------------------------------

// The eyes' targets: 240 x 400 (portrait; the vertex program turns the picture). 2x ANTIALIASING, as in ../t2k and
// ../mdk-sdl: they are twice as wide, and the display transfer that brings a finished eye to the screen averages each
// pair of samples into one pixel (SCALE_X). That axis is the panel's 240 lines. The CPU does nothing for it; the GPU
// fills twice the samples. VRAM: 768 KB per eye for colour and as much for depth. Not inside a citro3d frame.
static bool topTargetsMake(int scale) {
    const u32 flags = DISPLAY_TRANSFER_FLAGS(scale > 1 ? GX_TRANSFER_SCALE_X : GX_TRANSFER_SCALE_NO);
    sTopLeft  = C3D_RenderTargetCreate(240 * scale, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    sTopRight = C3D_RenderTargetCreate(240 * scale, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (scale > 1 && (!sTopLeft || !sTopRight)) {
        if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);
        if (sTopRight) C3D_RenderTargetDelete(sTopRight);
        sTopLeft = sTopRight = NULL;
        return false;
    }
    sTopScale = scale;
    if (sTopLeft)  C3D_RenderTargetSetOutput(sTopLeft,  GFX_TOP, GFX_LEFT,  flags);
    if (sTopRight) C3D_RenderTargetSetOutput(sTopRight, GFX_TOP, GFX_RIGHT, flags);
    plat3dsLogv("[tgfx3ds] top targets %dx400, VRAM free %u KB", 240 * scale, (unsigned)(vramSpaceFree() >> 10));
    return true;
}
static bool sTopWants2x;             // the setting the targets were last made for
static void topTargetsFollowSetting(void) {
    extern int g_cfg_antialias;
    extern int gfx_citro3d_in_frame(void);
    extern void gfx_citro3d_top_targets_lost(void);
    const bool want = g_cfg_antialias != 0;
    if (want == sTopWants2x || gfx_citro3d_in_frame()) return;
    sTopWants2x = want;
    if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);     // waits for the GPU
    if (sTopRight) C3D_RenderTargetDelete(sTopRight);
    sTopLeft = sTopRight = NULL;
    gfx_citro3d_top_targets_lost();
    if (!topTargetsMake(want ? 2 : 1)) topTargetsMake(1);
}

static void gfx_3ds_init(uint32_t width, uint32_t height) {
    (void)width; (void)height;

    // Run the New 3DS at full clock + extra L2 cache if available (no-op on O3DS).
    osSetSpeedupEnable(true);

    // gfxInit(..., true) puts the screen framebuffers in VRAM (0x1F000000+),
    // NOT at the start of the linear heap. gfxInitDefault() uses the linear heap
    // WITHOUT registering the buffers with linearAlloc's bookkeeping, so
    // citro3d's linearAlloc calls (13 sites in gfx_citro3d) return overlapping
    // addresses and the GPU's display transfer overwrites them with the screen
    // image — a hardware-only corruption (emulators don't model the overlap).
    // (Rosetta: the Forsaken 3DS port hit and fixed exactly this.)
    plat3dsBootLog("[tgfx3ds] screens and GPU: start");
    gfxInit(GSP_BGR8_OES, GSP_BGR8_OES, true);
    gfxSet3D(true); // enable the stereo display; per-frame we toggle via gfxSet3D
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

    // Top screen GPU framebuffers are 240 wide x 400 tall (portrait). We render
    // rotated (see the vertex-shader transform). Depth+stencil per target.
    sBottom   = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(sBottom,   GFX_BOTTOM, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS(GX_TRANSFER_SCALE_NO));
    { extern int g_cfg_antialias; sTopWants2x = g_cfg_antialias != 0; }
    if (!topTargetsMake(sTopWants2x ? 2 : 1)) topTargetsMake(1);

    // Nothing on the bottom screen yet: its backlight is off (battery).
    lcd_set_bottom(0);
    aptHook(&s_lcd_hook, lcd_apt_hook, NULL);
    plat3dsBootLog("[tgfx3ds] screens and GPU: done");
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

static void gfx_3ds_get_dimensions(uint32_t *w, uint32_t *h) { *w = 400; *h = 240; }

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
    sStereoLevel = s;
    sStereoActive = sStereoEnabled && (s > 0.0f) && (sTopRight != NULL);
    { extern void turok3dsLatchStereoCfg(void); turok3dsLatchStereoCfg(); }
    topTargetsFollowSetting();

    // Toggle the parallax barrier each frame: off when mono so we only draw the
    // left target once (the single-pass fast path), on when the slider is up.
    gfxSet3D(sStereoActive);
}

static void gfx_3ds_nothing(void) {}   // the frame opens and is presented in the renderer (C3D_FrameBegin / C3D_FrameEnd)

struct GfxWindowManagerAPI gfx_3ds = {
    gfx_3ds_init, gfx_3ds_handle_events, gfx_3ds_get_dimensions, gfx_3ds_nothing, gfx_3ds_nothing, NULL,
};
