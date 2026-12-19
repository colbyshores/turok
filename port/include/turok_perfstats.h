/* turok_perfstats.h -- the statistics behind the frame readout (OPTIONS > DISPLAY "frame stats", turok.cfg
 * `perf_readout`). Integer only, so the per-present feed costs a few adds and compares: no floating point,
 * no divide. Divides happen only when a half-second window closes (twice a second) and when a line is
 * formatted. turok_gfx.c feeds it once per present; tools/test_perfstats.c tests it on the host.
 *
 * One sample per present:
 *   interval  clock ticks from the previous frame start to this one (a frame starts when the renderer's
 *             wait for the display and the GPU returns, so the interval is the frame's time on screen)
 *   wait      ticks the main thread spent blocked inside that interval (the renderer's frame-begin wait for
 *             VBlank and the previous GPU frame, the 30 fps cap, a present-rate sleep)
 *   gpu       ticks from the frame's GPU submission to the GPU queue's completion, or TPERF_NONE
 * CPU time is interval - wait: everything the main thread did in the frame (logic, scene build, command
 * recording, the submission). GPU time is the span citro3d's C3D_GetDrawingTime reports.
 */
#ifndef TUROK_PERFSTATS_H
#define TUROK_PERFSTATS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TPERF_NONE        0xFFFFFFFFu   /* no GPU sample for this frame */
#define TPERF_WINDOWS     20            /* half-second windows kept: the last 10 s */
#define TPERF_WORST_WINS  8             /* the readout's worst frame covers the last 4 s */
#define TPERF_LINE        28            /* one readout line, NUL included */

/* A frame counts as "over 33.3 ms" above 35 ms. A 30 fps frame on the 3DS top screen (59.83 Hz) lasts two
 * refreshes, 33.43 ms, so a 33.3 ms threshold would count every frame at a steady 30; 35 ms passes those
 * and catches a frame that took a third refresh (50.1 ms) or any frame past 35 ms on an unsynced display. */
#define TPERF_SLOW_US     35000u

typedef struct {
    uint32_t ticks, frames, cpu, gpu, gpu_frames, max, slow;
} TPerfWin;

typedef struct {
    uint32_t tps;          /* clock ticks per second */
    uint32_t win_ticks;    /* window length: half a second */
    uint32_t slow_ticks;   /* TPERF_SLOW_US in ticks */
    TPerfWin cur;          /* the window being filled */
    TPerfWin ring[TPERF_WINDOWS];
    uint32_t nwin;         /* closed windows in the ring (at most TPERF_WINDOWS) */
    uint32_t head;         /* the ring slot the next closed window goes to */
} TPerfStats;

/* An aggregate over the last n closed windows. Times are in tenths of a millisecond, fps in tenths. */
typedef struct {
    uint32_t fps10, worst10, cpu10, gpu10;   /* gpu10 = TPERF_NONE: no frame in the span had a GPU sample */
    uint32_t slow, frames, span10;           /* span10: seconds x 10 the aggregate covers */
} TPerfView;

static inline void tperf_init(TPerfStats *s, uint32_t tps)
{
    memset(s, 0, sizeof *s);
    s->tps = tps;
    s->win_ticks = tps / 2u;
    s->slow_ticks = (uint32_t) (((uint64_t) tps * TPERF_SLOW_US) / 1000000u);
}

/* Add one present. Returns 1 when the sample closed a window (a new view is ready), else 0. */
static inline int tperf_feed(TPerfStats *s, uint32_t interval, uint32_t wait, uint32_t gpu)
{
    TPerfWin *w = &s->cur;
    w->ticks += interval;
    w->frames++;
    w->cpu += (interval > wait) ? interval - wait : 0u;
    if (gpu != TPERF_NONE) { w->gpu += gpu; w->gpu_frames++; }
    if (interval > w->max) w->max = interval;
    if (interval > s->slow_ticks) w->slow++;
    if (w->ticks < s->win_ticks) return 0;
    s->ring[s->head] = *w;
    s->head = (s->head + 1u < TPERF_WINDOWS) ? s->head + 1u : 0u;
    if (s->nwin < TPERF_WINDOWS) s->nwin++;
    memset(w, 0, sizeof *w);
    return 1;
}

