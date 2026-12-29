#!/usr/bin/env python3
"""800px wide mode (issue #8): the top-target mode state machine, compiled from the REAL topTargetsMake /
topTargetsSet / topTargetsFollow (port/fast3d/gfx_3ds.c) against a mock libctru whose gfxTopMode is ONE
exclusive byte (MODE_2D / MODE_3D / MODE_WIDE), exactly as the linked libctru stores it (vault
10-projects/turok/findings/800-column-top-screen-mode-and-mandarine.md). Covers:
  * option OFF: the old behavior exactly — stereo targets, wide never attempted; AA row remakes at 2x;
  * option ON + supported: a config change commits at once; a slider wish commits only after WIDE_DEBOUNCE
    stable frames; the dead band holds the mode both ways; slider UP returns to stereo after the debounce;
  * the target is created BEFORE the LCD mode moves, and wide has no right-eye output;
  * unsupported hardware: never wide, no attempts;
  * VRAM cannot hold the wide pair: give up once, fall back to stereo, never try again;
  * the LCD refuses the mode: the wide target is deleted, the state says non-wide (never claims wide
    without its target);
  * nothing allocates: log once, retry the remake every frame, recover when memory returns;
  * never between FrameBegin and FrameEnd;
  * a failed remake FROM wide drops the wide claim with the targets, and the per-frame mode write
    (topModeLcdRefresh, the tail of handle_events) re-asserts wide / restores stereo."""
import re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent

# Source guard (re-review #2): the renderer must not OPEN a C3D frame without a top target (the retry in
# gfx_3ds runs between frames, so the same frame that lost the target must be skipped, not drawn into),
# and end_frame must replay nothing when no frame was opened.
cpp = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
sf = cpp[cpp.index("static void gfx_citro3d_start_frame"):cpp.index("// Close the left-eye list")]
ef = cpp[cpp.index("static void gfx_citro3d_end_frame"):cpp.index("// The top-left framebuffer")]
pyfail = []
if "gfx3dsTopTarget(0)" not in sf.split("C3D_FrameBegin")[0]:
    pyfail.append("start_frame does not check gfx3dsTopTarget(0) before C3D_FrameBegin")
if not re.search(r"if \(!sInFrame\) \{", ef[:ef.index("C3D_RenderTargetClear(left")]):
    pyfail.append("end_frame does not return on !sInFrame before dereferencing the left target")
# Source guard (#8 residual): the skipped-frame path must drop the frame-clear intent with the discarded
# frame — the frame-open door already ran, and a surviving intent clears the NEXT presented frame with the
# discarded frame's colour (one frame of wrong clear/letterbox on recovery).
_skip = ef[ef.index("if (!sInFrame) {"):ef.index("return;", ef.index("if (!sInFrame) {"))]
if "sNativeFrameClearSet = false" not in _skip:
    pyfail.append("end_frame's skipped-frame path does not drop sNativeFrameClearSet with the frame")
for msg in pyfail:
    print(f"{msg:<76} FAIL")
if pyfail:
    sys.exit(1)

s = (repo / "port/fast3d/gfx_3ds.c").read_text()
a = s.index("static bool topTargetsMake(bool wide, int scale) {")
b = s.index("static void gfx_3ds_init", a)
targets = s[a:b]

prog = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
typedef unsigned int u32;
typedef struct C3D_RenderTarget { int w, h; } C3D_RenderTarget;
#define DISPLAY_TRANSFER_FLAGS(scaling) ((u32)(scaling))
enum { GX_TRANSFER_SCALE_X = 1, GX_TRANSFER_SCALE_NO = 0, GPU_RB_RGBA8 = 2, GPU_RB_DEPTH24_STENCIL8 = 3,
       GFX_TOP = 0, GFX_LEFT = 1, GFX_RIGHT = 2 };
