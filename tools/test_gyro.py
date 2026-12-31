#!/usr/bin/env python3
"""Gyro aiming (port/include/turok_gyro.h, the REAL header): the view turns as far as the console and the same way, however far
back it leans; a console lying still turns nothing, though its sensor reads a degree a second, or 3.7; and that reading is never
learned from a turn, a slow one included. Exit 0 and "test_gyro: PASS" when clean."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
PROG = r"""
#include <stdio.h>
#include <math.h>
#include "turok_gyro.h"
static int bad; static void ok(int c, const char *w, float v) { printf("%-86s %s (%.2f)\n", w, c ? "ok" : "FAIL", v); bad |= !c; }
static TurokGyro g; static float R, U;
static const float off[3] = { 0.9f, -1.1f, 1.0f };                 /* what a New 3DS reads at rest */
/* `secs` at 30 polls a second, leaning back by `lean` degrees from upright, turning at r (right) and u (up) degrees a second */
static void run(float secs, float lean, float r, float u) {
    const float c = cosf(lean * 0.0174533f), s = sinf(lean * 0.0174533f);
    const float a[3] = { 0, -512 * s, -512 * c }, w[3] = { -u + off[0], -r * s + off[1], -r * c + off[2] }; int i;
    for (i = 0; i < (int) (secs * 30 + .5f); i++) { float x, y; turokGyroTurn(&g, w, a, 1 / 30.0f, 1, &x, &y); R += x; U += y; } }
/* An Old 3DS lying still, measured 2026-12-30 over 900 polls: 3.7 degrees a second off on the tilt axis, never more than 0.13 from
 * that. Turning at r and u with a hand's tremor of `shake` degrees a second round it, 9 a second. */
static const float far[3] = { -3.698f, -0.458f, 0.569f };
static void run_far(float secs, float r, float u, float shake, int aiming) {
    const float a[3] = { 0, 0, -512 }; int i;
    for (i = 0; i < (int) (secs * 60 + .5f); i++) { const float n = .02f * ((i * 7919) % 13 - 6), t = shake * sinf(i * (6.2831853f * 9 / 60));
        const float w[3] = { -u + t + n + far[0], .6f * t - n + far[1], -r + .8f * t + n + far[2] }; float x, y;
        turokGyroTurn(&g, w, a, 1 / 60.0f, aiming, &x, &y); R += x; U += y; } }
