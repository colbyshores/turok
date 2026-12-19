/* === 09_fxwater.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_water 2: the water reflects the scene (turok_fx.h seam 2b; report run-data/water_reflect_2026-12-19/).
 *
 * The water draws of the frame are classified by 08_fx.inc's water stage exactly as for fx_water 1, but at
 * fx_water 2 they are drawn plainly: the reflection is a SECOND draw of each water surface, staged here at the
 * overlay point (after the world, the particles and the heat warp; before the weapon), so the scene copy it may
 * sample already holds the world. The second draw:
 *   - is the water mesh itself, tessellated (once, cold, cached) where its triangles are large: everything a
 *     PICA can compute is per vertex, and the hit point below is not linear across a triangle;
 *   - blends the reflection over the water by a Fresnel weight (TGFX_RM_FX_BLEND: the framebuffer alpha kept);
 *   - carries in its side-table entry (g_turok_fx_wrefl_cur) the body's proxy box, the cube's capture point and
 *     the ripple phase. The vertex stage runs the reflected ray to the box (the shore stand-in) and samples
 *     what the variant has at the hit point H; the sky plane is the fallback everywhere.
 * Nothing here runs while fx_water < 2, and nothing writes game state.
 * Not a header; the include order in the host file is load-bearing. */

const TurokFxWreflDraw *g_turok_fx_wrefl_cur;

int turok_fx_water_variant(void)
{
    int v = g_cfg_fx_water_var;
#if defined(PLATFORM_3DS)
    /* The PICA builds the shipped variant only: the mirror replay is a PC prototype (DEVICE_PLAN: not affordable
     * on either console as built), and the screen-copy reflection (A, C+A) would need a second copy-sampling unit
     * beside the warp's: both are PC arms here. */
    v = 0;
#endif
    return (v >= TURFX_WVAR_A && v <= TURFX_WVAR_CA) ? v : TURFX_WVAR_SHIP;
}

/* ============================ the bodies (the proxy boxes) ============================
 * A body is the water at one height: the union of the xz boxes of every water section seen at that height
 * since the level loaded. Persisting the union over frames keeps the proxy stable while sections cull in and out
 * of view. A baked cube (below) brings its own box and replaces the union for its body. */
#define FXW_BODY_MAX 16
typedef struct { float h, box[4]; int cube; float cap[3], top; } FxwBody;
static FxwBody s_fxw_body[FXW_BODY_MAX];
static int     s_fxw_nbody;
static int     s_fxw_level = -1, s_fxw_level_loaded = -2;
static unsigned s_fxw_staged, s_fxw_refused, s_fxw_tess_built, s_fxw_tess_tris;

/* 09_sunlight.inc's level hook forwards the level number (every level load, before the level's sections). */
static void turok_fx_water_level(int level) { s_fxw_level = level; }

static __attribute__((noinline)) int fxw_body_find(float h, const float bx[4], int grow)
{
    int i;
    for (i = 0; i < s_fxw_nbody; i++) {
        FxwBody *b = &s_fxw_body[i];
        if (!TURFX_LT(4.0f, fabsf(b->h - h))) {
            if (grow && !b->cube) {
                if (TURFX_LT(bx[0], b->box[0])) b->box[0] = bx[0];
                if (TURFX_LT(bx[1], b->box[1])) b->box[1] = bx[1];
                if (TURFX_LT(b->box[2], bx[2])) b->box[2] = bx[2];
                if (TURFX_LT(b->box[3], bx[3])) b->box[3] = bx[3];
            }
            /* a baked body owns only the water inside its box (a level may hold two bodies at one height) */
            if (!b->cube || (!TURFX_LT(bx[2], b->box[0]) && !TURFX_LT(b->box[2], bx[0])
                             && !TURFX_LT(bx[3], b->box[1]) && !TURFX_LT(b->box[3], bx[1]))) return i;
        }
    }
    if (!grow || s_fxw_nbody >= FXW_BODY_MAX) return -1;
    memset(&s_fxw_body[s_fxw_nbody], 0, sizeof s_fxw_body[0]);
    s_fxw_body[s_fxw_nbody].h = h;
    memcpy(s_fxw_body[s_fxw_nbody].box, bx, sizeof s_fxw_body[0].box);
    return s_fxw_nbody++;
}

/* ============================ the baked cubes (variant C) ============================
 * A level's cubes are one file, water_<level>.twc, built at build time from the player's own ROM by the PC renderer
 * (tools/water_cube_bake.py): no ROM-derived art is shipped. Layout (little endian):
 *   "TWC1", u32 level, u32 nbody, then per body: f32 plane, f32 box[4] (x0 z0 x1 z1), f32 top, f32 cap[3],
 *   u32 n (face size), then six faces of n*n RGBA8 (GL order +X -X +Y -Y +Z -Z, rows top-down; alpha 0 = sky).
 * Loaded once per level (cold), on the first water reflection of the level; absent = the union boxes + the sky. */