/* round(num / den), den > 0 */
static inline uint32_t tperf_div(uint64_t num, uint64_t den) { return (uint32_t) ((num + den / 2u) / den); }

/* Aggregate the last n closed windows (n is clamped to what the ring holds). */
static inline void tperf_view(const TPerfStats *s, uint32_t n, TPerfView *v)
{
    uint64_t ticks = 0, cpu = 0, gpu = 0;
    uint32_t frames = 0, gframes = 0, max = 0, slow = 0, i, k;
    if (n > s->nwin) n = s->nwin;
    for (i = 0, k = s->head; i < n; i++) {
        const TPerfWin *w;
        k = k ? k - 1u : TPERF_WINDOWS - 1u;
        w = &s->ring[k];
        ticks += w->ticks; cpu += w->cpu; gpu += w->gpu;
        frames += w->frames; gframes += w->gpu_frames; slow += w->slow;
        if (w->max > max) max = w->max;
    }
    memset(v, 0, sizeof *v);
    v->gpu10 = TPERF_NONE;
    v->frames = frames;
    v->slow = slow;
    if (!frames || !ticks || !s->tps) return;
    v->fps10   = tperf_div((uint64_t) frames * 10u * s->tps, ticks);
    v->worst10 = tperf_div((uint64_t) max * 10000u, s->tps);
    v->cpu10   = tperf_div(cpu * 10000u, (uint64_t) s->tps * frames);
    if (gframes) v->gpu10 = tperf_div(gpu * 10000u, (uint64_t) s->tps * gframes);
    v->span10  = tperf_div(ticks * 10u, s->tps);
}

/* "12.3" from tenths; values past 9999.9 print as 9999. */
static inline void tperf_tenths(char *out, size_t n, uint32_t t)
{
    if (t > 99999u) snprintf(out, n, "9999");
    else snprintf(out, n, "%u.%u", (unsigned) (t / 10u), (unsigned) (t % 10u));
}

/* The three readout lines: the last half second (fps, cpu, gpu), the worst frame of the last
 * TPERF_WORST_WINS windows, and the frames over 33.3 ms in the last 10 s. The small HUD font has a-z, 0-9,
 * space and . : / - + = and no '>' or '%'. */
static inline void tperf_lines(const TPerfStats *s, char out[3][TPERF_LINE])
{
    TPerfView last, worst, ten;
    char a[8], b[8];
    tperf_view(s, 1, &last);
    tperf_view(s, TPERF_WORST_WINS, &worst);
    tperf_view(s, TPERF_WINDOWS, &ten);
    tperf_tenths(a, sizeof a, last.fps10);
    tperf_tenths(b, sizeof b, worst.worst10);
    snprintf(out[0], TPERF_LINE, "fps %s worst %s", a, b);
    tperf_tenths(a, sizeof a, last.cpu10);
    if (last.gpu10 == TPERF_NONE) snprintf(b, sizeof b, "--");
    else tperf_tenths(b, sizeof b, last.gpu10);
    snprintf(out[1], TPERF_LINE, "cpu %s gpu %s", a, b);
    snprintf(out[2], TPERF_LINE, "over 33ms %u in %us", (unsigned) ten.slow, (unsigned) ((ten.span10 + 5u) / 10u));
}

/* The numeric part of a log line over the last n windows:
 * "fps=29.8 worst=41.2 cpu=21.3 gpu=18.0 over33=3 frames=298 span=10.0". */
static inline void tperf_logfields(const TPerfStats *s, uint32_t n, char *out, size_t len)
{
    TPerfView v;
    char f[8], w[8], c[8], g[8], sp[8];
    tperf_view(s, n, &v);
    tperf_tenths(f, sizeof f, v.fps10);
    tperf_tenths(w, sizeof w, v.worst10);
    tperf_tenths(c, sizeof c, v.cpu10);
    if (v.gpu10 == TPERF_NONE) snprintf(g, sizeof g, "-");
    else tperf_tenths(g, sizeof g, v.gpu10);
    tperf_tenths(sp, sizeof sp, v.span10);
    snprintf(out, len, "fps=%s worst=%s cpu=%s gpu=%s over33=%u frames=%u span=%s",
             f, w, c, g, (unsigned) v.slow, (unsigned) v.frames, sp);
}

#endif /* TUROK_PERFSTATS_H */
