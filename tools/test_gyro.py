#!/usr/bin/env python3
"""Gyro aiming (port/include/turok_gyro.h, the REAL header): the view turns as far as the console and the same way, however far
back it leans; a console lying still turns nothing, though its sensor reads about a degree a second; and that reading is never
learned from a turn. Exit 0 and "test_gyro: PASS" when clean."""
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
    for (i = 0; i < (int) (secs * 30 + .5f); i++) { float x, y; turokGyroTurn(&g, w, a, 1 / 30.0f, &x, &y); R += x; U += y; } }
int main(void) { float lean; int i;
    run(60, 40, 0, 0); ok(fabsf(R) < .3f && fabsf(U) < .3f, "a minute at rest: nothing, whatever the sensor reads", R);
    for (lean = 0; lean <= 90; lean += 30) { R = U = 0; run(1, lean, 45, 0); ok(fabsf(R - 45) < 2 && fabsf(U) < .1f, "a turn of 45 degrees to the right, leaning back 0, 30, 60, 90", R); run(1, lean, -45, 0); ok(fabsf(R) < .1f, "  and back: where it was", R); run(1, lean, 0, 0); }
    R = U = 0; run(.5f, 40, 0, 60); ok(fabsf(U - 30) < 1 && fabsf(R) < .1f, "tilting up: the view goes up", U); run(.5f, 40, 0, -60); ok(fabsf(U) < .1f, "  and back", U);
    R = U = 0; for (i = 0; i < 20; i++) { run(.5f, 40, 20, 0); run(.5f, 40, -20, 0); } ok(fabsf(R) < 1, "twenty times there and back: no creep", R);
    R = 0; run(8, 40, 60, 0); ok(fabsf(R - 472) < 1, "eight seconds round and round: as fast at the end as at the start", R);
    { float x, y; const float w[3] = { 0, 0, -100 }, a[3] = { 0, 0, 0 }; turokGyroTurn(&g, w, a, 9.0f, &x, &y); ok(x < 10 && x > 0, "a long pause between two polls is no turn; no accelerometer, and it still aims", x); }
    printf("test_gyro: %s\n", bad ? "FAIL" : "PASS"); return bad; }
"""
with tempfile.TemporaryDirectory() as d:
    (Path(d) / "t.c").write_text(PROG)
    subprocess.run(["gcc", "-O1", "-Wall", "-I", str(repo / "port/include"), "-o", d + "/t", d + "/t.c", "-lm"], check=True)
    sys.exit(subprocess.run([d + "/t"]).returncode)
