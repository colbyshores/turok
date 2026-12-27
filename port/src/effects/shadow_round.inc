/* === shadow_round.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_shadows 1 and 2: the enemies' round shadows are stretched away from the sun.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ blob shadows along the sun (fx_shadows) ============================
 * DESIGN S1. The actor's blob is a 2x2 quad (object x,z in [-1,1]) under the modelview the game builds
 * from the ground normal, the radius and the actor's ground point (romstruc.c). The stretch is applied in
 * the quad's OWN plane, in front of that modelview, so the shadow stays on the ground slope it already
 * lies on: scale by k along the sun's ground direction expressed in object space, and shift by (k - 1) so
 * the edge under the actor stays put and the rest falls away from the sun. k follows the sun's elevation
 * (1 + 0.9 * horizontal / vertical, capped at 2.5): the disc's ~47 degrees give ~1.8. */
static unsigned s_fx_shadows_drawn;
static float    s_fx_sh_g[2], s_fx_sh_k;   /* this frame's shadow direction (ground) and stretch */
static int      s_fx_sh_ok = -1;           /* -1 = not computed this frame, 0 = no stretch, 1 = valid */
static __attribute__((noinline)) void turok_fx_shadow_frame(void)
{
    const float *sd = g_turok_fx.sun_dir;
    float gx = -sd[0], gz = -sd[2], hz;            /* the shadow falls away from the sun */
    s_fx_sh_ok = 0;
    if (!TURFX_LT(0.05f, sd[1])) return;           /* no sun direction (or a sun at the horizon) */
    hz = sqrtf(gx * gx + gz * gz);
    if (TURFX_LT(hz, 1.0e-3f)) return;             /* sun overhead: the round blob is right */
    s_fx_sh_g[0] = gx / hz; s_fx_sh_g[1] = gz / hz;
    s_fx_sh_k = 1.0f + 0.9f * hz / sd[1];
    if (TURFX_LT(2.5f, s_fx_sh_k)) s_fx_sh_k = 2.5f;
    s_fx_sh_ok = 1;
}
/* mp = mv * proj on entry. The pre-transform P (object space, row-vector) touches only x and z, so
 * P * mv * proj = P * mp is three row combinations of mp: no second matrix product. */
static __attribute__((noinline)) void turok_fx_shadow_stretch(float mp[16])
{
    const float *mv = s_nmtx_stack[s_nmtx_depth];
    float ax, az, l0, l2, ex, ez, m, k1, p0, p2, p8, p10, p12, p14, r0[4], r2[4];
    int i;
    turok_fx_view_now();
    if (s_fx_sh_ok < 0) turok_fx_shadow_frame();
    if (!s_fx_sh_ok) return;
    /* the ground direction in object units: dot with the object's x and z axes (rows 0 and 2) */
    l0 = mv[0] * mv[0] + mv[1] * mv[1] + mv[2] * mv[2];
    l2 = mv[8] * mv[8] + mv[9] * mv[9] + mv[10] * mv[10];
    if (TURFX_LT(l0, 1.0e-6f) || TURFX_LT(l2, 1.0e-6f)) return;
    ax = (s_fx_sh_g[0] * mv[0] + s_fx_sh_g[1] * mv[2]) / l0;
    az = (s_fx_sh_g[0] * mv[8] + s_fx_sh_g[1] * mv[10]) / l2;
    m = ax * ax + az * az;
    if (TURFX_LT(m, 1.0e-12f)) return;
    m = 1.0f / sqrtf(m);
    ex = ax * m; ez = az * m;
    /* P: S = I + (k-1) e e^T on x,z, then translate by (k-1) e (object units; the blob spans [-1,1]) */
    k1 = s_fx_sh_k - 1.0f;
    p0 = 1.0f + k1 * ex * ex; p2 = k1 * ex * ez;
    p8 = p2;                  p10 = 1.0f + k1 * ez * ez;
    p12 = k1 * ex;            p14 = k1 * ez;
    for (i = 0; i < 4; i++) { r0[i] = mp[i]; r2[i] = mp[8 + i]; }
    for (i = 0; i < 4; i++) {
        mp[i]      = p0 * r0[i] + p2 * r2[i];
        mp[8 + i]  = p8 * r0[i] + p10 * r2[i];
        mp[12 + i] = p12 * r0[i] + p14 * r2[i] + mp[12 + i];
    }
    s_fx_shadows_drawn++;
}

static void turok_fx_round_end_frame(void) { s_fx_shadows_drawn = 0; s_fx_sh_ok = -1; }
