/* Host test for the frame readout's statistics, port/include/turok_perfstats.h (what turok_gfx.c feeds once
 * per present). Run: tools/test_perfstats.sh (exit 0 = pass). Checks, on the 3DS clock (SYSCLOCK_ARM11 / 16)
 * and on the PC clock (microseconds):
 *   1. a steady 30 fps on the 59.83 Hz top screen (33.43 ms frames) reads ~29.9 fps, the fed cpu and gpu
 *      times, worst 33.4, and no frame over 33.3 ms (the threshold is 35 ms for exactly this case);
 *   2. one 50 ms frame shows as worst for the 4 s the readout covers, then drops out, and counts once in
 *      "over 33ms" for 10 s, then drops out;
 *   3. a window closes every half second (two text updates a second);
 *   4. no GPU sample prints "gpu --"; wait longer than the interval gives cpu 0, never a wrap;
 *   5. a 10 s frame (a level load) neither overflows nor breaks the averages after it;
 *   6. every readout line fits the corner (<= 20 glyphs at 60 fps on the 3DS) and uses only glyphs the
 *      small HUD font has; the log fields read back as fed;
 *   7. the in-place tiler the readout texture uses (tgfx_pica_tile.h c3d_tile_rgba8_exact) writes exactly what
 *      the general c3d_tile_rgba8 writes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "turok_perfstats.h"
#include "tgfx_pica_tile.h"

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { s_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define TPS_3DS 16756991u
#define TPS_PC  1000000u

static uint32_t ms_ticks(uint32_t tps, double ms) { return (uint32_t) (ms * tps / 1000.0 + 0.5); }

/* feed n frames; returns the number of windows closed */
static int feed(TPerfStats *s, int n, double frame_ms, double cpu_ms, double gpu_ms)
{
    int i, closed = 0;
    uint32_t iv = ms_ticks(s->tps, frame_ms), wt = ms_ticks(s->tps, frame_ms - cpu_ms);
    uint32_t g = gpu_ms < 0 ? TPERF_NONE : ms_ticks(s->tps, gpu_ms);
    for (i = 0; i < n; i++) closed += tperf_feed(s, iv, wt, g);
    return closed;
}

static int small_font_ok(const char *l)
{
    for (; *l; l++)
        if (!((*l >= 'a' && *l <= 'z') || (*l >= '0' && *l <= '9') || strchr(" .:/-+=", *l))) return 0;
    return 1;
}

static int near(uint32_t got, uint32_t want, uint32_t tol) { return got + tol >= want && got <= want + tol; }

static void steady(uint32_t tps, const char *clock)
{
    TPerfStats s;
    TPerfView v;
    char lines[3][TPERF_LINE], logl[160];
    int closed, i;
    const double frame = 2000.0 / 59.8261;          /* two refreshes of the 3DS top screen */

    tperf_init(&s, tps);
    closed = feed(&s, 600, frame, 21.3, 15.0);       /* 20.06 s */
    CHECK(closed == 40, "%s: 20 s closed %d windows, want 40", clock, closed);
    tperf_view(&s, 1, &v);
    CHECK(near(v.fps10, 299, 1), "%s: fps10 %u", clock, v.fps10);
    CHECK(near(v.cpu10, 213, 1), "%s: cpu10 %u", clock, v.cpu10);
    CHECK(near(v.gpu10, 150, 1), "%s: gpu10 %u", clock, v.gpu10);
    tperf_view(&s, TPERF_WINDOWS, &v);
    CHECK(v.slow == 0, "%s: a steady 30 fps counted %u frames over 33.3 ms", clock, v.slow);
    CHECK(near(v.worst10, 334, 1), "%s: worst10 %u", clock, v.worst10);
    CHECK(near(v.span10, 100, 1), "%s: span10 %u", clock, v.span10);

    /* one 50 ms frame (a third refresh) */
    tperf_feed(&s, ms_ticks(tps, 50.15), ms_ticks(tps, 50.15 - 21.3), ms_ticks(tps, 15.0));
    feed(&s, 15, frame, 21.3, 15.0);                 /* close the window it is in */
    tperf_lines(&s, lines);
    CHECK(strstr(lines[0], "worst 50.") != NULL, "%s: worst line '%s'", clock, lines[0]);
    CHECK(strcmp(lines[2], "over 33ms 1 in 10s") == 0, "%s: over line '%s'", clock, lines[2]);
    for (i = 0; i < TPERF_WORST_WINS + 1; i++) feed(&s, 15, frame, 21.3, 15.0);   /* past 4 s */
    tperf_lines(&s, lines);
    CHECK(strstr(lines[0], "worst 33.4") != NULL, "%s: after 4 s the worst line is '%s'", clock, lines[0]);
    CHECK(strcmp(lines[2], "over 33ms 1 in 10s") == 0, "%s: the slow frame left before 10 s: '%s'", clock, lines[2]);
    for (i = 0; i < TPERF_WINDOWS; i++) feed(&s, 15, frame, 21.3, 15.0);           /* past 10 s */
    tperf_lines(&s, lines);
    CHECK(strcmp(lines[2], "over 33ms 0 in 10s") == 0, "%s: after 10 s: '%s'", clock, lines[2]);
    CHECK(strcmp(lines[1], "cpu 21.3 gpu 15.0") == 0, "%s: cpu line '%s'", clock, lines[1]);
    for (i = 0; i < 3; i++) {
        CHECK(strlen(lines[i]) <= 20, "%s: line %d is %zu glyphs: '%s'", clock, i, strlen(lines[i]), lines[i]);
        CHECK(small_font_ok(lines[i]), "%s: line %d has a glyph the small font lacks: '%s'", clock, i, lines[i]);
    }
    tperf_logfields(&s, 10, logl, sizeof logl);
    CHECK(strstr(logl, "fps=29.9 ") && strstr(logl, "cpu=21.3 ") && strstr(logl, "gpu=15.0 ") &&
          strstr(logl, "over33=0 ") && strstr(logl, "span=5.0"), "%s: log fields '%s'", clock, logl);
}

