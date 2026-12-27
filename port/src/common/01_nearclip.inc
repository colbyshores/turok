/* === 01_nearclip.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The near-plane clipper shared by both backends.
 * Not a header; the include order in the host file is load-bearing. */
/* <math.h> is deliberately NOT included. The game tree force-includes its own math
 * declarations and several TUs in this port have been bitten by an IMPLICITLY DECLARED float fn
 * (a bare `fabsf`/`fmodf` becomes `int f()` => garbage return, see CLAUDE.md's fmodf lesson). */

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
