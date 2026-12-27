#!/usr/bin/env python3
"""The mirror's picture holds every lookup of the water (fx_water 2 on the 3DS): the REAL port/src/effects/water_mirror.c (mirror_fit) and
tgfx_mirror_scale (effects/c3d/water_mirror_c3d.c), compiled on the host. For eyes over the water, pitches and the 3D slider at 0 and
full, every pixel of the view that shows water looks its reflection up at its own place, plus the ripple's largest shift, plus the eyes'
(gfx_citro3d.cpp's constants). From 13 units, an eye that swims (tmove.c: the feet rest 4 scaling units under the surface), none may leave the
picture; from 41 on it keeps half the screen's density; and it changes without a jump. `--table` prints how far out the lookups reach.
Exit 0 and "test_fx_mirror_fit: PASS" when clean."""
import re, subprocess, sys, tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
cd = (repo / "port/src/effects/c3d/water_mirror_c3d.c").read_text()
gfx = (repo / "port/fast3d/gfx_citro3d.cpp").read_text()
define = lambda n: float(re.search(r"#define %s\s+([\d.]+)f" % n, gfx).group(1))
scale = cd[cd.index("#define MIRROR_SIDE_MAX"):]; scale = scale[:scale.index("\n}\n") + 3]
prog = r"""
#define PLATFORM_3DS 1
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../src/effects/water_mirror.c"
int g_cfg_fx_water = TURFX_WATER_MIRROR; TurokFxFrame g_turok_fx; FxGate g_fx_gate;
static float s_proj[16], s_level; static int s_table;
const float *turok_stage_projection(void) { return s_proj; } void turok_stage_set_projection(const float m[16]) { memcpy(s_proj, m, sizeof s_proj); }
void turok_fx_view_now(void) {} uint32_t turok_native_stage_op(uint8_t k) { (void) k; return 1; }
const TGfxDrawState *tgfx_drawstate_get_frame(void) { static TGfxDrawState s; return &s; }
void tgfx_mirror_on(const float c[4], const uint8_t f[3]) { (void) c; (void) f; } void tgfx_mirror_off(void) {} int tgfx_mirror_available(void) { return 1; }
int water_in_view(int *i, const float **b, float *h) { static const float box[4] = { -9000, -9000, 9000, 9000 }; if ((*i)++) return 0; *b = box; *h = 0; return 1; }
#define N 4.0f
#define F 2048.0f
static void c3d_fx_screen_rows(float s[4], float t[4], float *lines, float *columns) { (void) s; (void) t; *lines = 240; *columns = 400; }
static int gfx_citro3d_eye_shear(float *dz, float *dw, int gun) { const float sx = s_proj[0], k = 0.5f * %SEP%f * sx; (void) gun; if (!s_level) return 0;
  *dz = -k * (F - N) / (F * N) * s_level; *dw = -k * (1.0f / %FOCAL%f - 1.0f / F) * s_level; return 1; }
%SCALE%
/* the eye at height h looking along +z, `pitch` down */
static void camera(float h, float pitch) { const float c = cosf(pitch), s = sinf(pitch), sy = 1.0f / tanf(47.5f * 0.5f * 3.14159265f / 180), sx = sy / (400.0f / 240.0f), A = (F + N) / (F - N), B = -2 * F * N / (F - N);
  const float R[3] = { 1, 0, 0 }, U[3] = { 0, c, s }, D[3] = { 0, -s, c }; int i;
  memset(s_proj, 0, sizeof s_proj); g_turok_fx.eye[0] = g_turok_fx.eye[2] = 0; g_turok_fx.eye[1] = h;
  for (i = 0; i < 3; i++) { s_proj[4 * i] = sx * R[i]; s_proj[4 * i + 1] = sy * U[i]; s_proj[4 * i + 2] = A * D[i]; s_proj[4 * i + 3] = D[i]; }
  s_proj[12] = 0; s_proj[13] = -sy * h * c; s_proj[14] = B + A * h * s; s_proj[15] = h * s; }
static int fail;
static void ok(int c, const char *w) { printf("%-110s %s\n", w, c ? "ok" : "FAIL"); if (!c) fail = 1; }
/* the largest lookup outside the picture, in screen pixels past its edge (side, up); *need = past the view's */
static void reach(float h, float pitch, float level, const float *fixed, float out[2], float need[2], float k[2]) { int x, y; float sx, sy;
  camera(h, pitch); s_level = level; s_mirror.top = 0; if (fixed) { k[0] = fixed[0]; k[1] = fixed[1]; } else mirror_fit(s_proj, g_turok_fx.eye, k);
  sx = s_proj[0]; sy = 1.0f / tanf(47.5f * 0.5f * 3.14159265f / 180); out[0] = out[1] = need[0] = need[1] = 0;
  for (y = 0; y <= 240; y += 4) for (x = 0; x <= 400; x += 8) { const float nx = x / 200.0f - 1, ny = 1 - y / 120.0f, ry = ny / sy * cosf(pitch) - sinf(pitch); float d, a, b;
    if (ry > -1e-4f) continue;
    d = (h - FXW_LIFT) / -ry;
    a = fabsf(nx) + 2 * FXW_RIPPLE_AMP / d + fabsf(level * 0.5f * %SEP%f * sx * (1 / d - 1 / %FOCAL%f));
    b = fabsf(ny) + 2 * FXW_RIPPLE_AMP / d * 400 / 240;
    need[0] = fmaxf(need[0], (a - 1) * 200); need[1] = fmaxf(need[1], (b - 1) * 120);
    out[0] = fmaxf(out[0], (a - 1 / k[0]) * 200); out[1] = fmaxf(out[1], (b - 1 / k[1]) * 120); } }
int main(int argc, char **argv) { static const float H[] = { 14.3f, 20, 28, 41, 55.3f, 80, 240 }, was[2] = { 400.0f / 512, 240.0f / 256 };
  float out[2], need[2], k[2], last[2], o2[2], worst = 0, dens = 0, jump = 0, edge = 0; int i, p, l; (void) argv;
  if (argc > 1) { printf("eye over    look     3D     lookups past the view    outside the 2.9.0 picture   outside now    screen pixels a texel\n");
    for (i = 0; i < 7; i++) for (p = 0; p < 3; p++) for (l = 0; l < 2; l++) { static const float P[] = { 0, 30, 70 };
      reach(H[i], P[p] * 3.14159265f / 180, l, was, out, need, k); reach(H[i], P[p] * 3.14159265f / 180, l, NULL, o2, need, k);
      printf("%6.1f   %3.0f down   %-4s   side %4.0f  up %4.0f       side %4.0f  up %4.0f       side %3.0f  up %3.0f     %.2f x %.2f\n", H[i], P[p], l ? "full" : "0", need[0], need[1], out[0], out[1], o2[0], o2[1], 400 / k[0] / 256, 240 / k[1] / 128); }
    return 0; }
  for (i = 0; i < 7; i++) for (p = -20; p <= 88; p += 2) for (l = 0; l < 2; l++) { reach(H[i], p * 3.14159265f / 180, l, NULL, out, need, k);
    worst = fmaxf(worst, fmaxf(out[0], out[1])); dens = fmaxf(dens, 1 / k[0]); if (H[i] >= 41 && k[0] < was[0] - 1e-4f) edge = fmaxf(edge, was[0] / k[0] - 1); }
  printf("   the furthest lookup outside the picture %.2f pixels; the widest picture %.2f views\n", worst, dens);
  ok(worst < 0.01f, "no lookup leaves the picture, from the swimmer's eye on, whatever the pitch, 3D off and full");
  ok(edge < 0.05f, "from 41 units over the water on the picture keeps its density (within 5 %)");
  for (l = 0; l < 2; l++) { last[0] = 0; for (i = 0; i < 6000; i++) { const float h = i < 3000 ? 1 + i * 0.02f : 14.3f, a = i < 3000 ? 0.5f : (i - 3000) * 0.0005f;
    camera(h, a); s_level = l; s_mirror.top = 0; mirror_fit(s_proj, g_turok_fx.eye, k); if (i % 3000 && last[0]) jump = fmaxf(jump, fmaxf(fabsf(k[0] - last[0]), fabsf(k[1] - last[1]))); last[0] = k[0]; last[1] = k[1]; } }
  ok(jump < 0.003f, "the scale follows the eye and the pitch without a jump");
  /* the mirror's half of the sky's fan, seen from above: the game's corners (camera.c: 0.827 to the side, 1.378 up and down) spread, against the image's */
  for (p = -14, i = l = 0; p <= 60; p += 2) { const float a = p * 3.14159265f / 180, c = cosf(a), s = sinf(a), x = 1024 * 0.8268f, y = x * 5 / 3; float sp, fan = 1e9f, img = 1e9f, v[15] = { 0, 14.3f, 0 }; int q;
    for (q = 0; q < 4; q++) { const float u = q < 2 ? y : -y; v[3 + 3 * q] = q & 1 ? x : -x; v[4 + 3 * q] = 14.3f + u * c - 1024 * s; v[5 + 3 * q] = u * s + 1024 * c; fan = fminf(fan, v[5 + 3 * q] / x); }
    camera(14.3f, a); s_level = 1; s_mirror.top = 0; mirror_fit(s_proj, g_turok_fx.eye, k); sp = turok_fx_mirror_spread(v);
    for (q = 0; q < 2; q++) img = fminf(img, (c + (q ? s : -s) * tanf(47.5f * 0.5f * 3.14159265f / 180) / k[1]) * s_proj[0] * k[0]);
    if (fan > 0 && fan / sp > img + 1e-3f) i++;
    if (p >= 20 && sp > 1.0f) l++; }
  ok(!i && !l, "the mirrored sky reaches round to the picture's side edges, and is not spread where the view's own corners reach");
  return fail; }
"""
prog = prog.replace("%SCALE%", scale).replace("%SEP%", "%.1f" % define("STEREO_EYE_SEP")).replace("%FOCAL%", "%.1f" % define("STEREO_FOCAL"))
with tempfile.TemporaryDirectory(prefix="fxfit.") as d:
    Path(d, "t.c").write_text(prog)
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", str(repo / "port/include"), d + "/t.c", "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode == 0: r = subprocess.run([d + "/t"] + sys.argv[1:], capture_output=True, text=True)
print(r.stdout + r.stderr[-2500:], end="")
print("test_fx_mirror_fit: %s" % ("PASS" if r.returncode == 0 else "FAIL"))
sys.exit(1 if r.returncode else 0)
