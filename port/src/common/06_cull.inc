/* === 06_cull.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The section frustum cull: the planes, the box tests, the stage-time stereo X and near tests
 * (stagecull), the union pre-cull and the host census surface over the same predicate.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ section frustum cull ============================
 * The N64 culled sections on the RSP: geometry.c loaded a section's 8 bounding-box vertices and issued
 * gSPCullDisplayList, which skips the section's display list when all 8 are outside the same clip plane
 * (BOUNDS_CHECK_THRESHOLD: sections of more than 24 vertices). The native path staged every section and
 * the backends drew them: 12-106 draws a frame at the benchmark warps lie wholly outside the view.
 *
 * A mesh draw is tested here, at stage time: the mesh's object-space AABB
 * (tgfx_mesh_bounds) goes through the draw's own MP, and the draw is dropped only when all 8 corners are
 * outside the same plane that the backend itself clips or drops on. A half-space is convex, so the whole
 * box, and every triangle in it, is outside, and the image does not change. The planes:
 *   x, y   -w <= x, y <= w: GL and PICA both clip to them. The test keeps a margin of 2^-13 of the
 *          terms' magnitude (|x*mp[0]| + ... + |mp[12]| plus the same for w, bounded once per draw from
 *          the box's largest coordinates): PICA evaluates the MP in f24 with truncated uniforms, so a
 *          box float32 puts barely outside could still reach an edge pixel there. A margin only culls
 *          less, so both backends use it. x is left out when something moves x after the MP: the X
 *          aspect adjustment (identity in play) and, on the 3DS, the stereo shear, whose x planes
 *          turok_native_stereo_x_culled tests per eye at replay; a 3DS warp zoom below 1 widens x and y.
 *   near   the backends' own BEHIND drop (tgfx_mesh_near_state, z + w*(1+GB) < 0). A box that is only
 *          behind the near plane is confirmed with that same function, so the decision is theirs.
 * There is no far plane: the PC GL context runs with GL_DEPTH_CLAMP (gfx_opengl.cpp), so a mesh beyond
 * it is still drawn there, at the clamped depth and fully fogged. (PICA does clip it, but at the
 * benchmark warps a far test with a margin for the shader's f24 rounding culled nothing more.)
 *
 * Render-only: the game side (instance visibility, AI) is untouched. The record is still written, as
 * TGFX_STAGE_CULLED with its mesh, material, MP and fog/depth/aspect state: the retain/section caches
 * that read a staged draw back (tgfx_native_staged_get) capture a culled section like a drawn one and
 * their replays re-test it, and the light publish still runs (it advances the coefficient cache). The
 * lights are not snapshotted and the replay skips the record, so its setters do not run either: every
 * drawn record applies its own complete state before it draws, so a skipped record's setters are
 * overwritten unread. The one exception is the last record of a replay batch, whose state outlives the
 * batch (tgfx_hud_ndc reads the aspect at stage time, the 3DS letterbox bands read the depth state at
 * frame open): a culled last record applies its captured state (see tgfx_native_replay). Nothing outside
 * a draw reads the backend's lights.
 * turok.dev.cfg `sectcull`: 0 = off, 1 = every mesh (default), 2 = meshes of more than 24 vertices only
 * (the N64's set). */
#define SCULL_XN 0x01u
#define SCULL_XP 0x02u
#define SCULL_YN 0x04u
#define SCULL_YP 0x08u
#define SCULL_NEAR 0x10u
#define SCULL_ABS(v) __builtin_fabsf(v)   /* vabs.f32; no compare */
#define SCULL_ABSMAX(a, b) (SCULL_ABS(a) > SCULL_ABS(b) ? SCULL_ABS(a) : SCULL_ABS(b))
/* The planes the section cull tests for THIS draw state: the aspect gate (the backends read
 * arat == 0 as 1 — gl/03_frame_state.inc, tgfx_c3d.c — so does the identity test) and, on the
 * 3DS, the stereo shear (x moves after the MP; turok_native_stereo_x_culled tests those planes
 * per eye at replay) and a warp zoom below 1 (widens x and y). Split out of
 * turok_native_mesh_culled unchanged so the TUROK_NODECENSUS box test (host) runs the SAME plane
 * set as the shipped per-mesh test — one test, one place. */
