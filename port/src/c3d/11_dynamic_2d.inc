/* === 11_dynamic_2d.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Dynamic geometry and its transport, screen-space 2-D quads, the frame-clear bands, render-target
 * and query stubs.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ dynamic geometry ============================ */
/* Every dynamic consumer stages through `tgfx_native_stage_dyn_state` (which COPIES into the frame
 * pool) and replays through `tgfx_draw_dyn_mvp`. The shared dynamic submit (3DS-7c) lives below with
 * the transport it belongs to. */
static void c3d_dyn_submit(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat,
                           const float *mp, int is2d, int screen_rect);

/* ★ 3DS-7d (S11) — the automap's gspL3DEX segments.
 *
 * Turok draws the map with the line microcode: each `gSPLine3D` is rasterised by the RDP as a SCREEN-SPACE
 * segment of width (1.5 + wd/2) N64 pixels, and the interpreter reproduces that by expanding the segment
 * into a quad in NDC (`gfx_sp_line3d`, gfx_pc.cpp:2488-2523). The expansion cannot happen at the emit site
 * — the map's MVP is only live when the NOOP marker replays — so it happens here, in the same place and
 * with the same formula the GL arm uses (`expand_lines_ndc`, tgfx_gl.c:2710). Keeping the formula rather
 * than inventing one is what makes the two native arms agree with the reference: the endpoints are the
 * PROJECTED ones (`x/w`), the perpendicular is taken in screen-PIXEL space so the line has a uniform width
 * in any direction, and the two triangles are the interpreter's own (0,1,2)+(1,3,2).
 *
 * ★ TWO THINGS THIS BACKEND MUST DO THAT THE GL ARM DOES NOT, because the panel is 5:3 and widescreen is
 * on there: the interpreter's X aspect adjustment and its 2-D pillarbox are applied to the CLIP-SPACE x of
 * every vertex of a 2-D projection BEFORE the divide (`gfx_pc.cpp:1724-1728`), so the reference's map lines
 * land in the centred 4:3 band. Skipping them would place the map off-centre and ~25 % wide in device -
 * > reference terms, which is exactly the class of "the transport draws, but not where the reference does"
 * residual the A/B exists to catch.
 *
 * `wd` is 0 at every Turok call site, so the width is the constant 1.5 N64 px scaled with the viewport
 * height exactly like the reference. Returns vertices written (a multiple of 6), 0 = nothing to draw. */
static TGfxVtxDyn *s_lnv; static int s_lncap;

/* The screen the replay is queueing for (turok_gfx.h, the second screen). Set by the common replay when a
 * record's screen differs from the last one, so it costs nothing per draw. The bottom screen is the game's
 * 320x240 2-D space 1:1: its lines take the bottom panel's size and neither the X aspect adjustment nor the
 * widescreen pillarbox, which exist only to fit the 4:3 picture into the 5:3 top panel. */
static int s_c3d_bottom;
extern void gfx_citro3d_set_bottom_recording(int on);
void tgfx_c3d_set_screen(int screen)
{
    s_c3d_bottom = (screen == TGFX_SCREEN_BOTTOM) ? 1 : 0;
    gfx_citro3d_set_bottom_recording(s_c3d_bottom);
}

