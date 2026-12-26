/* turok_mapview.h -- the bottom-screen map's view and touch controls (port/src/common/10_mapview.inc).
 *
 * The automap on a second screen (map.c CEngineApp__DrawMapBottom) is a north-up map the player pans by
 * dragging, zooms with two buttons, re-centres with a third (follow: the view tracks the player every frame),
 * switches between two styles with a fourth (outlines on black / the same over the floors) and closes with a
 * fifth. While it is closed a tap anywhere on the dark panel opens it; with touch aiming on, one on a button does, and the
 * rest of the panel aims. This file owns that state and its arithmetic: the button layout and hit test, the touch state machine
 * (tap, drag, double tap), the zoom steps, the fade, the matrices that place the world on the panel, and a
 * sine/cosine for the markers. It calls nothing in the engine or a backend, so tools/test_mapview.sh compiles
 * it on the host and drives it directly.
 *
 * Panel space: 320 x 240 bottom-screen pixels, origin top left, y down. The map is drawn in x < MAPV_BAR_X; the
 * buttons are a column on the right. World space: the level's x and z (the map's vertices carry them as x, y).
 * The map is north-up: at a yaw of 0 the player faces the top of the panel, as the classic overlay shows it.
 *
 * Arithmetic (CLAUDE.md 9c): the per-frame functions here do integer touch logic and float adds and multiplies;
 * no float -> int conversion, no float compare, no divide, no double, no libm. The zoom is an integer step into
 * two tables. */
#ifndef TUROK_MAPVIEW_H
#define TUROK_MAPVIEW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAPV_W          320     /* the panel */
#define MAPV_H          240
#define MAPV_BAR_X      260     /* the button column starts here; the map area is 0 .. MAPV_BAR_X-1 */
#define MAPV_CX         130     /* the view centre on the panel: the middle of the map area */
#define MAPV_CY         120

#define MAPV_ZOOM_STEPS   6
#define MAPV_ZOOM_DEFAULT 3     /* 12 world units per pixel: about the classic overlay's scale */
#define MAPV_FADE_STEPS   8     /* render frames from black to full (and back) */
#define MAPV_DRAG_SLOP    4     /* a touch that moves less than this (px, each axis) is a tap */
#define MAPV_TAP_SLOP     8     /* touch aiming: a touch on the map button that moves this far is a stroke, not a tap */
#define MAPV_DTAP_MS    400     /* the second tap of a double tap lands within this ... */
#define MAPV_DTAP_SLOP   24     /* ... and this many px of the first */

enum { MAPV_BTN_CLOSE, MAPV_BTN_ZOOMIN, MAPV_BTN_ZOOMOUT, MAPV_BTN_FOLLOW, MAPV_BTN_STYLE, MAPV_BTN_COUNT };
enum { MAPV_STYLE_OUTLINE = 0, MAPV_STYLE_FLOORS = 1, MAPV_STYLE_COUNT = 2 };

/* mapv_update result bits */
#define MAPV_R_REDRAW  1u       /* the picture changed: view, fade or a button's look */
#define MAPV_R_ZOOM    2u       /* the zoom step changed (the outline width is set per zoom step) */
#define MAPV_R_STYLE   4u       /* the style changed */
#define MAPV_R_CLOSE   8u       /* the close button: the caller turns the map off */
#define MAPV_R_SAVE   16u       /* a persisted setting (zoom, style) changed */

typedef struct { int16_t x0, y0, x1, y1; } MapvRect;          /* x0 <= x < x1, y0 <= y < y1 */
typedef struct { int down, x, y; uint32_t ms; } MapvTouch;    /* one touch-screen sample (ms: any monotonic clock) */

typedef struct {
    int      open;           /* a map session is running */
    int      follow;         /* the view centre is the player's position, every frame */
    float    cx, cz;         /* the view centre, world units */
    int      zoom, style;
    int      fade;           /* 0 = black .. MAPV_FADE_STEPS = full */
    int      closing;        /* the close button was pressed: fading down */
    int      pressed;        /* the button under a touch that started on it, -1 = none (drawn lit) */
    /* the touch in progress */
    int      t_down, t_drag, t_x, t_y, t_x0, t_y0;
    /* the last tap, for a double tap */
    int      tap_valid, tap_x, tap_y;
    uint32_t tap_ms;
} MapView;

extern const MapvRect g_mapv_btn[MAPV_BTN_COUNT];

int      mapv_hit(int x, int y);                 /* the button at panel (x, y), -1 = none */
int      mapv_units_per_px(int zoom);            /* world units per panel pixel at a zoom step (clamped) */
float    mapv_px_per_unit(int zoom);             /* the inverse, from a table */
int      mapv_clamp_zoom(int zoom);
int      mapv_clamp_style(int style);

/* A new session (the map was opened): follow on, centred on the player, the persisted zoom and style, black. */
void     mapv_open(MapView *v, int zoom, int style, float px, float pz);
/* One render frame while the map is shown. `t` is this frame's touch sample; `fade_down` is 1 while the game is
 * fading the map out (the map button was pressed again); (px, pz) is the player's position. Returns MAPV_R_*. */
unsigned mapv_update(MapView *v, const MapvTouch *t, int fade_down, float px, float pz);
/* The session ended (the map is no longer shown). */
void     mapv_close(MapView *v);

/* Matrices in the native stack's layout (N64 row vectors, out[i*4+j] == M[i][j]):
 * the world -> panel modelview for the view (a vertex's x, y = the world's x, z), and the panel -> clip ortho. */
void     mapv_world_mtx(const MapView *v, float m[16]);
void     mapv_panel_proj(float m[16]);
/* World (x, z) -> panel (sx, sy) under the same view, for the markers drawn in panel space. */
void     mapv_to_panel(const MapView *v, float x, float z, float *sx, float *sy);

/* sin and cos of any angle (radians), float only: a round-to-nearest turn reduction by the 1.5 * 2^23 trick and
 * two polynomials on [-pi, pi]. Absolute error under 2e-4 for |a| < 2^20 turns: for map arrows. */
void     mapv_sincos(float a, float *s, float *c);

/* The touch seam: the platform's input poll stores this frame's sample (input_3ds.c; on the PC host the
 * TUROK_MAP_TOUCH script, turokMapTouchScript), the map reads it while it is shown. */
void     turokMapTouchFeed(int down, int x, int y, uint32_t ms);
void     turokMapTouchGet(MapvTouch *t);
int      turokMapTapOpens(int closed);           /* once a frame in play: 1 = a tap that began and ended on the closed map */
/* Touch aiming (turok.cfg touch_aim; input_3ds.c feeds it once a poll): `playing` = the game takes aim now, `map_up` = the
 * map is shown. (dx, dy) = the stylus' motion since the last sample, in panel pixels, y down. Returns 1 when the touch is
 * the map's (turokMapTouchFeed); its tap on the button comes out of turokMapTapOpens. */
int      turokAimTouch(int down, int x, int y, int map_up, int playing, int *dx, int *dy);
int      turokAimButtonHeld(void);               /* the button is under the stylus (drawn lit) */
void     turokMapTouchScript(int frame);         /* PC host: TUROK_MAP_TOUCH; the 3DS: nothing */
void     turokMapLog(const char *line);          /* one debug line: boot.log on the 3DS, stderr on the PC */

#ifdef __cplusplus
}
#endif

#endif /* TUROK_MAPVIEW_H */
