/* === 10_lights_hud.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The light and lookat uniforms, the X-aspect triple, pillarbox and the
 * HUD NDC mapping.
 * Not a header; the include order in the host file is load-bearing. */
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
