/* === 01_nearclip.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The boot self-test dispatch and the near-plane clipper shared by both backends, with its self-test.
 * Not a header; the include order in the host file is load-bearing. */
/* <math.h> is deliberately NOT included. The game tree force-includes its own math
 * declarations and several TUs in this port have been bitten by an IMPLICITLY DECLARED float fn
 * (a bare `fabsf`/`fmodf` becomes `int f()` => garbage return, see CLAUDE.md's fmodf lesson).
 * The self-tests below therefore use explicit comparisons, never a libm call. */

static int s_init_done = 0;

static int tgfx_nearclip_selftest(void);   /* PD-revision 3 (defined below) */
int tgfx_frameclear_selftest(void);        /* S4 frame-clear bands (defined below) */
#if !defined(PLATFORM_3DS)
static int tgfx_cullexit_selftest(void);   /* the culled-section exit's owed publish and lazy tail */
static int tgfx_stagecull_selftest(void);  /* the one-pass stereo stage test (defined below) */
#endif

void tgfx_native_init(void)
{
    if (s_init_done) return;
    s_init_done = 1;

#if TUROK_DEV
    /* The near-clip self-test runs before anything else so a broken clipper is caught without a
     * GPU, a capture or a device. */
    if (turokEnvHasWord(TENV_SELFTEST, "clip"))
        tgfx_nearclip_selftest();
    /* The frame-clear band decomposition, same rule. */
    if (turokEnvHasWord(TENV_SELFTEST, "frame"))
        tgfx_frameclear_selftest();
#if !defined(PLATFORM_3DS)
    if (turokEnvHasWord(TENV_SELFTEST, "cullexit"))
        tgfx_cullexit_selftest();
    if (turokEnvHasWord(TENV_SELFTEST, "stagecull"))
        tgfx_stagecull_selftest();
#endif
#endif
}

/* ============================ PD-revision 3: near-clip ============================
 * Mirrors the interpreter's §29 Sutherland-Hodgman pass (port/fast3d/gfx_pc.cpp:1679-1736) so a
 * native draw is cut on exactly the plane Fast3D cuts on. The interpreter keeps its inserted
 * vertices on the plane and fans the result into two triangles; this returns the polygon and
 * lets the caller fan it. Pure float math, no backend state — shared so the GL path, the C3D
 * path and the self-test below cannot drift.
 *
 * ★ WHY THE PLANE IS `z + w*(1+GB)` AND NOT `z >= 0`: Turok's clip space is N64/guPerspective
 * (lib/ultralib/src/gu/perspective.c: m[2][3] = -1, so with N64's ROW-vector convention
 * w = -z_view > 0 in front of the eye; m[2][2] = (n+f)/(n-f), m[3][2] = 2nf/(n-f), and checking
 * z_view = -n and -f gives clip z = -w at NEAR and +w at FAR, i.e. the ordinary GL/PICA clip
 * volume -w <= z <= w). `-w <= z` is therefore the near plane and this predicate is it with the
 * interpreter's guard band; the earlier wording in this comment ("near at z = +w") was simply
 * wrong. No vertex inside the volume is cut, so only the guard band's tolerance changes.
 *
 * ★ PD's warning, ported: do NOT "clamp z" instead of clipping. §44.95 row 7 / 44.96
 * (../perfect_dark/docs/gbi_removal/44_kill_the_gbi_log.md) is a shipped, hardware-confirmed
 * regression from `z = max(z,-w)`: for w<0 that is a huge POSITIVE value, and it corrupts depth
 * and the clip crossing. The clamp is only safe AFTER a software near-clip has removed every
 * w<0 vertex — its precondition, which is this function. */
int tgfx_clip_near_tri(const TGfxClipPos in[3], TGfxClipPos out[4])
{
    float d[3];
    int np = 0, e;

    for (e = 0; e < 3; e++)
        d[e] = in[e].z + in[e].w * (1.0f + TGFX_NEAR_GB);

    for (e = 0; e < 3; e++) {
        const int e2 = (e + 1) % 3;
        const int ine  = (d[e]  >= 0.0f);
        const int ine2 = (d[e2] >= 0.0f);
        if (ine) out[np++] = in[e];
        if (ine != ine2) {
            /* edge crosses the plane: insert the intersection (t = 0 at this vertex) */
            const float t = d[e] / (d[e] - d[e2]);
            out[np].x = in[e].x + t * (in[e2].x - in[e].x);
            out[np].y = in[e].y + t * (in[e2].y - in[e].y);
            out[np].z = in[e].z + t * (in[e2].z - in[e].z);
            out[np].w = in[e].w + t * (in[e2].w - in[e].w);
            np++;
        }
    }
    return (np >= 3) ? np : 0;
}

