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
#include "plat_3ds.h"
#include "turok_log.h"
#include "turok_config.h"
#include "turok_dev.h"
#include "turok_hdtex.h"
#include "turok_padbinds.h"
#include "turok_updater.h"
#include "turok_audio.h"
#include "input.h"
#include "gfx_citro3d.h"

#define DISPLAY_TRANSFER_FLAGS(scaling) \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(scaling))

static C3D_RenderTarget *sTopLeft  = NULL;
static C3D_RenderTarget *sTopRight = NULL;
static int sTopScale = 1;
static int sTopH = 400;               // the top targets' logical landscape WIDTH (their portrait height): 400, or 800 in wide mode
static C3D_RenderTarget *sBottom   = NULL;

static bool  sStereoActive = false;
static float sStereoLevel  = 0.0f;
static bool  sStereoEnabled = true;   // master toggle (config/arg)

// 800px wide mode (issue #8). The 3D slider doubles as its switch when the option is on; see topTargetsFollow.
static bool  sWideActive = false;     // the targets and the LCD are in wide mode

// ── Bottom-screen backlight (battery) ──────────────────────────────────────
// The bottom screen shows the map, the HUD if the player moved it there, or the pad-rebind buttons, and is lit only while
// it shows something (gfx_3ds_handle_events). ★ Leaving the game (HOME menu: ONSUSPEND, sleep: ONSLEEP) powers it back on, or the
// HOME menu's bottom screen would stay dark; on return it is decided again.
// The Old 2DS (issue #9) is one wedge with ONE LCD panel and one backlight shared by both sections: powering the
// bottom backlight off blanks the whole display while the game and its sound keep running. There - and on a console
// whose model query failed - the bottom backlight is never powered off; lighting it uses the bottom bit, which drives
// the shared panel. The clamshells keep powering only the bottom section on and off.
static aptHookCookie s_lcd_hook;
static void lcd_set_bottom(int on) {
    if (plat3dsSinglePanel()) {
        if (!on) return;                                   // one shared backlight: never power it off
        if (R_SUCCEEDED(gspLcdInit())) {                   // transient gsp::Lcd session (standard idiom)
            GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
            gspLcdExit();
        }
        return;
    }
    if (R_SUCCEEDED(gspLcdInit())) {                       // transient gsp::Lcd session (standard idiom)
        if (on) GSPLCD_PowerOnBacklight(GSPLCD_SCREEN_BOTTOM);
        else    GSPLCD_PowerOffBacklight(GSPLCD_SCREEN_BOTTOM);
        gspLcdExit();
    }
}
// What the panel was last lit for: 1 = content, 0 = none (off), -1 = decide again at the next frame.
static int s_bl_content = -1;
static const char *lcd_bottom_state(int on) {
    if (plat3dsSinglePanel())
        return plat3dsIsOld2DS() ? "stays on (one LCD panel)" : "stays on (model unknown)";
    return on ? "on" : "off";
}
static void lcd_apt_hook(APT_HookType hook, void *param) {
    (void)param;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP)    // HOME menu / sleep → give the bottom screen back
        lcd_set_bottom(1);
    else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {  // back in the game
        lcd_set_bottom(0);           // clamshells go dark again; the Old 2DS stays lit (one shared panel)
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
int gfx3dsWideActive(void) {
    return sWideActive ? 1 : 0;
}
int gfx3dsTopHeight(void) {
    return sTopH;
}

// ---------------------------------------------------------------------------

// The eyes' targets: 240 x 400 (portrait; the vertex program turns the picture). 2x ANTIALIASING, as in ../t2k and
// ../mdk-sdl: they are twice as wide, and the display transfer that brings a finished eye to the screen averages each
// pair of samples into one pixel (SCALE_X). That axis is the panel's 240 lines. The CPU does nothing for it; the GPU
// fills twice the samples. VRAM: 768 KB per eye for colour and as much for depth. Not inside a citro3d frame.
//
// The 800px wide mode (issue #8) is the same portrait trick at double height: ONE 240 x 800 target, no right eye,
// no parallax barrier. The panel's wide mode shows the 800 landscape columns as two scanlines each, so the
// portrait target is twice as tall and the same SCALE_X transfer still averages each AA pair. Wide and stereo
// are mutually exclusive (libctru's gfxSetWide enforces that on the LCD side; topTargetsSet does on ours).
static bool topTargetsMake(bool wide, int scale) {
    const u32 flags = DISPLAY_TRANSFER_FLAGS(scale > 1 ? GX_TRANSFER_SCALE_X : GX_TRANSFER_SCALE_NO);
    const int h = wide ? 800 : 400;
    sTopLeft  = C3D_RenderTargetCreate(240 * scale, h, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    sTopRight = wide ? NULL : C3D_RenderTargetCreate(240 * scale, h, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!sTopLeft || (!wide && !sTopRight)) {
        if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);
        if (sTopRight) C3D_RenderTargetDelete(sTopRight);
        sTopLeft = sTopRight = NULL;
        return false;
    }
    sTopScale = scale; sTopH = h; sWideActive = wide;
    if (sTopLeft)  C3D_RenderTargetSetOutput(sTopLeft,  GFX_TOP, GFX_LEFT,  flags);
    if (sTopRight) C3D_RenderTargetSetOutput(sTopRight, GFX_TOP, GFX_RIGHT, flags);
    turokLog("[tgfx3ds] top targets %dx%d%s, VRAM free %u KB", 240 * scale, h,
             wide ? " WIDE" : "", (unsigned)(vramSpaceFree() >> 10));
    return true;
}
static bool sTopWants2x;             // the setting the targets were last made for
static bool sWideCfgPrev;            // the wide setting the wish was last computed against
static int  sWidePending;            // consecutive frames the wish has disagreed with the mode
static bool sWideGiveUp;             // wide mode failed once (VRAM, or the LCD mode refused): no more attempts this run
static bool sTopBroken;              // the last remake left NO top target: topTargetsFollow retries the remake every frame

// A remake that could not make ANY top target: the renderer has nothing to draw into. Log ONCE —
// topTargetsFollow calls the remake again every frame until one succeeds, and a log line per frame would
// be an SD write per frame on the appliance card (CLAUDE.md 11.2).
static void topTargetsFail(void) {
    if (sTopBroken) return;
    sTopBroken = true;
    turokLog("[tgfx3ds] top targets FAILED to allocate: retrying the remake every frame");
}

// Remake the top targets for the wanted mode. Only ever called between frames (the caller checks
// gfx_citro3d_in_frame). Deleting a target that is bound to a screen output drains the GPU command queue
// first: C3D_RenderTargetDelete -> C3D_RenderTargetDetachOutput -> C3D_RenderTargetSetOutput(NULL, ...) calls
// C3Di_WaitAndClearQueue(-1) outside a frame (vendored renderqueue.c), and the queue's own finish callback has
// presented the frame by then — so the last frame of the old mode is on the panel before its VRAM goes, and
// neither C3D_FrameSync nor a VBlank wait is needed here. The renderer drops everything derived from the old
// targets (gfx_citro3d_top_targets_lost) — the wide 480x800 colour buffer needs a whole VRAM bank, so the old
// scene-copy texture must be gone before the wide target asks for its memory. The LCD mode moves AFTER the
// new targets exist (see below): the mode is read when a finished frame swaps in, and nothing swaps between
// frames, so no present ever sees a mode without its targets.
static void topTargetsSet(bool wide, bool aa) {
    const int scale = aa ? 2 : 1;
    sTopWants2x = aa;
    if (sTopLeft)  C3D_RenderTargetDelete(sTopLeft);     // drains the GPU queue (the target is bound to an output)
    if (sTopRight) C3D_RenderTargetDelete(sTopRight);
    sTopLeft = sTopRight = NULL;
    gfx_citro3d_top_targets_lost();
    // No targets now: the state must not claim wide (or anything) until a make succeeds. topTargetsMake sets
    // both on success, so EVERY failure path below leaves the state non-wide with no target, and the renderer
    // skips frames until topTargetsFollow's retry makes one (gfx_citro3d_start_frame).
    sWideActive = false; sTopH = 400;
    // The target FIRST, then the LCD mode, then confirm it (vault 10-projects/turok/findings/
    // 800-column-top-screen-mode-and-mandarine.md): a wide screen whose target allocation failed shows
    // nothing, so a mode that cannot be fed is never set. libctru keeps 2D / 3D / wide in ONE exclusive mode
    // byte (gfxSet3D and gfxSetWide each set it whole), so gfxSetWide alone moves the panel both ways; the
    // gfxSet3D(false) is belt-and-braces for a libctru where wide and 3D were separate flags. gfxIsWide
    // confirms the byte took: the setter cannot fail in the linked libctru (a state store), and if it ever
    // does the run gives up on wide instead of showing garbage.
    if (wide) {
        if (topTargetsMake(true, scale)) {
            gfxSet3D(false);
            gfxSetWide(true);
            if (gfxIsWide()) { sTopBroken = false; return; }
            turokLog("[tgfx3ds] gfxSetWide(true) did not take: wide mode off for this run");
            sWideGiveUp = true;
            C3D_RenderTargetDelete(sTopLeft);            // the wide target the panel will not drive
            sTopLeft = NULL;
            sWideActive = false; sTopH = 400;            // the state must not claim wide without its target
        } else {
            turokLog("[tgfx3ds] 800px targets %dx800 did not fit in VRAM: wide mode off for this run", 240 * scale);
            sWideGiveUp = true;
        }
        if (topTargetsMake(false, scale) || topTargetsMake(false, 1)) { sTopBroken = false; return; }
        topTargetsFail();                                // the mode never moved: still the old non-wide one
        return;
    }
    if (topTargetsMake(false, scale) || topTargetsMake(false, 1)) {
        gfxSetWide(false);   // out of wide: the per-frame gfxSet3D re-enables stereo if the slider is up
        sTopBroken = false;
        return;
    }
    topTargetsFail();                                    // no targets at all; the entry reset already cleared wide
}

// ── 800px wide mode (issue #8) ──────────────────────────────────────────────────────────────
// With the option on and hardware that can drive the panel that way, the 3D slider doubles as the wide-mode
// switch: slider DOWN selects wide, slider UP returns to stereo. The two thresholds leave a dead band so a
// slider resting on the edge does not flip the mode every frame, and a wish commits only after it has HELD for
// WIDE_DEBOUNCE frames: remaking the targets is VRAM churn and a visible blank, and a slider crossing the
// threshold as a hand passes should not pay it. A config change or unsupported hardware commits at once —
// those are decisions, not slider noise. Antialiasing changes ride the same rebuild.
#define WIDE_ON_S     0.02f   // stereo -> wide at or below this slider value
#define WIDE_OFF_S    0.05f   // wide -> stereo above this one; between them the mode holds
#define WIDE_DEBOUNCE 2       // frames the wish must hold before it commits
static void topTargetsFollow(float slider) {
    if (gfx_citro3d_in_frame()) return;                 // never between FrameBegin and FrameEnd
    const bool want2x = g_cfg_antialias != 0;
    const bool supported = plat3dsWideSupported() && !sWideGiveUp;
    const bool cfgOn = g_cfg_wide != 0;
    const bool cfgChanged = cfgOn != sWideCfgPrev;
    bool want;
    sWideCfgPrev = cfgOn;
    if (!supported || !cfgOn) want = false;
    else if (sWideActive)     want = slider <= WIDE_OFF_S;    // hold wide through the dead band
    else                      want = slider <= WIDE_ON_S;     // enter wide only clearly below it
    if (want == sWideActive) {
        sWidePending = 0;
        // the antialiasing row changed, OR the last remake left no targets at all: retry every frame
        if (!sTopLeft || want2x != sTopWants2x) topTargetsSet(want, want2x);
        return;
    }
    if (!cfgChanged && supported && ++sWidePending < WIDE_DEBOUNCE) return;
    sWidePending = 0;
    topTargetsSet(want, want2x);
}

// The per-frame LCD mode write — the tail of gfx_3ds_handle_events, split out so the state machine is
// testable (tools/test_wide_mode.py). The libctru mode byte is exclusive (see topTargetsSet): a wide frame
// re-asserts wide (gfxSet3D(false) would drop the panel to plain 2D), a non-wide frame hands stereo to
// gfxSet3D. Both calls are pure state stores; the present reads the byte when the frame's queue finishes.
static void topModeLcdRefresh(void) {
    if (sWideActive) gfxSetWide(true);
    else gfxSet3D(sStereoActive);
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
    turokLog("[tgfx3ds] screens and GPU: start");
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
        turokLog("[tgfx3ds] C3D_Init FAILED at the x16 command-buffer size");
    }

    // Top screen GPU framebuffers are 240 wide x 400 tall (portrait). We render
    // rotated (see the vertex-shader transform). Depth+stencil per target.
    sBottom   = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(sBottom,   GFX_BOTTOM, GFX_LEFT,  DISPLAY_TRANSFER_FLAGS(GX_TRANSFER_SCALE_NO));
    sTopWants2x = g_cfg_antialias != 0;
    sWideCfgPrev = g_cfg_wide != 0;   // the first frame sees no config change; the slider decides from there
    if (!topTargetsMake(false, sTopWants2x ? 2 : 1)) topTargetsMake(false, 1);

    // Nothing on the bottom screen yet: its backlight is off (battery) — except on the Old 2DS (one shared panel),
    // where it stays on. Ask the model before the first gsp::Lcd call or the APT hook is registered.
    (void)plat3dsSinglePanel();
    lcd_set_bottom(0);
    aptHook(&s_lcd_hook, lcd_apt_hook, NULL);
    turokLog("[tgfx3ds] screens and GPU: done");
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

static void gfx_3ds_get_dimensions(uint32_t *w, uint32_t *h) { *w = sWideActive ? 800u : 400u; *h = 240; }
// The panel is the same physical 400x240 in both modes — wide mode doubles the columns into scanlines, it does
// not widen the picture — so the projection and the HUD stay at the physical 5:3 even while the render buffer
// is 800x240 (issue #8; gfx_start_frame publishes this as g_turok_aspect).
static float gfx_3ds_get_aspect(void) { return 400.0f / 240.0f; }

static void gfx_3ds_handle_events(void) {
    // The HOME menu's close, the power button, the pause menu's "quit game": back to the HOME menu.
    if (!aptMainLoop() || g_turok_quit_requested) {
        // Every thread has to be gone before svcExitProcess takes the memory away: one still running then faults on
        // its own stack (a Luma dump at "quit"). No C3D_FrameSync here: after a HOME close no frame is submitted, so
        // it would wait for ever.
        audioThreadStop();
        turokHdShutdown();       // the texture packs' reader
#ifdef THREEDS_UPDATER
        turokUpdaterShutdown();  // the self-updater's worker (a check, a download, or an installed update's idle one)
#endif
        audioClose();            // libctru's own ndsp thread (ndspExit), after the thread that feeds it
        gfx_3ds_close();   // C3D_Fini() + gfxExit() — joins/stops the GSP event thread before we exit
        exit(0);
    }

    input3dsScan();   // poll HID -> the inputSetState seam each frame

    // The bottom backlight is lit ONLY while the bottom screen shows something: the gamepad-rebind touch buttons
    // while a capture is armed (the "press a button" window), or any content the last frame presented or kept on
    // the second screen (the bottom-screen map). Edge-only so we don't hit gspLcdInit/Exit every frame.
    {
      int active = (g_padbind_capture_action >= 0 || gfx_citro3d_bottom_lit()) ? 1 : 0;
      if (active != s_bl_content) {
          lcd_set_bottom(active);
          s_bl_content = active;
          turokLog("[bottom] backlight %s", lcd_bottom_state(active));
      }
    }

    // 3D slider: osGet3DSliderState() returns garbage in Mandarine, so clamp.
    float s = osGet3DSliderState();
    if (s < 0.0f || s > 1.0f || s != s /* NaN */) s = 0.0f;
#if TUROK_DEV
    // Profiling lever (turok.dev.cfg force_slider, -1..1): -1 reads the clamped hardware value above; 0 holds the
    // slider DOWN (mono; with `wide 1` the 800px single-eye target); 1 holds it UP (stereo). The override lands
    // here, BEFORE every consumer below — sStereoLevel, the stereo latch, topTargetsFollow's wide/stereo choice
    // and sStereoActive at the tail — so the whole mode state machine sees the forced value and a transition can
    // be driven without a physical slider (the wide hysteresis/debounce still apply). Compiled out when TUROK_DEV
    // is 0: a shipped build reads the hardware and nothing else.
    if (g_cfg_force_slider >= 0) s = (g_cfg_force_slider > 0) ? 1.0f : 0.0f;
#endif
    sStereoLevel = s;
    turok3dsLatchStereoCfg();
    topTargetsFollow(s);   // 800px mode + antialiasing: remakes the targets between frames when either changed

    // Stereo is the slider AND a right target to draw into: in wide mode there is none, so the single-pass
    // mono path takes the frame. The parallax barrier follows each frame: off when mono so we only draw the
    // left target once, on when the slider is up.
    sStereoActive = sStereoEnabled && (s > 0.0f) && (sTopRight != NULL);
    topModeLcdRefresh();
}

static void gfx_3ds_nothing(void) {}   // the frame opens and is presented in the renderer (C3D_FrameBegin / C3D_FrameEnd)

struct GfxWindowManagerAPI gfx_3ds = {
    gfx_3ds_init, gfx_3ds_handle_events, gfx_3ds_get_dimensions, gfx_3ds_nothing, gfx_3ds_nothing, NULL,
    gfx_3ds_get_aspect,
};