static int c3d_expand_lines(const TGfxVtxDyn *v, int nv, const float *mp, float width_px)
{
    /* The panel, not 320x240: this is the C3D backend, so the fallback (a mask without S4, whose
     * tgfx_set_viewport feed is what supplies s_vp) is the DEVICE resolution the interpreter would use.
     * A bottom-screen draw takes the bottom panel, whatever the top's viewport is. */
    int tw, th;
    float vw, vh;
    tgfx_target_size(&tw, &th);   /* an unfed viewport is the full target (turok_gfx.h) */
    if (s_c3d_bottom) { vw = (float) TGFX_BOTTOM_W; vh = (float) TGFX_BOTTOM_H; }
    else {
        vw = (s_vp[2] > 0) ? (float) s_vp[2] : (float) tw;
        vh = (s_vp[3] > 0) ? (float) s_vp[3] : (float) th;
    }
    const float hw = vw * 0.5f, hh = vh * 0.5f;
    const float n64_px = (width_px > 0.0f) ? width_px : 1.5f;   /* gfx_sp_line3d's (1.5 + wd/2), wd == 0 */
    const float half_px = n64_px * 0.5f * (vh / 240.0f);
    extern int g_turok_proj_is_2d;
    const int is2d = (g_turok_proj_is_2d != 0);
    const int top = !s_c3d_bottom;
    int i, n = 0;

    if (nv < 2) return 0;
    if (((nv / 2) * 6) > s_lncap) {
        const int nc = (nv / 2) * 6 + 64;
        TGfxVtxDyn *nd = (TGfxVtxDyn *) realloc(s_lnv, (size_t) nc * sizeof(*nd));
        if (!nd) return 0;
        s_lnv = nd; s_lncap = nc;
    }
    for (i = 0; i + 1 < nv; i += 2) {
        const TGfxVtxDyn *ea = &v[i], *eb = &v[i + 1];
        float ax, ay, az, aw, bx, by, bz, bw, dx, dy, len, nx, ny;
        /* The four corners live in their OWN array: the fan-out below writes s_lnv[n..n+5], so an
         * aliased corner would be overwritten before it is read (the S11 "half-width lines" bug
         * tgfx_gl.c documents at its q[4] — same trap, same fix). */
        TGfxVtxDyn q[4];
        static const float sgn[4] = { 1.0f, -1.0f, 1.0f, -1.0f };
        static const int   tri[6] = { 0, 1, 2, 1, 3, 2 };
        int k;

        ax = ea->x*mp[0] + ea->y*mp[4] + ea->z*mp[8]  + mp[12];
        ay = ea->x*mp[1] + ea->y*mp[5] + ea->z*mp[9]  + mp[13];
        az = ea->x*mp[2] + ea->y*mp[6] + ea->z*mp[10] + mp[14];
        aw = ea->x*mp[3] + ea->y*mp[7] + ea->z*mp[11] + mp[15];
        bx = eb->x*mp[0] + eb->y*mp[4] + eb->z*mp[8]  + mp[12];
        by = eb->x*mp[1] + eb->y*mp[5] + eb->z*mp[9]  + mp[13];
        bz = eb->x*mp[2] + eb->y*mp[6] + eb->z*mp[10] + mp[14];
        bw = eb->x*mp[3] + eb->y*mp[7] + eb->z*mp[11] + mp[15];
        if (aw <= 0.0f || bw <= 0.0f) continue;       /* behind the eye (gfx_sp_line3d) */
        /* The interpreter applied these two to the vertex's clip x before projecting it, so the
         * divide must happen AFTER them (see the note above). */
        if (top) {
            ax = c3d_aspect_adjust_x(ax, aw); if (is2d) ax = c3d_ws_pillarbox(ax);
            bx = c3d_aspect_adjust_x(bx, bw); if (is2d) bx = c3d_ws_pillarbox(bx);
        }
        ax /= aw; ay /= aw; az /= aw;
        bx /= bw; by /= bw; bz /= bw;

        dx = (bx - ax) * hw; dy = (by - ay) * hh;
        len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-6f) continue;                    /* degenerate segment */
        nx = (-dy / len) * half_px / hw;
        ny = ( dx / len) * half_px / hh;

        for (k = 0; k < 4; k++) {
            const TGfxVtxDyn *src = (k < 2) ? ea : eb;
            const float px = (k < 2) ? ax : bx, py = (k < 2) ? ay : by, pz = (k < 2) ? az : bz;
            q[k] = *src;
            q[k].x = px + sgn[k] * nx;
            q[k].y = py + sgn[k] * ny;
            q[k].z = pz;
        }
        for (k = 0; k < 6; k++) s_lnv[n + k] = q[tri[k]];
        n += 6;
    }
    return n;
}

