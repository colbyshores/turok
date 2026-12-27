/* water_mirror.c -- fx_water 2: the water shows the scenery through a camera mirrored at its surface: the game walks the static scenery once more
 * (scene.c CScene__DrawMirrored) under the mirrored projection, clipped at the water, into a small image that the
 * overlay samples at the vertex's own screen point.
 *
 * The mirrored plane is a height, not a pool: one sheet of water can be several pools of the game's, side by side and a few
 * units apart in height (level 6: 67 and 72). All water in view shows the one image; water off the plane sees the scenery
 * displaced by twice the difference, which beats any other picture of it. No reflection ever changes at once: when other
 * water is clearly nearer, the reflections fade out, the plane moves, and they fade back in; and each fades with the eye's
 * height over it, so an eye that bobs at the surface meets none. */
#include "water.h"

#define MIRROR_PLANE_TOL  16.0f        /* water this close in height counts as the plane's own */
#define MIRROR_PLANE_KEEP 96.0f        /* other water has to be this much nearer to take the mirror over */
#define MIRROR_PLANE_FADE (1.0f / 12.0f)   /* per field: out and in again in 0.4 s */
#define MIRROR_EYE_FADE   12.0f        /* the eye's height over the water at which its reflection is whole */
static struct {
    int      set;          /* there is a mirrored plane; the first one is taken at once */
    float    h;            /* its height */
    float    k;            /* the share of the reflections that shows: under 1 while the plane changes */
    int      shown;        /* reflections drawn in the last frame */
    uint32_t clk; float clks;
    int      image;        /* this frame has a mirror image (of h) */
    float    save[16];     /* the projection the walk's own replaces */
    float    clip[4];      /* the water plane in the mirrored clip space: dot(clip, position) >= 0 is above it */
    uint8_t  fog[3];       /* what the image starts as: the colour the frame does */
} s_mirror = { .k = 1.0f };
static int mirror_same_plane(float a, float b) { return !TURFX_LT(MIRROR_PLANE_TOL, fabsf(a - b)); }
#define MIRROR_SINK 8.0f        /* the mirrored scenery is cut this far under the water: a ripple at the shore finds the bank, not a gap */
void turok_fx_mirror_replay(int on) { if (on) tgfx_mirror_on(s_mirror.clip, s_mirror.fog); else tgfx_mirror_off(); }
/* The water plane y >= h - sink in the mirrored camera's clip space, straight from the camera. A clip position's x, y and w
 * are the eye-relative point along the camera's three axes (the matrix columns, orthogonal), so the point's height is a
 * weighted sum of them; the constant term rides on z = A w + B. (An inverse of the matrix costs accuracy in single floats.) */
static void mirror_clip_plane(const float m[16], const float eye[3], float h, float out[4])
{
    static const int col[3] = { 0, 1, 3 };
    float A, B, k;
    int i;
    water_depth_line(m, eye, &A, &B);
    k = (h + MIRROR_SINK - eye[1]) / B;
    for (i = 0; i < 3; i++) {
        const int c = col[i];
        out[c] = -m[4 + c] / (m[c] * m[c] + m[4 + c] * m[4 + c] + m[8 + c] * m[8 + c]);
    }
    out[2] = k;
    out[3] -= k * A;
}
/* How far the game's view corner lies from the image's side edge, in corners: over 1 = the image reaches past it. */
static float mirror_corner(const float m[16], const float ur[3], int k)
{
    return (ur[0] * m[3] + ur[1] * m[7] + ur[2] * m[11] + m[15]) / (ur[0] * m[k] + ur[1] * m[4 + k] + ur[2] * m[8 + k] + m[12 + k]);
}
float turok_fx_mirror_spread(const float ur[3])
{
    float wide[2], c;
    tgfx_mirror_scale(wide);
    c = mirror_corner(turok_stage_projection(), ur, 0) / wide[0];
    return TURFX_LT(1.0f, c) ? c : 1.0f;
}
/* The part of the image the drawn water can show (x0, y0, x1, y1): the scenery outside it is skipped by the game's walk.
 * `m` is the image's projection. In units of the game's view corners, +-1 = the corner `ur` (up right, a world point),
 * which lies outside the screen. 0 = no part. */