static void fxw_cubes_release(void)
{
    int i;
    for (i = 0; i < s_fxw_nbody; i++) if (s_fxw_body[i].cube) tgfx_fx_cube_release(s_fxw_body[i].cube);
    s_fxw_nbody = 0;
}
static uint32_t fxw_rd32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static float fxw_rdf(const uint8_t *p) { union { uint32_t u; float f; } c; c.u = fxw_rd32(p); return c.f; }
static __attribute__((noinline)) void fxw_cubes_load(int level)
{
    char path[256];
    FILE *fp;
    uint8_t hd[12], bh[40];
    uint32_t nb, k;
#if defined(PLATFORM_3DS)
    snprintf(path, sizeof path, "sdmc:/3ds/turok/water_cubes/water_%d.twc", level);
#else
    {   const char *d = turokEnv(TENV_WATER_CUBES);
        snprintf(path, sizeof path, "%s/water_%d.twc", d ? d : "water_cubes", level); }
#endif
    fp = fopen(path, "rb");
    if (!fp) return;
    if (fread(hd, 1, 12, fp) != 12 || memcmp(hd, "TWC1", 4) != 0 || (int) fxw_rd32(hd + 4) != level) { fclose(fp); return; }
    nb = fxw_rd32(hd + 8);
    for (k = 0; k < nb && s_fxw_nbody < FXW_BODY_MAX; k++) {
        FxwBody *b;
        uint32_t n;
        size_t sz;
        uint8_t *faces;
        if (fread(bh, 1, 40, fp) != 40) break;
        n = fxw_rd32(bh + 36);
        if (n < 8 || n > 256 || (n & (n - 1))) break;
        sz = (size_t) n * n * 4 * 6;
        faces = (uint8_t *) malloc(sz);
        if (!faces) break;
        if (fread(faces, 1, sz, fp) != sz) { free(faces); break; }
        b = &s_fxw_body[s_fxw_nbody];
        memset(b, 0, sizeof *b);
        b->h = fxw_rdf(bh);
        b->box[0] = fxw_rdf(bh + 4); b->box[1] = fxw_rdf(bh + 8); b->box[2] = fxw_rdf(bh + 12); b->box[3] = fxw_rdf(bh + 16);
        b->top = fxw_rdf(bh + 20);
        b->cap[0] = fxw_rdf(bh + 24); b->cap[1] = fxw_rdf(bh + 28); b->cap[2] = fxw_rdf(bh + 32);
        b->cube = tgfx_fx_cube_create((int) n, faces);
        free(faces);
        if (b->cube) s_fxw_nbody++;
    }
    fclose(fp);
#if TUROK_DEV
    {   char line[160]; extern int g_cfg_debug;
        snprintf(line, sizeof line, "[fxw] level %d: %d baked cube bodies from %s", level, s_fxw_nbody, path);
        if (g_cfg_debug) {
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(line); }
#else
            fprintf(stderr, "%s\n", line);
#endif
        } }
#endif
}

/* ============================ the tessellation (cold, cached) ============================
 * The reflection is computed per vertex, and H (the hit on the proxy box) is not linear across a triangle, so a
 * triangle longer than FXW_TESS_LEN world units is cut into an n x n grid (n per MESH, from its longest edge:
 * two triangles of one mesh share their cut points, so no T-junction opens inside a mesh). Built the first time
 * the mesh is reflected, kept while the source mesh lives (its content hash is checked on every use), released
 * through a two-frame retire list (a queued draw may still name it). */
#define FXW_TESS_LEN   160.0f   /* the reflection alone: its hit point varies slowly */
#define FXW_TESS_LEN_WARP 48.0f /* the surface warp: a quarter of its ~120-unit waves, so a vertex grid carries them */
#define FXW_TESS_NMAX  8
#define FXW_TESS_MAX   48
typedef struct { TGfxMesh src, tess; uint64_t hash; uint32_t last; int fine; } FxwTess;
static FxwTess  s_fxw_tess[FXW_TESS_MAX];
static int      s_fxw_ntess;
static TGfxMesh s_fxw_retire[FXW_TESS_MAX];
static uint8_t  s_fxw_retire_age[FXW_TESS_MAX];
static int      s_fxw_nretire;
static uint32_t s_fxw_frame;

