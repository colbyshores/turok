/* === 06_cull.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The section frustum cull: the planes, the box tests, the stage-time stereo X and near tests
 * (stagecull).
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
 * per eye at replay) and a warp zoom below 1 (widens x and y). */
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
 * caller because it is mesh-specific (tgfx_mesh_near_state). The near test is written `>= -0.0f`, as in
 * turok_native_box_outside_both: IEEE-754 compares -0.0 equal to 0.0, so it is the `>= 0` test. */
static unsigned turok_native_box_outside(const float *mn, const float *mx, unsigned planes, const float *mp)
{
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
        if (!(cz + cw * (1.0f + TGFX_NEAR_GB) >= -0.0f)) out |= SCULL_NEAR;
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

/* turok_native_box_outside and turok_native_stereo_x_box in one pass over the corners: the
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
    if (d->skin) { d->tested = 1; return; }   /* the mesh's own box means nothing here: the actor's was tested */
    if (!g_cfg_stagecull || !g_cfg_sectcull) return;
    if (tgfx_mesh_bounds(d->mesh, &mn, &mx) <= 0 || tgfx_mesh_is_dynamic(d->mesh)) return;
    d->tested = 1;
}
#else
#define turok_native_sc_mark(d, st) ((void) 0)
#endif

/* The stage cull's verdict on a box under mp: 1 = wholly outside the view, so every triangle in it is. m is the mesh the
 * box bounds (its stereo and near rules), or TGFX_NULL for a box that bounds several (a still actor's, in world space):
 * that one is never confirmed behind the near plane alone (it is left to its meshes). */
static int turok_native_box_culled(const float *mn, const float *mx, const float *mp, const TGfxDrawState *st, TGfxMesh m)
{
    unsigned planes, mask;

    planes = turok_native_cull_planes(st);
#if defined(PLATFORM_3DS)
    {
        float sa, sb;
        if (g_cfg_stagecull && turok_native_sc_shear(m, st, &sa, &sb)) {
            int x;
            mask = turok_native_box_outside_both(mn, mx, planes, mp, sa, sb, &x);
            if (x) return 1;
        } else
            mask = turok_native_box_outside(mn, mx, planes, mp);
    }
#else
    mask = turok_native_box_outside(mn, mx, planes, mp);
#endif
    if (mask == 0) return 0;
    if (mask == SCULL_NEAR) return m != TGFX_NULL && tgfx_mesh_near_state(m, mp) == TGFX_NEAR_BEHIND;
    return 1;
}

static int turok_native_mesh_culled(TGfxMesh m, const float *mp, const TGfxDrawState *st)
{
    extern int g_cfg_sectcull;
    const float *mn, *mx;

    if (!g_cfg_sectcull || s_skin_actor) return 0;   /* a skinned actor was tested whole (tgfx_skin_actor_begin) */
#if TUROK_DEV && !defined(PLATFORM_3DS)
    if (turok_grassbake_touring()) return 0;   /* the mask bake's tour: every section of the grid it draws is seen */
#endif
    if (tgfx_mesh_bounds(m, &mn, &mx) <= 0) return 0;
    return turok_native_box_culled(mn, mx, mp, st, m);
}

/* STILL-RETAIN (geometry.c): 1 when a world-space box (a still actor's sections, each under its own modelview) is wholly
 * outside the view under this frame's projection and draw state. With the camera in the projection a world box's MP is
 * the projection, so this is the stage cull of every section in the box at once: all of them would be culled. */
int tgfx_native_world_box_culled(const float mn[3], const float mx[3])
{
    extern int g_cfg_sectcull;

    if (!g_cfg_sectcull) return 0;
    return turok_native_box_culled(mn, mx, s_nmtx_proj, &s_frame_state, TGFX_NULL);
}