/* ==================== the dynamic transport ====================
 *
 * A dynamic draw has no retained mesh: the game hands float vertices that change every frame. It shares
 * everything downstream of the vertex source with the world path (tgfx_draw_mesh_mvp): the same native
 * program, the same material plan staged at the same record-time marker and the same `NATF_WORLD` cmd,
 * so replay has one code path and a dynamic draw lands in stream order and per eye like a world section.
 * Only the vertex format differs: a TGfxVtxDyn is what the GPU reads (TGFX3DS_VF_DYN: float position
 * and texcoord, u8 colour), where a mesh vertex is TGFX3DS_VF_MESH.
 *
 * Units shared with the world path: the texcoord is the raw 10.5 value as a float (the material's
 * tex_scale carries `mult/65536/32/texW`), which is what a section's `TGfxVtxN64.s` holds, so the same
 * uv scale, half-texel bias and integer quantiser in `tgfx_c3d_apply_native_draw` serve both.
 *
 * Primitives: a triangle list. Quads and lines are fanned or expanded to triangles by the callers below;
 * any other primitive is refused, because a TRIANGLES draw of it would render garbage.
 *
 * No near-plane classification: a per-frame float list has no AABB, and the geometry on this transport
 * is screen-covering or billboard geometry that is clipped per triangle only. */
/* The shared submit of every dynamic consumer (world-space triangles, screen-space quads and lines):
 * stage the material plan and queue the caller's vertices as they are. The one place that decides the
 * viewport/clip rect and the queue flags, like the world mesh path.
 * `is2d` marks a screen-space draw: its vertices are already clip-space (so `mp` is the identity) and the
 * replay must use the MONO transform, not the eye's (TGFX3DS_NATF_2D). `screen_rect` marks a QUADS_NDC
 * rect, which takes the full-panel viewport and only the scissor (turok_gfx.h, CLIP-RECT UNITS). */
/* The clip rect a dynamic draw queues: the game's viewport + scissor (3DS-6 iter 132: a native draw must
 * not fall back to the full panel when the RDP viewport/scissor is narrower), except that a screen-space
 * rect and an unfed viewport take the full panel. A zero rect is applyViewport's full-panel default; the
 * stored rects are in the panel's logical 400x240 units. */
static const int *c3d_dyn_clip(int screen_rect, int vp[4])
{
    if (screen_rect || s_vp[2] <= 0 || s_vp[3] <= 0) { vp[0] = vp[1] = vp[2] = vp[3] = 0; }
    else { vp[0] = s_vp[0]; vp[1] = s_vp[1]; vp[2] = s_vp[2]; vp[3] = s_vp[3]; }
    return (s_sc[2] > 0 && s_sc[3] > 0) ? s_sc : NULL;
}
static void c3d_dyn_submit(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat,
                           const float *mp, int is2d, int screen_rect)
{
    int mi, i, vp[4];
    const int *sc;
    uint32_t flags = TGFX3DS_NATF_WORLD | (is2d ? TGFX3DS_NATF_2D : 0u), depth = 0xFFFFFFFFu;
    /* Same request as the world path, same reason: the per-draw fog factor (plan mode 2) is a function
     * of this draw's vertices and mp. */
    s_frame_draw++;          /* keep the frame's draw ordinal unique across both transports */
    HWI_ZONE_BEGIN(mat);
    mi = c3d_native_stage_mat(&s_dyn_pm, mat, v, TGFX3DS_VF_DYN, nv, mp);
    HWI_ZONE_END(mat);
    if (!mi) {
        { extern int g_cfg_debug; static int s_nm;
          if (g_cfg_debug && s_nm < 4) {
              char lb[128];
              snprintf(lb, sizeof lb, "[tgfx3ds] native dyn: NO PLAN cc=%u verts=%d",
                       (unsigned) mat->key.combine, nv);
              plat3dsBootLog(lb); s_nm++;
          } }
        return;
    }
    if (mat->key.flags & TGFX_MF_SHOT) {   /* its view depth: a trail's is its head's, the farthest */
        float d = 0.0f;
        for (i = 0; i < nv; i++) d = fmaxf(d, v[i].x * mp[3] + v[i].y * mp[7] + v[i].z * mp[11] + mp[15]);
        flags |= TGFX3DS_NATF_SHOT;
        depth = (uint32_t) fminf(16.0f * d, 1.0e6f);
    }
    sc = c3d_dyn_clip(screen_rect, vp);
    if (!gfx_citro3d_native_queue(v, TGFX3DS_VF_DYN, nv, mp, depth, flags,
                                  NULL, 1.0f, 1.0f, vp[0], vp[1], vp[2], vp[3], sc, mi)) {
        if (!s_exp_bad++) plat3dsBootLog("[tgfx3ds] native dyn: QUEUE REJECTED (cmd/vbo budget)");
        return;
    }
    HWI_COUNT(dyn, 1);
    { extern int g_cfg_debug; static int s_ok;
      if (g_cfg_debug && s_ok < 8) {
          char lb[160];
          snprintf(lb, sizeof lb, "[tgfx3ds] native dyn QUEUED nv=%d mat=%d cc=%u%s",
                   nv, mi, (unsigned) mat->key.combine, is2d ? " 2d" : "");
          plat3dsBootLog(lb); s_ok++;
      } }
}

