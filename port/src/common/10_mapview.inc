/* common/10_mapview.inc -- the bottom-screen map's view and touch controls. See port/include/turok_mapview.h.
 * Platform-neutral and engine-free. It is a slice of tgfx_common.c rather than its own translation unit: every new
 * 3DS object adds one line to the link's enum-size note (the dev build's warning ceiling counts them), so the
 * module rides in an existing TU, as the effects and the sunlight slices do. The 3DS build, the PC host build
 * (TUROK_MAP_BOTTOM=1 runs the 3DS game path) and the host unit test (tools/test_mapview.c #includes this file
 * with -DMAPV_TEST) compile the same text. */
#include <string.h>
#include "turok_mapview.h"

/* The button column: five bands of 48 px on the right of the panel. The hit area is the whole band (a finger
 * on a 77 mm wide panel covers about 40 px); the drawn button is inset (map.c). Top to bottom: close, zoom in,
 * zoom out, follow, style. */
const MapvRect g_mapv_btn[MAPV_BTN_COUNT] = {
    { MAPV_BAR_X,   0, MAPV_W,  48 },
    { MAPV_BAR_X,  48, MAPV_W,  96 },
    { MAPV_BAR_X,  96, MAPV_W, 144 },
    { MAPV_BAR_X, 144, MAPV_W, 192 },
    { MAPV_BAR_X, 192, MAPV_W, 240 },
};

/* World units per panel pixel, far to near. Step 0 fits a whole level (the largest spans about 25 000 units) in
 * the map area; step 3 is about the classic overlay's 10 units per pixel. */
static const int   s_upp[MAPV_ZOOM_STEPS] = { 96, 48, 24, 12, 6, 3 };
static const float s_ppu[MAPV_ZOOM_STEPS] = { 1.0f / 96.0f, 1.0f / 48.0f, 1.0f / 24.0f, 1.0f / 12.0f,
                                              1.0f / 6.0f, 1.0f / 3.0f };

int mapv_clamp_zoom(int zoom)
{
    return zoom < 0 ? 0 : (zoom >= MAPV_ZOOM_STEPS ? MAPV_ZOOM_STEPS - 1 : zoom);
}

int mapv_clamp_style(int style)
{
    return (style == MAPV_STYLE_FLOORS) ? MAPV_STYLE_FLOORS : MAPV_STYLE_OUTLINE;
}

int mapv_units_per_px(int zoom) { return s_upp[mapv_clamp_zoom(zoom)]; }
float mapv_px_per_unit(int zoom) { return s_ppu[mapv_clamp_zoom(zoom)]; }

int mapv_hit(int x, int y)
{
    int i;
    for (i = 0; i < MAPV_BTN_COUNT; i++)
        if (x >= g_mapv_btn[i].x0 && x < g_mapv_btn[i].x1 && y >= g_mapv_btn[i].y0 && y < g_mapv_btn[i].y1)
            return i;
    return -1;
}

void mapv_open(MapView *v, int zoom, int style, float px, float pz)
{
    memset(v, 0, sizeof *v);
    v->open = 1;
    v->follow = 1;
    v->cx = px;
    v->cz = pz;
    v->zoom = mapv_clamp_zoom(zoom);
    v->style = mapv_clamp_style(style);
    v->pressed = -1;
}

void mapv_close(MapView *v)
{
    v->open = 0;
    v->closing = 0;
    v->t_down = 0;
    v->pressed = -1;
    v->tap_valid = 0;
}

static int iabs(int a) { return a < 0 ? -a : a; }

/* A float's bits, to tell "moved" from "still" without a float compare (CLAUDE.md 9c R3). */
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, sizeof u); return u; }

