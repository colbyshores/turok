/* === 10_stereo_selftest.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The stereo/replay self-test, the light and lookat uniforms, the X-aspect triple, pillarbox and the
 * HUD NDC mapping.
 * Not a header; the include order in the host file is load-bearing. */
/* ==================== 3DS-5(a): STEREO / REPLAY SELFTEST ====================
 *
 * Pure CPU (no GPU, no draw), run at tgfx_init on device AND in the emulator — like the 3DS-2 and 3DS-4
 * selftests, and for the same reason: it is the only part of the stereo arm the emulator can reach.
 * `gfx_3ds.c:200` arms the right eye only when the 3D slider reports > 0, and Mandarine reports garbage
 * which the port clamps to 0 (measured, not assumed) — so NO emulator run can ever show the stereo arm,
 * no matter which cfg key is set. What remains verifiable off-hardware is the arithmetic, and that is
 * exactly what a per-eye draw gets wrong.
 *
 *  A. MONO IS THE Fast3D TRANSFORM. out == tf(0) * c, explicitly out.z == c.z and out.w == c.w. The
 *     re-derived matrix this replaced got exactly this wrong: it applied the `(z - w)/2` PICA remap a
 *     second time (gfx_pc.cpp:2138 already did it) — invisible to date only because both device probes
 *     ran with the depth test OFF.
 *  B. THE SHEAR IS THE Fast3D SHEAR. Adding buildTransform's two clip-space shear terms to row 1 must move
 *     out.y by exactly `sz*c.z + sw*c.w` (the definition of the shear) and must leave x, z, w alone.
 *  C. EYE ANTISYMMETRY. Negating the shear terms negates the y delta exactly, i.e. the two eyes differ by
 *     the parallax term and nothing else. This is the property that makes a QUEUED native draw
 *     replay-safe: the cmd stores raw object-space vertices + `mp`, so re-entering it for the second eye
 *     with that eye's tf yields the other eye. Baking the MVP at record time would freeze one eye's
 *     parallax into both.
 *
 * One boot line, raw numbers, pass/fail per assertion — a probe that can fail is the whole point. */
static void c3d_fvec_apply(const C3D_Mtx *m, const float *v, float *out)
{
    int i;
    for (i = 0; i < 4; i++)
        out[i] = m->r[i].x * v[0] + m->r[i].y * v[1] + m->r[i].z * v[2] + m->r[i].w * v[3];
}