void tgfx_draw_dyn_mvp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat,
                       const float *mp, int prim)
{
    /* ★ 3DS-7d: LINES take PAIRS, so the minimum is 2, not 3. The S11 map stages one vertex per
     * segment ENDPOINT (map.c MAP_LINE appends two), and a scope that happens to carry a single
     * segment (a two-region map) is legal — the shared `nv < 3` guard silently dropped it. Every
     * other primitive below still refuses fewer than 3 at its own branch. */
    if (!s_nat_ready || !v || !mat || !mp || nv < 2) return;
    /* ★★ 3DS-7c (S10/S13) — SCREEN-SPACE QUADS. The caller's 4 verts are ALREADY clip-space
     * (`ul, ll, ur, lr`; the game builds them with `tgfx_hud_ndc`), so the GL arm draws them under an
     * IDENTITY MVP with culling off and no uv bias (tgfx_gl.c:2785-2805). PICA has no quad primitive in
     * this transport — the replay issues GPU_TRIANGLES — so the quad is fanned into the interpreter's own
     * two triangles ((ul,ll,ur) + (ll,lr,ur), gfx_pc.cpp gfx_dp_texture_rectangle) here, at RECORD time,
     * and submitted as a 6-vertex list. The identity `mp` is passed through to the queue so the replay's
     * `c3d_native_mvp` composes `tf x I` = the panel transform alone, exactly like a Fast3D texrect whose
     * verts are handed to buildTransform. */
    if (prim == TGFX_PRIM_QUADS_NDC) {
        static const int tri[6] = { 0, 1, 2, 1, 3, 2 };
        TGfxVtxDyn six[6];
        float id[16];
        int k;
        if (nv < 4) return;
        for (k = 0; k < 6; k++) six[k] = v[tri[k]];
        memset(id, 0, sizeof id);
        id[0] = id[5] = id[10] = id[15] = 1.0f;   /* column-major identity (the same either way up) */
        c3d_dyn_submit(six, 6, mat, id, 1, 1);
        return;
    }
    if (prim == TGFX_PRIM_LINES) {
        /* ★ 3DS-7d (S11) — the automap. Expand the segments to screen-space quads with the
         * interpreter's own formula (c3d_expand_lines), then submit the resulting triangle list as a
         * SCREEN-SPACE (2-D) draw: identity MVP, the MONO transform on replay and no half-texel bias,
         * exactly like the QUADS_NDC branch above — a line quad has no facing and no parallax, and the
         * Fast3D arm flattens the same draws (the map's projection is ortho, gfx_citro3d.cpp:2586). */
        float id[16];
        const int n = c3d_expand_lines(v, nv, mp, 0.0f);   /* wd == 0 at every Turok call site */
        { extern int g_cfg_debug; static int s_ll;
          /* ★ 3DS-7d acceptance — BOTH MATRIX SCOPES. The map stages one LINES batch per scope
           * (map.c:1007 the mMap region/player/enemy batch, :1054 the mIdent compass batch), so a
           * boot with the map open must show a PER-FRAME pair of these lines with very different
           * segment counts (hundreds vs six). One number would be a half-transport (the iter-132
           * clip-rect class), so this is the observation the box asks for, not a guess. */
          if (g_cfg_debug && s_ll < 16) {
              char lb[160];
              snprintf(lb, sizeof lb, "[tgfx3ds] native lines QUEUED segs=%d nv=%d quads=%d 2d",
                       nv / 2, nv, n / 6);
              plat3dsBootLog(lb); s_ll++;
          } }
        if (n < 3 || !mat) return;
        memset(id, 0, sizeof id);
        id[0] = id[5] = id[10] = id[15] = 1.0f;
        c3d_dyn_submit(s_lnv, n, mat, id, 1, 0);
        return;
    }
    if (prim != TGFX_PRIM_TRIS) {
        /* Refuse rather than draw a strip/quad/line list as independent triangles (garbage). */
        { extern int g_cfg_debug;
          static int s_pl;
          if (g_cfg_debug && s_pl < 3) {
              char lb[128];
              snprintf(lb, sizeof lb, "[tgfx3ds] native dyn: prim=%d not implemented (draw skipped)", prim);
              plat3dsBootLog(lb); s_pl++;
          } }
        return;
    }
    /* An orthographic matrix (its w row is 0 0 0 1) is the screen's own space, whatever is drawn with it: the menus'
     * highlight bar. It has no depth, so both eyes see it in one place, like the text on it. */
    c3d_dyn_submit(v, nv, mat, mp, !s_c3d_bottom && !mp[3] && !mp[7] && !mp[11], 0);
}