/* A button pressed (the touch went down on it). */
static unsigned mapv_button(MapView *v, int b)
{
    switch (b) {
    case MAPV_BTN_CLOSE:
        v->closing = 1;
        return MAPV_R_CLOSE | MAPV_R_REDRAW;
    case MAPV_BTN_ZOOMIN:
        if (v->zoom + 1 >= MAPV_ZOOM_STEPS) return MAPV_R_REDRAW;
        v->zoom++;
        return MAPV_R_ZOOM | MAPV_R_SAVE | MAPV_R_REDRAW;
    case MAPV_BTN_ZOOMOUT:
        if (v->zoom <= 0) return MAPV_R_REDRAW;
        v->zoom--;
        return MAPV_R_ZOOM | MAPV_R_SAVE | MAPV_R_REDRAW;
    case MAPV_BTN_FOLLOW:
        v->follow = 1;
        return MAPV_R_REDRAW;
    case MAPV_BTN_STYLE:
        v->style = (v->style == MAPV_STYLE_FLOORS) ? MAPV_STYLE_OUTLINE : MAPV_STYLE_FLOORS;
        return MAPV_R_STYLE | MAPV_R_SAVE | MAPV_R_REDRAW;
    default:
        return 0;
    }
}

unsigned mapv_update(MapView *v, const MapvTouch *t, int want_open, float px, float pz)
{
    unsigned r = 0;

    /* the map was opened again while a close was fading it out */
    if (want_open == 0)
        v->closing = 1;
    else if (v->closing && !v->t_down)
        v->closing = 0;

    /* the touch: a press on a button acts at once; a press on the map is a tap or, once it moves, a drag */
    if (t->down) {
        if (!v->t_down) {
            v->t_down = 1;
            v->t_drag = 0;
            v->t_x0 = v->t_x = t->x;
            v->t_y0 = v->t_y = t->y;
            v->pressed = mapv_hit(t->x, t->y);
            if (v->pressed >= 0 && !v->closing)
                r |= mapv_button(v, v->pressed);
        } else if (v->pressed < 0 && !v->closing) {
            int dx = t->x - v->t_x, dy = t->y - v->t_y;
            if (!v->t_drag) {
                if (iabs(t->x - v->t_x0) >= MAPV_DRAG_SLOP || iabs(t->y - v->t_y0) >= MAPV_DRAG_SLOP) {
                    v->t_drag = 1;
                    dx = t->x - v->t_x0;
                    dy = t->y - v->t_y0;
                } else
                    dx = dy = 0;
            }
            if (dx | dy) {
                /* the map moves with the finger: sx = CX - (x - cx) / upp, sy = CY + (z - cz) / upp */
                const int upp = mapv_units_per_px(v->zoom);
                v->follow = 0;
                v->cx += (float) (dx * upp);
                v->cz -= (float) (dy * upp);
                r |= MAPV_R_REDRAW;
            }
            v->t_x = t->x;
            v->t_y = t->y;
        }
    } else if (v->t_down) {
        v->t_down = 0;
        if (v->pressed >= 0) {
            v->pressed = -1;
            r |= MAPV_R_REDRAW;
        } else if (!v->t_drag && !v->closing) {
            /* a tap on the map; the second of two close taps re-centres on the player and follows him */
            if (v->tap_valid && (uint32_t) (t->ms - v->tap_ms) <= MAPV_DTAP_MS
                && iabs(v->t_x0 - v->tap_x) <= MAPV_DTAP_SLOP && iabs(v->t_y0 - v->tap_y) <= MAPV_DTAP_SLOP) {
                v->tap_valid = 0;
                if (!v->follow) {
                    v->follow = 1;
                    r |= MAPV_R_REDRAW;
                }
            } else {
                v->tap_valid = 1;
                v->tap_ms = t->ms;
                v->tap_x = v->t_x0;
                v->tap_y = v->t_y0;
            }
        }
    }

    /* follow: the view centre is the player, every frame */
    if (v->follow) {
        if ((fbits(v->cx) ^ fbits(px)) | (fbits(v->cz) ^ fbits(pz)))
            r |= MAPV_R_REDRAW;
        v->cx = px;
        v->cz = pz;
    }

    /* the fade: up to full while the map is wanted, down to black while it closes */
    if (v->closing) {
        if (v->fade > 0) { v->fade--; r |= MAPV_R_REDRAW; }
    } else if (v->fade < MAPV_FADE_STEPS) {
        v->fade++;
        r |= MAPV_R_REDRAW;
    }
    return r;
}