static void fxw_retire(TGfxMesh m)
{
    if (m == TGFX_NULL) return;
    if (s_fxw_nretire < FXW_TESS_MAX) { s_fxw_retire[s_fxw_nretire] = m; s_fxw_retire_age[s_fxw_nretire++] = 0; }
    else tgfx_mesh_release(m);   /* full: cannot happen with the table sizes above */
}
static int16_t fxw_s16(float f)
{
    const int32_t i = turok_fx_f2i(f);
    return (int16_t) (i < -32768 ? -32768 : (i > 32767 ? 32767 : i));
}

static __attribute__((noinline)) TGfxMesh fxw_tess_build(TGfxMesh src, float scale, int fine)
{
    const float len = fine ? FXW_TESS_LEN_WARP : FXW_TESS_LEN;
    const TGfxVtxN64 *v;
    const uint16_t *ix;
    TGfxVtxN64 *ov;
    uint16_t *oi;
    int nv, ni, t, n = 1, i, j, nov = 0, noi = 0, per_v, per_i;
    float lmax = 0.0f;
    const void *owner = s_cur_owner;
    TGfxMesh out;
    if (!tgfx_mesh_geometry(src, &v, &nv, &ix, &ni) || ni < 3) return TGFX_NULL;
    for (t = 0; t + 2 < ni; t += 3) {
        for (j = 0; j < 3; j++) {
            const TGfxVtxN64 *a = &v[ix[t + j]], *b = &v[ix[t + (j + 1) % 3]];
            const float dx = (float) (a->x - b->x), dy = (float) (a->y - b->y), dz = (float) (a->z - b->z);
            const float l2 = dx * dx + dy * dy + dz * dz;
            if (l2 > lmax) lmax = l2;
        }
    }
    lmax = sqrtf(lmax) * scale;
    n = turok_fx_f2i(lmax / len + 0.4999f);   /* ceil, solved (9c T1/T2: no float loop condition) */
    if (n < 1) n = 1;
    if (n > FXW_TESS_NMAX) n = FXW_TESS_NMAX;
    per_v = (n + 1) * (n + 2) / 2;
    per_i = n * n * 3;
    if ((ni / 3) * per_v > 65535) n = 1, per_v = 3, per_i = 3;
    ov = (TGfxVtxN64 *) malloc((size_t) (ni / 3) * per_v * sizeof *ov);
    oi = (uint16_t *) malloc((size_t) (ni / 3) * per_i * sizeof *oi);
    if (!ov || !oi) { free(ov); free(oi); return TGFX_NULL; }
    for (t = 0; t + 2 < ni; t += 3) {
        const TGfxVtxN64 *p0 = &v[ix[t]], *p1 = &v[ix[t + 1]], *p2 = &v[ix[t + 2]];
        const int base = nov;
        const float inv = 1.0f / (float) n;
        /* lattice (i, j), i + j <= n: P = p0 + (p1 - p0) * i/n + (p2 - p0) * j/n */
        for (i = 0; i <= n; i++)
            for (j = 0; j <= n - i; j++) {
                const float a = (float) i * inv, b = (float) j * inv;
                TGfxVtxN64 *o = &ov[nov++];
                int k;
                o->x = fxw_s16((float) p0->x + (float) (p1->x - p0->x) * a + (float) (p2->x - p0->x) * b);
                o->y = fxw_s16((float) p0->y + (float) (p1->y - p0->y) * a + (float) (p2->y - p0->y) * b);
                o->z = fxw_s16((float) p0->z + (float) (p1->z - p0->z) * a + (float) (p2->z - p0->z) * b);
                o->flag = 1;
                o->s = fxw_s16((float) p0->s + (float) (p1->s - p0->s) * a + (float) (p2->s - p0->s) * b);
                o->t = fxw_s16((float) p0->t + (float) (p1->t - p0->t) * a + (float) (p2->t - p0->t) * b);
                for (k = 0; k < 4; k++)
                    o->cn.rgba[k] = (uint8_t) fxw_s16((float) p0->cn.rgba[k] + (float) (p1->cn.rgba[k] - p0->cn.rgba[k]) * a
                                                      + (float) (p2->cn.rgba[k] - p0->cn.rgba[k]) * b);
            }
        /* row offsets of the lattice: row i starts at base + sum_{r<i} (n + 1 - r) */
        for (i = 0; i < n; i++) {
            const int r0 = base + i * (n + 1) - (i * (i - 1)) / 2;
            const int r1 = r0 + (n + 1 - i);
            for (j = 0; j < n - i; j++) {
                oi[noi++] = (uint16_t) (r0 + j); oi[noi++] = (uint16_t) (r1 + j); oi[noi++] = (uint16_t) (r0 + j + 1);
                if (j + 1 < n - i) { oi[noi++] = (uint16_t) (r0 + j + 1); oi[noi++] = (uint16_t) (r1 + j); oi[noi++] = (uint16_t) (r1 + j + 1); }
            }
        }
    }
    s_cur_owner = NULL;                           /* the effects' own mesh: released here, never by a cart block */
    out = tgfx_mesh_create(ov, nov, oi, noi, 0x6678777400000000ULL ^ (tgfx_mesh_hash(src) * 31u) ^ (uint64_t) n
                           ^ ((uint64_t) fine << 8));
    s_cur_owner = owner;
    s_fxw_tess_built++;
    s_fxw_tess_tris += (unsigned) (noi / 3);
#if !defined(PLATFORM_3DS)
    if (turokEnv(TENV_FXW_CENSUS))
        fprintf(stderr, "[fxw-tess] mesh %u: %d tris, longest edge %.0f world units -> n=%d, %d tris\n",
                (unsigned) src, ni / 3, lmax, n, noi / 3);
#endif
    free(ov); free(oi);
    return out;
}