static void fresh(void) { const TurokGyro none = { { 0 } }; g = none; R = U = 0; }
static void far_offset(void) { int d, i;
    fresh(); run_far(GYRO_LAID_DOWN_SECS + .1f, 0, 0, 0, 1); R = U = 0; run_far(60, 0, 0, 0, 1);
    ok(R == 0 && U == 0, "a sensor 3.7 off, laid down in play: no drift in a minute", U);
    fresh(); run_far(3, 0, 0, 2, 0); R = U = 0; run_far(30, 0, 0, 2, 1);
    ok(fabsf(R) < 1 && fabsf(U) < 1, "  held in the hands, from a menu into play: no drift in half a minute", U);
    for (d = 3; d <= 15; d += 2) { const float want = (d - GYRO_NOISE) * 10;
        fresh(); run_far(3, 0, 0, 0, 0); R = U = 0; run_far(10, d, 0, 1, 1); ok(fabsf(R - want) < .1f * want + .5f && fabsf(g.rest[2] - far[2]) < .5f, "  ten seconds of slow aiming, 3 to 15 a second: all there, not learned", R);
        U = 0; run_far(10, 0, d, 1, 1); ok(fabsf(U - want) < .1f * want + .5f && fabsf(g.rest[0] - far[0]) < .5f, "  and tilting", U); }
    { float worst = 0; int s, dir;                /* the menu closes while the console is slowly raised or lowered */
      for (d = 2; d <= 12; d += 2) for (dir = -1; dir <= 1; dir += 2) for (s = 1; s <= 6; s++) {
          fresh(); run_far(4, 0, 0, 1.5f, 0); run_far(s, 0, d * dir, 1, 0); R = U = 0; run_far(30, 0, 0, 1.5f, 1);
          worst = fmaxf(worst, fmaxf(fabsf(U), fabsf(R))); }
      ok(worst < 3, "a swing of 2 to 12 a second for 1 to 6 s as a menu closes: no drift in half a minute", worst); }
    fresh(); run_far(1.5f, 0, 5, 1, 0); ok(!g.learned, "  with nothing learned yet, a second and a half of it teaches nothing", g.rest[0]);
    fresh(); run_far(5, 0, 4, .5f, 0); run_far(GYRO_LAID_DOWN_SECS * 2 + .1f, 0, 0, 0, 1); ok(fabsf(g.rest[0] - far[0]) < .1f, "learned wrong from swinging only: laid down, it is put right", g.rest[0]);
    fresh(); run_far(5, 0, 4, .5f, 0); run_far(GYRO_HELD_SECS * (GYRO_AGREE_CHANGE + 2), 0, 0, 1, 0); ok(fabsf(g.rest[0] - far[0]) < .5f, "  or held still in a menu", g.rest[0]);
    fresh(); run_far(10, 45, 0, 0, 0); ok(g.rest[2] == 0, "a turn of 45 a second is no offset, even without a tremor", g.rest[2]);
    fresh(); run_far(1.4f, 0, 0, 2, 0); R = U = 0; run_far(30, 0, 0, 2, 1); ok(fabsf(U) < 40, "a menu left before anything is learned, then held: the slow follow still catches up", U);
    fresh(); run_far(20, 0, 0, 1.5f, 0); for (i = 1; i <= 8; i++) run_far(.5f, 0, .5f * i, 1, 0); run_far(1, 0, 4, 1, 0); R = U = 0; run_far(30, 0, 0, 1.5f, 1);
    ok(fabsf(U) < 8, "  after a long hold, a swing that builds up over four seconds is not learned", U);
    fresh(); run_far(GYRO_LAID_DOWN_SECS - .2f, 0, 0, 0, 1); { float x, y; const float a[3] = { 0, 0, -512 }; turokGyroTurn(&g, far, a, 9.0f, 1, &x, &y); }
    ok(g.rest[0] == 0, "a long pause ends the steady while: nobody saw what the console did", g.rest[0]); }
int main(void) { float lean; int i;
    far_offset(); fresh();
    run(60, 40, 0, 0); ok(fabsf(R) < .3f && fabsf(U) < .3f, "a minute at rest: nothing, whatever the sensor reads", R);
    for (lean = 0; lean <= 90; lean += 30) { R = U = 0; run(1, lean, 45, 0); ok(fabsf(R - 45) < 2 && fabsf(U) < .1f, "a turn of 45 degrees to the right, leaning back 0, 30, 60, 90", R); run(1, lean, -45, 0); ok(fabsf(R) < .1f, "  and back: where it was", R); run(1, lean, 0, 0); }
    R = U = 0; run(.5f, 40, 0, 60); ok(fabsf(U - 30) < 1 && fabsf(R) < .1f, "tilting up: the view goes up", U); run(.5f, 40, 0, -60); ok(fabsf(U) < .1f, "  and back", U);
    R = U = 0; for (i = 0; i < 20; i++) { run(.5f, 40, 20, 0); run(.5f, 40, -20, 0); } ok(fabsf(R) < 1, "twenty times there and back: no creep", R);
    R = 0; run(8, 40, 60, 0); ok(fabsf(R - 472) < 1, "eight seconds round and round: as fast at the end as at the start", R);
    { float x, y; const float w[3] = { 0, 0, -100 }, a[3] = { 0, 0, 0 }; turokGyroTurn(&g, w, a, 9.0f, 1, &x, &y); ok(x < 10 && x > 0, "a long pause between two polls is no turn; no accelerometer, and it still aims", x); }
    printf("test_gyro: %s\n", bad ? "FAIL" : "PASS"); return bad; }
"""
with tempfile.TemporaryDirectory() as d:
    (Path(d) / "t.c").write_text(PROG)
    subprocess.run(["gcc", "-O1", "-Wall", "-I", str(repo / "port/include"), "-o", d + "/t", d + "/t.c", "-lm"], check=True)
    sys.exit(subprocess.run([d + "/t"]).returncode)