void tgfx_c3d_stereo_selftest(void)
{
    /* Column-major `mp` (the interpreter's layout) times an off-centre test vertex: every row's
     * contribution is non-zero, c.z stays inside [-c.w, +c.w] like a real in-frustum vertex, and c.w
     * differs from c.z so a row-2/row-3 mix-up cannot pass by symmetry. */
    static const float mp[16] = { 0.90f, 0.00f, 0.00f, 0.00f,
                                  0.00f, 1.20f, 0.00f, 0.00f,
                                  0.00f, 0.00f, 1.05f, 0.10f,
                                  0.00f, 0.00f, -1.00f, 3.00f };
    const float v[4] = { 0.40f, -0.75f, 2.00f, 1.00f };
    const float sz = 0.075f, sw = 0.004f;   /* magnitudes in buildTransform's own units */
    C3D_Mtx tm, ts, tl, mm, ms, ml;
    float c[4], om[4], os[4], ol[4];
    float dA, dB, dC, want;
    int i;

    c3d_native_tf_mono(&tm);
    ts = tm; ts.r[1].z += sz; ts.r[1].w += sw;   /* this eye */
    tl = tm; tl.r[1].z -= sz; tl.r[1].w -= sw;   /* the other eye */
    c3d_native_mvp(&mm, mp, &tm);
    c3d_native_mvp(&ms, mp, &ts);
    c3d_native_mvp(&ml, mp, &tl);
    /* c = mp * v, computed here independently of both transforms. */
    for (i = 0; i < 4; i++) c[i] = mp[0 * 4 + i] * v[0] + mp[1 * 4 + i] * v[1]
                                 + mp[2 * 4 + i] * v[2] + mp[3 * 4 + i] * v[3];
    c3d_fvec_apply(&mm, v, om);
    c3d_fvec_apply(&ms, v, os);
    c3d_fvec_apply(&ml, v, ol);

    /* A — mono: rotation on x/y, the PICA depth remap on z, pass-through on w. The remap is asserted
     * here (3DS-6): the native arm applies `mp` to raw mesh vertices in the shader, so it never sees
     * gfx_pc's CPU-side `z = (z_orig - w)/2`, and without it PICA's [-w, 0] depth clip removes the world. */
    const float czp = 0.5f * (c[2] - c[3]);   /* the interpreter's clip z, in PICA range */
    dA = fabsf(os[0] - om[0]) + fabsf(os[2] - om[2]) + fabsf(os[3] - om[3]);
    dA += fabsf(om[0] - c[1]) + fabsf(om[1] + c[0]) + fabsf(om[2] - czp) + fabsf(om[3] - c[3]);
    /* B — the shear moves out.y by sz*c.z + sw*c.w read from the REMAPPED z (the same lane Fast3D's
     * own shader multiplies), and only out.y. */
    want = sz * czp + sw * c[3];
    dB = fabsf((os[1] - om[1]) - want) + fabsf(os[0] - om[0]) + fabsf(os[2] - om[2])
       + fabsf(os[3] - om[3]);
    /* C — the other eye is the exact mirror of that delta. */
    dC = fabsf((ol[1] - om[1]) + (os[1] - om[1]));
    {
        char line[224];
        const float tol = 1e-4f;
        snprintf(line, sizeof line,
                 "[tgfx3ds] stereo selftest (3DS-5a): mono=%.1e shear dy=%.6f want=%.6f mouth=%.1e "
                 "asym=%.1e -> %s",
                 (double) dA, (double) (os[1] - om[1]), (double) want, (double) dB, (double) dC,
                 (dA <= tol && dB <= tol && dC <= tol) ? "PASS" : "FAIL");
        plat3dsBootLog(line);
    }
}

/* The interpreter's live light set (see turok_gfx.h). `n` includes the ambient light at index n-1;
 * 0..n-2 are directional. Stored with the SAME normalisation the GL arm uses so the two arms cannot
 * disagree about a lit section's shade. */
void tgfx_native_set_lights(int n, const float *dir_coeffs, const unsigned char *cols) {
    int i, ndir;
    if (n < 0) n = 0;
    if (n > 8) n = 8;
    s_light_n = n;
    ndir = (n > 0) ? n - 1 : 0;
    for (i = 0; i < ndir; i++) {
        s_lit_coeff[i][0] = dir_coeffs ? dir_coeffs[i * 3 + 0] : 0.0f;
        s_lit_coeff[i][1] = dir_coeffs ? dir_coeffs[i * 3 + 1] : 0.0f;
        s_lit_coeff[i][2] = dir_coeffs ? dir_coeffs[i * 3 + 2] : 0.0f;
        s_lit_col[i][0] = cols ? (float) cols[i * 3 + 0] : 0.0f;
        s_lit_col[i][1] = cols ? (float) cols[i * 3 + 1] : 0.0f;
        s_lit_col[i][2] = cols ? (float) cols[i * 3 + 2] : 0.0f;
    }
    for (; i < 8; i++) {
        s_lit_coeff[i][0] = s_lit_coeff[i][1] = s_lit_coeff[i][2] = 0.0f;
        s_lit_col[i][0] = s_lit_col[i][1] = s_lit_col[i][2] = 0.0f;
    }
    if (n > 0 && cols) {
        int a = (n - 1) * 3;
        s_lit_amb[0] = (float) cols[a + 0];
        s_lit_amb[1] = (float) cols[a + 1];
        s_lit_amb[2] = (float) cols[a + 2];
    } else {
        s_lit_amb[0] = s_lit_amb[1] = s_lit_amb[2] = 0.0f;
    }
}
/* The interpreter's live reflect-map axes (tgfx_gl.c's tgfx_native_set_lookat, same contract). */
void tgfx_native_set_lookat(int enabled, const float coeffs[2][3]) {
    if (!enabled || !coeffs) { s_lookat_valid = 0; return; }
    memcpy(s_lookat, coeffs, sizeof s_lookat);
    s_lookat_valid = 1;
}
/* ★ 3DS-7c — the interpreter's live X aspect operands, published at every native marker
 * (gfx_pc.cpp:3522) with the SAME four values tgfx_gl.c consumes. The 2-D HUD needs them: the reference
 * builds a texrect's NDC with `(ofs*w + x) * scale / ratio` and then the widescreen pillarbox, so a 2-D
 * quad that skipped them would be offset/wider than the arm it is replacing. Stored, not consumed by a
 * CPU pre-projection (the C3D transport hands `mp` to the shader); `tgfx_hud_ndc` is the consumer. */
