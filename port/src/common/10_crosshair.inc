/* common/10_crosshair.inc -- the crosshair (turok.cfg crosshair: 1 a cross, 2 a dot; onscrn.c COnScreen__StageCrosshair decides when).
 * A slice of tgfx_common.c.
 *
 * Every shot leaves along the view's own axis (CGameObjectInstance__GetAimRotation), so the mark is the axis: the exact
 * middle of the world's picture. It is a draw of the world, not of the HUD: vertex-coloured bars in N64 pixels at the view
 * depth CROSSHAIR_DEPTH, so in the 3DS's 3D the two eyes see it as far away as the things one shoots at, with either 3D
 * style. Flat, like the HUD, it would stand at the glass and everything aimed at would double behind it. Staged after the
 * world and before the weapon's depth reset: over the world, under the weapon in hand. */
#define CROSSHAIR_DEPTH  600.0f     /* twice the screen's distance (gfx_citro3d.cpp STEREO_FOCAL): between a near fight and
                                     * the horizon, two pixels an eye from both */
void turok_crosshair_stage(int dot)
{
    /* x0, y0, x1, y1 around the middle: whole pixels, so every bar is as thick on the 240 line panel at any 3D depth */
    static const signed char cross[4][4] = { { -8, -1, -3, 1 }, { 3, -1, 8, 1 }, { -1, -8, 1, -3 }, { -1, 3, 1, 8 } };
    static const signed char spot[2][4]  = { { -2, -1, 2, 1 }, { -1, -2, 1, 2 } };        /* four pixels across, no corners */
    static const uint8_t     rgba[2][4] = { { 0, 0, 0, 150 }, { 240, 240, 225, 230 } };   /* the rim, then the bar */
    static const uint8_t     white[4] = { 255, 255, 255, 255 };
    const signed char (*bar)[4] = dot ? spot : cross;
    const int     n = dot ? 2 : 4;
    TGfxVtxDyn    v[2 * 4 * 6], *o = v;
    TGfxMaterial  m;
    TGfxDrawState st;
    const float  *P;
    float         mp[16], ww, a, b, d, ky;
    int           pass, i, k;

    turok_fx_view_now();
    P = g_turok_fx.proj;
    /* the projection's clip z is a w + b */
    ww = P[3] * P[3] + P[7] * P[7] + P[11] * P[11];
    if (TURFX_LT(ww, 1.0e-6f)) return;
    a = (P[2] * P[3] + P[6] * P[7] + P[10] * P[11]) / ww;
    b = P[14] - a * P[15];
    d = CROSSHAIR_DEPTH;
    if (TURFX_LT(d, a * d + b)) d = 0.9f * b / (1.0f - a);      /* past the far plane (z = w) */
    ky = d * (2.0f / 240.0f);
    memset(mp, 0, sizeof mp);
    mp[0] = ky * sqrtf((P[0] * P[0] + P[4] * P[4] + P[8] * P[8]) / (P[1] * P[1] + P[5] * P[5] + P[9] * P[9]));   /* square pixels */
    mp[5] = ky;
    mp[10] = a * d + b;                                         /* the vertices' z is 1 */
    mp[11] = d;

    for (pass = dot ? 1 : 0; pass < 2; pass++)                  /* the dot has no rim */
        for (i = 0; i < n; i++) {
            const float g = pass ? 0.0f : 1.0f;
            const float x0 = (float) bar[i][0] - g, y0 = (float) bar[i][1] - g;
            const float x1 = (float) bar[i][2] + g, y1 = (float) bar[i][3] + g;
            for (k = 0; k < 6; k++, o++) {
                o->x = ((0x32 >> k) & 1) ? x1 : x0;             /* corners 0 1 2, 2 1 3 of (x0 y0) (x1 y0) (x0 y1) (x1 y1) */
                o->y = ((0x2c >> k) & 1) ? y1 : y0;
                o->z = 1.0f;
                o->u = o->v = 0.0f;
                memcpy(o->rgba, dot ? white : rgba[pass], 4);
            }
        }
    turok_fx_overlay_material(&m, &st);
    m.key.combine = (uint16_t) TGFX_CC_SHADE;
    m.key.render = (uint16_t) TGFX_RM_XLU_SURF_NODEPTH;
    m.key.flags = 0;
    m.tex = m.tex1 = TGFX_NULL;
    st.dt = st.dc = 0;                                          /* the world never hides it */
    turok_fx_stage_dyn_mp(v, (int) (o - v), &m, TGFX_PRIM_TRIS, &st, mp);
}
