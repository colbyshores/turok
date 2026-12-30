#!/usr/bin/env python3
"""Old 2DS single-panel backlight (issue #9), compiled from the REAL blocks of port/fast3d/gfx_3ds.c
(lcd_set_bottom / lcd_bottom_state / lcd_apt_hook) and port/src/sys_3ds.c (plat3dsModel / the model
queries) against a mock libctru. Covers:
  * Old 2DS: the bottom backlight is never powered off (boot, HOME restore/wake, content-off), lighting
    uses GSPLCD_SCREEN_BOTTOM, and the log says "stays on (one LCD panel)";
  * unknown model (CFGU query failed): treated as single-panel, log "stays on (model unknown)";
  * clamshells (Old 3DS, New 3DS, New 2DS XL): bottom still powers off and on exactly as before, and the
    log says "can go dark";
  * the model is queried once and cached (one cfguInit/cfguExit pair), and its failure answers the safe side."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent

g = (repo / "port/fast3d/gfx_3ds.c").read_text()
a = g.index("static aptHookCookie s_lcd_hook;")
b = g.index("// ---------------------------------------------------------------------------", a)
gfx_block = g[a:b]

s = (repo / "port/src/sys_3ds.c").read_text()
a = s.index("static int plat3dsModel(void)")
b = s.index("_Static_assert(ARM11_HZ", a)
sys_block = s[a:b]

gfx_prog = r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdarg.h>
#include <string.h>
typedef unsigned int u32;
typedef int Result;
#define R_SUCCEEDED(r) ((r) >= 0)
#define GSPLCD_SCREEN_BOTTOM 2u
typedef enum { APTHOOK_ONSUSPEND, APTHOOK_ONSLEEP, APTHOOK_ONRESTORE, APTHOOK_ONWAKEUP } APT_HookType;
typedef struct { int x; } aptHookCookie;
static int g_single, g_old, g_inits, g_exits, g_on, g_off, g_on_screen, g_off_screen, g_lost;
static char g_log[256];
static Result gspLcdInit(void) { g_inits++; return 0; }
static void gspLcdExit(void) { g_exits++; }
static Result GSPLCD_PowerOnBacklight(u32 s) { g_on++; g_on_screen = (int)s; return 0; }
static Result GSPLCD_PowerOffBacklight(u32 s) { g_off++; g_off_screen = (int)s; return 0; }
static void gfx_citro3d_bottom_lost(void) { g_lost++; }
static void turokLog(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_log, sizeof g_log, fmt, ap); va_end(ap);
}
static int plat3dsSinglePanel(void) { return g_single; }
static int plat3dsIsOld2DS(void) { return g_old; }
@@BLOCK@@
static int fails;
static void chk(const char *what, int ok) { printf("%-76s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) fails++; }
static void reset(void) { g_inits = g_exits = g_on = g_off = g_on_screen = g_off_screen = g_lost = 0; g_log[0] = 0; s_bl_content = -1; }
int main(void)
{
    /* Old 2DS: one shared panel/backlight */
    g_single = 1; g_old = 1;
    reset(); lcd_set_bottom(0);
    chk("old 2DS: boot off is a no-op (no power-off, no gsp::Lcd call)", g_off == 0 && g_inits == 0);
    reset(); lcd_set_bottom(1);
    chk("old 2DS: lighting uses PowerOn(BOTTOM) in one transient session",
        g_on == 1 && g_off == 0 && g_on_screen == (int)GSPLCD_SCREEN_BOTTOM && g_inits == 1 && g_exits == 1);
    reset(); lcd_apt_hook(APTHOOK_ONRESTORE, NULL);
    chk("old 2DS: HOME restore never powers off, still invalidates the bottom picture",
        g_off == 0 && g_lost == 1 && s_bl_content == -1);
    reset(); lcd_apt_hook(APTHOOK_ONWAKEUP, NULL);
    chk("old 2DS: wakeup never powers off", g_off == 0 && g_lost == 1);
    reset(); lcd_apt_hook(APTHOOK_ONSUSPEND, NULL);
    chk("old 2DS: suspend lights/reasserts the shared panel", g_on == 1 && g_off == 0);
    chk("old 2DS: log phrases name the shared panel",
        !strcmp(lcd_bottom_state(0), "stays on (one LCD panel)") && !strcmp(lcd_bottom_state(1), "stays on (one LCD panel)"));
    /* unknown model: same safe behavior, distinct log */
    g_single = 1; g_old = 0;
    reset(); lcd_set_bottom(0); lcd_set_bottom(1);
    chk("unknown: never powers off, lights with BOTTOM", g_off == 0 && g_on == 1 && g_on_screen == (int)GSPLCD_SCREEN_BOTTOM);
    chk("unknown: log says stays on (model unknown)", !strcmp(lcd_bottom_state(0), "stays on (model unknown)"));
    /* clamshell: unchanged battery behavior */
    g_single = 0; g_old = 0;
    reset(); lcd_set_bottom(0);
    chk("clamshell: off powers off the BOTTOM backlight", g_off == 1 && g_off_screen == (int)GSPLCD_SCREEN_BOTTOM && g_on == 0);
    reset(); lcd_set_bottom(1);
    chk("clamshell: on powers on the BOTTOM backlight", g_on == 1 && g_on_screen == (int)GSPLCD_SCREEN_BOTTOM && g_off == 0);
    reset(); lcd_apt_hook(APTHOOK_ONRESTORE, NULL);
    chk("clamshell: restore powers off and invalidates the picture", g_off == 1 && g_lost == 1 && s_bl_content == -1);
    chk("clamshell: log says on/off", !strcmp(lcd_bottom_state(1), "on") && !strcmp(lcd_bottom_state(0), "off"));
    printf("%d FAIL\n", fails);
    return fails != 0;
}
'''.replace("@@BLOCK@@", gfx_block)

sys_prog = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
typedef unsigned char u8;
typedef int Result;
#define R_SUCCEEDED(r) ((r) >= 0)
#define R_FAILED(r) ((r) < 0)
enum { CFG_MODEL_3DS = 0, CFG_MODEL_2DS = 3, CFG_MODEL_N2DSXL = 5 };
static int g_init_rc, g_get_rc, g_model, g_inits, g_exits;
static char g_log[512];
static Result cfguInit(void) { g_inits++; return g_init_rc; }
static void cfguExit(void) { g_exits++; }
static Result CFGU_GetSystemModel(u8 *m) { if (g_get_rc < 0) return g_get_rc; *m = (u8)g_model; return 0; }
static void turokLog(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    size_t n = strlen(g_log);
    vsnprintf(g_log + n, sizeof g_log - n, fmt, ap);
    va_end(ap);
}
@@BLOCK@@
int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    g_init_rc = atoi(argv[1]); g_get_rc = atoi(argv[2]); g_model = atoi(argv[3]);
    const int wide1 = plat3dsWideSupported(), wide2 = plat3dsWideSupported();
    const int sp1 = plat3dsSinglePanel(), sp2 = plat3dsSinglePanel();
    const int old = plat3dsIsOld2DS();
    printf("%d %d %d %d %d %d %d %d\n", wide1, wide2, sp1, sp2, old, g_inits, g_exits, 0);
    printf("%s\n", g_log);
    return 0;
}
'''.replace("@@BLOCK@@", sys_block)

fails = 0
def chk(what, ok):
    global fails
    print(f"{what:<76} {'ok' if ok else 'FAIL'}")
    if not ok: fails += 1

with tempfile.TemporaryDirectory() as td:
    open(td + "/g.c", "w").write(gfx_prog)
    b = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", td + "/g.c", "-o", td + "/g"],
                       capture_output=True, text=True)
    if b.returncode != 0:
        print(b.stderr[-3000:]); sys.exit(1)
    r = subprocess.run([td + "/g"], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.stderr: print(r.stderr[-1000:])
    fails |= r.returncode

    open(td + "/s.c", "w").write(sys_prog)
    b = subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused", td + "/s.c", "-o", td + "/s"],
                       capture_output=True, text=True)
    if b.returncode != 0:
        print(b.stderr[-3000:]); sys.exit(1)
    def run_sys(init_rc, get_rc, model):
        r = subprocess.run([td + "/s", str(init_rc), str(get_rc), str(model)], capture_output=True, text=True)
        lines = r.stdout.splitlines()
        vals = list(map(int, lines[0].split())) if lines else [0] * 8
        log = "\n".join(lines[1:])
        return vals, log
    v, log = run_sys(0, 0, 3)
    chk("model query: Old 2DS -> wide off, single panel, old2ds, one cfgu session",
        v[0] == 0 and v[1] == 0 and v[2] == 1 and v[3] == 1 and v[4] == 1 and v[5] == 1 and v[6] == 1)
    chk("model query: Old 2DS log says 800px unsupported and one LCD panel",
        "800px mode unsupported" in log and "stays on (one LCD panel)" in log)
    v, log = run_sys(0, 0, 5)
    chk("model query: New 2DS XL -> wide on, clamshell, not old2ds",
        v[0] == 1 and v[2] == 0 and v[4] == 0 and v[5] == 1 and v[6] == 1)
    chk("model query: New 2DS XL log says supported and can go dark",
        "800px mode supported" in log and "can go dark" in log)
    v, log = run_sys(0, 0, 0)
    chk("model query: Old 3DS -> wide on, clamshell", v[0] == 1 and v[2] == 0 and v[4] == 0 and "can go dark" in log)
    v, log = run_sys(-1, 0, 0)
    chk("model query: cfguInit failed -> wide off, single panel, no cfguExit",
        v[0] == 0 and v[2] == 1 and v[4] == 0 and v[5] == 1 and v[6] == 0)
    chk("model query: cfguInit failed log says model unknown", "stays on (model unknown)" in log)
    v, log = run_sys(0, -1, 0)
    chk("model query: CFGU_GetSystemModel failed -> wide off, single panel, cfguExit paired",
        v[0] == 0 and v[2] == 1 and v[4] == 0 and v[5] == 1 and v[6] == 1 and "stays on (model unknown)" in log)

print(f"{fails} FAIL")
if fails == 0: print("test_single_panel: PASS")
sys.exit(1 if fails else 0)