int main(void)
{
    TPerfStats s;
    TPerfView v;
    char lines[3][TPERF_LINE];
    int i;

    steady(TPS_3DS, "3ds");
    steady(TPS_PC, "pc");

    /* 3: two windows a second at 60 fps */
    tperf_init(&s, TPS_3DS);
    CHECK(feed(&s, 600, 1000.0 / 59.8261, 9.0, 7.0) == 20, "60 fps: 10 s should close 20 windows");
    tperf_lines(&s, lines);
    CHECK(strcmp(lines[0], "fps 59.8 worst 16.7") == 0, "60 fps line 0 '%s'", lines[0]);

    /* 4: no GPU sample; wait longer than the interval */
    tperf_init(&s, TPS_PC);
    for (i = 0; i < 40; i++) tperf_feed(&s, 16667, 20000, TPERF_NONE);
    tperf_view(&s, 1, &v);
    CHECK(v.gpu10 == TPERF_NONE && v.cpu10 == 0, "no gpu/over-wait: gpu10 %u cpu10 %u", v.gpu10, v.cpu10);
    tperf_lines(&s, lines);
    CHECK(strcmp(lines[1], "cpu 0.0 gpu --") == 0, "no gpu line '%s'", lines[1]);

    /* 5: a 10 s frame on each clock */
    tperf_init(&s, TPS_3DS);
    feed(&s, 60, 33.43, 20.0, 12.0);
    tperf_feed(&s, ms_ticks(TPS_3DS, 10000.0), ms_ticks(TPS_3DS, 100.0), ms_ticks(TPS_3DS, 5.0));
    tperf_view(&s, 1, &v);
    CHECK(near(v.worst10, 100000, 1), "10 s frame: worst10 %u", v.worst10);
    tperf_lines(&s, lines);
    CHECK(strstr(lines[0], "worst 9999") != NULL, "10 s frame clamps to 9999: '%s'", lines[0]);
    feed(&s, 600, 33.43, 20.0, 12.0);
    tperf_view(&s, 1, &v);
    CHECK(near(v.fps10, 299, 1) && near(v.cpu10, 200, 1) && near(v.gpu10, 120, 1),
          "after a 10 s frame: fps10 %u cpu10 %u gpu10 %u", v.fps10, v.cpu10, v.gpu10);

    /* an empty ring reads as zeros, not a divide by zero */
    tperf_init(&s, TPS_3DS);
    tperf_view(&s, TPERF_WINDOWS, &v);
    CHECK(v.frames == 0 && v.fps10 == 0 && v.gpu10 == TPERF_NONE, "empty view");

    /* 7: the readout texture's in-place tiling (c3d_tile_rgba8_exact) matches the general tiler */
    {
        static uint32_t src[256 * 32], a[256 * 32], b[256 * 32];
        static const uint32_t dims[3][2] = { { 256, 32 }, { 8, 8 }, { 64, 16 } };
        int d;
        for (i = 0; i < 256 * 32; i++) src[i] = (uint32_t) i * 2654435761u;
        for (d = 0; d < 3; d++) {
            const uint32_t w = dims[d][0], h = dims[d][1];
            memset(a, 0, sizeof a); memset(b, 0, sizeof b);
            c3d_tile_rgba8(src, a, w, h, w, h);
            c3d_tile_rgba8_exact(src, b, w, h);
            CHECK(memcmp(a, b, w * h * 4) == 0, "exact tiler differs at %ux%u", w, h);
        }
    }

    if (s_fail) { printf("test_perfstats: FAIL (%d)\n", s_fail); return 1; }
    printf("test_perfstats: PASS\n");
    return 0;
}