static unsigned turok_native_cull_planes(const TGfxDrawState *st)
{
    unsigned planes = SCULL_XN | SCULL_XP | SCULL_YN | SCULL_YP | SCULL_NEAR;
    const float rat = (st->arat != 0.0f) ? st->arat : 1.0f;
    if (!st->afb && (st->ao != 0.0f || st->asc != rat)) planes &= ~(SCULL_XN | SCULL_XP);
#if defined(PLATFORM_3DS)
    {
        extern int gfx3dsStereoActive(void);
        extern float g_turok_warp_zoom;
        if (gfx3dsStereoActive()) planes &= ~(SCULL_XN | SCULL_XP);
        if (g_turok_warp_zoom < 1.0f) planes &= ~(SCULL_XN | SCULL_XP | SCULL_YN | SCULL_YP);
    }
#endif
    return planes;
}

/* The 8-corner clip test on an object-space AABB: returns the surviving plane mask (0 = the box
 * is not wholly outside any single plane). The margin bounds PICA's f24 MVP exactly as before,
 * bounded once per box from its largest coordinates: |x|max*|mp[0]| + |y|max*|mp[4]| +
 * |z|max*|mp[8]| + |mp[12]|, plus the same for w. The NEAR-only confirmation stays with the
 * caller because it is mesh-specific (tgfx_mesh_near_state).
 *
 * `near_margin` (M5, review of 0fc236c) is EXTRA slack on the near plane, used only by the union
 * pre-cull, which has no mesh to run the per-mesh near confirmation on — see
 * tgfx_native_union_culled. The shipped per-mesh path passes 0.0f, which is bit-identical to the
 * previous `>= 0.0f`: IEEE-754 compares -0.0 equal to 0.0, so `x >= -0.0f` and `x >= 0.0f` agree
 * for every x (including -0.0) and disagree for none. */
static unsigned turok_native_box_outside(const float *mn, const float *mx, unsigned planes, const float *mp,
                                         float near_margin)
{
    const float nez = -near_margin;   /* hoisted: the shipped path folds this to -0.0f */
    float ex, ey;
    int c;
    {   /* per-draw bound of the terms' magnitude: |x|max*|mp[0]| + |y|max*|mp[4]| + |z|max*|mp[8]| + |mp[12]| */
        const float ax = SCULL_ABSMAX(mn[0], mx[0]), ay = SCULL_ABSMAX(mn[1], mx[1]), az = SCULL_ABSMAX(mn[2], mx[2]);
        const float bw = ax * SCULL_ABS(mp[3]) + ay * SCULL_ABS(mp[7]) + az * SCULL_ABS(mp[11]) + SCULL_ABS(mp[15]);
        ex = (ax * SCULL_ABS(mp[0]) + ay * SCULL_ABS(mp[4]) + az * SCULL_ABS(mp[8]) + SCULL_ABS(mp[12]) + bw)
             * (1.0f / 8192.0f);
        ey = (ax * SCULL_ABS(mp[1]) + ay * SCULL_ABS(mp[5]) + az * SCULL_ABS(mp[9]) + SCULL_ABS(mp[13]) + bw)
             * (1.0f / 8192.0f);
    }
    /* @vfp-exempt R3 — clip-space plane tests are float compares by nature; <= 8 corners x 5 per staged
     * mesh draw, early exit once no plane is left. measured cpu -0.12..-2.43 ms/frame net (Old 3DS
     * timedemo A/B, docs/merge-evidence/p3-sectioncull.md). Verified 2026-12-09. */
    for (c = 0; c < 8; c++) {
        const float x = (c & 1) ? mx[0] : mn[0], y = (c & 2) ? mx[1] : mn[1], z = (c & 4) ? mx[2] : mn[2];
        const float cx = x * mp[0] + y * mp[4] + z * mp[8]  + mp[12];
        const float cy = x * mp[1] + y * mp[5] + z * mp[9]  + mp[13];
        const float cz = x * mp[2] + y * mp[6] + z * mp[10] + mp[14];
        const float cw = x * mp[3] + y * mp[7] + z * mp[11] + mp[15];
        unsigned out = 0;
        if (cx + cw < -ex) out |= SCULL_XN;
        if (cx - cw >  ex) out |= SCULL_XP;
        if (cy + cw < -ey) out |= SCULL_YN;
        if (cy - cw >  ey) out |= SCULL_YP;
        if (!(cz + cw * (1.0f + TGFX_NEAR_GB) >= nez)) out |= SCULL_NEAR;
        planes &= out;
        if (!planes) return 0;  /* no plane has every corner so far outside it */
    }
    return planes;
}