/* sx = CX - (x - cx) * k, sy = CY + (z - cz) * k with k = pixels per unit; the vertex carries (x, z) as (x, y).
 * Row vectors: out = v * M, so the translation is the fourth row. */
void mapv_world_mtx(const MapView *v, float m[16])
{
    const float k = mapv_px_per_unit(v->zoom);
    memset(m, 0, 16 * sizeof(float));
    m[0]  = -k;
    m[5]  = k;
    m[10] = 1.0f;
    m[12] = (float) MAPV_CX + v->cx * k;
    m[13] = (float) MAPV_CY - v->cz * k;
    m[15] = 1.0f;
}

void mapv_to_panel(const MapView *v, float x, float z, float *sx, float *sy)
{
    const float k = mapv_px_per_unit(v->zoom);
    *sx = (float) MAPV_CX - (x - v->cx) * k;
    *sy = (float) MAPV_CY + (z - v->cz) * k;
}

/* Panel pixels (y down) -> clip space, the depth of guOrtho(near -200, far 200) so z = 0 lands where the classic
 * overlay's does. */
void mapv_panel_proj(float m[16])
{
    memset(m, 0, 16 * sizeof(float));
    m[0]  = 2.0f / (float) MAPV_W;
    m[5]  = -2.0f / (float) MAPV_H;
    m[10] = -2.0f / 400.0f;
    m[12] = -1.0f;
    m[13] = 1.0f;
    m[15] = 1.0f;
}

/* Round-to-nearest whole turns by adding and subtracting 1.5 * 2^23 (exact while |a / 2pi| < 2^22; the compiler
 * keeps the order without -ffast-math), then Taylor polynomials to x^13 (sin) and x^14 (cos) on [-pi, pi]. */
void mapv_sincos(float a, float *s, float *c)
{
    const float inv2pi = 0.15915494309f, twopi = 6.28318530718f, magic = 12582912.0f;
    volatile float t = a * inv2pi + magic;   /* volatile: the rounding store is the point */
    const float n = t - magic;
    const float x = a - n * twopi, x2 = x * x;
    *s = x * (1.0f + x2 * (-1.0f / 6.0f + x2 * (1.0f / 120.0f + x2 * (-1.0f / 5040.0f
            + x2 * (1.0f / 362880.0f + x2 * (-1.0f / 39916800.0f + x2 * (1.0f / 6227020800.0f)))))));
    *c = 1.0f + x2 * (-0.5f + x2 * (1.0f / 24.0f + x2 * (-1.0f / 720.0f + x2 * (1.0f / 40320.0f
            + x2 * (-1.0f / 3628800.0f + x2 * (1.0f / 479001600.0f + x2 * (-1.0f / 87178291200.0f)))))));
}

/* ---- the touch seam: the platform's input poll stores one sample a frame, the map reads it ---- */
static MapvTouch s_touch;

void turokMapTouchFeed(int down, int x, int y, uint32_t ms)
{
    s_touch.down = down ? 1 : 0;
    s_touch.x = x;
    s_touch.y = y;
    s_touch.ms = ms;
}

void turokMapTouchGet(MapvTouch *t) { *t = s_touch; }

/* The map opens when the finger lifts, so the tap that opens it never lands on a button of the open map; a touch that
 * began on the open map (its close button) does not open it again. */
static int s_aim_opens;      /* touch aiming's own tap, below */