static __attribute__((noinline)) TGfxMesh fxw_tess_get(TGfxMesh src, float scale, int fine)
{
    const uint64_t h = tgfx_mesh_hash(src);
    int i, old = 0;
    for (i = 0; i < s_fxw_ntess; i++) {
        if (s_fxw_tess[i].src != src || s_fxw_tess[i].fine != fine) continue;
        if (s_fxw_tess[i].hash == h) { s_fxw_tess[i].last = s_fxw_frame; return s_fxw_tess[i].tess; }
        fxw_retire(s_fxw_tess[i].tess);           /* the handle was reused by other content */
        s_fxw_tess[i] = s_fxw_tess[--s_fxw_ntess];
        break;
    }
    if (s_fxw_ntess >= FXW_TESS_MAX) {            /* full: retire the least recently used */
        for (i = 1; i < s_fxw_ntess; i++) if (s_fxw_tess[i].last < s_fxw_tess[old].last) old = i;
        fxw_retire(s_fxw_tess[old].tess);
        s_fxw_tess[old] = s_fxw_tess[--s_fxw_ntess];
    }
    s_fxw_tess[s_fxw_ntess].src = src;
    s_fxw_tess[s_fxw_ntess].hash = h;
    s_fxw_tess[s_fxw_ntess].last = s_fxw_frame;
    s_fxw_tess[s_fxw_ntess].fine = fine;
    s_fxw_tess[s_fxw_ntess].tess = fxw_tess_build(src, scale, fine);
    return s_fxw_tess[s_fxw_ntess++].tess;
}

/* ============================ the overlay draws ============================ */
#define FXW_DRAW_MAX TURFX_WATER_MAX
static TurokFxWreflDraw s_fxw_draw[FXW_DRAW_MAX];
static uint32_t         s_fxw_draw_idx[FXW_DRAW_MAX];
static int              s_fxw_draw_n, s_fxw_cursor;
#define FXW_RIPPLE_AMP   0.035f   /* the normal's tilt (radians, about): the reflection's wobble */
#define FXW_TOP_MIN      240.0f   /* the proxy box's height over the water: half its larger side, clamped */
#define FXW_TOP_MAX      1600.0f
#define FXW_WARP_AMP     2.0f     /* the refraction wobble: clip units * w (a world-scale shift: smaller far away) */
#define FXW_GLINT_GAIN   3.0f


/* In-stream: the shipped variant without the warp needs no scene copy, so its draw follows the water record
 * directly (staged by 07's stage paths through turok_fx_wrefl_flush): the particles, the splashes and the sky that
 * the stream draws after the water then draw over the reflection, as they do over the water. The copy-sampling
 * variants (the warp, A, C+A) and the mirror (B) stay at the overlay point, after the copy. */
static int turok_fx_wrefl_inline(void)
{
    return g_cfg_fx_water >= 2 && !g_cfg_fx_water_warp && turok_fx_water_variant() == TURFX_WVAR_C;
}
static float    s_fxw_phase;
static uint32_t s_fxw_prep_frame = 0xFFFFFFFFu;
static __attribute__((noinline)) void fxw_frame_prep(int stream_ops)
{
    const TurokFxFrame *f = &g_turok_fx;
    const int var = turok_fx_water_variant();
    if (s_fxw_prep_frame == s_fxw_frame) return;
    s_fxw_prep_frame = s_fxw_frame;
    turok_fx_view_now();
    if (s_fxw_level != s_fxw_level_loaded) {      /* a new level: the bodies and cubes of the old one go */
        fxw_cubes_release();
        s_fxw_level_loaded = s_fxw_level;
        if (s_fxw_level >= 0) fxw_cubes_load(s_fxw_level);
    }
    if (stream_ops) {
        /* A and the warp sample the scene copy: one per eye, shared with the heat warp (which may have staged it
         * with a narrower extent: the water widens it to the whole width, the heat draws sample the same texture). */
        if (var == TURFX_WVAR_A || var == TURFX_WVAR_CA || g_cfg_fx_water_warp) {
            if (!s_scene_copy_n) tgfx_native_stage_scene_copy(-1.0f, 1.0f);
            else { s_scene_copy_x[0] = -1.0f; s_scene_copy_x[1] = 1.0f; }
        }
#if !defined(PLATFORM_3DS)
        if (var == TURFX_WVAR_B && g_cfg_fx_water >= 2) turok_native_stage_op(TGFX_STAGE_WATER_MIRROR);
#endif
    }
    {   const uint32_t q = (f->heat_fields * 1311u) & 0xFFFFu;   /* ~1.2 periods per second, Q16 (no float->int) */
        s_fxw_phase = (float) q * (1.0f / 65536.0f) + f->heat_sub * (1311.0f / 65536.0f); }
}

