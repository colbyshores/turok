#!/usr/bin/env python3
"""Guard for the S12 sun probe (sun occlusion from the rendered depth). Usage: python3 tools/test_sun_probe.py

The class it guards: the sun's visibility must agree with what is DRAWN under the sun star. Each check
fails when one link of that chain is broken:
  1. the probe points are the star's own points (tgfx_hud_ndc, the 2-D quad mapping), 9 of them, centre
     weighted 3 of 11 (compiled from the real sun.c block, against stubs of the HAL);
  2. a result counts only for the frame after a probe, and a gap without the sun restarts at "hidden";
  3. the 3DS read-back address: c3d_top_ndc_pixel and c3d_top_fb_word (compiled from the real
     tgfx_pica_tile.h) agree, for every pixel of the 400x240 panel, with an independent model of the
     PICA render target (the backend's own panel rotation read from gfx_citro3d.cpp, the memory row order
     and Morton bit interleave of the PICA framebuffer) — and again for the 800x240 panel of the wide
     top mode (issue #8), whose target is 240x800;
  4. GL and PICA test the same far threshold, and the PICA stamp is read from the stencil byte;
  5. the probe sits between the world and the weapon's depth reset, in play and in cinemas."""
import re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
eng = repo / "src/PR/tengine"
sun = (eng / "sun.c").read_text()
scene = (eng / "scene.c").read_text()
tile = (repo / "port/include/tgfx_pica_tile.h").read_text()
citro = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
glfs = (repo / "port/src/gl/03_frame_state.inc").read_text()
depth3ds = (repo / "port/include/tgfx_depth3ds.h").read_text()
onscrn = (eng / "onscrn.c").read_text()
fails = []

def check(name, ok):
    print(("ok   " if ok else "FAIL ") + name)
    if not ok:
        fails.append(name)

def build_run(src, tag):
    with tempfile.TemporaryDirectory() as d:
        c = Path(d) / (tag + ".c"); c.write_text(src)
        r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused-function", str(c), "-o", d + "/t", "-lm"],
                           capture_output=True, text=True)
        if r.returncode:
            print(r.stderr); sys.exit(2)
        return subprocess.run([d + "/t"], capture_output=True, text=True).stdout