/* the statics gfx_3ds.c declares above the extracted region */
static C3D_RenderTarget *sTopLeft, *sTopRight;
static int sTopScale = 1;
static int sTopH = 400;
static bool sWideActive = false;
static bool sStereoActive;          // the slider+right-target stereo state handle_events hands to topModeLcdRefresh
/* --- the mock: gfxTopMode is ONE exclusive byte, as in the linked libctru (a state store) --- */
static int g_mode = 3;                    // 2 = 2D, 3 = 3D, 1 = wide
static int g_refuseWide;                  // gfxSetWide(true) does not take (the byte stays non-wide)
static int g_failWide, g_failAll;         // C3D_RenderTargetCreate returns NULL
static int g_attempts, g_wideAttempts, g_creates400, g_wideDeletes, g_leftOuts, g_rightOuts, g_retryLogs, g_lost, g_inFrame;
static char g_ev[128][16]; static int g_evN;
static void ev(const char *t) { if (g_evN < 128) snprintf(g_ev[g_evN++], 16, "%s", t); }
static int evpos(const char *t) { for (int i = 0; i < g_evN; i++) if (!strcmp(g_ev[i], t)) return i; return 1 << 20; }
static C3D_RenderTarget *C3D_RenderTargetCreate(int w, int h, int c, int d) {
    (void)c; (void)d; g_attempts++;
    if (h == 800) g_wideAttempts++;          /* an attempt, whether or not VRAM allowed it */
    if (g_failAll || (h == 800 && g_failWide)) return NULL;
    if (h == 800) ev("C800"); else { g_creates400++; ev("C400"); }
    C3D_RenderTarget *t = calloc(1, sizeof *t); t->w = w; t->h = h; return t;
}
static void C3D_RenderTargetDelete(C3D_RenderTarget *t) { if (t) { if (t->h == 800) { g_wideDeletes++; ev("D800"); } free(t); } }
static void C3D_RenderTargetSetOutput(C3D_RenderTarget *t, int screen, int side, u32 f) {
    (void)t; (void)screen; (void)f; if (side == GFX_RIGHT) g_rightOuts++; if (side == GFX_LEFT) g_leftOuts++;
}
static void gfxSet3D(int on) { g_mode = on ? 3 : 2; ev(on ? "3D1" : "3D0"); }
static void gfxSetWide(int on) { g_mode = (on && !g_refuseWide) ? 1 : 2; ev(on ? "W1" : "W0"); }
static int gfxIsWide(void) { return g_mode == 1; }
static u32 vramSpaceFree(void) { return 2400u << 10; }
static int gfx_citro3d_in_frame(void) { return g_inFrame; }
static void gfx_citro3d_top_targets_lost(void) { g_lost++; }
static int g_supported = 1, g_cfg_wide, g_cfg_antialias;
static int plat3dsWideSupported(void) { return g_supported; }
static void turokLog(const char *fmt, ...) { if (strstr(fmt, "retrying")) g_retryLogs++; }
@@TARGETS@@
/* --- the driver --- */
static int fails;
static void chk(const char *what, int ok) { printf("%-76s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) fails++; }
static void reset(void) {
    free(sTopLeft); free(sTopRight);
    sTopLeft = sTopRight = NULL; sTopScale = 1; sTopH = 400; sWideActive = false;
    sTopWants2x = false; sWideCfgPrev = false; sWidePending = 0; sWideGiveUp = false; sTopBroken = false;
    g_mode = 3; g_refuseWide = g_failWide = g_failAll = 0;
    sStereoActive = false;
    g_attempts = g_wideAttempts = g_creates400 = g_wideDeletes = g_leftOuts = g_rightOuts = g_retryLogs = g_lost = g_inFrame = 0;
    g_evN = 0; g_supported = 1; g_cfg_wide = 0; g_cfg_antialias = 0;
}
int main(void)
{
    /* 1. option OFF: the old behavior exactly */
    reset();
    for (int i = 0; i < 5; i++) topTargetsFollow(0.0f);
    chk("off: the first follow makes the stereo pair", g_creates400 == 2 && sTopLeft && sTopRight);
    chk("off: slider down never enters wide", g_wideAttempts == 0 && !sWideActive && g_mode != 1);
    g_cfg_antialias = 1; topTargetsFollow(0.0f);
    chk("off: the AA row remakes the targets at 2x", sTopLeft->w == 480 && sTopScale == 2);
    /* 2. option ON + supported: a config change is a decision, it commits at once */
    reset(); g_cfg_wide = 1;
    topTargetsFollow(0.0f);
    chk("on: the config change commits wide on the first frame", sWideActive && g_mode == 1 && sTopLeft && sTopLeft->h == 800 && !sTopRight);
    chk("on: the target exists BEFORE the LCD mode moves", evpos("C800") < evpos("W1") && evpos("3D0") < evpos("W1"));
    chk("on: wide has no right-eye output", g_rightOuts == 0 && g_lost == 1);
    chk("on: the wide target is bound to GFX_LEFT", g_leftOuts == 1);
    /* 3. a slider wish must HOLD for WIDE_DEBOUNCE frames */
    reset(); g_cfg_wide = 1; topTargetsFollow(0.5f);   /* consume cfgChanged with the slider UP */
    g_wideAttempts = 0;
    topTargetsFollow(0.0f);
    chk("debounce: one frame down is not enough", !sWideActive && g_wideAttempts == 0);
    topTargetsFollow(0.0f);
    chk("debounce: the second stable frame commits", sWideActive && g_wideAttempts == 1);
    /* 4. the dead band holds the mode both ways */
    for (int i = 0; i < 4; i++) topTargetsFollow(0.03f);
    chk("dead band: wide holds at slider 0.03", sWideActive && g_mode == 1);
    topTargetsFollow(0.10f);
    chk("slider up: one frame is not enough to leave wide", sWideActive);
    topTargetsFollow(0.10f);
    chk("slider up: stereo returns after the debounce", !sWideActive && g_mode == 2 && sTopRight != NULL);
    reset(); g_cfg_wide = 1; topTargetsFollow(0.5f); g_wideAttempts = 0;
    for (int i = 0; i < 5; i++) topTargetsFollow(0.03f);
    chk("dead band: stereo holds at slider 0.03 (never entered)", !sWideActive && g_wideAttempts == 0);
    /* 5. unsupported hardware: never wide, no attempts */
    reset(); g_supported = 0; g_cfg_wide = 1;
    for (int i = 0; i < 5; i++) topTargetsFollow(0.0f);
    chk("unsupported: never wide, no attempts, stereo intact", g_wideAttempts == 0 && !sWideActive && sTopLeft && sTopLeft->h == 400);
    /* 6. VRAM cannot hold the wide pair: give up once, fall back, never try again */
    reset(); g_cfg_wide = 1; g_failWide = 1;
    topTargetsFollow(0.0f);
    chk("vram fail: wide attempted once, stereo fallback made", g_wideAttempts == 1 && sTopLeft && sTopLeft->h == 400 && !sWideActive);
    int att6 = g_attempts;
    for (int i = 0; i < 3; i++) topTargetsFollow(0.0f);
    chk("vram fail: no wide retry after giving up", g_attempts == att6 && !sWideActive);
    /* 7. the LCD refuses the mode: the state must not claim wide without its target */
    reset(); g_cfg_wide = 1; g_refuseWide = 1;
    topTargetsFollow(0.0f);
    chk("refused: fallback stereo made, state non-wide", !sWideActive && sTopH == 400 && sTopLeft && sTopLeft->h == 400 && sTopRight != NULL);
    chk("refused: the wide target was deleted again", g_wideDeletes == 1 && g_mode == 2);
    /* 8. nothing allocates: log once, retry every frame, recover */
    reset(); g_failAll = 1;
    topTargetsFollow(0.0f);
    chk("broken: no targets, the retry logged once", sTopLeft == NULL && g_retryLogs == 1);
    int att = g_attempts;
    for (int i = 0; i < 3; i++) topTargetsFollow(0.0f);
    chk("broken: retried every frame, still logged once", g_attempts >= att + 4 && g_retryLogs == 1);
    g_failAll = 0; topTargetsFollow(0.0f);
    chk("broken: recovers when an allocation succeeds", sTopLeft != NULL && sTopLeft->h == 400 && g_retryLogs == 1);
    /* 9. never between FrameBegin and FrameEnd */
    reset(); g_inFrame = 1; g_cfg_wide = 1;
    topTargetsFollow(0.0f);
    chk("in-frame: follow does nothing", g_attempts == 0 && !sWideActive);
    /* 10. wide active, AA change, every make fails: the state must drop wide WITH the targets (re-review #1) */
    reset(); g_cfg_wide = 1; topTargetsFollow(0.0f);
    chk("wide before the failed remake", sWideActive && sTopH == 800 && sTopLeft && g_mode == 1);
    g_cfg_antialias = 1; g_failWide = 1; g_failAll = 1;
    topTargetsFollow(0.0f);
    chk("failed remake from wide: no target, no wide claim", !sTopLeft && !sWideActive && sTopH == 400);
    topModeLcdRefresh();
    chk("failed remake from wide: the LCD leaves wide (no stale mode)", g_mode == 2);
    /* 11. the per-frame mode write (topModeLcdRefresh, the tail of handle_events) */
    reset(); g_cfg_wide = 1; topTargetsFollow(0.0f);          // wide
    g_mode = 2;                                                // something clobbered the byte mid-run
    topModeLcdRefresh();
    chk("wide re-asserts wide every frame", g_mode == 1);
    reset(); sStereoActive = true; topModeLcdRefresh();
    chk("leaving wide restores stereo through gfxSet3D", g_mode == 3);
    reset(); sStereoActive = false; topModeLcdRefresh();
    chk("mono stays plain 2D", g_mode == 2);
    printf("%d FAIL\n", fails);
    return fails != 0;
}
'''
prog = prog.replace("@@TARGETS@@", targets)
with tempfile.TemporaryDirectory() as td:
    open(td + "/t.c", "w").write(prog)
    b = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-misleading-indentation",
                        td + "/t.c", "-o", td + "/t"], capture_output=True, text=True)
    if b.returncode != 0:
        print(b.stderr[-3000:]); sys.exit(1)
    r = subprocess.run([td + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.stderr: print(r.stderr[-1000:])
    if r.returncode == 0: print("test_wide_mode: PASS")
    sys.exit(r.returncode)
