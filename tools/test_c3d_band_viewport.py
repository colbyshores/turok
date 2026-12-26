#!/usr/bin/env python3
"""Clip-rect units fixture (3DS letterbox band clear, HUD rects, and the class guard).

Compiles on the host, with the GPU calls stubbed, the REAL band decomposition (port/src/common/05_frame.inc
tgfx_frame_clear_bands), the REAL band staging + 2-D quad (port/src/c3d/11_dynamic_2d.inc
c3d_stage_frame_clear_bands / c3d_2d_quad), the REAL HUD pixel->NDC (port/src/c3d/10_stereo_selftest.inc tgfx_hud_ndc),
the REAL dynamic clip-rect choice (c3d_dyn_clip) and the REAL applyViewport (port/fast3d/gfx_citro3d.cpp). The routing
of each primitive to c3d_dyn_clip is checked against tgfx_draw_dyn_mvp's source.

The convention (port/include/turok_gfx.h, CLIP-RECT UNITS): viewport/scissor rects are in render-target units (the
logical 400x240 panel on 3DS), never N64 screen units (320x240); a QUADS_NDC rect spans the whole target, so it is
drawn under the full-target viewport and clipped by the scissor alone.
  1. Letterbox band clear (camera.c band 48..192, and 30..210): every band quad covers panel x 0..400 on its own rows,
     no scissor, and the camera's clip rect is handed back untouched. A 320x240 rect left an 80-px strip unfilled.
  2. HUD rect under the cinematic camera viewport: it lands on its own N64 rows (not squashed into the band) and is
     clipped by the band scissor. Under the camera viewport the "LEVEL 2 KEY" text was squashed to 0.6 height.
  3. A line batch (automap) follows the camera viewport; an unfed viewport is the full panel.
  4. A full-WIDTH fill rect (the loadsave.c requestor dim, 0,0,320,240) covers the whole 400-wide panel; a HUD box
     keeps the centred 4:3 pillarbox. Pillarboxing the dim left 40 px un-dimmed on each side of the panel.
  5. Static guard over the 2-D transports (port/src/c3d, port/src/gl, port/src/common): no stored rect is assigned
     outside tgfx_set_viewport / tgfx_set_scissor and the scissor save/clear/restore, no viewport/scissor call restates
     320/240/TGFX_SCREEN_*, both backends route QUADS_NDC to the full target, and the game's box fill
     (onscrn.c onbox_stage) builds its rect with tgfx_fill_rect_ndc."""
import subprocess, sys, tempfile, re
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
fail = []

def src(path):
    return (repo / path).read_text()

def block(path, start, end, incl_end=True):
    s = src(path)
    a = s.index(start)
    b = s.index(end, a)
    return s[a:b + (len(end) if incl_end else 0)]

# ---------- 4. static guard (runs first: it needs no compiler) ----------
c3d2d = src("port/src/c3d/11_dynamic_2d.inc")
dyn = block("port/src/c3d/11_dynamic_2d.inc", "void tgfx_draw_dyn_mvp(const TGfxVtxDyn *v", "\n}\n")
routes = re.findall(r"c3d_dyn_submit\([^;]*?,\s*(\d|!s_c3d_bottom && !mp\[3\] && !mp\[7\] && !mp\[11\])\s*,\s*(\d)\s*\);", dyn)
want_routes = [("1", "1"), ("1", "0"), ("!s_c3d_bottom && !mp[3] && !mp[7] && !mp[11]", "0")]   # QUADS_NDC, LINES, TRIS (2-D under an ortho matrix) in source order
if routes != want_routes:
    fail.append(f"c3d tgfx_draw_dyn_mvp routes {routes}, want QUADS_NDC=(2d,screen_rect) {want_routes}")
gl = src("port/src/gl/08_draw_dyn.inc")
glq = gl[gl.index("if (prim == TGFX_PRIM_QUADS_NDC) {"):]
glq = glq[:glq.index("\n    }\n")]
if not re.search(r"screen_rect\s*=\s*1\s*;", glq):
    fail.append("gl QUADS_NDC branch does not mark screen_rect")
if not re.search(r"if\s*\(screen_rect\)\s*\{[^}]*tgfx_target_size\(&tw, &th\);\s*glViewport\(0, 0, tw, th\);", gl):
    fail.append("gl screen_rect draws are not under the tgfx_target_size viewport")
allowed_vp = re.compile(r"void tgfx_set_(viewport|scissor)\(")
def blank_setters(text):   # the setters ARE the stores; blank their bodies, keep the line numbers
    return re.sub(r"void tgfx_set_(viewport|scissor)\([^)]*\)\s*\{.*?\n?\}", lambda m: "\n" * m.group(0).count("\n"),
                  text, flags=re.S)