static __attribute__((noinline)) void fxw_stage_one(int i)
{
    const int var = turok_fx_water_variant();
    const TurokFxFrame *f = &g_turok_fx;
    const float phase = s_fxw_phase;
    const uint32_t ri = s_fx_water_idx[i];
    TGfxNativeDraw *rd;
    TurokFxWreflDraw *e;
    TGfxMaterial m;
    TGfxDrawState st;
    TGfxMesh mesh;
    float mp[16], scale, bx[4], h;
    uint32_t idx;
    int b;
    if (s_fxw_draw_n >= FXW_DRAW_MAX || !ri || ri > s_native_count) return;
    rd = &s_native_draws[ri - 1];
    if (rd->kind != TGFX_STAGE_DRAW || rd->mesh == TGFX_NULL) return;
    memcpy(mp, rd->mp, sizeof mp);            /* the record table may move while staging below */
    h = s_fx_water_box[i][4];
    memcpy(bx, s_fx_water_box[i], sizeof bx);
    b = fxw_body_find(h, bx, 1);
    scale = sqrtf(s_fx_water[i].model[0][0] * s_fx_water[i].model[0][0] + s_fx_water[i].model[1][0] * s_fx_water[i].model[1][0]
                  + s_fx_water[i].model[2][0] * s_fx_water[i].model[2][0]);
    mesh = fxw_tess_get(rd->mesh, scale, g_cfg_fx_water_warp != 0);
    rd = &s_native_draws[ri - 1];
    if (mesh == TGFX_NULL) mesh = rd->mesh;
    memset(&m, 0, sizeof m);
    m.key.combine = (uint16_t) TGFX_CC_MODULATERGBA;
    m.key.render  = (uint16_t) TGFX_RM_FX_BLEND;   /* the reflection over the water, the framebuffer alpha kept */
    m.key.flags   = TGFX_MF_WREFL;
    m.tex = f->sky_valid ? f->sky_tex : TGFX_NULL;
    /* the PICA plan's constant: the sky tint, and the strength faded by the fog at the section's centre (the GL
     * program fogs per vertex; one fade per section is the PICA's, its fog factor rides the alpha lane) */
    {   float c[3], wv, fog, a;
        int k;
        c[0] = 0.5f * (bx[0] + bx[2]); c[1] = h; c[2] = 0.5f * (bx[1] + bx[3]);
        fog = rd->st_gf ? turok_fx_fog_at(c, &wv) : 0.0f;
        rd = &s_native_draws[ri - 1];
        a = TURFX_WATER_STRENGTH * (1.0f - fog) * (g_cfg_fx_water >= 1 ? 255.0f : 0.0f);
        for (k = 0; k < 3; k++) m.prim[k] = (uint8_t) turok_fx_f2i(255.0f * f->sky_tint[k]);   /* tint <= 1 */
        m.prim[3] = (uint8_t) turok_fx_f2i(a); }
    m.env[0] = m.env[1] = m.env[2] = m.env[3] = 255;
    m.tex_scale_s = m.tex_scale_t = 1.0f;
    st = *tgfx_drawstate_get_frame();
    memcpy(st.fog, rd->st_fog, sizeof st.fog);    /* the water's own fog */
    st.fmul = rd->st_fmul; st.foff = rd->st_foff;
    st.gf = rd->st_gf; st.df = rd->st_df; st.cy2 = 0;
    st.dt = 1; st.du = 0; st.dc = 1; st.dsp = 0;
    st.zm = (uint8_t) TGFX_ZMODE_DEC;              /* the decal pull: on the water's own plane */
    st.ao = rd->st_ao; st.asc = rd->st_asc; st.arat = rd->st_arat; st.afb = rd->st_afb;
    e = &s_fxw_draw[s_fxw_draw_n];
    e->w = &s_fx_water[i];
    e->var = var;
    e->cube = 0;
    e->cap[0] = e->cap[1] = e->cap[2] = e->cap[3] = 0.0f;
    if (b >= 0) {
        const FxwBody *B = &s_fxw_body[b];
        float top;
        memcpy(e->box, B->box, sizeof e->box);
        top = 0.5f * (TURFX_LT(B->box[2] - B->box[0], B->box[3] - B->box[1]) ? B->box[3] - B->box[1] : B->box[2] - B->box[0]);
        if (TURFX_LT(top, FXW_TOP_MIN)) top = FXW_TOP_MIN;
        if (TURFX_LT(FXW_TOP_MAX, top)) top = FXW_TOP_MAX;
        e->plane[1] = B->cube ? B->top : h + top;
        if (B->cube && var >= TURFX_WVAR_C) {
            e->cube = B->cube;
            e->cap[0] = B->cap[0]; e->cap[1] = B->cap[1]; e->cap[2] = B->cap[2]; e->cap[3] = 1.0f;
        }
    } else {
        memcpy(e->box, bx, sizeof e->box);
        e->plane[1] = h + FXW_TOP_MIN;
    }
    e->plane[0] = h;
    e->plane[2] = FXW_RIPPLE_AMP;
    e->plane[3] = phase;
    /* the surface (fx_water_warp): the refraction wobble, the reflection kind it is layered with, glints */
    e->warp[0] = g_cfg_fx_water_warp ? FXW_WARP_AMP : 0.0f;
    e->warp[1] = g_cfg_fx_water >= 2 ? 2.0f : (float) g_cfg_fx_water;
    e->warp[2] = g_cfg_fx_water_warp >= 2 ? FXW_GLINT_GAIN : 0.0f;
    e->warp[3] = phase;        /* the warp's waves (~1.2 periods a second); the glints scroll at a third of it */
    e->sun[0] = f->sun_dir[0]; e->sun[1] = f->sun_dir[1]; e->sun[2] = f->sun_dir[2];
    e->sun[3] = TURFX_LT(0.05f, f->sun_dir[1]) ? 1.0f : 0.0f;
    if (e->cube) m.key.flags |= TGFX_MF_WR_CUBE;
    if (g_cfg_fx_water_warp) m.key.flags |= TGFX_MF_WR_WARP;
    idx = turok_fx_stage_mesh_mp(mesh, &m, &st, mp);
    if (!idx) { s_fxw_refused++; return; }
    s_fxw_draw_idx[s_fxw_draw_n++] = idx;
    s_fxw_staged++;
}

