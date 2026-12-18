#!/usr/bin/env python3
"""3DS letterbox frame-clear fixture: the REAL band decomposition (port/src/common/05_frame.inc tgfx_frame_clear_bands),
the REAL band staging + 2-D quad (port/src/c3d/11_dynamic_2d.inc c3d_stage_frame_clear_bands / c3d_2d_quad), the REAL
clip-rect choice of the dynamic submit (c3d_dyn_submit) and the REAL applyViewport (port/fast3d/gfx_citro3d.cpp),
compiled on the host with the GPU calls stubbed. For a cinematic letterbox (band 48..192, camera.c) every staged band
quad must land on the WHOLE 400-wide top panel, each band on its own rows, with no scissor. A clip rect in N64 screen
units (320x240) on the 400x240 logical panel leaves an 80-px landscape strip unfilled: the fog backdrop then stops short
of one edge and the cinematic shows a black/dark bar there wherever the world does not cover it."""
import subprocess, sys, tempfile, re
from pathlib import Path
repo = Path(__file__).resolve().parent.parent

def block(path, start, end, incl_end=True):
    s = (repo / path).read_text()
    a = s.index(start)
    b = s.index(end, a)
    return s[a:b + (len(end) if incl_end else 0)]

bands = block("port/src/common/05_frame.inc", "int tgfx_frame_clear_bands(const TGfxFrameClear *c", "\n}\n")
rgba8 = block("port/src/c3d/02_shader_init.inc", "static uint32_t c3d_fill5551_to_rgba8(uint32_t f)", "\n}\n")
quad = block("port/src/c3d/11_dynamic_2d.inc", "static int s_2d_w = 320, s_2d_h = 240;", "void tgfx_2d_end(void)", False)
submit = block("port/src/c3d/11_dynamic_2d.inc", "    vpx = s_vp[0]; vpy = s_vp[1]; vpw = s_vp[2]; vph = s_vp[3];",
               "if (vpw <= 0 || vph <= 0) { vpx = vpy = vpw = vph = 0; }")
cpp = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
remap = block("port/fast3d/gfx_citro3d.cpp", "static inline int remapLX(int v)", "static inline int remapLH(int v) { return v; }")
applyvp = block("port/fast3d/gfx_citro3d.cpp", "static void applyViewport(const DrawCmd *cmd) {", "#endif // VOID_DIAG_FULLSCREEN\n}")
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
static u32 g_vp[4]; static int g_sc_mode;
static void C3D_SetViewport(u32 x, u32 y, u32 w, u32 h) { g_vp[0] = x; g_vp[1] = y; g_vp[2] = w; g_vp[3] = h; }
static void C3D_SetScissor(int m, u32 l, u32 t, u32 r, u32 b) { (void) l; (void) t; (void) r; (void) b; g_sc_mode = m; }
%REMAP%
%APPLYVP%
%BANDS%
static int s_nat_ready = 1, s_dp_test = 1, s_dp_write = 1, s_cycle_2cyc = 1;
static int s_vp[4], s_sc[4];
static TGfxClearBand s_fcbands[4];
static int s_fcbandn;
%RGBA8%
/* the dynamic transport, reduced to what decides WHERE a staged quad lands: its NDC rect and the clip rect
 * c3d_dyn_submit records (the real lines), realised by the real applyViewport */