/* turok_skin.h: the box is in the space of the matrix the actor's draws are staged under (its orientation). */
int tgfx_skin_box_visible(const float mn[3], const float mx[3])
{
    extern int g_cfg_sectcull;

    turok_native_mtx_mp_ready();
#if !defined(PLATFORM_3DS)
    {   /* the GL backend cuts such a draw on the CPU, as tgfx_mesh_near_state decides for every other mesh */
        int c, nout = 0;
        for (c = 0; c < 8; c++) {
            const float x = (c & 1) ? mx[0] : mn[0], y = (c & 2) ? mx[1] : mn[1], z = (c & 4) ? mx[2] : mn[2];
            const float cz = x * s_nat_mp[2] + y * s_nat_mp[6] + z * s_nat_mp[10] + s_nat_mp[14];
            const float cw = x * s_nat_mp[3] + y * s_nat_mp[7] + z * s_nat_mp[11] + s_nat_mp[15];
            if (!(cz + cw * (1.0f + TGFX_NEAR_GB) >= 0.0f)) nout++;
        }
        if (nout == 8) return 0;
        s_skin_clip = nout > 0;
    }
#endif
    return !(g_cfg_sectcull && turok_native_box_culled(mn, mx, s_nat_mp, &s_frame_state, TGFX_NULL));
}

float tgfx_skin_screen_height(const float mn[3], const float mx[3])
{
    float lo = 1e30f, hi = -1e30f, near = 1e30f;
    int c;

    turok_native_mtx_mp_ready();
    for (c = 0; c < 8; c++) {
        const float x = (c & 1) ? mx[0] : mn[0], y = (c & 2) ? mx[1] : mn[1], z = (c & 4) ? mx[2] : mn[2];
        const float w = x * s_nat_mp[3] + y * s_nat_mp[7] + z * s_nat_mp[11] + s_nat_mp[15];
        const float v = x * s_nat_mp[1] + y * s_nat_mp[5] + z * s_nat_mp[9] + s_nat_mp[13];
        const float iw = 1.0f / ((w < 1.0f) ? 1.0f : w), y1 = v * iw;
        near = (w < near) ? w : near;
        lo = (y1 < lo) ? y1 : lo;
        hi = (y1 > hi) ? y1 : hi;
    }
    return (near < 1.0f) ? 9.0f : 0.5f * (hi - lo);
}

int tgfx_skin_actor_begin(const float mn[3], const float mx[3])
{
    if (!tgfx_skin_box_visible(mn, mx)) return 0;
    s_skin_actor = 1;
    return 1;
}

void tgfx_skin_actor_end(void) { s_skin_actor = 0; s_skin_next = 0; }

void tgfx_skin_texture(TGfxTex tex) { if (s_skin_next) s_skins[s_skin_next - 1].tex = tex; }

int tgfx_skin_next(TGfxMesh m, const TGfxBone *bones, const uint8_t *index, int n)
{
    int k;

    s_skin_next = 0;
    if (s_nskins == s_capskins) {
        int nc = s_capskins ? s_capskins * 2 : 64;
        TGfxSkinDraw *p = (TGfxSkinDraw *) realloc(s_skins, (size_t) nc * sizeof *p);
        if (!p) return 0;
        s_skins = p; s_capskins = nc;
    }
    if (bones && s_nskinrows + n * 3 > s_capskinrows) {
        int nc = (s_nskinrows + n * 3) * 2 + 512;
        float (*p)[4] = (float (*)[4]) realloc(s_skin_rows, (size_t) nc * sizeof *p);
        if (!p) return 0;
        s_skin_rows = p; s_capskinrows = nc;
    }
    s_skins[s_nskins].mesh = m;
    s_skins[s_nskins].tex = TGFX_NULL;
    s_skins[s_nskins].row = bones ? s_nskinrows : s_skins[s_nskins - 1].row;
    s_skins[s_nskins].nrows = n * 3;
    s_skins[s_nskins].clip = s_skin_clip;
    if (bones)
        for (k = 0; k < n; k++, s_nskinrows += 3) memcpy(s_skin_rows[s_nskinrows], bones[index[k]].r, sizeof bones[0].r);
    s_skin_next = (uint32_t) ++s_nskins;
    return 1;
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
        a = turok_native_box_outside(mn, mx, planes, mp);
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