static void turok_fx_wrefl_flush(void)
{
    s_fxw_pending = 0;
    if (!s_fx_water_n) return;
    fxw_frame_prep(0);
    fxw_stage_one(s_fx_water_n - 1);
}

/* The overlay point: every water record's reflection, unless they were staged in-stream. */
static __attribute__((noinline)) void turok_fx_wrefl_stage(void)
{
    int i;
    if (!s_fx_water_n || turok_fx_wrefl_inline()) return;
    fxw_frame_prep(1);
    for (i = 0; i < s_fx_water_n; i++) fxw_stage_one(i);
}

/* Replay: the side-table entry of overlay record idx1 (records and entries are both in stream order). */
static __attribute__((noinline)) void turok_fx_wrefl_replay(uint32_t idx1)
{
    while (s_fxw_cursor < s_fxw_draw_n && s_fxw_draw_idx[s_fxw_cursor] < idx1) s_fxw_cursor++;
    g_turok_fx_wrefl_cur = (s_fxw_cursor < s_fxw_draw_n && s_fxw_draw_idx[s_fxw_cursor] == idx1) ? &s_fxw_draw[s_fxw_cursor] : NULL;
}

#if !defined(PLATFORM_3DS)
/* ============================ B: the mirror replay (PC prototype) ============================
 * At its op the backend switches to the mirror target and this replays the frame's world records again with the
 * reflected view: mp' = mp * P^-1 * M * P (row vectors; P = the world projection, M = the reflection in the
 * water plane), winding flipped, clipped at the plane. Records that are not world are skipped: the water itself
 * and its overlays, the heat warp, stream ops. The cost on a console is this loop: see DEVICE_PLAN. */