/* The two-eye X test on an object-space box (see turok_native_stereo_x_culled for the derivation). 1 = every
 * corner is outside one x plane for the left eye and outside one for the right. */
static int turok_native_stereo_x_box(const float *mn, const float *mx, const float *mp, float sa, float sb)
{
    float ex;
    unsigned pl = SCULL_XN | SCULL_XP, pr = SCULL_XN | SCULL_XP;
    int c;
    {
        const float ax = SCULL_ABSMAX(mn[0], mx[0]), ay = SCULL_ABSMAX(mn[1], mx[1]);
        const float az = SCULL_ABSMAX(mn[2], mx[2]);
        const float bx = ax * SCULL_ABS(mp[0]) + ay * SCULL_ABS(mp[4]) + az * SCULL_ABS(mp[8])
                       + SCULL_ABS(mp[12]);
        const float bz = ax * SCULL_ABS(mp[2]) + ay * SCULL_ABS(mp[6]) + az * SCULL_ABS(mp[10])
                       + SCULL_ABS(mp[14]);
        const float bw = ax * SCULL_ABS(mp[3]) + ay * SCULL_ABS(mp[7]) + az * SCULL_ABS(mp[11])
                       + SCULL_ABS(mp[15]);
        ex = (bx + bw + SCULL_ABS(sa) * (bz + bw) + 2.0f * SCULL_ABS(sb) * bw) * (1.0f / 8192.0f);
    }
    /* @vfp-exempt R3 — clip-space plane tests are float compares by nature; <= 8 corners x 4 per drawn
     * mesh record while stereo is on, early exit once an eye has no plane left. measured n/a (the Old
     * 3DS A/B is listed in docs/merge-evidence/p3-cull2.md). Verified 2026-12-10. */
    for (c = 0; c < 8; c++) {
        const float x = (c & 1) ? mx[0] : mn[0], y = (c & 2) ? mx[1] : mn[1], z = (c & 4) ? mx[2] : mn[2];
        const float cx = x * mp[0] + y * mp[4] + z * mp[8]  + mp[12];
        const float cz = x * mp[2] + y * mp[6] + z * mp[10] + mp[14];
        const float cw = x * mp[3] + y * mp[7] + z * mp[11] + mp[15];
        const float sh = sa * (0.5f * (cz - cw)) + sb * cw;
        const float ul = cx + sh, ur = cx - sh;
        unsigned ol = 0, orr = 0;
        if (ul + cw < -ex) ol |= SCULL_XN;
        if (ul - cw >  ex) ol |= SCULL_XP;
        if (ur + cw < -ex) orr |= SCULL_XN;
        if (ur - cw >  ex) orr |= SCULL_XP;
        pl &= ol; pr &= orr;
        if (!pl || !pr) return 0;
    }
    return 1;
}