int tgfx_clip_fan_indices(int np, int idx[6])
{
    if (np < 3) return 0;
    idx[0] = 0; idx[1] = 1; idx[2] = 2;
    if (np == 3) return 3;
    /* a quad MUST become two triangles; emitting 4 vertices into a triangle list is a
     * corruption bug, not a seam (see the declaration comment in turok_gfx.h). */
    idx[3] = 0; idx[4] = 2; idx[5] = 3;
    return 6;
}

/* ---- self-test (TUROK_SELFTEST=clip): falsifiable, no GPU needed ----
 * The four properties the C3D clip depends on:
 *   (1) a fully-in-front triangle comes back UNTOUCHED (the fast path must be free);
 *   (2) every returned vertex is on or in front of the plane (the PICA precondition);
 *   (3) an inserted vertex lands ON the plane (t exact) so the cut edge cannot re-clip;
 *   (4) w > 0 for every returned vertex — the property d >= 0 is supposed to imply, and the one
 *       that makes "straddle => clip" sufficient (a vertex with w <= 0 must never survive).
 * The corpus uses real Turok-shaped numbers: a guPerspective-like z/w (near 4, far 1024, so
 * z = a*w + b with a ~ -0.99, b ~ -4) and section-sized world coordinates in the thousands. */
static int tgfx_nearclip_selftest(void)
{
    static const float kNear = 4.0f, kFar = 1024.0f;
    const float a = (kNear + kFar) / (kNear - kFar);        /* m[2][2] */
    const float b = (2.0f * kNear * kFar) / (kNear - kFar); /* m[3][2] */
    int fails = 0, cases = 0;

    /* corner: clip-space position of a world-space xyz through a view translation (z_view = z - camz)
     * with the real projection — w = -z_view, z = a*z_view + b. */
    #define MK(p, X, Y, Zv) do { p.x = (X); p.y = (Y); p.w = -(Zv); p.z = a * (Zv) + b; } while (0)

    /* case table: z_view of each vertex; negative = IN FRONT of the eye (camera looks down -z),
     * so w = -z_view > 0. Positive = behind the eye. */
    static const float cases_zv[5][3] = {
        { -50.0f, -60.0f, -45.0f },   /* all in front            -> 3, untouched  */
        {   5.0f, -60.0f, -45.0f },   /* one behind the eye      -> 4 (quad)    */
        {  30.0f,  10.0f, -45.0f },   /* two behind              -> 3            */
        {  10.0f,   8.0f,   6.0f },   /* all behind              -> 0 (drop)     */
        {   0.0f, -60.0f, -45.0f },   /* exactly at the eye plane-> 4, degenerate t=1 */
    };

    for (int c = 0; c < 5; c++) {
        TGfxClipPos in[3], out[4];
        int np; float mind = 1e9f, maxw = -1e9f;
        cases++;
        for (int i = 0; i < 3; i++) {
            MK(in[i], 100.0f * (float)(i + 1), 40.0f * (float)(i - 1), cases_zv[c][i]);
        }
        np = tgfx_clip_near_tri(in, out);
        if (np == 3 && cases_zv[c][0] < 0.0f && cases_zv[c][1] < 0.0f && cases_zv[c][2] < 0.0f) {
            /* (1) untouched fast path */
            for (int i = 0; i < 3; i++)
                if (out[i].x != in[i].x || out[i].y != in[i].y || out[i].z != in[i].z || out[i].w != in[i].w) {
                    fprintf(stderr, "[cliptest] case %d: in-front triangle was MODIFIED\n", c); fails++;
                }
        }
        if (cases_zv[c][0] > 0.0f && cases_zv[c][1] > 0.0f && cases_zv[c][2] > 0.0f) {
            if (np != 0) { fprintf(stderr, "[cliptest] case %d: all-behind returned np=%d (want 0)\n", c, np); fails++; }
            continue;
        }
        for (int i = 0; i < np; i++) {
            const float d = out[i].z + out[i].w * (1.0f + TGFX_NEAR_GB);
            if (d < mind) mind = d;
            if (out[i].w > maxw) maxw = out[i].w;
            /* (2)+(4) */
            if (d < -1e-3f || out[i].w <= 0.0f) {
                fprintf(stderr, "[cliptest] case %d vert %d: d=%.4f w=%.4f (want d>=0, w>0)\n", c, i, d, out[i].w);
                fails++;
            }
        }
        /* (3) at least one vertex sits on the plane for a straddling case */
        if (np > 3 && mind > 1e-3f) {
            fprintf(stderr, "[cliptest] case %d: np=%d but no inserted vertex on the plane (mind=%.4f)\n", c, np, mind);
            fails++;
        }
        fprintf(stderr, "[cliptest] case %d np=%d mind=%.5f maxw=%.2f\n", c, np, mind, maxw);
    }

    /* ---- (5) THE FAN — the property that was WRONG in the GL consumer. A clip result is a
     * POLYGON; a triangle-list draw needs a FAN of it. The GL path used to append the polygon's
     * 4 vertices verbatim into a GL_TRIANGLES list, which (a) drops half of every quad and
     * (b) shifts every FOLLOWING triangle's vertex alignment by one, so the rest of a straddling
     * mesh rasterises as garbage. Falsifiable here without a GPU: the fanned triangles' total area
     * must equal the polygon's own area, and the emitted count must be a multiple of 3. ---- */
    {
        TGfxClipPos in[3], poly[4];
        int idx[6], np, ni, k, ntri = 0, fails_fan = 0;
        double a_poly = 0.0, a_tri = 0.0;
        cases++;
        /* x/y from a real section-sized face; z from the projection. The third vertex is pushed
         * past the plane (z+w < 0) so the cut produces a QUAD - the case the fan must handle. */
        MK(in[0], -300.0f, -100.0f, -50.0f);
        MK(in[1],  250.0f, -120.0f, -60.0f);
        MK(in[2],   40.0f,  320.0f,   5.0f);
        /* keep w > 0 (no libm here: see the include note above) */
        if (in[2].w < 0.0f) in[2].w = -in[2].w;

        np = tgfx_clip_near_tri(in, poly);
        ni = tgfx_clip_fan_indices(np, idx);
        if (np != 4) { fprintf(stderr, "[cliptest] fan: clip returned np=%d (want 4, a quad)\n", np); fails_fan++; }
        if (ni % 3 != 0 || ni != (np == 4 ? 6 : 3)) {
            fprintf(stderr, "[cliptest] fan: emitted %d indices for np=%d (want a multiple of 3)\n", ni, np);
            fails_fan++;
        }
        for (k = 0; k < ni; k++)
            if (idx[k] < 0 || idx[k] >= np) { fprintf(stderr, "[cliptest] fan: index %d out of range\n", idx[k]); fails_fan++; }
        if (np >= 3) {
            /* shoelace in NDC x/y (these verts all have comparable w, so the divide is monotone) */
            for (k = 0; k < np; k++) {
                const int k2 = (k + 1) % np;
                a_poly += (double) poly[k].x / poly[k].w * poly[k2].y / poly[k2].w
                        - (double) poly[k2].x / poly[k2].w * poly[k].y / poly[k].w;
            }
            a_poly = (a_poly < 0.0) ? -a_poly : a_poly;
            a_poly *= 0.5;
            for (k = 0; k + 2 < ni; k += 3) {
                const TGfxClipPos *p0 = &poly[idx[k]], *p1 = &poly[idx[k + 1]], *p2 = &poly[idx[k + 2]];
                double t = (double) p0->x / p0->w * p1->y / p1->w - (double) p1->x / p1->w * p0->y / p0->w
                         + (double) p1->x / p1->w * p2->y / p2->w - (double) p2->x / p2->w * p1->y / p1->w
                         + (double) p2->x / p2->w * p0->y / p0->w - (double) p0->x / p0->w * p2->y / p2->w;
                a_tri += (t < 0.0 ? -t : t) * 0.5;
                ntri++;
            }
            if (ntri != (np == 4 ? 2 : 1)) { fprintf(stderr, "[cliptest] fan: %d triangles for np=%d\n", ntri, np); fails_fan++; }
            const double adiff = (a_poly - a_tri < 0.0) ? (a_tri - a_poly) : (a_poly - a_tri);
            if (a_poly > 1e-6 && adiff > 1e-3 * a_poly) {
                fprintf(stderr, "[cliptest] fan: area %.4f != polygon area %.4f (uncovered %.1f%%)\n",
                        a_tri, a_poly, 100.0 * (a_poly - a_tri) / a_poly);
                fails_fan++;
            }
        }
        fprintf(stderr, "[cliptest] case %d fan np=%d indices=%d tris=%d area %.4f/%.4f -> %s\n",
                cases - 1, np, ni, ntri, a_tri, a_poly, fails_fan ? "FAIL" : "OK");
        fails += fails_fan;
    }
    #undef MK
    fprintf(stderr, "[cliptest] %d cases, %d failures -> %s\n", cases, fails, fails ? "FAIL" : "PASS");
    return fails;
}