void tgfx_fx_mirror_begin(const float clip_plane[4]);   /* gl/09_fx.inc */
void tgfx_fx_mirror_end(void);
static unsigned s_fxw_mirror_draws, s_fxw_mirror_culled;
static int fxw_inv4_rowmajor(const float m[16], float o[16]);
static __attribute__((noinline)) void turok_fx_mirror_apply(uint32_t op_idx)
{
    const float *P = g_turok_fx.proj;
    float Pi[16], K[16], T[16], pl[4], mp[16];
    float h = 0.0f;
    uint32_t i;
    int r, c, k, any = 0;
    if (!s_fx_water_n || !fxw_inv4_rowmajor(P, Pi)) return;
    for (k = 0; k < s_fx_water_n; k++) {          /* the plane: the nearest water's height (one plane per frame) */
        if (!any || TURFX_LT(fabsf(s_fx_water_box[k][4] - g_turok_fx.eye[1]), fabsf(h - g_turok_fx.eye[1]))) h = s_fx_water_box[k][4];
        any = 1;
    }
    /* T = Pi * M (M: y -> 2h - y, row vectors: x' = x * M) then K = T * P */
    for (r = 0; r < 4; r++) {
        T[r * 4 + 0] = Pi[r * 4 + 0];
        T[r * 4 + 1] = -Pi[r * 4 + 1] + 2.0f * h * Pi[r * 4 + 3];
        T[r * 4 + 2] = Pi[r * 4 + 2];
        T[r * 4 + 3] = Pi[r * 4 + 3];
    }
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) s += T[r * 4 + k] * P[k * 4 + c];
            K[r * 4 + c] = s;
        }
    /* keep what was above the water: in the mirrored world y' < h, i.e. dot(world', (0,-1,0,h)) > 0; in mirrored clip
     * space world' = clip' * Pi, so the clip-space plane is Pi * (0,-1,0,h)^T (one unit under the surface) */
    for (r = 0; r < 4; r++) pl[r] = -Pi[r * 4 + 1] + (h + 1.0f) * Pi[r * 4 + 3];
    tgfx_fx_mirror_begin(pl);
    for (i = 1; i < op_idx; i++) {
        const TGfxNativeDraw *rd = &s_native_draws[i - 1];
        if (rd->kind != TGFX_STAGE_DRAW || rd->screen != TGFX_SCREEN_TOP) continue;
        if (rd->mat.key.flags & (TGFX_MF_HEAT | TGFX_MF_WREFL | TGFX_MF_WATER)) continue;
        {   int w, skip = 0;
            for (w = 0; w < s_fx_water_n && !skip; w++) skip = s_fx_water_idx[w] == i;
            if (skip) continue; }
        for (r = 0; r < 4; r++)
            for (c = 0; c < 4; c++) {
                float s = 0.0f;
                for (k = 0; k < 4; k++) s += rd->mp[r * 4 + k] * K[k * 4 + c];
                mp[r * 4 + c] = s;
            }
        if (rd->mesh != TGFX_NULL && rd->dyn_off < 0 && turok_native_mesh_culled(rd->mesh, mp, &s_frame_state)) { s_fxw_mirror_culled++; continue; }
        turok_native_apply_state(rd);
        {   const TGfxLightSet *L = turok_native_record_lights(rd);
            tgfx_native_set_lights(L->lit_n, &L->lit_coeff[0][0], &L->lit_col[0][0]);
            tgfx_native_set_lookat(L->la_en, L->la_en ? L->la_coeff : NULL); }
        if (rd->dyn_off >= 0) tgfx_draw_dyn_mvp(&s_dynpool[rd->dyn_off], rd->ndyn, &rd->mat, mp, rd->prim);
        else tgfx_draw_mesh_mvp(rd->mesh, &rd->mat, mp);
        s_fxw_mirror_draws++;
    }
    tgfx_fx_mirror_end();
}
static int fxw_inv4_rowmajor(const float m[16], float o[16])
{   /* Gauss-Jordan on a copy (cold: once per mirror op) */
    float a[4][8];
    int r, c, k;
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) { a[r][c] = m[r * 4 + c]; a[r][c + 4] = (r == c) ? 1.0f : 0.0f; }
    for (c = 0; c < 4; c++) {
        int p = c;
        for (r = c + 1; r < 4; r++) if (fabsf(a[r][c]) > fabsf(a[p][c])) p = r;
        if (a[p][c] == 0.0f) return 0;
        if (p != c) for (k = 0; k < 8; k++) { const float t = a[c][k]; a[c][k] = a[p][k]; a[p][k] = t; }
        {   const float iv = 1.0f / a[c][c];
            for (k = 0; k < 8; k++) a[c][k] *= iv; }
        for (r = 0; r < 4; r++) if (r != c) {
            const float fct = a[r][c];
            for (k = 0; k < 8; k++) a[r][k] -= fct * a[c][k];
        }
    }
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) o[r * 4 + c] = a[r][c + 4];
    return 1;
}