static float s_ar_ofs, s_ar_scale = 1.0f, s_ar_ratio = 1.0f;
static int   s_ar_fb;
void tgfx_native_set_aspect(float ofs, float scale, float ratio, int fb_active) {
    s_ar_ofs = ofs; s_ar_scale = scale;
    s_ar_ratio = (ratio != 0.0f) ? ratio : 1.0f;   /* the interpreter divides by it; never 0 there */
    s_ar_fb = fb_active ? 1 : 0;
}
/* gfx_pc.cpp:1458-1461 verbatim (a render-to-texture pass skips it). */
static inline float c3d_aspect_adjust_x(float x, float w) {
    if (s_ar_fb) return x;
    return (s_ar_ofs * w + x) * s_ar_scale / s_ar_ratio;
}
/* gfx_pc.cpp:1676-1682 verbatim (`gfx_ws_pillarbox`): scale a clip-space X into the CENTRED 4:3 region so
 * 2-D content stays undistorted on a wide output. The interpreter applies it to every vertex of a 2-D
 * (ortho) projection (`gfx_pc.cpp:1728`), i.e. the HUD texrects, the menu ortho tris and the automap's
 * line endpoints alike — so both of this backend's 2-D consumers share ONE spelling of it here. */
static inline float c3d_ws_pillarbox(float x) {
    extern int g_cfg_widescreen;
    extern float g_turok_aspect;
    if (g_cfg_widescreen && g_turok_aspect > 1.3334f) return x * (4.0f / 3.0f) / g_turok_aspect;
    return x;
}

/* ★ S10 (HUD/2D) — an N64 screen PIXEL -> device NDC, the C3D half of tgfx_gl.c:877. Same three steps the
 * reference's texrect build uses (gfx_pc.cpp gfx_dp_texture_rectangle): `x/160 - 1`, `-(y/120) + 1`, the
 * interpreter's X aspect adjustment, then the widescreen 2-D pillarbox. This function is the game's ONLY
 * source of the staged 2-D quad's coordinates (onscrn.c:3591/3775), so if the two backends disagree here
 * the whole HUD moves — it is not a per-element offset. */
void tgfx_hud_ndc(float px, float py, float *ox, float *oy) {
    /* The divisor is HALF the screen (the interpreter's `x / (4*HALF_SCREEN_WIDTH) - 1` with
     * SCREEN_WIDTH = 320, i.e. `x / 160 - 1`); dividing by 320 would shrink the HUD toward the centre. */
    float x = px * (1.0f / 160.0f) - 1.0f;
    float y = 1.0f - py * (1.0f / 120.0f);
    if (g_tgfx_stage_screen == TGFX_SCREEN_TOP) {   /* the bottom screen is the game's 4:3 space 1:1 */
        x = c3d_aspect_adjust_x(x, 1.0f);
        x = c3d_ws_pillarbox(x);
    }
    if (ox) *ox = x;
    if (oy) *oy = y;
}