/* turok_native_box_outside (near_margin 0) and turok_native_stereo_x_box in one pass over the corners: the
 * same expressions and margins, so the same two answers (TUROK_SELFTEST=stagecull compares them). Returns the
 * surviving plane mask; *xculled = the two-eye verdict. */
static unsigned turok_native_box_outside_both(const float *mn, const float *mx, unsigned planes, const float *mp,
                                              float sa, float sb, int *xculled)
{
    float ex, ey, sx;
    unsigned pl = SCULL_XN | SCULL_XP, pr = SCULL_XN | SCULL_XP;
    int c;
    {
        const float ax = SCULL_ABSMAX(mn[0], mx[0]), ay = SCULL_ABSMAX(mn[1], mx[1]), az = SCULL_ABSMAX(mn[2], mx[2]);
        const float bx = ax * SCULL_ABS(mp[0]) + ay * SCULL_ABS(mp[4]) + az * SCULL_ABS(mp[8]) + SCULL_ABS(mp[12]);
        const float by = ax * SCULL_ABS(mp[1]) + ay * SCULL_ABS(mp[5]) + az * SCULL_ABS(mp[9]) + SCULL_ABS(mp[13]);
        const float bz = ax * SCULL_ABS(mp[2]) + ay * SCULL_ABS(mp[6]) + az * SCULL_ABS(mp[10]) + SCULL_ABS(mp[14]);
        const float bw = ax * SCULL_ABS(mp[3]) + ay * SCULL_ABS(mp[7]) + az * SCULL_ABS(mp[11]) + SCULL_ABS(mp[15]);
        ex = (bx + bw) * (1.0f / 8192.0f);
        ey = (by + bw) * (1.0f / 8192.0f);
        sx = (bx + bw + SCULL_ABS(sa) * (bz + bw) + 2.0f * SCULL_ABS(sb) * bw) * (1.0f / 8192.0f);
    }
    /* @vfp-exempt R3 — the two tests above in one pass; <= 8 corners per staged mesh draw while stereo is on,
     * early exit once neither test can still cull. measured n/a (device A/B pending). Verified 2026-12-16. */
    for (c = 0; c < 8; c++) {
        const float x = (c & 1) ? mx[0] : mn[0], y = (c & 2) ? mx[1] : mn[1], z = (c & 4) ? mx[2] : mn[2];
        const float cx = x * mp[0] + y * mp[4] + z * mp[8]  + mp[12];
        const float cz = x * mp[2] + y * mp[6] + z * mp[10] + mp[14];
        const float cw = x * mp[3] + y * mp[7] + z * mp[11] + mp[15];
        if (planes) {
            const float cy = x * mp[1] + y * mp[5] + z * mp[9] + mp[13];
            unsigned out = 0;
            if (cx + cw < -ex) out |= SCULL_XN;
            if (cx - cw >  ex) out |= SCULL_XP;
            if (cy + cw < -ey) out |= SCULL_YN;
            if (cy - cw >  ey) out |= SCULL_YP;
            if (!(cz + cw * (1.0f + TGFX_NEAR_GB) >= -0.0f)) out |= SCULL_NEAR;
            planes &= out;
        }
        if (pl | pr) {
            const float sh = sa * (0.5f * (cz - cw)) + sb * cw;
            const float ul = cx + sh, ur = cx - sh;
            unsigned ol = 0, orr = 0;
            if (ul + cw < -sx) ol |= SCULL_XN;
            if (ul - cw >  sx) ol |= SCULL_XP;
            if (ur + cw < -sx) orr |= SCULL_XN;
            if (ur - cw >  sx) orr |= SCULL_XP;
            pl &= ol; pr &= orr;
            if (!pl || !pr) pl = pr = 0;
        }
        if (!planes && !pl) break;
    }
    *xculled = pl != 0;
    return planes;
}