int turokMapTapOpens(int closed)
{
    static int s_began;      /* the touch in progress: 0 = none, 1 = it began on the closed map, 2 = on the open one */
    int opens;
    if (s_aim_opens) {
        s_aim_opens = 0;
        return closed;
    }
    if (s_touch.down) {
        if (!s_began) s_began = closed ? 1 : 2;
        return 0;
    }
    opens = s_began == 1 && closed;
    s_began = 0;
    return opens;
}

/* ---- touch aiming ----
 * While the map is closed the panel is a pad: a stroke turns and tilts the view by as much as the stylus moved since the
 * last sample, so nothing jumps where it lands and nothing springs back where it lifts. The map's own corner (its close
 * button) holds the button that opens it. A touch belongs, until it lifts, to what it landed on: a stroke that crosses the
 * button aims on, and one that began on the button and leaves the spot aims from there and opens nothing. */
enum { TA_NONE, TA_DEAD, TA_MAP, TA_BUTTON, TA_AIM };
static int s_ta_owner, s_ta_x, s_ta_y, s_ta_x0, s_ta_y0;

int turokAimTouch(int down, int x, int y, int map_up, int playing, int *dx, int *dy)
{
    *dx = *dy = 0;
    if (!playing)
        s_aim_opens = 0;
    if (!down) {
        if (s_ta_owner == TA_BUTTON && playing)
            s_aim_opens = 1;
        s_ta_owner = TA_NONE;
        return 0;
    }
    if (s_ta_owner == TA_NONE) {
        s_ta_owner = map_up ? TA_MAP : !playing ? TA_DEAD : mapv_hit(x, y) == MAPV_BTN_CLOSE ? TA_BUTTON : TA_AIM;
        s_ta_x0 = x;
        s_ta_y0 = y;
    } else if (s_ta_owner == TA_BUTTON && (iabs(x - s_ta_x0) >= MAPV_TAP_SLOP || iabs(y - s_ta_y0) >= MAPV_TAP_SLOP))
        s_ta_owner = TA_AIM;
    else if (s_ta_owner == TA_AIM && playing) {
        *dx = x - s_ta_x;
        *dy = y - s_ta_y;
    }
    s_ta_x = x;
    s_ta_y = y;
    return s_ta_owner == TA_MAP;
}

int turokAimButtonHeld(void) { return s_ta_owner == TA_BUTTON; }

#if !defined(PLATFORM_3DS) && !defined(MAPV_TEST)
#include <stdio.h>
#include <stdlib.h>
#include "turok_env.h"
/* The PC host has no touch screen. TUROK_MAP_TOUCH drives the same seam from a script, so the host runs of the
 * bottom-map path (TUROK_MAP_BOTTOM=1: the state A/B, the cost counters) can pan, zoom, switch style and close:
 * "F:X,Y,D;..." sets the sample to (X, Y, down D) from render frame F on (the clock is F * 33 ms). */
void turokMapTouchScript(int frame)
{
    const char *p = turokEnv(TENV_MAP_TOUCH);
    int f, x, y, d, n;
    if (!p)
        return;
    while (sscanf(p, "%d:%d,%d,%d%n", &f, &x, &y, &d, &n) == 4) {
        if (f == frame)
            turokMapTouchFeed(d, x, y, (uint32_t) frame * 33u);
        p += n;
        while (*p == ';' || *p == ' ')
            p++;
    }
    s_touch.ms = (uint32_t) frame * 33u;
}
#elif !defined(MAPV_TEST)
void turokMapTouchScript(int frame) { (void) frame; }   /* the 3DS reads its touch screen (input_3ds.c) */
#endif

#if !defined(MAPV_TEST)
/* One line of the map's debug log (`debug 1`): boot.log on the 3DS, stderr on the PC host. */
#if defined(PLATFORM_3DS)
#include "turok_dev.h"
void turokMapLog(const char *line) { plat3dsBootLog(line); }
#else
#include <stdio.h>
void turokMapLog(const char *line) { fprintf(stderr, "%s\n", line); }
#endif
#endif
