/* Host test for the bottom-screen map's view and touch controls: port/src/common/10_mapview.inc (a slice of
 * tgfx_common.c in the game), #included below as-is with -DMAPV_TEST (tools/test_mapview.sh, exit 0 = pass). It drives the module the way map.c does, one call per
 * render frame, and checks:
 *   1. the buttons: every band of the column hits its button, the map area and the column's edges hit nothing,
 *      the bands tile the column (no gap, no overlap), and every button is at least 40 x 40 px (a finger);
 *   2. zoom: the steps halve the units per pixel, px_per_unit is their exact inverse, the clamp holds at both
 *      ends (pressing past the end does not move or report a save), a zoom press reports ZOOM | SAVE;
 *   3. the view transform: mapv_world_mtx, applied as the GPU applies it (row vector * M, then the ortho),
 *      puts the view centre on the map area's centre, matches mapv_to_panel, is north-up with the classic
 *      overlay's orientation (yaw 0 faces up) and lands the panel's corners on clip -1 / +1;
 *   4. follow and pan: a session opens following, centred on the player; a touch that moves less than the slop
 *      is a tap and does not pan; a drag pans by (pixels x units per pixel) with the map under the finger and
 *      turns follow off; while off the centre stays put as the player moves; the follow button and a double
 *      tap (within the time and distance) turn it back on and re-centre; a slow second tap or a far one does not;
 *   5. the fade: up one step a frame to full while the map is wanted, down one a frame to black when the game
 *      closes it (want_open 0) or the close button is pressed (which reports CLOSE); reopening while fading out
 *      fades back up; every fade step reports REDRAW, and a still frame at full reports nothing;
 *   6. the style button flips the style and reports STYLE | SAVE; the clamps map stray values (a hand-edited
 *      turok.cfg) into range;
 *   7. mapv_sincos agrees with sinf/cosf within 2e-4 over [-50, 50] radians;
 *   8. the touch seam stores and returns one sample;
 *   9. a tap on the closed map opens it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "turok_mapview.h"
#include "../port/src/common/10_mapview.inc"   /* the module under test, the same text the game compiles */

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static MapvTouch up(uint32_t ms) { MapvTouch t = { 0, 0, 0, ms }; return t; }
static MapvTouch dn(int x, int y, uint32_t ms) { MapvTouch t = { 1, x, y, ms }; return t; }

/* the GPU's view of a world point: row vector (x, z, 0, 1) * W * P -> clip */
static void gpu(const MapView *v, float x, float z, float *cx, float *cy)
{
    float w[16], p[16], a[4], b[4];
    int j, k;
    mapv_world_mtx(v, w);
    mapv_panel_proj(p);
    for (j = 0; j < 4; j++) a[j] = x * w[0 * 4 + j] + z * w[1 * 4 + j] + 0.0f * w[2 * 4 + j] + w[3 * 4 + j];
    for (j = 0; j < 4; j++) { b[j] = 0; for (k = 0; k < 4; k++) b[j] += a[k] * p[k * 4 + j]; }
    *cx = b[0] / b[3];
    *cy = b[1] / b[3];
}

static int near(float a, float b, float e) { return fabsf(a - b) <= e; }