/* ============================ 2D ============================ */
/* ★ 3DS-7c — the HAL's immediate 2-D path, mirroring tgfx_gl.c's `tgfx_2d_begin`/`emit_quad`: the caller
 * supplies N64 SCREEN PIXELS under the ortho that `tgfx_2d_begin(w,h)` declares, and the backend turns
 * each rect into the same screen-space quad the staged S10 consumer stages. (The game's HUD does NOT use
 * this path — it stages through `tgfx_native_stage_dyn_state` so its draws replay at their DL marker; the
 * frame-clear bands below are its caller.) */
static int s_2d_w = 320, s_2d_h = 240;
void tgfx_2d_begin(int w, int h) { if (w > 0) s_2d_w = w; if (h > 0) s_2d_h = h; }
static void c3d_2d_quad(TGfxTex t, float x, float y, float w, float h,
                        float u0, float v0, float u1, float v1, const uint8_t rgba[4], TGfxRender rm)
{
    TGfxVtxDyn q[4];
    TGfxMaterial m;
    const float x1 = x + w, y1 = y + h;
    const float hw = 0.5f * (float) s_2d_w, hh = 0.5f * (float) s_2d_h;
    /* the tgfx_2d_begin ortho (pixel -> NDC), evaluated on the CPU because the transport's 2-D branch
     * takes clip-space vertices and an identity `mp`. */
    q[0].x = x / hw - 1.0f;  q[0].y = 1.0f - y / hh;   q[0].u = u0; q[0].v = v0; q[0].z = 0.0f;
    q[1].x = x / hw - 1.0f;  q[1].y = 1.0f - y1 / hh;  q[1].u = u0; q[1].v = v1; q[1].z = 0.0f;
    q[2].x = x1 / hw - 1.0f; q[2].y = 1.0f - y / hh;   q[2].u = u1; q[2].v = v0; q[2].z = 0.0f;
    q[3].x = x1 / hw - 1.0f; q[3].y = 1.0f - y1 / hh;  q[3].u = u1; q[3].v = v1; q[3].z = 0.0f;
    memset(&m, 0, sizeof m);
    m.key.render = (uint16_t) rm;
    m.key.combine = (t != TGFX_NULL) ? (uint16_t) TGFX_CC_MODULATERGBA : (uint16_t) TGFX_CC_PRIMITIVE;
    m.key.flags = (t != TGFX_NULL) ? (uint32_t) (TGFX_MF_CLAMP_S | TGFX_MF_CLAMP_T) : 0u;
    m.tex = t;
    m.tex1 = TGFX_NULL;
    memcpy(m.prim, rgba, 4);
    m.env[0] = m.env[1] = m.env[2] = m.env[3] = 255;
    m.prim_lod = 0;
    m.tex_scale_s = 1.0f; m.tex_scale_t = 1.0f;
    m.tex_q_s = 0.0f; m.tex_q_t = 0.0f;
    { int i; for (i = 0; i < 4; i++) memcpy(q[i].rgba, rgba, 4); }
    /* ★ P5 STEP 6 (iter 309) — `tgfx_draw_dyn_mvp` rejects a NULL `mp` (its top guard), so the old
     * `(const float *) 0` here made every tgfx_2d_fill a silent NO-OP on C3D. The
     * QUADS_NDC branch never reads `mp` (it uses its own identity), so pass an explicit identity to
     * satisfy the guard. This is what lets the P5 letterbox band clear reuse this fill path. */
    { static const float ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
      tgfx_draw_dyn_mvp(q, 4, &m, ident, TGFX_PRIM_QUADS_NDC); }
}
void tgfx_2d_fill(float x, float y, float w, float h, const uint8_t rgba[4], TGfxRender rm) {
    c3d_2d_quad(TGFX_NULL, x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, rgba, rm);
}