/* ============================ the cube bake capture (PC, build time) ============================
 * TUROK_FXW_BAKE=<path> TUROK_FXW_BAKE_FRAME=<n>: at render frame n, at the overlay point (the world, sky and
 * particles drawn; no weapon, no HUD), the backend dumps the picture, its depth and the world projection to <path>.
 * tools/water_cube_bake.py places the camera with TUROK_FARVIS_PATH, runs one capture per view and resamples them
 * into the cube faces. Host only: nothing of it exists in a 3DS build. */
void tgfx_fx_bake_dump(const char *path, const float proj[16], const float eye[4]);   /* gl/09_fx.inc */
static const char *s_fxw_bake_path;
static int s_fxw_bake_frame = -2;
static void turok_fx_wbake_stage(void)
{
    extern int turokGfxRenderFrame(void);
    if (s_fxw_bake_frame == -2) {
        const char *f = turokEnv(TENV_FXW_BAKE_FRAME);
        s_fxw_bake_path = turokEnv(TENV_FXW_BAKE);
        s_fxw_bake_frame = (s_fxw_bake_path && f) ? atoi(f) : -1;
    }
    if (s_fxw_bake_frame < 0 || turokGfxRenderFrame() != s_fxw_bake_frame) return;
    turok_fx_view_now();
    turok_native_stage_op(TGFX_STAGE_WATER_BAKE);
}
static void turok_fx_wbake_apply(void)
{
    const float e[4] = { g_turok_fx.eye[0], g_turok_fx.eye[1], g_turok_fx.eye[2], g_turok_fx.sky_valid ? g_turok_fx.sky_h : 1.0e9f };
    fprintf(stderr, "[fxw-bake] level=%d\n", s_fxw_level);
    tgfx_fx_bake_dump(s_fxw_bake_path, g_turok_fx.proj, e);
}
#endif

/* ============================ the frame boundary ============================ */
static __attribute__((noinline)) void turok_fx_wrefl_end_frame(void)
{
    int i, k;
    g_turok_fx_wrefl_cur = NULL;
    s_fxw_draw_n = 0;
    s_fxw_cursor = 0;
    s_scene_copy_n = 0;
    s_fxw_frame++;
    for (i = 0, k = 0; i < s_fxw_nretire; i++) {
        if (++s_fxw_retire_age[i] >= 2) { tgfx_mesh_release(s_fxw_retire[i]); continue; }
        s_fxw_retire[k] = s_fxw_retire[i]; s_fxw_retire_age[k++] = s_fxw_retire_age[i];
    }
    s_fxw_nretire = k;
    if (g_cfg_fx_water < 2 && !g_cfg_fx_water_warp && (s_fxw_ntess || s_fxw_nbody)) {   /* the toggles left */
        for (i = 0; i < s_fxw_ntess; i++) fxw_retire(s_fxw_tess[i].tess);
        s_fxw_ntess = 0;
        fxw_cubes_release();
        s_fxw_level_loaded = -2;
    }
#if TUROK_DEV
    {   extern int g_cfg_debug;
        static unsigned frames;
        if (g_cfg_debug && (g_cfg_fx_water >= 2 || g_cfg_fx_water_warp) && ++frames >= 120) {
            char b[200];
            snprintf(b, sizeof b, "[fxw] level=%d sun%%=%d,%d,%d frames=%u var=%d staged=%u refused=%u bodies=%d tess=%d built=%u tris=%u",
                     s_fxw_level, (int) turok_fx_f2i(100.0f * g_turok_fx.sun_dir[0]),
                     (int) turok_fx_f2i(100.0f * g_turok_fx.sun_dir[1]), (int) turok_fx_f2i(100.0f * g_turok_fx.sun_dir[2]), frames, turok_fx_water_variant(), s_fxw_staged, s_fxw_refused, s_fxw_nbody, s_fxw_ntess,
                     s_fxw_tess_built, s_fxw_tess_tris);
#if defined(PLATFORM_3DS)
            { extern void plat3dsBootLog(const char *); plat3dsBootLog(b); }
#else
            fprintf(stderr, "%s mirror draws=%u culled=%u\n", b, s_fxw_mirror_draws, s_fxw_mirror_culled);
            {   int i2; for (i2 = 0; i2 < s_fxw_nbody; i2++)
                fprintf(stderr, "[fxw] body %d: h=%.1f box=(%.0f,%.0f)-(%.0f,%.0f) cube=%d\n", i2, s_fxw_body[i2].h,
                        s_fxw_body[i2].box[0], s_fxw_body[i2].box[1], s_fxw_body[i2].box[2], s_fxw_body[i2].box[3], s_fxw_body[i2].cube); }
            s_fxw_mirror_draws = s_fxw_mirror_culled = 0;
#endif
            frames = 0; s_fxw_staged = s_fxw_refused = 0;
        }
    }
#endif
}