/* ---- cfg stagecull: the replay's stereo X and near tests answered at stage time ---------------------------
 * The slider and eye shear hold for the whole frame (gfx_3ds latches both before staging; a menu change to
 * the shear applies from the next frame), so the stage test sees what the replay test would. Meshes rewritten
 * after creation (morph destinations) keep both replay tests. */
#if defined(PLATFORM_3DS)

/* Whether the replay's stereo test would run for this mesh and state, and with which shear. */
static int turok_native_sc_shear(TGfxMesh m, const TGfxDrawState *st, float *sa, float *sb)
{
    extern float g_turok_warp_zoom;
    extern int gfx_citro3d_eye_shear(float *a, float *b);
    const float rat = (st->arat != 0.0f) ? st->arat : 1.0f;
    if (!gfx_citro3d_eye_shear(sa, sb) || g_turok_warp_zoom < 1.0f) return 0;
    if (!st->afb && (st->ao != 0.0f || st->asc != rat)) return 0;
    return !tgfx_mesh_is_dynamic(m);
}

static void turok_native_sc_mark(TGfxNativeDraw *d, const TGfxDrawState *st)
{
    extern int g_cfg_sectcull;
    const float *mn, *mx;
    (void) st;
    if (!g_cfg_stagecull || !g_cfg_sectcull) return;
    if (tgfx_mesh_bounds(d->mesh, &mn, &mx) <= 0 || tgfx_mesh_is_dynamic(d->mesh)) return;
    d->tested = 1;
}
#else
#define turok_native_sc_mark(d, st) ((void) 0)
#endif

static int turok_native_mesh_culled(TGfxMesh m, const float *mp, const TGfxDrawState *st)
{
    extern int g_cfg_sectcull;
    const float *mn, *mx;
    unsigned planes, mask;
    int nv;

    if (!g_cfg_sectcull) return 0;
    nv = tgfx_mesh_bounds(m, &mn, &mx);
    if (nv <= 0) return 0;
    planes = turok_native_cull_planes(st);
#if defined(PLATFORM_3DS)
    {
        float sa, sb;
        if (g_cfg_stagecull && turok_native_sc_shear(m, st, &sa, &sb)) {
            int x;
            mask = turok_native_box_outside_both(mn, mx, planes, mp, sa, sb, &x);
            if (x) return 1;
        } else
            mask = turok_native_box_outside(mn, mx, planes, mp, 0.0f);
    }
#else
    mask = turok_native_box_outside(mn, mx, planes, mp, 0.0f);
#endif
    if (mask == 0) return 0;
    if (mask == SCULL_NEAR) return tgfx_mesh_near_state(m, mp) == TGFX_NEAR_BEHIND;
    return 1;
}

/* Union-AABB pre-cull test (SPEC_HOTLOOP_NEXT item 1): an object-space AABB (a part or node
 * union, in the same node-local space the stage-time MP maps) against THE ONE shipped section
 * predicate — same planes, same margins, same MP cache, same sectcull gates. Returns 1 = wholly
 * outside (every section box inside it is individually culled), 0 = not, -1 = untestable
 * (sectcull off, or no bounds: `nv` is the min vertex count of the sections in the box).
 *
 * WHY the verdict implies per-section cull, plane by plane — this is the correctness claim the
 * whole lever rests on, and TUROK_NODECENSUS re-measures it as viol/contain on every warp:
 *  - X/Y: the union box CONTAINS every section box, so its ex/ey margins (bounded from the
 *    union's own coordinate magnitudes) are >= a section's. Being outside a plane by more than
 *    the union's margin implies being outside it by more than the section's, so the section's own
 *    test marks the same plane.
 *  - NEAR: the shipped per-mesh path does not trust the corner test alone — a NEAR-only mask is
 *    confirmed with tgfx_mesh_near_state(), which re-evaluates the same expression on the MESH's
 *    own 8 AABB corners. The union has no mesh to confirm with, and both evaluations are float: a
 *    section corner can round that expression to exactly >= 0 where the union corners rounded < 0,
 *    which would claim a cull the shipped test would not. So the union passes a near margin of the
 *    same 2^-13-of-|MVP| form as ex/ey, scaled by 3 to pay for BOTH float evaluations (the bound is
 *    derived at the computation below), making it STRICTLY conservative on near-only: a box that is
 *    near-only-outside inside the margin is not claimed. The union then culls less than it could,
 *    never more than the sections do. */