static const float k_rect_pad[2] = { 0.22f, 0.1f };   /* the shifts: sideways the 3D's too (the image's margin, tgfx_mirror_scale) */
static int mirror_rect(const float m[16], const float ur[3], float r[4])
{
    const float *box;
    float h;
    int g = 0, i, k;
    r[0] = r[1] = 1.0f; r[2] = r[3] = -1.0f;
    while (water_in_view(&g, &box, &h)) {
        float v[4][3];                                      /* clip x, y, w of the cell's corners, in ring order */
        for (i = 0; i < 4; i++) {
            const float x = box[(i == 1 || i == 2) ? 2 : 0], z = box[i >= 2 ? 3 : 1];
            for (k = 0; k < 3; k++) { const int c = k == 2 ? 3 : k; v[i][k] = x * m[c] + h * m[4 + c] + z * m[8 + c] + m[12 + c]; }
        }
        for (i = 0; i < 4; i++) {                           /* its outline cut at w = 1 */
            const float *a = v[i], *b = v[(i + 1) & 3];
            const int in = !TURFX_LT(a[2], 1.0f), cross = in != !TURFX_LT(b[2], 1.0f);
            const float t = cross ? (1.0f - a[2]) / (b[2] - a[2]) : 0.0f, iw = in ? 1.0f / a[2] : 1.0f;
            for (k = 0; k < 2; k++) {
                if (in) { const float p = a[k] * iw; if (TURFX_LT(p, r[k])) r[k] = p; if (TURFX_LT(r[2 + k], p)) r[2 + k] = p; }
                if (cross) { const float p = a[k] + t * (b[k] - a[k]); if (TURFX_LT(p, r[k])) r[k] = p; if (TURFX_LT(r[2 + k], p)) r[2 + k] = p; }
            }
        }
    }
    for (k = 0; k < 2; k++) {
        const float c = mirror_corner(m, ur, k);
        const float edge = TURFX_LT(1.0f, c) ? c : 1.0f;     /* the image's, where it is wider than the corners */
        const float lo = (r[k] - k_rect_pad[k]) * c, hi = (r[2 + k] + k_rect_pad[k]) * c;
        r[k] = TURFX_LT(-edge, lo) ? lo : -edge;
        r[2 + k] = TURFX_LT(hi, edge) ? hi : edge;
    }
    return TURFX_LT(r[0], r[2]) && TURFX_LT(r[1], r[3]);
}
/* A reflection fades with the eye's height over the water, and as the plane changes. Without an image this frame: none, not the sky instead. */
float water_mirror_share(float h, int image)
{
    float k = (g_turok_fx.eye[1] - h - 1.0f) * (1.0f / MIRROR_EYE_FADE);
    if (s_mirror.set && !image) return 0.0f;
    k = TURFX_LT(k, 0.0f) ? 0.0f : (TURFX_LT(1.0f, k) ? 1.0f : k);
    return k * s_mirror.k;
}
int  water_mirror_image(void) { return s_mirror.image; }
void water_mirror_end_frame(int drawn) { s_mirror.shown = drawn; }
/* Once a frame, when the frame's water is known: which plane is mirrored. 1 = some of its water is in view, under the eye. */
static int mirror_plane_pick(void)
{
    const TurokFxFrame *f = &g_turok_fx;
    float dcur = 0.0f, dnew = 0.0f, hnew = 0.0f, dt;
    const float *box;
    float h;
    int g = 0, cur = 0, other = 0, under;
    dt = (float) (int32_t) (f->heat_fields - s_mirror.clk) + (f->heat_sub - s_mirror.clks);
    s_mirror.clk = f->heat_fields; s_mirror.clks = f->heat_sub;
    dt = TURFX_LT(dt, 0.0f) ? 0.0f : (TURFX_LT(4.0f, dt) ? 4.0f : dt);
    while (water_in_view(&g, &box, &h)) {
        const float d2 = water_dist2(box, f->eye);
        if (s_mirror.set && mirror_same_plane(h, s_mirror.h)) {
            if (!cur || TURFX_LT(d2, dcur)) dcur = d2;
            cur = 1;
        } else if (TURFX_LT(h + 1.0f, f->eye[1]) && (!other || TURFX_LT(d2, dnew))) {
            dnew = d2; hnew = h; other = 1;
        }
    }
    if (!s_mirror.set || (other && !cur && !s_mirror.shown)) {   /* nothing on the screen that could be seen to change */
        if (!other) return cur && TURFX_LT(s_mirror.h + 1.0f, f->eye[1]);
        s_mirror.set = 1; s_mirror.h = hnew; s_mirror.k = 1.0f;
        return 1;
    }
    under = !TURFX_LT(s_mirror.h + 1.0f, f->eye[1]);
    if (other && (!cur || under || TURFX_LT(__builtin_sqrtf(dnew) + MIRROR_PLANE_KEEP, __builtin_sqrtf(dcur)))) {
        s_mirror.k -= dt * MIRROR_PLANE_FADE;
        if (!TURFX_LT(0.0f, s_mirror.k)) {
            s_mirror.k = 0.0f; s_mirror.h = hnew;
            return 1;
        }
    } else {
        s_mirror.k += dt * MIRROR_PLANE_FADE;
        if (TURFX_LT(1.0f, s_mirror.k)) s_mirror.k = 1.0f;
    }
    return !under;
}
int turok_fx_mirror_begin(const float ur[3], float *h, float rect[4])
{
    const TurokFxFrame *f = &g_turok_fx;
    float m[16], wide[2];
    int i;
    s_mirror.image = 0;
    if (g_cfg_fx_water != TURFX_WATER_MIRROR || !tgfx_mirror_available()) { s_mirror.set = 0; return 0; }
    turok_fx_view_now();
    if (!mirror_plane_pick()) return 0;
    *h = s_mirror.h;
    memcpy(s_mirror.save, turok_stage_projection(), sizeof s_mirror.save);
    memcpy(m, s_mirror.save, sizeof m);
    tgfx_mirror_scale(wide);
    for (i = 0; i < 16; i += 4) { m[i] *= wide[0]; m[i + 1] *= wide[1]; }
    if (!mirror_rect(m, ur, rect)) return 0;
    s_mirror.image = 1;
    for (i = 0; i < 3; i++) { const uint8_t c = tgfx_drawstate_get_frame()->fog[i]; s_mirror.fog[i] = (uint8_t) ((c & 0xF8) | (c >> 5)); }   /* RGB5551, as the frame's clear */
    mirror_clip_plane(m, f->eye, *h, s_mirror.clip);
    /* y' = 2h - y before the projection (row vectors): row 1 negated, row 3 + 2h * row 1 */
    for (i = 0; i < 4; i++) { m[12 + i] += 2.0f * *h * m[4 + i]; m[4 + i] = -m[4 + i]; }
    turok_stage_set_projection(m);
    g_fx_gate.mirror = 1;
    turok_native_stage_op(TGFX_STAGE_MIRROR_ON);
    return 1;
}
void turok_fx_mirror_end(void)
{
    turok_native_stage_op(TGFX_STAGE_MIRROR_OFF);
    g_fx_gate.mirror = 0;
    turok_stage_set_projection(s_mirror.save);
}
