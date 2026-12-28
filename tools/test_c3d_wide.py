#!/usr/bin/env python3
"""800px wide mode (issue #8): the geometry helpers that read the top target's logical landscape width,
compiled from the REAL sources and run on the host at sTopH = 400 and 800.
  * applyViewport (port/fast3d/gfx_citro3d.cpp): the viewport/scissor mapping into the portrait target —
    the default viewport is the whole 800, a subrect lands at portrait y = 800 - (x + w), a rect past the
    far edge clamps, and the scissor follows the same flip.
  * tgfx_scene_copy_apply (port/src/c3d/02_shader_init.inc): the scene copy takes 100 tile rows in wide
    (50 normal), clamps to them, and keeps whole tiles of the picture at odd letterbox rows.
  * c3d_fx_screen_rows (port/src/c3d/12_fx.inc): the scene-copy s/t mapping. Wide maps logical landscape x
    to PHYSICAL columns by a FLOAT half — an odd logical edge keeps its half (101 logical rows are 50.5
    physical, not a truncating shift) — and the full panel maps EXACTLY as in the 400 mode.
  * c3d_expand_lines (port/src/c3d/11_dynamic_2d.inc): line thickness in PHYSICAL pixels — a vertical line
    is as thick as a horizontal one in both modes (the wide panel is 400 physical columns with 1:2 px)."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent

def src(p):
    return (repo / p).read_text()

def block(p, start, end):
    s = src(p); a = s.index(start); b = s.index(end, a)
    return s[a:b + len(end)]

applyvp = block("port/fast3d/gfx_citro3d.cpp", "static void applyViewport(const DrawCmd *cmd) {", "\n}\n")
scapply = block("port/src/c3d/02_shader_init.inc", "void tgfx_scene_copy_apply(float x0, float x1) {", "\n}\n")
srows   = block("port/src/c3d/12_fx.inc", "void c3d_fx_screen_rows(float s[4]", "\n}\n")
lines   = block("port/src/c3d/11_dynamic_2d.inc", "static int c3d_expand_lines(", "    return n;\n}\n")
fxmath  = block("port/include/turok_fx.h", "static inline int32_t turok_fx_fkey",
                "#define TURFX_LE(a, b) (turok_fx_fkey(a) <= turok_fx_fkey(b))")

prog = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <stdint.h>
#include "turok_gfx.h"
typedef unsigned int u32;
enum { GPU_SCISSOR_DISABLE = 0, GPU_SCISSOR_NORMAL = 3 };
typedef struct { int16_t vpX, vpY, vpW, vpH, scX, scY, scW, scH; bool scissorOn; } DrawCmd;
#define TOP_W 240
static int sTopH = 400;                 /* the runtime landscape width; the driver flips 400 <-> 800 */
int gfx3dsTopHeight(void) { return sTopH; }
static int sAa = 1;
static u32 g_vp[4]; static u32 g_sc[4]; static int g_scMode;
static void C3D_SetViewport(u32 x, u32 y, u32 w, u32 h) { g_vp[0]=x; g_vp[1]=y; g_vp[2]=w; g_vp[3]=h; }
static void C3D_SetScissor(int m, u32 l, u32 t, u32 r, u32 b) { g_scMode=m; g_sc[0]=l; g_sc[1]=t; g_sc[2]=r; g_sc[3]=b; }
static int s_vp[4];
static int g_native[4];
static void gfx_citro3d_native_scene_copy(int r0, int r1, int c0, int c1) { g_native[0]=r0; g_native[1]=r1; g_native[2]=c0; g_native[3]=c1; }
@@FXMATH@@
@@APPLYVP@@
@@SCAPPLY@@
@@SROWS@@
/* --- the c3d_expand_lines surface (11_dynamic_2d.inc) --- */
static int s_c3d_bottom;
static TGfxVtxDyn *s_lnv; static int s_lncap;
int g_turok_proj_is_2d;
void tgfx_target_size(int *w, int *h) { *w = sTopH; *h = 240; }
static inline float c3d_aspect_adjust_x(float x, float w) { (void)w; return x; }
static inline float c3d_ws_pillarbox(float x) { return x; }
@@LINES@@
static int fails;
static int feq(float a, float b) { float d = a - b; return d > -1e-6f && d < 1e-6f; }
static void chk(const char *what, int ok) { printf("%-76s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) fails++; }
int main(void)
{
    /* ---- applyViewport: the portrait mapping at 800 ---- */
    DrawCmd c; memset(&c, 0, sizeof c);
    sTopH = 800; applyViewport(&c);
    chk("wide full panel: viewport 0,0,240,800", g_vp[0]==0 && g_vp[1]==0 && g_vp[2]==240 && g_vp[3]==800);
    memset(&c, 0, sizeof c); c.vpX=200; c.vpY=40; c.vpW=400; c.vpH=160; applyViewport(&c);
    chk("wide subrect 200,40,400,160 -> portrait 40,200,160,400", g_vp[0]==40 && g_vp[1]==200 && g_vp[2]==160 && g_vp[3]==400);
    memset(&c, 0, sizeof c); c.vpX=600; c.vpW=400; applyViewport(&c);
    chk("wide clip past far edge: w clamps to 200, portrait y to 0", g_vp[1]==0 && g_vp[3]==200);
    memset(&c, 0, sizeof c); c.scissorOn=true; c.scX=700; c.scY=10; c.scW=200; c.scH=100; applyViewport(&c);
    chk("wide scissor 700,10,200,100 -> 10,0,110,100", g_scMode==3 && g_sc[0]==10 && g_sc[1]==0 && g_sc[2]==110 && g_sc[3]==100);
    sTopH = 400; memset(&c, 0, sizeof c); applyViewport(&c);
    chk("normal full panel: viewport 0,0,240,400 (unchanged)", g_vp[3]==400);
    /* ---- tgfx_scene_copy_apply: 100 tile rows in wide ---- */
    memset(s_vp, 0, sizeof s_vp); sTopH = 800; tgfx_scene_copy_apply(-1.0f, 1.0f);
    chk("wide scene copy: 100 tile rows, full columns", g_native[0]==0 && g_native[1]==100 && g_native[2]==0 && g_native[3]==240);
    sTopH = 400; tgfx_scene_copy_apply(-1.0f, 1.0f);
    chk("normal scene copy: 50 tile rows (unchanged)", g_native[1]==50);
    sTopH = 800; memset(s_vp, 0, sizeof s_vp); s_vp[2]=800; s_vp[1]=3; s_vp[3]=235; tgfx_scene_copy_apply(-1.0f, 1.0f);
    chk("wide copy, odd letterbox rows 3..238: whole tiles 8..232", g_native[0]==0 && g_native[1]==100 && g_native[2]==8 && g_native[3]==232);
    memset(s_vp, 0, sizeof s_vp); tgfx_scene_copy_apply(0.0f, 1.0f);
    chk("wide copy half screen x0=0: r0 mid-panel, r1 clamped to 100", g_native[1]==100 && g_native[0]>=49 && g_native[0]<=50);
    /* ---- c3d_fx_screen_rows: the physical s/t mapping ---- */
    float s[4], t[4], ln, cl;
    memset(s_vp, 0, sizeof s_vp); sTopH = 400; c3d_fx_screen_rows(s, t, &ln, &cl);
    chk("rows 400 full: s 0.46875, t 0.390625/0.609375, 240x400", feq(s[0],0.46875f) && feq(t[1],0.390625f) && feq(t[3],0.609375f) && feq(ln,240) && feq(cl,400));
    sTopH = 800; c3d_fx_screen_rows(s, t, &ln, &cl);
    chk("rows 800 full maps EXACTLY as 400 (physical 240x400)", feq(s[0],0.46875f) && feq(t[1],0.390625f) && feq(t[3],0.609375f) && feq(cl,400));
    s_vp[0]=100; s_vp[2]=101; s_vp[3]=240; c3d_fx_screen_rows(s, t, &ln, &cl);
    chk("rows 800 odd subrect x100 w101: 50.5 physical cols, t 0.049316/0.853027", feq(cl,50.5f) && feq(t[1],0.04931640625f) && feq(t[3],0.85302734375f));
    sTopH = 400; c3d_fx_screen_rows(s, t, &ln, &cl);
    chk("rows 400 same subrect: 101 cols, t 0.098633/0.706055", feq(cl,101) && feq(t[1],0.0986328125f) && feq(t[3],0.7060546875f));
    sTopH = 800; memset(s_vp, 0, sizeof s_vp); s_vp[0]=700; s_vp[2]=200; s_vp[3]=240; c3d_fx_screen_rows(s, t, &ln, &cl);
    chk("rows 800 rect past far edge clamps: 50 cols at t 0.048828/0.267578", feq(cl,50) && feq(t[1],0.048828125f) && feq(t[3],0.267578125f));
    /* ---- c3d_expand_lines: physical thickness in both modes ---- */
    memset(s_vp, 0, sizeof s_vp);   /* an unfed viewport: the full target (turok_gfx.h) */
    float mp[16]; memset(mp, 0, sizeof mp); mp[0]=mp[5]=mp[10]=mp[15]=1.0f;
    TGfxVtxDyn hl[2] = {{-0.5f,0,0},{0.5f,0,0}}, vl[2] = {{0,-0.5f,0},{0,0.5f,0}};
    float ny400, nx400, ny800, nx800;
    sTopH = 400;
    int a = c3d_expand_lines(hl, 2, mp, 0.0f); ny400 = s_lnv[0].y;
    int b = c3d_expand_lines(vl, 2, mp, 0.0f); nx400 = s_lnv[0].x;
    sTopH = 800;
    int c2 = c3d_expand_lines(hl, 2, mp, 0.0f); ny800 = s_lnv[0].y;
    int d = c3d_expand_lines(vl, 2, mp, 0.0f);  nx800 = s_lnv[0].x;
    chk("lines: 6 vertices per line in both modes", a==6 && b==6 && c2==6 && d==6);
    chk("lines 400: vertical physical half-thickness == horizontal (0.75 px)", feq(fabsf(nx400)*200.0f, 0.75f) && feq(fabsf(ny400)*120.0f, 0.75f));
    chk("lines 800: vertical physical half-thickness == horizontal (0.75 px)", feq(fabsf(nx800)*200.0f, 0.75f) && feq(fabsf(ny800)*120.0f, 0.75f));
    chk("lines: wide NDC offsets == normal (physical thickness unchanged by wide)", feq(nx800, nx400) && feq(ny800, ny400));
    /* the FED sub-viewport path: the same logical rect 200,40,400,160 at both widths. half_px =
     * 1.5*0.5*160/240 = 0.5; the viewport's PHYSICAL half-width is 200 at 400 and 400*0.5*0.5 = 100 at
     * 800, so the NDC x offset doubles in wide while the physical thickness must not move. */
    s_vp[0]=200; s_vp[1]=40; s_vp[2]=400; s_vp[3]=160;
    sTopH = 400;
    c3d_expand_lines(hl, 2, mp, 0.0f); float nySub400 = s_lnv[0].y;
    c3d_expand_lines(vl, 2, mp, 0.0f); float nxSub400 = s_lnv[0].x;
    sTopH = 800;
    c3d_expand_lines(hl, 2, mp, 0.0f); float nySub800 = s_lnv[0].y;
    c3d_expand_lines(vl, 2, mp, 0.0f); float nxSub800 = s_lnv[0].x;
    chk("lines subrect 400: physical half-thickness 0.5 on both axes", feq(fabsf(nxSub400)*200.0f, 0.5f) && feq(fabsf(nySub400)*80.0f, 0.5f));
    chk("lines subrect wide: physical half-thickness 0.5 on both axes", feq(fabsf(nxSub800)*100.0f, 0.5f) && feq(fabsf(nySub800)*80.0f, 0.5f));
    chk("lines subrect: wide NDC x offset doubles (half the physical width), y unchanged", feq(nxSub800, nxSub400*2.0f) && feq(nySub800, nySub400));
    printf("%d FAIL\n", fails);
    return fails != 0;
}
'''
prog = (prog.replace("@@FXMATH@@", fxmath).replace("@@APPLYVP@@", applyvp)
            .replace("@@SCAPPLY@@", scapply).replace("@@SROWS@@", srows).replace("@@LINES@@", lines))
with tempfile.TemporaryDirectory() as td:
    open(td + "/t.c", "w").write(prog)
    b = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-Wno-misleading-indentation",
                        "-I", str(repo / "port/include"), td + "/t.c", "-lm", "-o", td + "/t"],
                       capture_output=True, text=True)
    if b.returncode != 0:
        print(b.stderr[-3000:]); sys.exit(1)
    r = subprocess.run([td + "/t"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.stderr: print(r.stderr[-1000:])
    if r.returncode == 0: print("test_c3d_wide: PASS")
    sys.exit(r.returncode)