int tgfx_native_union_culled(const float *mn, const float *mx, int nv)
{
    extern int g_cfg_sectcull;
    unsigned planes, mask;
    float mp[16], ez;
    if (!g_cfg_sectcull || nv <= 0) return -1;
    planes = turok_native_cull_planes(tgfx_drawstate_get_frame());
    turok_native_mtx_get_mp(mp);
    {   /* the near-plane slack, bounded exactly as ex/ey are, TIMES THREE.
         *
         * Two float evaluations have to be bridged here, not one, because the union has no mesh to
         * confirm with: (a) the union corner value the union test actually computed, and (b) the
         * SECTION corner value the shipped per-mesh test would have computed. Each can differ from
         * the exact linear form f by at most eps*S(box), with S(box) the sum of the terms'
         * magnitudes for that box and eps = 2^-13 the same margin constant ex/ey use (which is
         * ~1000x the true f32 dot-product error, so the bound is generous, not tight).
         *
         * The near clip form is linear in (x,y,z) and the section box is inside the union box, so
         * the maximum of f over the section box is at most its maximum over the union's corners:
         *     max_section g  <=  max_union f + eps*S_section            [containment + linearity]
         *                  <=  max_union g + eps*S_union + eps*S_section
         * and the union claims NEAR only when max_union g < -k*eps*S_union, hence
         *     max_section g  <  (2 - k) * eps * S_union        [S_section <= S_union]
         * which is STRICTLY negative — i.e. the section's own `>= 0` test marks the plane — only for
         * k > 2. k = 3 is the smallest integer that closes the implication strictly, so it is what
         * the margin uses. With k = 1 (the first cut of this fix) the two single-evaluation errors
         * were not both paid for, and the claim rested on the census rather than on the bound. */
        const float ax = SCULL_ABSMAX(mn[0], mx[0]), ay = SCULL_ABSMAX(mn[1], mx[1]), az = SCULL_ABSMAX(mn[2], mx[2]);
        const float bw = ax * SCULL_ABS(mp[3]) + ay * SCULL_ABS(mp[7]) + az * SCULL_ABS(mp[11]) + SCULL_ABS(mp[15]);
        ez = (ax * SCULL_ABS(mp[2]) + ay * SCULL_ABS(mp[6]) + az * SCULL_ABS(mp[10]) + SCULL_ABS(mp[14])
              + (1.0f + TGFX_NEAR_GB) * bw) * (3.0f / 8192.0f);
    }
    mask = turok_native_box_outside(mn, mx, planes, mp, ez);
    return mask != 0u;
}

#if defined(PLATFORM_3DS)
/* The x planes under the stereo shear, for a mesh record the stage-time test kept. Each eye's panel x
 * is out.y = -x + s*(A*z' + B*w) (buildTransform row 1, s = -1 left / +1 right, z' = (z - w)/2 the
 * PICA depth remap c3d_native_mvp folds in), so eye s sees the box only if u = x - s*(A*z' + B*w)
 * stays within -w..w. The record is culled when every corner is outside one x plane for the left eye
 * and outside one x plane for the right eye. A, B come from gfx_citro3d_eye_shear at replay: the
 * options menu can change the shear after the world is staged (UpdatePause runs late in the build),
 * and no game code runs between the replay and gfx_citro3d_end_frame. A warp zoom of 1 or more only
 * scales x, so the test holds for it. The margin bounds PICA's f24 MVP and the right eye's added
 * delta (2*A*z' + 2*B*w) as the stage-time test does. */