int main(void)
{
    MapView v;
    unsigned r;
    int i, x, y;
    float sx, sy, cx, cy;

    /* 1. buttons */
    for (i = 0; i < MAPV_BTN_COUNT; i++) {
        const MapvRect *b = &g_mapv_btn[i];
        CHECK(b->x1 - b->x0 >= 40 && b->y1 - b->y0 >= 40, "button %d is %dx%d", i, b->x1 - b->x0, b->y1 - b->y0);
        CHECK(mapv_hit((b->x0 + b->x1) / 2, (b->y0 + b->y1) / 2) == i, "button %d centre", i);
        CHECK(mapv_hit(b->x0, b->y0) == i && mapv_hit(b->x1 - 1, b->y1 - 1) == i, "button %d corners", i);
    }
    for (y = 0; y < MAPV_H; y++)
        for (x = 0; x < MAPV_W; x++) {
            int h = mapv_hit(x, y), n = 0;
            for (i = 0; i < MAPV_BTN_COUNT; i++)
                n += (x >= g_mapv_btn[i].x0 && x < g_mapv_btn[i].x1 && y >= g_mapv_btn[i].y0 && y < g_mapv_btn[i].y1);
            if (x < MAPV_BAR_X) CHECK(h == -1, "map area (%d,%d) hit %d", x, y, h);
            else CHECK(h >= 0 && n == 1, "column (%d,%d) hit %d covered %d times", x, y, h, n);
        }
    CHECK(mapv_hit(-1, 10) == -1 && mapv_hit(MAPV_W, 10) == -1 && mapv_hit(300, -1) == -1 && mapv_hit(300, MAPV_H) == -1,
          "outside the panel hits nothing");

    /* 2. zoom */
    for (i = 0; i + 1 < MAPV_ZOOM_STEPS; i++)
        CHECK(mapv_units_per_px(i) == 2 * mapv_units_per_px(i + 1), "zoom %d halves", i);
    for (i = 0; i < MAPV_ZOOM_STEPS; i++)
        CHECK(near(mapv_px_per_unit(i) * (float) mapv_units_per_px(i), 1.0f, 1e-6f), "zoom %d inverse", i);
    CHECK(mapv_clamp_zoom(-3) == 0 && mapv_clamp_zoom(99) == MAPV_ZOOM_STEPS - 1, "zoom clamp");
    mapv_open(&v, MAPV_ZOOM_STEPS - 1, 0, 0, 0);
    { MapvTouch t = dn(290, 70, 0); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.zoom == MAPV_ZOOM_STEPS - 1 && !(r & (MAPV_R_ZOOM | MAPV_R_SAVE)), "zoom in past the end");
    { MapvTouch t = up(10); mapv_update(&v, &t, 1, 0, 0); }
    { MapvTouch t = dn(290, 120, 20); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.zoom == MAPV_ZOOM_STEPS - 2 && (r & MAPV_R_ZOOM) && (r & MAPV_R_SAVE), "zoom out");
    { MapvTouch t = dn(290, 120, 40); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.zoom == MAPV_ZOOM_STEPS - 2 && !(r & MAPV_R_ZOOM), "a held button acts once");
    mapv_open(&v, 0, 0, 0, 0);
    { MapvTouch t = dn(290, 120, 0); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.zoom == 0 && !(r & MAPV_R_SAVE), "zoom out past the end");

    /* 3. the view transform */
    for (i = 0; i < MAPV_ZOOM_STEPS; i++) {
        mapv_open(&v, i, 0, 1234.0f, -5678.0f);
        mapv_to_panel(&v, 1234.0f, -5678.0f, &sx, &sy);
        CHECK(near(sx, MAPV_CX, 1e-3f) && near(sy, MAPV_CY, 1e-3f), "zoom %d: centre at (%g,%g)", i, sx, sy);
        gpu(&v, 1234.0f + 100.0f, -5678.0f + 300.0f, &cx, &cy);
        mapv_to_panel(&v, 1234.0f + 100.0f, -5678.0f + 300.0f, &sx, &sy);
        CHECK(near(cx, sx / 160.0f - 1.0f, 1e-4f) && near(cy, 1.0f - sy / 120.0f, 1e-4f),
              "zoom %d: GPU (%g,%g) vs panel (%g,%g)", i, cx, cy, sx, sy);
        /* yaw 0 faces world -z (the classic arrow tip is pos - (40 sin, 40 cos)): it must point up the panel */
        mapv_to_panel(&v, 1234.0f, -5678.0f - 100.0f, &sx, &sy);
        CHECK(sy < MAPV_CY && near(sx, MAPV_CX, 1e-3f), "zoom %d: yaw 0 faces up", i);
        /* and the classic overlay at yaw 0 (rotate 180, ortho y up) puts world +x on the panel's left */
        mapv_to_panel(&v, 1234.0f + 100.0f, -5678.0f, &sx, &sy);
        CHECK(sx < MAPV_CX, "zoom %d: +x is left", i);
        CHECK(near(MAPV_CX - sx, 100.0f * mapv_px_per_unit(i), 1e-3f), "zoom %d: scale", i);
    }
    {   /* the panel's corners are clip's corners */
        float p[16], c[2];
        int k;
        const float pts[4][2] = { { 0, 0 }, { MAPV_W, 0 }, { 0, MAPV_H }, { MAPV_W, MAPV_H } };
        const float want[4][2] = { { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, -1 } };
        mapv_panel_proj(p);
        for (k = 0; k < 4; k++) {
            c[0] = pts[k][0] * p[0] + pts[k][1] * p[4] + p[12];
            c[1] = pts[k][0] * p[1] + pts[k][1] * p[5] + p[13];
            CHECK(near(c[0], want[k][0], 1e-6f) && near(c[1], want[k][1], 1e-6f), "corner %d -> (%g,%g)", k, c[0], c[1]);
        }
        CHECK(near(0.0f * p[10] + p[14], 0.0f, 1e-6f), "z 0 -> clip 0 (the classic overlay's depth)");
    }

    /* 4. follow and pan */
    mapv_open(&v, 3, 0, 500.0f, 700.0f);
    CHECK(v.follow == 1 && v.cx == 500.0f && v.cz == 700.0f && v.fade == 0 && v.pressed == -1, "open state");
    { MapvTouch t = dn(100, 100, 0); mapv_update(&v, &t, 1, 510.0f, 700.0f); }
    CHECK(v.follow && v.cx == 510.0f, "follow tracks the player");
    { MapvTouch t = dn(102, 103, 10); r = mapv_update(&v, &t, 1, 510.0f, 700.0f); }
    CHECK(v.follow && v.cx == 510.0f && v.cz == 700.0f, "inside the slop: no pan");
    { MapvTouch t = dn(110, 90, 20); r = mapv_update(&v, &t, 1, 520.0f, 700.0f); }
    /* moved +10, -10 from the press: the world point under the finger moves with it */
    CHECK(!v.follow && (r & MAPV_R_REDRAW), "a drag turns follow off");
    CHECK(v.cx == 510.0f + 10.0f * 12.0f && v.cz == 700.0f + 10.0f * 12.0f, "pan by px x upp: (%g,%g)", v.cx, v.cz);
    {   /* the map moves with the finger: the world point that was under (100,100) is now under (110,90) */
        float wx, wz, ax, ay;
        wx = 510.0f - (100.0f - MAPV_CX) * 12.0f;   /* inverse of sx = CX - (x - cx) / 12 */
        wz = 700.0f + (100.0f - MAPV_CY) * 12.0f;
        mapv_to_panel(&v, wx, wz, &ax, &ay);
        CHECK(near(ax, 110.0f, 1e-3f) && near(ay, 90.0f, 1e-3f), "the map follows the finger (%g,%g)", ax, ay);
    }
    { MapvTouch t = dn(115, 90, 30); mapv_update(&v, &t, 1, 530.0f, 700.0f); }
    CHECK(v.cx == 510.0f + 15.0f * 12.0f, "drag continues per frame");
    { MapvTouch t = up(40); r = mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    CHECK(!v.follow && v.cx == 690.0f && !v.tap_valid, "a drag's release is not a tap, the centre stays");
    /* the follow button */
    { MapvTouch t = dn(290, 165, 50); r = mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    CHECK(v.follow && v.cx == 540.0f && v.cz == 760.0f && v.pressed == MAPV_BTN_FOLLOW, "follow button");
    { MapvTouch t = up(60); r = mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    CHECK(v.pressed == -1 && (r & MAPV_R_REDRAW), "release lights the button off");
    /* double tap */
    { MapvTouch t = dn(50, 50, 100); mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    { MapvTouch t = dn(80, 50, 110); mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    { MapvTouch t = up(120); mapv_update(&v, &t, 1, 540.0f, 760.0f); }
    CHECK(!v.follow, "drag off follow again");
    { MapvTouch t = dn(60, 60, 200); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    { MapvTouch t = up(230); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    CHECK(!v.follow && v.tap_valid, "one tap does not follow");
    { MapvTouch t = dn(70, 62, 230 + MAPV_DTAP_MS + 1); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    { MapvTouch t = up(230 + MAPV_DTAP_MS + 20); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    CHECK(!v.follow, "a slow second tap does not follow");
    { MapvTouch t = dn(70 + MAPV_DTAP_SLOP + 5, 62, 700); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    { MapvTouch t = up(710); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    CHECK(!v.follow, "a far second tap does not follow");
    { MapvTouch t = dn(100, 64, 800); mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    { MapvTouch t = up(810); r = mapv_update(&v, &t, 1, 600.0f, 800.0f); }
    CHECK(v.follow && v.cx == 600.0f && v.cz == 800.0f && (r & MAPV_R_REDRAW), "double tap follows and re-centres");

    /* 5. the fade */
    mapv_open(&v, 3, 0, 0, 0);
    for (i = 1; i <= MAPV_FADE_STEPS; i++) {
        MapvTouch t = up((uint32_t) i);
        r = mapv_update(&v, &t, 1, 0, 0);
        CHECK(v.fade == i && (r & MAPV_R_REDRAW), "fade up %d", i);
    }
    { MapvTouch t = up(100); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.fade == MAPV_FADE_STEPS && r == 0, "a still frame at full reports nothing (r=%u)", r);
    { MapvTouch t = up(101); r = mapv_update(&v, &t, 0, 0, 0); }
    CHECK(v.fade == MAPV_FADE_STEPS - 1 && v.closing, "the game closing the map fades down");
    { MapvTouch t = up(102); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.fade == MAPV_FADE_STEPS && !v.closing, "reopened while fading out fades back up");
    { MapvTouch t = dn(290, 20, 103); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK((r & MAPV_R_CLOSE) && v.closing && v.fade == MAPV_FADE_STEPS - 1, "the close button");
    for (i = 0; i < MAPV_FADE_STEPS + 3; i++) {
        MapvTouch t = (i < 2) ? dn(290, 20, 104 + (uint32_t) i) : up(104 + (uint32_t) i);
        r = mapv_update(&v, &t, 0, 0, 0);   /* the caller turned MapToggle off */
        CHECK(!(r & MAPV_R_CLOSE), "close reported once");
    }
    CHECK(v.fade == 0 && v.closing, "faded to black");
    { MapvTouch t = dn(100, 100, 200); r = mapv_update(&v, &t, 0, 0, 0); }
    { MapvTouch t = dn(150, 150, 210); r = mapv_update(&v, &t, 0, 5, 5); }
    CHECK(v.cx == 5.0f && v.follow, "no pan while closing");
    mapv_close(&v);
    CHECK(!v.open && !v.closing, "session closed");

    /* 6. style */
    mapv_open(&v, 3, MAPV_STYLE_OUTLINE, 0, 0);
    { MapvTouch t = dn(290, 215, 0); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.style == MAPV_STYLE_FLOORS && (r & MAPV_R_STYLE) && (r & MAPV_R_SAVE), "style button");
    { MapvTouch t = up(5); mapv_update(&v, &t, 1, 0, 0); }
    { MapvTouch t = dn(300, 230, 10); r = mapv_update(&v, &t, 1, 0, 0); }
    CHECK(v.style == MAPV_STYLE_OUTLINE, "style back");
    CHECK(mapv_clamp_style(7) == MAPV_STYLE_OUTLINE && mapv_clamp_style(1) == MAPV_STYLE_FLOORS, "style clamp");
    mapv_open(&v, 42, 9, 0, 0);
    CHECK(v.zoom == MAPV_ZOOM_STEPS - 1 && v.style == MAPV_STYLE_OUTLINE, "open clamps a hand-edited cfg");

    /* 7. sincos */
    {
        float a, s, c, worst = 0;
        for (a = -50.0f; a <= 50.0f; a += 0.001f) {
            mapv_sincos(a, &s, &c);
            if (fabsf(s - sinf(a)) > worst) worst = fabsf(s - sinf(a));
            if (fabsf(c - cosf(a)) > worst) worst = fabsf(c - cosf(a));
        }
        CHECK(worst < 2e-4f, "sincos worst error %g", worst);
    }

    /* 8. the touch seam */
    {
        MapvTouch t;
        turokMapTouchFeed(1, 12, 34, 56);
        turokMapTouchGet(&t);
        CHECK(t.down == 1 && t.x == 12 && t.y == 34 && t.ms == 56, "touch seam");
        turokMapTouchFeed(0, 0, 0, 60);
    }

    /* 9. a tap opens the closed map: when the finger lifts, once, and never the touch that closed it */
    {
        CHECK(!turokMapTapOpens(1), "no touch opens nothing");
        turokMapTouchFeed(1, 300, 10, 70);
        CHECK(!turokMapTapOpens(1) && !turokMapTapOpens(1), "a finger that is down has not tapped yet");
        turokMapTouchFeed(0, 0, 0, 80);
        CHECK(turokMapTapOpens(1), "the lift opens the map");
        CHECK(!turokMapTapOpens(1), "one tap opens it once");
        turokMapTouchFeed(1, 300, 10, 90);
        CHECK(!turokMapTapOpens(0), "a touch on the open map");
        CHECK(!turokMapTapOpens(1), "the close button turned the map off under the finger");
        turokMapTouchFeed(0, 0, 0, 100);
        CHECK(!turokMapTapOpens(1), "lifting off the close button does not open it again");
        turokMapTouchFeed(1, 10, 10, 110); turokMapTapOpens(1); turokMapTouchFeed(0, 0, 0, 120);
        CHECK(!turokMapTapOpens(0), "opened by the button meanwhile: nothing to open");
    }

    /* 10. touch aiming: strokes aim, only a still tap on the button opens the map */
    {
        int dx, dy;
#define AIM(d, x, y, map, play) turokAimTouch(d, x, y, map, play, &dx, &dy)
        CHECK(!AIM(1, 100, 100, 0, 1) && !dx && !dy, "no jump where the stylus lands");
        CHECK(!AIM(1, 103, 98, 0, 1) && dx == 3 && dy == -2, "the first pixel aims: no dead zone (%d,%d)", dx, dy);
        AIM(1, 290, 20, 0, 1);
        CHECK(dx == 187 && dy == -78 && !turokAimButtonHeld(), "a stroke over the button aims on");
        AIM(0, 0, 0, 0, 1);
        CHECK(!dx && !dy && !turokMapTapOpens(1), "it lifts on the button and opens nothing");
        AIM(1, 40, 200, 0, 1);
        CHECK(!dx && !dy, "the next stroke starts where it lands");
        AIM(0, 0, 0, 0, 1);
        CHECK(!turokMapTapOpens(1), "a tap on the pad opens nothing");

        AIM(1, 290, 20, 0, 1);
        CHECK(turokAimButtonHeld(), "the button lights");
        AIM(1, 290 + MAPV_TAP_SLOP - 1, 20, 0, 1);
        CHECK(!dx && turokAimButtonHeld(), "a finger rolls a little");
        AIM(0, 0, 0, 0, 1);
        CHECK(turokMapTapOpens(1) && !turokMapTapOpens(1), "a tap on the button opens the map, once");

        AIM(1, 290, 20, 0, 1);
        AIM(1, 290 - MAPV_TAP_SLOP, 20, 0, 1);
        CHECK(!dx && !turokAimButtonHeld(), "a stroke that began on the button: no jump");
        AIM(1, 270, 25, 0, 1);
        CHECK(dx == -(20 - MAPV_TAP_SLOP) && dy == 5, "and it aims");
        AIM(1, 290, 20, 0, 1); AIM(0, 0, 0, 0, 1);
        CHECK(!turokMapTapOpens(1), "back on the button it still opens nothing");

        CHECK(AIM(1, 100, 100, 1, 1) && AIM(1, 120, 100, 1, 1) && !dx, "the open map has its touches: they pan");
        CHECK(AIM(1, 140, 100, 0, 1) && !dx, "the map closed under the stylus: this stroke does not aim");
        AIM(0, 0, 0, 0, 1);
        AIM(1, 100, 100, 0, 1);
        CHECK(!AIM(1, 110, 100, 1, 1) && dx == 10, "the map opened by the button under a stroke: it aims on, no pan");
        AIM(0, 0, 0, 1, 1);

        AIM(1, 100, 100, 0, 1);
        AIM(1, 150, 100, 0, 0);
        CHECK(!dx, "no aiming in a menu");
        AIM(1, 155, 100, 0, 1);
        CHECK(dx == 5, "and no jump back into the game (%d)", dx);
        AIM(0, 0, 0, 0, 1);
        AIM(1, 290, 20, 0, 0); AIM(0, 0, 0, 0, 1);
        CHECK(!turokMapTapOpens(1), "a touch that began in a menu opens nothing");
        AIM(1, 290, 20, 0, 1); AIM(0, 0, 0, 0, 1); AIM(0, 0, 0, 0, 0);
        CHECK(!turokMapTapOpens(1), "a tap is forgotten when the level is left");
        CHECK(AIM(1, 100, 100, 1, 0), "the map pans in the pause menu");
        AIM(0, 0, 0, 1, 0);
#undef AIM
    }

    if (fails) { printf("test_mapview: FAIL (%d)\n", fails); return 1; }
    printf("test_mapview: PASS\n");
    return 0;
}