/* ★★ P5 STEP 6 (iter 309) — the LETTERBOX band transport. `C3D_FrameBufClear` (what
 * C3D_RenderTargetClear inlines) is a `GX_MemoryFill` over the framebuffer's backing memory, so it
 * ignores the scissor and cannot clear a band (measured: findings/p5-the-c3d-depth-reset-has-its-
 * executor-and-the-band-clear-cannot-be-a-scissored-clear.md). For a letterboxed frame the fog wash is
 * 2-3 bands (black bar / fog band / black bar), so draw each band as an OPAQUE screen-space quad through
 * the same dynamic transport S10/S13 use, STAGED at record time (this runs from tgfx_frame_clear_apply at
 * frame-open) so the quads land in sCmds BEFORE the world's first draw — the stream position the reference
 * arm's fill rects occupied. The frame owner still clears the whole target black first; the quads paint the
 * fog band over it. The black bars need no quad (the clear is already black) but are drawn anyway so the
 * native arm matches the reference's clear-all-bands behaviour exactly.
 *
 * ★ The 2-D render modes disable depth on GL (tgfx_gl.c:1317-1320) but `c3d_plan_build` otherwise takes
 * depth from the interpreter's LIVE word (`s_dp_test`), which at frame-open still holds the PREVIOUS
 * frame's last draw — so depth is forced off here and restored. The band is opaque (alpha 255), so even
 * though PASS_CLD_SURF_2D leaves blending on, src_alpha*1 + dst*0 == the band colour exactly (a
 * mathematical no-op, not a coverage compromise). The band quads are screen-space rects, so they take the
 * full-panel viewport by convention (c3d_dyn_clip); the scissor is still the stored one (stale at
 * frame-open, e.g. last frame's letterbox band), so it is switched off and restored. */
static void c3d_stage_frame_clear_bands(void)
{
    int i;
    int sv_t = s_dp_test, sv_w = s_dp_write, sv_c = s_cycle_2cyc;
    int sv_sc[4];
    if (!s_nat_ready || s_fcbandn <= 0) return;
    memcpy(sv_sc, s_sc, sizeof sv_sc);
    s_dp_test = 0; s_dp_write = 0; s_cycle_2cyc = 0;   /* a fill rect is 1-cycle, like the reference */
    s_sc[0] = s_sc[1] = s_sc[2] = s_sc[3] = 0;
    tgfx_2d_begin(TGFX_SCREEN_WD, TGFX_SCREEN_HT);
    for (i = 0; i < s_fcbandn; i++) {
        uint32_t a8 = c3d_fill5551_to_rgba8(s_fcbands[i].fill5551);
        uint8_t rgba[4];
        rgba[0] = (uint8_t) ((a8 >> 24) & 0xff);
        rgba[1] = (uint8_t) ((a8 >> 16) & 0xff);
        rgba[2] = (uint8_t) ((a8 >>  8) & 0xff);
        rgba[3] = 255;
        tgfx_2d_fill((float) s_fcbands[i].x0, (float) s_fcbands[i].y0,
                     (float) (s_fcbands[i].x1 - s_fcbands[i].x0),
                     (float) (s_fcbands[i].y1 - s_fcbands[i].y0),
                     rgba, TGFX_RM_PASS_CLD_SURF_2D);
    }
    s_dp_test = sv_t; s_dp_write = sv_w; s_cycle_2cyc = sv_c;
    memcpy(s_sc, sv_sc, sizeof sv_sc);
}
void tgfx_2d_end(void) { }

/* ============================ render targets / queries ============================ */