static int turok_native_stereo_x_culled(const TGfxNativeDraw *d)
{
    extern int g_cfg_sectcull;
    extern float g_turok_warp_zoom;
    extern int gfx_citro3d_eye_shear(float *a, float *b);
    const float *mn, *mx;
    float sa, sb;
    int nv;

    if (!g_cfg_sectcull || !gfx_citro3d_eye_shear(&sa, &sb) || g_turok_warp_zoom < 1.0f) return 0;
    {
        const float rat = (d->st_arat != 0.0f) ? d->st_arat : 1.0f;
        if (!d->st_afb && (d->st_ao != 0.0f || d->st_asc != rat)) return 0;
    }
    nv = tgfx_mesh_bounds(d->mesh, &mn, &mx);
    if (nv <= 0) return 0;
    return turok_native_stereo_x_box(mn, mx, d->mp, sa, sb);
}
#endif

#if !defined(PLATFORM_3DS)
/* TUROK_SELFTEST=stagecull: the one-pass stage test against the two separate tests on random boxes and
 * matrices. Both cull directions must occur, or the comparison proves nothing. */
static int tgfx_stagecull_selftest(void)
{
    uint32_t r = 2463534242u;
    int t, i, fails = 0, nmono = 0, nx = 0;
#define SC_RND() (r ^= r << 13, r ^= r >> 17, r ^= r << 5, (float) (int) (r % 2001u - 1000u) * 0.001f)
    for (t = 0; t < 400000; t++) {
        float mn[3], mx[3], mp[16], sa, sb;
        unsigned planes, a, b;
        int xa, xb;
        for (i = 0; i < 3; i++) { float p = SC_RND() * 300.0f, q = p + (SC_RND() + 1.0f) * 40.0f; mn[i] = p; mx[i] = q; }
        for (i = 0; i < 16; i++) mp[i] = SC_RND() * (((i & 3) == 3) ? 0.02f : 0.01f);
        mp[12] = SC_RND() * 6.0f; mp[13] = SC_RND() * 6.0f; mp[14] = SC_RND() * 6.0f; mp[15] = SC_RND() * 6.0f;
        sa = SC_RND() * 0.3f; sb = SC_RND() * 0.03f;
        planes = (t & 1) ? (SCULL_YN | SCULL_YP | SCULL_NEAR) : (unsigned) (r & 0x1f);
        a = turok_native_box_outside(mn, mx, planes, mp, 0.0f);
        xa = turok_native_stereo_x_box(mn, mx, mp, sa, sb);
        b = turok_native_box_outside_both(mn, mx, planes, mp, sa, sb, &xb);
        if ((a != 0) != (b != 0) || (a == SCULL_NEAR) != (b == SCULL_NEAR) || xa != xb) fails++;
        nmono += a != 0; nx += xa;
    }
#undef SC_RND
    if (!nmono || !nx) fails++;
    fprintf(stderr, "[stageculltest] 400000 cases, %d plane-culled, %d stereo-culled, %d failures: %s\n",
            nmono, nx, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
#endif

#if !defined(PLATFORM_3DS)
/* ============================ TUROK_NODECENSUS host-only census surface ============================
 * The node-level pre-cull census (docs/perf/SPEC_HOTLOOP_NEXT_2026-12.md item 1) lives in
 * src/PR/tengine/geometry.c, where the geometry directory walk is. These accessors expose THE ONE
 * cull test (turok_native_cull_planes + turok_native_box_outside + the per-mesh gates), the
 * stage-time MP cache, and the staged record's kind/captured state, so the census measures the
 * shipped predicate instead of a second implementation that could drift from it. Host-only: none
 * of this compiles into the 3DS build, and the census is off unless TUROK_NODECENSUS is set. */

/* A box verdict through the shipped planes/margins with the CURRENT stage-time MP and frame draw
 * state. Returns 1 = wholly outside (culled), 0 = not, -1 = untestable (sectcull off, no bounds).
 * A NEAR-only mask counts as culled: the near predicate is
 * linear in (x,y,z), so a box wholly behind it contains only points behind it, and every section
 * box inside the union confirms BEHIND in tgfx_mesh_near_state (which tests the same 8 AABB
 * corners with the same expression) — subject to the float-evaluation margin derived inside
 * tgfx_native_union_culled, which is what makes that implication hold rather than nearly hold.
 * The census verifies the implication per section rather than trusting it (the viol counters). */
int tgfx_nc_box_culled(const float *mn, const float *mx, int nv)
{
    return tgfx_native_union_culled(mn, mx, nv);
}

/* The per-mesh verdict, same gates and test as turok_native_mesh_culled, with the untestable case
 * distinguishable (the census's exactness check: a fully-culled union must imply verdict 1 for
 * every section inside it). */
int tgfx_nc_mesh_verdict(TGfxMesh m)
{
    extern int g_cfg_sectcull;
    const float *mn, *mx;
    unsigned planes, mask;
    float mp[16];
    int nv;
    if (!g_cfg_sectcull) return -1;
    if (m == TGFX_NULL || !tgfx_native_mesh_selected(m)) return -1;
    nv = tgfx_mesh_bounds(m, &mn, &mx);
    if (nv <= 0) return -1;
    planes = turok_native_cull_planes(tgfx_drawstate_get_frame());
    turok_native_mtx_get_mp(mp);
    mask = turok_native_box_outside(mn, mx, planes, mp, 0.0f);
    if (mask == 0) return 0;
    if (mask == SCULL_NEAR) return tgfx_mesh_near_state(m, mp) == TGFX_NEAR_BEHIND;
    return 1;
}

/* The MP the next staged draw of this matrix context would capture (same cache, same compute). */
void tgfx_nc_cur_mp(float out[16]) { turok_native_mtx_get_mp(out); }

/* Staged record kind, normalised for the census: 0 = no such record, 1 = DRAW, 2 = CULLED,
 * 3 = anything else (depth-clear op). */
int tgfx_nc_kind(uint32_t idx1)
{
    if (idx1 == 0 || idx1 > s_native_count) return 0;
    if (s_native_draws[idx1 - 1].kind == TGFX_STAGE_DRAW) return 1;
    if (s_native_draws[idx1 - 1].kind == TGFX_STAGE_CULLED) return 2;
    return 3;
}

/* Do two staged records capture the same fog/geom-fog/draw-fog/cycle/depth/aspect state? These
 * are the fields tgfx_native_replay applies for the batch-final record, i.e. the state that
 * outlives the batch and reaches tgfx_hud_ndc / the letterbox bands. Field-by-field (no struct
 * padding is ever compared). */
int tgfx_nc_state_eq(uint32_t a1, uint32_t b1)
{
    const TGfxNativeDraw *a, *b;
    if (a1 == 0 || a1 > s_native_count || b1 == 0 || b1 > s_native_count) return 0;
    a = &s_native_draws[a1 - 1];
    b = &s_native_draws[b1 - 1];
    return memcmp(a->st_fog, b->st_fog, sizeof a->st_fog) == 0
        && a->st_fmul == b->st_fmul && a->st_foff == b->st_foff
        && a->st_gf == b->st_gf && a->st_df == b->st_df && a->st_cy2 == b->st_cy2
        && a->st_dt == b->st_dt && a->st_du == b->st_du && a->st_dc == b->st_dc
        && a->st_dsp == b->st_dsp && a->st_zm == b->st_zm
        && a->st_ao == b->st_ao && a->st_asc == b->st_asc && a->st_arat == b->st_arat
        && a->st_afb == b->st_afb;
}
#endif /* !PLATFORM_3DS: census surface */