for f in sorted(list((repo / "port/src/c3d").glob("*.inc")) + list((repo / "port/src/gl").glob("*.inc")) +
                list((repo / "port/src/common").glob("*.inc"))):
    for n, line in enumerate(blank_setters(f.read_text()).splitlines(), 1):
        code = line.split("/*")[0].split("//")[0]
        rel = f.relative_to(repo)
        if re.search(r"\bs_vp\s*\[\s*\d\s*\]\s*=[^=]", code) and not allowed_vp.search(code):
            fail.append(f"{rel}:{n}: stores a viewport outside tgfx_set_viewport: {line.strip()}")
        if re.search(r"\bs_sc\s*\[\s*\d\s*\]\s*=[^=]", code) and not allowed_vp.search(code) \
                and not re.fullmatch(r"\s*s_sc\[0\] = s_sc\[1\] = s_sc\[2\] = s_sc\[3\] = 0;\s*", code):
            fail.append(f"{rel}:{n}: stores a scissor other than 'off': {line.strip()}")
        m = re.search(r"\b(glViewport|glScissor|C3D_SetViewport|C3D_SetScissor|gfx_citro3d_native_queue\w*)\s*\((.*)", code)
        if m and re.search(r"\b(320|240|TGFX_SCREEN_WD|TGFX_SCREEN_HT)\b", m.group(2)):
            fail.append(f"{rel}:{n}: restates N64 screen units in a clip rect: {line.strip()}")
ons = src("src/PR/tengine/onscrn.c")
ob = ons[ons.rindex("static int onbox_stage(Gfx **ppDLP"):]   # the definition (the first is a prototype)
ob = ob[:ob.index("\n}\n")]
if "tgfx_fill_rect_ndc(" not in ob or "tgfx_hud_ndc(" in ob:
    fail.append("onscrn.c onbox_stage does not build its fill rect with tgfx_fill_rect_ndc")
for msg in fail:
    print("guard:", msg, " FAIL")
print(f"guard: 2-D transport routing + no restated rects  {'FAIL' if fail else 'ok'}")

# ---------- 1-3. the real code on the host ----------
bands = block("port/src/common/05_frame.inc", "int tgfx_frame_clear_bands(const TGfxFrameClear *c", "\n}\n")
rgba8 = block("port/src/c3d/02_shader_init.inc", "static uint32_t c3d_fill5551_to_rgba8(uint32_t f)", "\n}\n")
quad = block("port/src/c3d/11_dynamic_2d.inc", "static int s_2d_w = 320, s_2d_h = 240;", "void tgfx_2d_end(void)", False)
fillr = block("port/src/common/07_stage_replay.inc", "void tgfx_fill_rect_ndc(float x1", "\n}\n")
clip = block("port/src/c3d/11_dynamic_2d.inc", "static const int *c3d_dyn_clip(int screen_rect, int vp[4])", "\n}\n")
_h = src("port/src/c3d/10_stereo_selftest.inc")
_a = _h.index("static float s_ar_ofs, s_ar_scale = 1.0f, s_ar_ratio = 1.0f;")
hud = _h[_a:_h.index("\n}\n", _h.index("void tgfx_hud_ndc(float px", _a)) + 3]
cpp = src("port/fast3d/gfx_citro3d.cpp")
remap = block("port/fast3d/gfx_citro3d.cpp", "static inline int remapLX(int v)", "static inline int remapLH(int v) { return v; }")
applyvp = block("port/fast3d/gfx_citro3d.cpp", "static void applyViewport(const DrawCmd *cmd, int half) {", "#endif // VOID_DIAG_FULLSCREEN\n}")
vdiag = re.search(r"#define VOID_DIAG_FULLSCREEN \d+", cpp).group(0)