# ---- 1 + 2: the sun.c port block ----
blk0 = sun.index("/* Sun occlusion from the rendered depth.")
blk1 = sun.index("/* Every frame: takes the last probe", blk0)
block = sun[blk0:blk1]
SUN = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef int BOOL;
#define TRUE 1
#define FALSE 0
typedef struct { float m_ScreenX, m_ScreenY, m_Opacity; } CSun;
static CSun sun;
#define CREDITS_WARP_ID 9999
typedef struct { int m_WarpID; int m_Camera; } CApp;
static CApp g_app; static CApp *GetApp(void) { return &g_app; }
static struct { int InSun; } CTurokMovement = { 1 };
static int g_cfg_fx_rays, g_sunlit, g_cinema;
static int turok_sunlight_level_sunlit(void) { return g_sunlit; }
static int CCamera__InCinemaMode(int *c) { (void) c; return g_cinema; }
/* tgfx_hud_ndc stand-in: x/160-1, 1-y/120 and a widescreen pillarbox, so a probe that skipped it shows */
static void tgfx_hud_ndc(float px, float py, float *ox, float *oy) { *ox = (px / 160.0f - 1.0f) * 0.8f; *oy = 1.0f - py / 120.0f; }
static float g_pts[32][2]; static int g_n, g_staged;
static uint32_t tgfx_native_stage_sun_probe(const float ndc[][2], int n) { memcpy(g_pts, ndc, sizeof(float) * 2 * n); g_n = n; g_staged++; return 1; }
static int g_have; static uint32_t g_mask;
static int tgfx_sun_probe_result(uint32_t *mask) { if (!g_have) return 0; g_have = 0; *mask = g_mask; return 1; }
''' + block + r'''
int main(void)
{
    int i, bad = 0;
    float x, y;
    Sun__StageProbe(100.0f, 50.0f);
    printf("npoints %d\n", g_n);
    for (i = 0; i < g_n; i++) {
        tgfx_hud_ndc(100.0f + 3.0f * kSunProbeOffset[i][0], 50.0f + 3.0f * kSunProbeOffset[i][1], &x, &y);
        if (x != g_pts[i][0] || y != g_pts[i][1]) bad++;
    }
    printf("centre_is_sun %d\n", kSunProbeOffset[0][0] == 0 && kSunProbeOffset[0][1] == 0);
    printf("points_off_hud %d\n", bad);
    printf("reach %g\n", (double) SUN_PROBE_REACH);
    printf("op_all %g op_none %g op_centre %g op_one %g op_ring %g\n", (double) Sun__ProbeOpacity(0x1ff),
           (double) Sun__ProbeOpacity(0), (double) Sun__ProbeOpacity(1), (double) Sun__ProbeOpacity(2), (double) Sun__ProbeOpacity(0x1fe));
    /* take: probed frame -> result applies; no result yet -> unchanged; gap -> hidden; stale result after a gap -> dropped */
    sun.m_Opacity = 0.5f; s_bSunProbed = s_bStarProbed = TRUE; g_have = 1; g_mask = 0x1ff; Sun__TakeProbe();
    printf("take_fresh %g\n", (double) sun.m_Opacity);
    Sun__StageProbe(160.0f, 120.0f); g_have = 0; sun.m_Opacity = 0.25f; Sun__TakeProbe();
    printf("take_pending %g\n", (double) sun.m_Opacity);
    sun.m_Opacity = 0.75f; g_have = 1; g_mask = 0x1ff; Sun__TakeProbe();      /* s_bSunProbed is FALSE now */
    printf("take_after_gap %g\n", (double) sun.m_Opacity);
    /* the light shafts' rings: 16 more points on a sunlit level, their own share of clear sky, the star untouched */
    g_cfg_fx_rays = 1; g_sunlit = 0; Sun__StageProbe(160.0f, 120.0f); printf("rays_unlit %d\n", g_n);
    g_sunlit = 1; Sun__StageProbe(160.0f, 120.0f); printf("rays_lit %d\n", g_n);
    { float a = (g_pts[9][0] - g_pts[0][0]) * 200.0f, b = (g_pts[17][0] - g_pts[0][0]) * 200.0f; printf("rays_reach %.0f %.0f\n", (double) a, (double) b); }
    g_have = 1; g_mask = 0x1ff | (0xffu << 9); Sun__TakeProbe(); printf("rays_open %g star %g\n", (double) s_fSunOpen, (double) sun.m_Opacity);
    CTurokMovement.InSun = 0; Sun__StageProbe(160.0f, 120.0f); g_have = 1; g_mask = 0x1ffffff; Sun__TakeProbe();
    printf("rays_nostar %g star %g\n", (double) s_fSunOpen, (double) sun.m_Opacity);
    CTurokMovement.InSun = 1; g_cfg_fx_rays = 0;
    /* cinema: nothing staged until the world is drawn, then once */
    g_staged = 0; CSun__StageCinemaProbe(); printf("cinema_idle %d\n", g_staged);
    s_bSunProbeDeferred = TRUE; sun.m_ScreenX = 200.0f; sun.m_ScreenY = 30.0f; CSun__StageCinemaProbe(); CSun__StageCinemaProbe();
    tgfx_hud_ndc(200.0f, 30.0f, &x, &y);
    printf("cinema_staged %d at_sun %d\n", g_staged, g_pts[0][0] == x && g_pts[0][1] == y);
    return 0;
}
'''
out = dict(l.split(" ", 1) for l in build_run(SUN, "sun").strip().splitlines())
check("nine probe points", out["npoints"] == "9")
check("point 0 is the sun's own pixel", out["centre_is_sun"] == "1")
check("every point mapped with tgfx_hud_ndc, where the star is drawn", out["points_off_hud"] == "0")
check("neighbours 3 N64 px out (the RDP 8x1 block's reach)", out["reach"] == "3")
v = [float(t) for t in re.findall(r"op_\w+ (\S+)", "op_all " + out["op_all"])]
check("opacity: all clear 1, none 0, centre 3/11, one neighbour 1/11, ring 8/11",
      abs(v[0] - 1) < 1e-6 and v[1] == 0 and abs(v[2] - 3 / 11) < 1e-6 and abs(v[3] - 1 / 11) < 1e-6 and abs(v[4] - 8 / 11) < 1e-6)
check("a probed frame's result becomes the opacity", out["take_fresh"] == "1")
check("no result yet keeps the opacity", out["take_pending"] == "0.25")
check("a result after a frame without the sun is dropped (hidden until measured)", out["take_after_gap"] == "0")
check("light shafts: 16 ring points join the probe on a sunlit level only", out["rays_unlit"] == "9" and out["rays_lit"] == "25")
check("their rings lie 36 and 90 N64 px out", out["rays_reach"] == "36 90")
check("a ring clear and one covered is an open share of a half; the star's opacity is its own", out["rays_open"] == "0.5 star 1")
check("out of the sun spots the rings still answer and the star stays hidden", out["rays_nostar"] == "1 star 0")
check("cinema: nothing staged before the world", out["cinema_idle"] == "0")
check("cinema: staged once, at the sun", out["cinema_staged"] == "1 at_sun 1")

# ---- 3: the 3DS read-back address ----
TILE = r'''
#include <stdio.h>
#include <stdint.h>
''' + tile + r'''
int main(void)
{
    uint32_t sx, sy, px, py;
    for (sy = 0; sy < 240; sy++)
        for (sx = 0; sx < 400; sx++) {
            float nx = ((float) sx + 0.5f) / 200.0f - 1.0f, ny = 1.0f - ((float) sy + 0.5f) / 120.0f;
            c3d_top_ndc_pixel(nx, ny, &px, &py);
            printf("%u %u %u %u\n", px, py, c3d_top_fb_word(sx, sy, 1), c3d_top_fb_word(sx, sy, 2));
        }
    printf("off");
    { static const float e[6][2] = { {-1.01f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.01f}, {0.0f, -1.0f}, {-7.0f, 9.0f}, {3.0f, -3.0f} };
      int k; for (k = 0; k < 6; k++) { c3d_top_ndc_pixel(e[k][0], e[k][1], &px, &py); printf(" %u,%u", px, py); } }
    printf("\n");
    return 0;
}
'''
rows = build_run(TILE, "tile").strip().splitlines()
offline = rows.pop()
# the backend's mono panel transform: out.x = in.y (row 0 takes y), out.y = -in.x (row 1 takes -x)
bt = citro[citro.index("static void buildTransform"):]
bt = bt[:bt.index("\n}\n")]
check("panel rotation in buildTransform is out.x = in.y, out.y = -in.x",
      "Mtx_Zeros(m);" in bt and re.findall(r"m->r\[([01])\]\.([xy]) = (-?)1\.f;", bt) == [("0", "y", ""), ("1", "x", "-")])

def memory_xy(sx, sy):
    nx, ny = (sx + 0.5) / 200 - 1, 1 - (sy + 0.5) / 120
    fx, fy = ny, -nx                                   # the panel rotation above
    wx, wy = int((fx + 1) * 120), int((fy + 1) * 200)  # the 240x400 target's window, y up
    return wx, 399 - wy                                # PICA framebuffers store the top window row first

def model(sx, sy, aa=1):
    mx, my = memory_xy(sx, sy)
    mx *= aa
    m = 0
    for b in range(3):                                 # Morton: x0 y0 x1 y1 x2 y2 from bit 0
        m |= ((mx >> b) & 1) << (2 * b) | ((my >> b) & 1) << (2 * b + 1)
    return (my // 8) * 30 * aa * 64 + (mx // 8) * 64 + m

bad_px = bad_w = bad_w2 = 0
seen = set()
i = 0
for sy in range(240):
    for sx in range(400):
        px, py, w, w2 = map(int, rows[i].split()); i += 1
        bad_px += (px, py) != (sx, sy)
        bad_w += w != model(sx, sy)
        bad_w2 += w2 != model(sx, sy, 2)
        seen.add(w)
check("c3d_top_ndc_pixel: every pixel centre maps to its own pixel", bad_px == 0)
check("c3d_top_fb_word agrees with the model for all 96000 pixels", bad_w == 0)
check("... and on the twice as wide target of 2x antialiasing, at each pixel's first sample", bad_w2 == 0)
check("c3d_top_fb_word is a bijection onto the 240x400 target", len(seen) == 96000 and max(seen) == 95999)
check("screen (x, y) is memory column 239-y, row x (the layout another port measured on hardware)",
      memory_xy(0, 0) == (239, 0) and memory_xy(399, 239) == (0, 399) and memory_xy(17, 5) == (234, 17))
check("points off the panel clamp to its nearest edge pixel (the N64 clamped the sun's pixel)",
      offline == "off 0,120 399,120 200,0 200,239 0,0 399,239")

# ---- 3w: the same read-back on the 800x240 panel of the wide top mode (issue #8) ----
TILEW = r'''
#include <stdio.h>
#include <stdint.h>
''' + tile + r'''
int main(void)
{
    uint32_t sx, sy, px, py;
    for (sy = 0; sy < 240; sy++)
        for (sx = 0; sx < 800; sx++) {
            float nx = ((float) sx + 0.5f) / 400.0f - 1.0f, ny = 1.0f - ((float) sy + 0.5f) / 120.0f;
            c3d_top_ndc_pixel_w(nx, ny, 800u, &px, &py);
            printf("%u %u %u %u\n", px, py, c3d_top_fb_word(sx, sy, 1), c3d_top_fb_word(sx, sy, 2));
        }
    printf("off");
    { static const float e[2][2] = { {-1.01f, 0.0f}, {1.0f, 0.0f} };
      int k; for (k = 0; k < 2; k++) { c3d_top_ndc_pixel_w(e[k][0], e[k][1], 800u, &px, &py); printf(" %u,%u", px, py); } }
    printf("\n");
    return 0;
}
'''
rows = build_run(TILEW, "tilew").strip().splitlines()
offline = rows.pop()

def memory_xy_w(sx, sy):
    nx, ny = (sx + 0.5) / 400 - 1, 1 - (sy + 0.5) / 120
    fx, fy = ny, -nx                                   # the same panel rotation
    wx, wy = int((fx + 1) * 120), int((fy + 1) * 400)  # the 240x800 target's window, y up
    return wx, 799 - wy

def model_w(sx, sy, aa=1):
    mx, my = memory_xy_w(sx, sy)
    mx *= aa
    m = 0
    for b in range(3):                                 # Morton: x0 y0 x1 y1 x2 y2 from bit 0
        m |= ((mx >> b) & 1) << (2 * b) | ((my >> b) & 1) << (2 * b + 1)
    return (my // 8) * 30 * aa * 64 + (mx // 8) * 64 + m

bad_px = bad_w = bad_w2 = 0
seen = set()
i = 0
for sy in range(240):
    for sx in range(800):
        px, py, w, w2 = map(int, rows[i].split()); i += 1
        bad_px += (px, py) != (sx, sy)
        bad_w += w != model_w(sx, sy)
        bad_w2 += w2 != model_w(sx, sy, 2)
        seen.add(w)
check("wide: c3d_top_ndc_pixel_w maps every pixel centre of the 800-wide panel to its own pixel", bad_px == 0)
check("wide: c3d_top_fb_word agrees with the model of the 240x800 target for all 192000 pixels", bad_w == 0)
check("wide: ... and on the twice as wide target of 2x antialiasing", bad_w2 == 0)
check("wide: c3d_top_fb_word is a bijection onto the 240x800 target", len(seen) == 192000 and max(seen) == 191999)
check("wide: off-panel points clamp to the 800-wide panel's edges", offline == "off 0,120 799,120")

# ---- 4: one threshold, both backends ----
check("GL: a point is clear when its depth >= 1 - TGFX_SUN_PROBE_FAR_EPS",
      "d[i] >= 1.0f - TGFX_SUN_PROBE_FAR_EPS" in glfs)
check("GL: points are clamped onto the target, as on the 3DS",
      "(GLint) fx : w - 1) : 0" in glfs and "(GLint) fy : h - 1) : 0" in glfs)
pb = citro[citro.index("if (cmd->sunProbe) {"):citro.index("if (cmd->clearDepth) {")]
check("PICA: the probe's fragments sit at the far threshold and pass where the stored depth is <= it",
      "C3D_DepthMap(true, 0.0f, TGFX3DS_DEPTH_SUN_PROBE)" in pb and "C3D_DepthTest(true, TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL" in pb
      and re.search(r"TGFX3DS_DEPTH_SUN_PROBE\s+\(TGFX3DS_DEPTH_FAR \+ TGFX_SUN_PROBE_FAR_EPS\)", depth3ds) is not None
      and re.search(r"TGFX3DS_DEPTH_FAR\s+0\.0f", depth3ds) is not None
      and re.search(r"TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL\s+GPU_GEQUAL", depth3ds) is not None)
check("PICA depth is the GL depth reversed (stored = 1 - d), so the two thresholds are one",
      re.search(r"TGFX3DS_DEPTH_SCALE\s+\(-1\.0f\)", depth3ds) is not None and re.search(r"TGFX3DS_DEPTH_OFFSET\s+0\.0f", depth3ds) is not None)
check("PICA: the stamp is stencil 1 on depth pass, read back from the D24S8 top byte, writes masked",
      "C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_REPLACE)" in pb and "(GPU_WRITEMASK) 0" in pb
      and ">> 24) & 1u" in citro and "GPU_ALWAYS, 1, 0xFF, 0x01)" in pb and "C3D_StencilTest(false" in pb)
check("PICA: the stamps are read before the next frame's clear",
      re.search(r"C3D_FrameBegin\(C3D_FRAME_SYNCDRAW\);[\s\S]{0,400}if \(sSunProbe\.submitted\) sunProbeHarvest\(\);", citro) is not None)

# ---- 5: stream position ----
ds = scene[scene.index("void CScene__DrawSelf(CScene *pThis"):]
check("play: the probe (CSun__ReadZDepth) is staged before the weapon's depth reset",
      0 <= ds.find("CSun__ReadZDepth(&sun);") < ds.find("CEngineApp__ClearZBuffer("))
dr = scene[scene.index("CScene__DrawEnvironment(pThis);"):]
check("cinema: the deferred probe is staged after the world and before the play-mode DrawSelf",
      0 < dr.find("CSun__StageCinemaProbe();") < dr.find("CScene__DrawSelf(pThis, &usInstances);"))
check("the star's 2-D quads are placed with tgfx_hud_ndc too", "tgfx_hud_ndc(" in onscrn)

print("test_sun_probe: " + ("FAIL (%d)" % len(fails) if fails else "PASS"))
sys.exit(1 if fails else 0)