static int nq; static float qx0[8], qx1[8], qy0[8], qy1[8]; static u32 qvp[8][4]; static int qsc[8];
void tgfx_draw_dyn_mvp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, const float *mp, int prim)
{
    int vpx, vpy, vpw, vph, k; const int *sc; DrawCmd cmd; (void) mat; (void) mp;
    if (prim != TGFX_PRIM_QUADS_NDC || nv < 4 || nq >= 8) return;
%SUBMIT%
    memset(&cmd, 0, sizeof cmd);
    cmd.vpX = (int16_t) vpx; cmd.vpY = (int16_t) vpy; cmd.vpW = (int16_t) vpw; cmd.vpH = (int16_t) vph;
    cmd.scissorOn = (sc != NULL);   /* native_queue_impl: a NULL sc is "no scissor" */
    if (sc) { cmd.scX = (int16_t) sc[0]; cmd.scY = (int16_t) sc[1]; cmd.scW = (int16_t) sc[2]; cmd.scH = (int16_t) sc[3]; }
    applyViewport(&cmd);
    qx0[nq] = qx1[nq] = v[0].x; qy0[nq] = qy1[nq] = v[0].y;
    for (k = 1; k < 4; k++) {
        if (v[k].x < qx0[nq]) qx0[nq] = v[k].x; if (v[k].x > qx1[nq]) qx1[nq] = v[k].x;
        if (v[k].y < qy0[nq]) qy0[nq] = v[k].y; if (v[k].y > qy1[nq]) qy1[nq] = v[k].y;
    }
    memcpy(qvp[nq], g_vp, sizeof g_vp); qsc[nq] = g_sc_mode; nq++;
}
%QUAD%
int main(void)
{
    static const int cases[][2] = { { 48, 192 }, { 30, 210 } };   /* the camera.c letterbox, and a narrower one */
    int fail = 0, c, i;
    for (c = 0; c < 2; c++) {
        TGfxFrameClear fc; fc.fill5551 = 0x6b9f0501u; fc.depth = 1; fc.lb_top = cases[c][0]; fc.lb_bottom = cases[c][1];
        s_fcbandn = tgfx_frame_clear_bands(&fc, s_fcbands, 4);
        /* the game's cinematic clip rect, as camera.c publishes it on the 400x240 panel (must not leak in) */
        s_vp[0] = 0; s_vp[1] = 192; s_vp[2] = 400; s_vp[3] = 144; s_sc[0] = 0; s_sc[1] = 48; s_sc[2] = 400; s_sc[3] = 144;
        nq = 0;
        c3d_stage_frame_clear_bands();
        if (nq != s_fcbandn || nq != 3) { printf("case %d: %d quads for %d bands  FAIL\n", c, nq, s_fcbandn); fail = 1; continue; }
        for (i = 0; i < nq; i++) {
            /* PICA viewport (portrait x, y, w, h) back to landscape: x = TOP_H - (y + h) .. TOP_H - y, y = x .. x + w */
            const float lx0 = (float) TOP_H - (float) (qvp[i][1] + qvp[i][3]), lw = (float) qvp[i][3];
            const float ly0 = (float) qvp[i][0], lh = (float) qvp[i][2];
            const float px0 = lx0 + (qx0[i] + 1.0f) * 0.5f * lw, px1 = lx0 + (qx1[i] + 1.0f) * 0.5f * lw;
            /* the quad's NDC y is +1 at the top row; the landscape viewport y is bottom-up (GL convention) */
            const float rtop = (float) TOP_W - (ly0 + (qy1[i] + 1.0f) * 0.5f * lh);
            const float rbot = (float) TOP_W - (ly0 + (qy0[i] + 1.0f) * 0.5f * lh);
            const float want_t = s_fcbands[i].y0 * (float) TOP_W / 240.0f, want_b = s_fcbands[i].y1 * (float) TOP_W / 240.0f;
            int ok = px0 <= 0.5f && px1 >= (float) TOP_H - 0.5f && rtop > want_t - 0.5f && rtop < want_t + 0.5f
                  && rbot > want_b - 0.5f && rbot < want_b + 0.5f && qsc[i] == GPU_SCISSOR_DISABLE;
            printf("case %d band %d rows %3d..%3d fill %08x: panel x %6.1f..%6.1f of %d, rows %6.1f..%6.1f, pica vp %u,%u,%u,%u, scissor %s  %s\n",
                   c, i, s_fcbands[i].y0, s_fcbands[i].y1, (unsigned) s_fcbands[i].fill5551, px0, px1, TOP_H, rtop, rbot,
                   qvp[i][0], qvp[i][1], qvp[i][2], qvp[i][3], qsc[i] ? "on" : "off", ok ? "ok" : "FAIL");
            if (!ok) fail = 1;
        }
        /* the staging must hand the game's clip rect back untouched */
        if (s_vp[2] != 400 || s_vp[3] != 144 || s_sc[1] != 48 || s_dp_test != 1 || s_cycle_2cyc != 1) {
            printf("case %d: state not restored  FAIL\n", c); fail = 1; }
    }
    puts(fail ? "test_c3d_band_viewport: FAIL" : "test_c3d_band_viewport: PASS");
    return fail;
}
'''
for k, v in (("%VDIAG%", vdiag), ("%REMAP%", remap), ("%APPLYVP%", applyvp), ("%BANDS%", bands), ("%RGBA8%", rgba8),
             ("%SUBMIT%", submit), ("%QUAD%", quad)):
    prog = prog.replace(k, v)
with tempfile.TemporaryDirectory() as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-misleading-indentation", "-I", str(repo / "port/include"),
                        d + "/t.c", "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:]); print("test_c3d_band_viewport: FAIL (build)"); sys.exit(1)
    r = subprocess.run([d + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    sys.exit(r.returncode)