prog = r'''
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "turok_gfx.h"
#define TOP_W 240
#define TOP_H 400
typedef uint32_t u32;
enum { GPU_SCISSOR_DISABLE = 0, GPU_SCISSOR_NORMAL = 3 };
typedef struct { int16_t vpX, vpY, vpW, vpH, scX, scY, scW, scH; bool scissorOn; } DrawCmd;
%VDIAG%
int g_cfg_widescreen = 1; float g_turok_aspect = 400.0f / 240.0f;
int g_tgfx_stage_screen;   /* the second screen's staging tag (turok_gfx.h): TOP unless a case sets it */
static int sAa = 1, sCol = 1; static u32 g_vp[4]; static int g_sc_mode; static u32 g_sc[4];
static void C3D_SetViewport(u32 x, u32 y, u32 w, u32 h) { g_vp[0] = x; g_vp[1] = y; g_vp[2] = w; g_vp[3] = h; }
static void C3D_SetScissor(int m, u32 l, u32 t, u32 r, u32 b) { g_sc_mode = m; g_sc[0] = l; g_sc[1] = t; g_sc[2] = r; g_sc[3] = b; }
%REMAP%
%APPLYVP%
%BANDS%
static int s_nat_ready = 1, s_dp_test = 1, s_dp_write = 1, s_cycle_2cyc = 1;
static int s_vp[4], s_sc[4];
static TGfxClearBand s_fcbands[4];
static int s_fcbandn;
%RGBA8%
%HUD%
%FILLR%
%CLIP%
/* tgfx_draw_dyn_mvp reduced to where a draw lands: QUADS_NDC takes the screen_rect value its source passes
 * (QUAD_SCREEN_RECT, parsed from tgfx_draw_dyn_mvp), then the real c3d_dyn_clip and the real applyViewport. */
#define QUAD_SCREEN_RECT %QSR%
static int nq; static float qx0[8], qx1[8], qy0[8], qy1[8]; static u32 qvp[8][4], qsc[8][4]; static int qscm[8];
void tgfx_draw_dyn_mvp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, const float *mp, int prim)
{
    int vp[4], k; const int *sc; DrawCmd cmd; (void) mat; (void) mp;
    if (nv < 4 || nq >= 8) return;
    sc = c3d_dyn_clip(prim == TGFX_PRIM_QUADS_NDC ? QUAD_SCREEN_RECT : 0, vp);
    memset(&cmd, 0, sizeof cmd);
    cmd.vpX = (int16_t) vp[0]; cmd.vpY = (int16_t) vp[1]; cmd.vpW = (int16_t) vp[2]; cmd.vpH = (int16_t) vp[3];
    cmd.scissorOn = (sc != NULL);   /* native_queue_impl: a NULL sc is "no scissor" */
    if (sc) { cmd.scX = (int16_t) sc[0]; cmd.scY = (int16_t) sc[1]; cmd.scW = (int16_t) sc[2]; cmd.scH = (int16_t) sc[3]; }
    applyViewport(&cmd, 0);
    qx0[nq] = qx1[nq] = v[0].x; qy0[nq] = qy1[nq] = v[0].y;
    for (k = 1; k < 4; k++) {
        if (v[k].x < qx0[nq]) qx0[nq] = v[k].x; if (v[k].x > qx1[nq]) qx1[nq] = v[k].x;
        if (v[k].y < qy0[nq]) qy0[nq] = v[k].y; if (v[k].y > qy1[nq]) qy1[nq] = v[k].y;
    }
    memcpy(qvp[nq], g_vp, sizeof g_vp); memcpy(qsc[nq], g_sc, sizeof g_sc); qscm[nq] = g_sc_mode; nq++;
}
%QUAD%
/* landscape panel rect (x right, y DOWN, 400x240) of quad i: the PICA viewport back to landscape, then NDC into it */
static void land(int i, float *x0, float *x1, float *top, float *bot)
{
    const float lx0 = (float) TOP_H - (float) (qvp[i][1] + qvp[i][3]), lw = (float) qvp[i][3];
    const float ly0 = (float) qvp[i][0], lh = (float) qvp[i][2];
    *x0 = lx0 + (qx0[i] + 1.0f) * 0.5f * lw; *x1 = lx0 + (qx1[i] + 1.0f) * 0.5f * lw;
    *top = (float) TOP_W - (ly0 + (qy1[i] + 1.0f) * 0.5f * lh);
    *bot = (float) TOP_W - (ly0 + (qy0[i] + 1.0f) * 0.5f * lh);
}
static int near(float a, float b) { return a > b - 0.5f && a < b + 0.5f; }
/* the camera.c cinematic clip rect on the 400x240 panel (turok_gfx_viewport_rect / _scissor_rect, GL bottom-up) */
static void cinema(int top, int bot) { s_vp[0] = 0; s_vp[1] = 240 - bot; s_vp[2] = 400; s_vp[3] = bot - top;
                                       memcpy(s_sc, s_vp, sizeof s_vp); }
int main(void)
{
    static const int cases[][2] = { { 48, 192 }, { 30, 210 } };   /* the camera.c letterbox, and a narrower one */
    int fail = 0, c, i;
    for (c = 0; c < 2; c++) {
        TGfxFrameClear fc; fc.fill5551 = 0x6b9f0501u; fc.depth = 1; fc.lb_top = cases[c][0]; fc.lb_bottom = cases[c][1];
        s_fcbandn = tgfx_frame_clear_bands(&fc, s_fcbands, 4);
        cinema(cases[c][0], cases[c][1]);
        nq = 0;
        c3d_stage_frame_clear_bands();
        if (nq != s_fcbandn || nq != 3) { printf("band case %d: %d quads for %d bands  FAIL\n", c, nq, s_fcbandn); fail = 1; continue; }
        for (i = 0; i < nq; i++) {
            float x0, x1, t, b; int ok;
            land(i, &x0, &x1, &t, &b);
            ok = x0 <= 0.5f && x1 >= (float) TOP_H - 0.5f && near(t, s_fcbands[i].y0) && near(b, s_fcbands[i].y1)
              && qscm[i] == GPU_SCISSOR_DISABLE;
            printf("band case %d band %d rows %3d..%3d: panel x %6.1f..%6.1f of %d, rows %6.1f..%6.1f, pica vp %u,%u,%u,%u, scissor %s  %s\n",
                   c, i, s_fcbands[i].y0, s_fcbands[i].y1, x0, x1, TOP_H, t, b, qvp[i][0], qvp[i][1], qvp[i][2], qvp[i][3],
                   qscm[i] ? "on" : "off", ok ? "ok" : "FAIL");
            if (!ok) fail = 1;
        }
        if (s_vp[1] != 240 - cases[c][1] || s_sc[3] != cases[c][1] - cases[c][0] || s_dp_test != 1 || s_cycle_2cyc != 1) {
            printf("band case %d: camera clip rect / state not restored  FAIL\n", c); fail = 1; }
    }
    { /* 2. a HUD rect (N64 px 100,200 .. 220,216) under the cinematic camera viewport */
      TGfxVtxDyn q[4]; float ax, ay, bx, by, x0, x1, t, b, want0, want1; int ok;
      memset(q, 0, sizeof q);
      tgfx_hud_ndc(100.0f, 200.0f, &ax, &ay); tgfx_hud_ndc(220.0f, 216.0f, &bx, &by);
      q[0].x = ax; q[0].y = ay; q[1].x = ax; q[1].y = by; q[2].x = bx; q[2].y = ay; q[3].x = bx; q[3].y = by;
      cinema(48, 192); nq = 0;
      tgfx_draw_dyn_mvp(q, 4, NULL, NULL, TGFX_PRIM_QUADS_NDC);
      land(0, &x0, &x1, &t, &b);
      want0 = 200.0f + (100.0f / 160.0f - 1.0f) * 0.8f * 200.0f; want1 = 200.0f + (220.0f / 160.0f - 1.0f) * 0.8f * 200.0f;
      ok = near(x0, want0) && near(x1, want1) && near(t, 200.0f) && near(b, 216.0f) && qscm[0] == GPU_SCISSOR_NORMAL
        && qsc[0][0] == 48 && qsc[0][2] == 192;   /* portrait scissor left/right = landscape rows 48..192 */
      printf("hud rect N64 100,200..220,216 in cinema: panel x %6.1f..%6.1f (want %.1f..%.1f), rows %6.1f..%6.1f (want 200..216), scissor %s %u..%u  %s\n",
             x0, x1, want0, want1, t, b, qscm[0] ? "on" : "off", qsc[0][0], qsc[0][2], ok ? "ok" : "FAIL");
      if (!ok) fail = 1; }
    { /* 2b. the same HUD pixels staged for the BOTTOM screen: the game's 4:3 space 1:1 (no aspect adjustment, no
       * widescreen pillarbox), so N64 px 100,200 is NDC 100/160-1, 1-200/120 exactly; staging returns to the top */
      float ax, ay, bx, by; int ok;
#define NDC_EQ(a, b) ((a) - (b) < 1e-4f && (b) - (a) < 1e-4f)
      g_tgfx_stage_screen = TGFX_SCREEN_BOTTOM;
      tgfx_hud_ndc(100.0f, 200.0f, &ax, &ay); tgfx_hud_ndc(320.0f, 0.0f, &bx, &by);
      g_tgfx_stage_screen = TGFX_SCREEN_TOP;
      ok = NDC_EQ(ax, 100.0f / 160.0f - 1.0f) && NDC_EQ(ay, 1.0f - 200.0f / 120.0f) && NDC_EQ(bx, 1.0f) && NDC_EQ(by, 1.0f);
      tgfx_hud_ndc(320.0f, 0.0f, &bx, &by);
      ok = ok && !NDC_EQ(bx, 1.0f);   /* the top screen still pillarboxes the right edge (0.8 at 5:3) */
      printf("hud pixels staged for the bottom screen: ndc %.4f,%.4f; right edge bottom 1.0, top %.4f (pillarboxed)  %s\n",
             ax, ay, bx, ok ? "ok" : "FAIL");
      if (!ok) fail = 1; }
    { /* 3. lines follow the camera viewport; an unfed viewport is the full panel */
      int vp[4]; int ok;
      cinema(48, 192); c3d_dyn_clip(0, vp);
      ok = vp[0] == 0 && vp[1] == 48 && vp[2] == 400 && vp[3] == 144;
      memset(s_vp, 0, sizeof s_vp); c3d_dyn_clip(0, vp);
      ok = ok && vp[0] == 0 && vp[1] == 0 && vp[2] == 0 && vp[3] == 0;
      printf("viewport-following draw keeps the camera rect; unfed = full panel  %s\n", ok ? "ok" : "FAIL");
      if (!ok) fail = 1; }
    { /* 4. a full-width fill (the requestor dim) vs a HUD box, through the real fill-rect build + transport */
      static const float r[2][4] = { { 0, 0, 320, 240 }, { 100, 200, 220, 216 } };
      static const float want[2][2] = { { 0.0f, 400.0f }, { 140.0f, 260.0f } };
      int k;
      memset(s_vp, 0, sizeof s_vp); memset(s_sc, 0, sizeof s_sc);
      for (k = 0; k < 2; k++) {
          TGfxVtxDyn q[4]; float ax, ay, bx, by, x0, x1, t, b; int ok;
          memset(q, 0, sizeof q);
          tgfx_fill_rect_ndc(r[k][0], r[k][1], r[k][2], r[k][3], &ax, &ay, &bx, &by);
          q[0].x = ax; q[0].y = ay; q[1].x = ax; q[1].y = by; q[2].x = bx; q[2].y = ay; q[3].x = bx; q[3].y = by;
          nq = 0; tgfx_draw_dyn_mvp(q, 4, NULL, NULL, TGFX_PRIM_QUADS_NDC);
          land(0, &x0, &x1, &t, &b);
          ok = near(x0, want[k][0]) && near(x1, want[k][1]) && near(t, r[k][1]) && near(b, r[k][3]);
          printf("fill rect N64 %g,%g..%g,%g: panel x %6.1f..%6.1f (want %.1f..%.1f), rows %6.1f..%6.1f  %s\n",
                 r[k][0], r[k][1], r[k][2], r[k][3], x0, x1, want[k][0], want[k][1], t, b, ok ? "ok" : "FAIL");
          if (!ok) fail = 1;
      } }
    { /* 5. the 800-column target: the same rects with the panel's columns doubled; the mirror image is not touched */
      static const u32 want_vp[4] = { 48, 2 * 260, 144, 2 * 100 }, want_sc[4] = { 50, 2 * 270, 180, 2 * 350 };
      DrawCmd cmd; u32 half[4]; int ok;
      memset(&cmd, 0, sizeof cmd);
      cmd.vpX = 40; cmd.vpY = 48; cmd.vpW = 100; cmd.vpH = 144; cmd.scissorOn = true; cmd.scX = 50; cmd.scY = 50; cmd.scW = 80; cmd.scH = 130;
      applyViewport(&cmd, 1); memcpy(half, g_vp, sizeof half);
      sCol = 2;
      applyViewport(&cmd, 0); ok = !memcmp(g_vp, want_vp, sizeof g_vp) && !memcmp(g_sc, want_sc, sizeof g_sc);
      applyViewport(&cmd, 1); ok = ok && !memcmp(g_vp, half, sizeof half);
      sCol = 1;
      printf("800 columns: viewport and scissor doubled along the panel's columns only  %s\n", ok ? "ok" : "FAIL");
      if (!ok) fail = 1; }
    return fail;
}
'''
for k, v in (("%QSR%", routes[0][1] if routes else "0"), ("%VDIAG%", vdiag), ("%REMAP%", remap), ("%APPLYVP%", applyvp), ("%BANDS%", bands), ("%RGBA8%", rgba8),
             ("%HUD%", hud), ("%FILLR%", fillr), ("%CLIP%", clip), ("%QUAD%", quad)):
    prog = prog.replace(k, v)
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-misleading-indentation", "-I", str(repo / "port/include"),
                        d + "/t.c", "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:]); print("test_c3d_band_viewport: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
ok = r.returncode == 0 and not fail
print("test_c3d_band_viewport: PASS" if ok else "test_c3d_band_viewport: FAIL")
sys.exit(0 if ok else 1)
