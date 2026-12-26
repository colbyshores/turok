/* === 01_nearclip.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The near-plane clipper shared by both backends.
 * Not a header; the include order in the host file is load-bearing. */
/* <math.h> is deliberately NOT included. The game tree force-includes its own math
 * declarations and several TUs in this port have been bitten by an IMPLICITLY DECLARED float fn
 * (a bare `fabsf`/`fmodf` becomes `int f()` => garbage return, see CLAUDE.md's fmodf lesson). */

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
