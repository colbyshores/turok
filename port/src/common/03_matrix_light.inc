/* === 03_matrix_light.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The native path's own modelview stack and light set, fed by the engine's matrix and light walk, the
 * cached light coefficients and their publish, and the fog / combiner / depth / aspect feeds.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ the native path's own modelview stack ============================
 * The GBI-free replacement for the RSP's modelview stack. Until this existed the native path
 * read the interpreter's LIVE `rsp.MP_matrix` at the S2 marker (gfx_pc.cpp's G_NOOP handler),
 * which made the GBI interpreter LOAD-BEARING for the native renderer: delete the interpreter
 * and every native draw loses its transform.
 *
 * ★ WHY A SHADOW STACK AND NOT THE BACKENDS' STACK: the backends carry a modelview stack of
 * their own, but it is fed by the game's OTHER, unrelated calls (the camera's projection and the
 * world instance's orientation) and is READ by the 2-D/HUD path. Feeding the game's matrix ops
 * into it would change what the HUD draws. This stack is the native path's OWN, and it is fed
 * only by the mirror.
 *
 * ★ THE SEMANTICS ARE THE RSP's EXACTLY (gfx_pc.cpp gfx_sp_matrix / gfx_sp_pop_matrix):
 *   - MODELVIEW|LOAD  replaces the top of the stack;
 *   - MODELVIEW|MUL   top = matrix * top (the matrix on the LEFT — gfx_pc.cpp:1706-1707 computes
 *                      `gfx_matrix_mul(stack[top], matrix, stack[top])`);
 *   - G_MTX_PUSH      duplicates the top and descends one level;
 *   - POPMTX          ascends one level, floored at the base (the RSP refuses to pop the camera
 *                      matrix away).
 *   - PROJECTION|LOAD replaces the projection matrix.
 * The base is level 0 and holds the camera/modelview matrix — the interpreter's `gfx_sp_reset`
 * sets its stack SIZE to 1 (one level of base) and the base's CONTENT survives across frames, so
 * this stack's base also survives.
 *
 * ★ THE ARITHMETIC IS THE INTERPRETER'S, IN THE INTERPRETER'S LAYOUT. The interpreter's matrices
 * are `float[4][4]` row-major and its `gfx_matrix_mul(res, a, b)` computes res = a*b in that
 * layout (gfx_pc.cpp:1627). So this stack stores the matrices the same way (out[i*4+j] == M[i][j])
 * and composes the same way — which makes the composed MP the SAME FLAT BYTES the interpreter
 * hands the native path (`rsp.MP_matrix` flattened), so the native draw submits byte-identical
 * data to the reference. VERIFIED: an element-by-element comparison against the interpreter's
 * live MP matched on every draw.
 */
#define TGFX_NATIVE_MTX_DEPTH 64   /* the interpreter's MODELVIEW_STACK_DEPTH (gfx_pc.cpp:153) */
static float s_nmtx_stack[TGFX_NATIVE_MTX_DEPTH][16];
static int   s_nmtx_depth = 0;
static float s_nmtx_proj[16];

/* The N64 Mtx decode — ONE implementation, shared with the backends (see the header). */
void turok_n64mtx_to_float(const void *mtx, float out[16])
{
    const int32_t *addr = (const int32_t *)mtx;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j += 2) {
            int32_t  int_part  = addr[i * 2 + j / 2];
            uint32_t frac_part = (uint32_t)addr[8 + i * 2 + j / 2];
            /* The `int_part << 16` is SIGNED in the interpreter (a left shift of a negative int is
             * UB in C, but it is what the original code does and what the numbers were composed
             * against), so it is reproduced here SIGNED. */
            int32_t v0 = (int32_t)((int_part & 0xffff0000) | (frac_part >> 16));
            int32_t v1 = (int32_t)(((int_part << 16) | (frac_part & 0xffff)));
            out[i * 4 + j]     = (float) v0 / 65536.0f;
            out[i * 4 + j + 1] = (float) v1 / 65536.0f;
        }
    }
}

/* out = a * b, row-major, the interpreter's `gfx_matrix_mul` (gfx_pc.cpp:1627). */
static void turok_nmtx_mul(float *out, const float *a, const float *b)
{
    /* Unrolled so the four independent column sums of a row overlap in the VFP pipeline (the rolled
     * loop was one 64-long dependent vmla chain on the ARM11). Bit-identical to the rolled loop: every
     * output keeps the same left-to-right order (((0 + a0*b0) + a1*b1) + a2*b2) + a3*b3, the `0.0f +`
     * is kept (it turns a -0.0 first product into +0.0 exactly as the old `float s = 0.0f; s += ...`
     * did), and all 16 results are formed before any store because `out` may alias `a` or `b`. */
    float t[16];
#define NMUL_ROW(i)                                                                              \
    do {                                                                                         \
        const float a0 = a[(i)*4], a1 = a[(i)*4 + 1], a2 = a[(i)*4 + 2], a3 = a[(i)*4 + 3];     \
        t[(i)*4 + 0] = (((0.0f + a0 * b[0]) + a1 * b[4]) + a2 * b[8]) + a3 * b[12];             \
        t[(i)*4 + 1] = (((0.0f + a0 * b[1]) + a1 * b[5]) + a2 * b[9]) + a3 * b[13];             \
        t[(i)*4 + 2] = (((0.0f + a0 * b[2]) + a1 * b[6]) + a2 * b[10]) + a3 * b[14];            \
        t[(i)*4 + 3] = (((0.0f + a0 * b[3]) + a1 * b[7]) + a2 * b[11]) + a3 * b[15];            \
    } while (0)
    NMUL_ROW(0); NMUL_ROW(1); NMUL_ROW(2); NMUL_ROW(3);
#undef NMUL_ROW
    memcpy(out, t, sizeof t);
}

/* The RSP's G_MTX_* flags (F3DEX, not F3DEX2) — asserted against the build's own gbi.h by
 * tools/check_gbi_flags.sh, so a GBI variant change cannot silently desync the mirror. */
#define TUROK_G_MTX_PROJECTION 0x01
#define TUROK_G_MTX_LOAD       0x02
#define TUROK_G_MTX_PUSH       0x04

/* ★ THE STACK IS FED BY THE DISPLAY-LIST WALK, NOT BY A BUILD-TIME MIRROR.
 *
 * A build-time mirror (the game calling a `turokMatrix` wrapper that also updated this stack)
 * looks equivalent and is NOT, for two measured reasons:
 *
 *   1. THE RSP READS A MATRIX'S CONTENTS WHEN THE LIST IS WALKED, not when the command was
 *      emitted (`gSPMatrix` is a MOVEWORD that carries the matrix's ADDRESS). The game rebuilds
 *      its matrices every frame, so an emit-time copy can be a frame stale.
 *   2. THE GAME'S DISPLAY LISTS ARE NESTED. A section's own display list carries its `gSPMatrix`
 *      commands, and the interpreter applies them when it descends into that list — a call-site
 *      mirror in the game's own code NEVER SEES THEM. Measured: a build-time mirror diverged from
 *      the interpreter on 62% of the draws.
 *
 * So the native stack is fed by the SAME walk that applies the interpreter's, at the SAME point,
 * with the matrix ALREADY DECODED (so the decode is not duplicated). The feed is a pair of calls
 * from the walker's matrix/pop handlers.
 *
 * The semantics are the RSP's EXACTLY (gfx_pc.cpp gfx_sp_matrix / gfx_sp_pop_matrix):
 *   - MODELVIEW|LOAD  replaces the top of the stack;
 *   - MODELVIEW|MUL   top = matrix * top (the matrix on the LEFT);
 *   - G_MTX_PUSH      duplicates the top and descends one level;
 *   - POPMTX          ascends one level, floored at the base;
 *   - PROJECTION|LOAD replaces the projection matrix.
 * and the ARITHMETIC is the interpreter's, in the interpreter's flat layout (out[i*4+j] == M[i][j]),
 * so the composed MP is the same flat bytes as `rsp.MP_matrix`. */
/* Build-time matrix feed for DL=0: decode the game's N64 Mtx NOW (a copy, at the emit
 * moment) and feed the native stack. Paired with stage-time MP capture below, this is
 * not the stale build-time mirror the findings retired: that mirror captured the MP at
 * REPLAY time from a stack whose tops had moved on; here each staged draw snapshots its
 * MP at stage time, in stream order. */
void turok_native_walk_matrix_n64(int flags, const void *mtx)
{
    float f[16];
    turok_n64mtx_to_float(mtx, f);
    turok_native_walk_matrix(flags, f);
}
/* turok_gfx.h: one decode feeds the walk, then the backend's CPU transform (projection or modelview), in that order. */
void tgfx_feed_n64mtx(int flags, const void *mtx)
{
    float f[16];
    turok_n64mtx_to_float(mtx, f);
    turok_native_walk_matrix(flags, f);
    if (flags & TUROK_G_MTX_PROJECTION) tgfx_set_projection(f);
    else                                tgfx_load_matrix(f);
}
void turok_native_walk_lookat_pair(const void *la)
{
    /* gSPLookAt: X record at la+0 -> index 0, Y record at la+16 -> index 1
     * (the interpreter's !((index-G_MV_LOOKATY)/2) mapping, G_MV_LOOKATY=0x82). */
    turok_native_walk_lookat(0, la);
    turok_native_walk_lookat(1, (const char *) la + 16);
}
void turok_native_walk_lights1(const void *lights1)
{
    /* Lights1 = { Ambient a (8B); Light l[1] (12B) }: NUMLIGHT counts ambient+l = 2,
     * directional at index 0, ambient record at index 1 (same layout the MOVEMEM feed
     * produces; the 12-byte read of the ambient mirrors the interpreter's). */
    const char *b = (const char *) lights1;
    turok_native_walk_num_lights(2);
    turok_native_walk_light(0, b + 8);
    turok_native_walk_light(1, b);
}
void turok_native_walk_matrix(int flags, const float m[16])
{
    if (flags & TUROK_G_MTX_PUSH) {
        if (flags & TUROK_G_MTX_PROJECTION) turok_native_lights_keep();   /* may overwrite the owed level */
        if (s_nmtx_depth + 1 < TGFX_NATIVE_MTX_DEPTH) {
            s_nat_mp_valid = 0;
            memcpy(s_nmtx_stack[s_nmtx_depth + 1], s_nmtx_stack[s_nmtx_depth], sizeof s_nmtx_stack[0]);
            s_nmtx_depth++;
        }
    }
    if (flags & TUROK_G_MTX_PROJECTION) {
        memcpy(s_nmtx_proj, m, sizeof s_nmtx_proj);
        s_nat_mp_valid = 0;
        {   /* The interpreter's 2D-ortho classification (gfx_pc.cpp:1701): the perspective
             * column's L1 norm; the native C3D arm reads g_turok_proj_is_2d for its
             * pillarbox decision, and at DL=0 this walk is its only source. */
            extern int g_turok_proj_is_2d;
            float p0 = s_nmtx_proj[3], p1 = s_nmtx_proj[7], p2 = s_nmtx_proj[11];
            float persp = (p0 < 0 ? -p0 : p0) + (p1 < 0 ? -p1 : p1) + (p2 < 0 ? -p2 : p2);
            g_turok_proj_is_2d = (persp < 0.5f) ? 1 : 0;
        }
        /* ★ A PROJECTION op does NOT dirty the lights: the interpreter sets `lights_changed`
         * only in the MODELVIEW branch (gfx_pc.cpp:1719), so the light coefficients it keeps
         * CACHED stay cached across a projection change. Dirtying here would recompute the
         * coefficients from a newer modelview than the interpreter's cached ones, and the two
         * would disagree on every draw after a projection op. */
    } else {
        s_nat_mp_valid = 0;
        s_nat_pub_valid = 0;
        if (flags & TUROK_G_MTX_LOAD) {
            memcpy(s_nmtx_stack[s_nmtx_depth], m, 16 * sizeof(float));
        } else {
            /* MUL: top = matrix * top (the matrix on the LEFT). */
            turok_nmtx_mul(s_nmtx_stack[s_nmtx_depth], m, s_nmtx_stack[s_nmtx_depth]);
        }
        /* The modelview changed, so the light coefficients derived from it must be recomputed —
         * the native counterpart of the interpreter's `lights_changed` flag. */
        turok_native_lights_dirty();
    }
}

void turok_native_walk_pop(void)
{
    /* The RSP floors a POP at the base (gfx_sp_pop_matrix refuses to pop the camera away). */
    if (s_nmtx_depth > 0) { s_nmtx_depth--; s_nat_mp_valid = 0; }
    /* ★ A POP DOES NOT INVALIDATE THE CACHED COEFFICIENTS. The interpreter's POP
     * (gfx_sp_pop_matrix) does NOT set `lights_changed` — so the coefficients it keeps cached
     * stay keyed to the modelview from BEFORE the pop. The native path must do the same: dirtying
     * here would recompute from the post-pop modelview and disagree with the interpreter on
     * exactly the draws that follow a pop. (Measured: the disagreement was 10 of 45 093 draws —
     * the group that follows a pop.) */
}

/* The native modelview stack's current depth (the RSP's level index). */
int turok_native_mtx_depth(void) { return s_nmtx_depth; }
/* Its top: the modelview a draw staged now takes (STILL-RETAIN, geometry.c, keeps each section's). */
void tgfx_native_mtx_top(float out[16]) { memcpy(out, s_nmtx_stack[s_nmtx_depth], sizeof s_nmtx_stack[0]); }

/* The MP that applies to the draw being staged: modelview * projection, in the interpreter's flat
 * layout (so the bytes are identical to the interpreter's `rsp.MP_matrix`). */
static void turok_native_mtx_mp_ready(void)   /* make s_nat_mp current */
{
    if (s_nat_mp_valid) return;
    turok_nmtx_mul(s_nat_mp, s_nmtx_stack[s_nmtx_depth], s_nmtx_proj);
    s_nat_mp_valid = 1;
}
static void turok_native_mtx_get_mp(float out[16])
{
    turok_native_mtx_mp_ready();
    memcpy(out, s_nat_mp, sizeof s_nat_mp);
}

/* ============================ the native path's own light set ============================
 * The RSP transforms each light's direction by the LIVE modelview and normalises it
 * (gfx_pc.cpp calculate_normal_dir), and shades every vertex with the result. The native path
 * read the interpreter's computed coefficients at the S2 marker, which made the interpreter
 * load-bearing for the native renderer's LIGHTING exactly as it was for its transform.
 *
 * ★ THE LIGHT STATE IS FED BY THE DISPLAY-LIST WALK, AND IT IS THE INTERPRETER'S OWN STATE.
 * `gSPLight(pkt, &name.l[0], n)` is a MOVEMEM that carries the light record's ADDRESS; the RSP
 * copies the record's bytes out of that address when the list is WALKED, and the game rebuilds its
 * light every frame (`CScene__SetupRealTimeLight`, `CEngineApp__UpdateSpiritMode`). So the native
 * path copies from the same address at the same moment — it does not re-derive the light set, and
 * it does not guess where the ambient is.
 *
 * The block layout is read BYTE-SIZED so the port does not depend on the N64 header's struct
 * padding: the RSP's own in-memory layout is what the display list encodes and therefore what the
 * interpreter reads (its MOVEMEM handler memcpy's `sizeof(Light_t)` bytes out of the block).
 *
 *   Light_t  = { col[3], pad1, colc[3], pad2, dir[3], pad3 }   -> 12 bytes (MEASURED, not assumed)
 *   Ambient_t= { col[3], pad1, colc[3], pad2 }                 ->  8 bytes
 *   Lights1  = { Ambient a; Light l[1]; }
 *   Lights2  = { Ambient a; Light l[2]; }
 *
 * ★ The SIZES are the N64's, MEASURED with a sizeof probe: the display list carries the RSP's
 * layout, so reading the block with the host's idea of the struct size reads the WRONG bytes for
 * the second light.
 */
#define TUROK_N64_LIGHT_SZ   12
#define TUROK_N64_AMBIENT_SZ  8
#define TUROK_NATIVE_MAX_LIGHTS 8

static int    s_nat_num_lights = 2;      /* the interpreter's `current_num_lights` (ambient included) */
/* The CACHED light coefficients and lookat axes — recomputed only when the modelview (or the
 * light set) changed, exactly as the interpreter's `lights_changed` flag does. */
static float  s_nat_lit_coeff[TUROK_NATIVE_MAX_LIGHTS][3];
static float  s_nat_lookat_coeff[2][3];
static uint8_t s_nat_lit_col[TUROK_NATIVE_MAX_LIGHTS][3];
static uint8_t s_nat_light[TUROK_NATIVE_MAX_LIGHTS][TUROK_N64_LIGHT_SZ];
static uint8_t s_nat_lookat[2][TUROK_N64_LIGHT_SZ];
static int    s_nat_lookat_enabled = 0;

static void turok_normalize3(float v[3])
{
    /* The interpreter's `gfx_normalize_vector` (gfx_pc.cpp:1598) — `sqrtf`, NO zero guard.
     *
     * `__builtin_sqrtf`, NOT `sqrtf`: this file deliberately does not include <math.h> (see the
     * note at the top — an IMPLICITLY DECLARED float function becomes `int f()` and returns
     * garbage). The first version of this code called `sqrtf` and got `int f()`, so the root was
     * truncated and the coefficients came out as inf/NaN — the light set silently wrong for every
     * draw. The builtin is the same IEEE single-precision sqrt the interpreter's `sqrtf` performs,
     * with no header and no implicit declaration. */
    float s = __builtin_sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    v[0] /= s; v[1] /= s; v[2] /= s;
}

/* The interpreter's `gfx_transposed_matrix_mul` (gfx_pc.cpp:1606): each component of `a` dotted
 * with a ROW of `b`. `b` is the interpreter's float[4][4] modelview; this stack holds the SAME
 * matrix in the SAME flat layout, so row i is out[i*4 .. i*4+3]. */
static void turok_transposed_mul3(float res[3], const float a[3], const float b[16])
{
    res[0] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    res[1] = a[0] * b[4] + a[1] * b[5] + a[2] * b[6];
    res[2] = a[0] * b[8] + a[1] * b[9] + a[2] * b[10];
}

/* The dir/127.f decode is a pure function of ONE signed byte, so all 256 values are precomputed
 * once. A lookup is BIT-IDENTICAL to the per-call divide on every target: each table entry is
 * produced by the identical expression (int->float is exact; the divide is correctly rounded and
 * rounded to float32 exactly once on both the host's x87 store and the VFP's vdiv.f32), and no
 * build here sets -ffast-math/-freciprocal-math, so neither compiler may fold the divide into a
 * reciprocal multiply on either side. This removes 3 of the 6 vdiv.f32 per call on the Old 3DS
 * (VFP11's divide is iterative; an L1 load is not) with zero numerical change. The census for
 * this item measured ~988 calculate_normal_dir calls per frame in warp 4002 (dettick, 150 frames).
 * Lazy init from the call itself covers every entry point (R6's init-before-use rule); the light
 * state is game-thread-only, so the one-time fill needs no synchronization. */
static float s_dir127[256];
static int   s_dir127_ready = 0;

static void turok_dir127_init(void)
{
    int i;
    for (i = 0; i < 256; i++) s_dir127[i] = (float)(int8_t) i / 127.f;
    s_dir127_ready = 1;
}

/* The interpreter's `calculate_normal_dir` (gfx_pc.cpp:1611-1615), applied to the native stack's
 * modelview: coeffs = normalize(transpose(modelview) * (dir / 127.f)). */
static void turok_native_calculate_normal_dir(const uint8_t *light, float coeffs[3], const float *mv)
{
    float d[3];
    CX_COUNT(dirs);
    if (!s_dir127_ready) turok_dir127_init();
    d[0] = s_dir127[light[8]];
    d[1] = s_dir127[light[9]];
    d[2] = s_dir127[light[10]];
    turok_transposed_mul3(coeffs, d, mv);
    turok_normalize3(coeffs);
}

/* Compute the coefficient cache: from the stack top when dirty, from the level of the culled section
 * that first needed it when owed. */
static void turok_native_light_coeffs(void)
{
    const float *mv = s_nmtx_stack[s_nat_mtx_dirty == NAT_DIRTY ? s_nmtx_depth : s_nat_mtx_dirty - NAT_OWED];
    int i;
    CX_COUNT(coeffs);
    for (i = 0; i < s_nat_num_lights - 1 && i < TUROK_NATIVE_MAX_LIGHTS; i++)
        turok_native_calculate_normal_dir(s_nat_light[i], s_nat_lit_coeff[i], mv);
    if (s_nat_lookat_enabled) {
        turok_native_calculate_normal_dir(s_nat_lookat[0], s_nat_lookat_coeff[0], mv);
        turok_native_calculate_normal_dir(s_nat_lookat[1], s_nat_lookat_coeff[1], mv);
    }
    s_nat_mtx_dirty = NAT_CLEAN;
}

/* ★ THE WALK FEEDS: the light count (the RSP's NUMLIGHT word) and the light records (the RSP's
 * MOVEMEM, which carries the record's ADDRESS and is copied at walk time). */
void turok_native_walk_num_lights(int n)
{
    s_nat_num_lights = n;
    s_nat_pub_valid = 0;
    /* The interpreter sets `lights_changed` on the NUMLIGHT word (gfx_pc.cpp:2779). */
    turok_native_lights_dirty();
}

void turok_native_walk_light(int index, const void *data)
{
    if (index < 0 || index >= TUROK_NATIVE_MAX_LIGHTS) return;
    turok_native_lights_keep();
    memcpy(s_nat_light[index], data, TUROK_N64_LIGHT_SZ);
    s_nat_pub_valid = 0;
}

void turok_native_walk_lookat(int index, const void *data)
{
    if (index < 0 || index > 1) return;
    /* The interpreter copies the Light record's `l` member (gfx_pc.cpp:2757) — i.e. the Light_t
     * at the address, which is what the RSP reads. */
    memcpy(s_nat_lookat[index], data, TUROK_N64_LIGHT_SZ);
    s_nat_pub_valid = 0;
    s_nat_lookat_enabled = (index == 0) ||
        (s_nat_lookat[1][8] || s_nat_lookat[1][9]);
    /* The interpreter sets `lights_changed` on the lookat MOVEMEM (gfx_pc.cpp:2759). */
    turok_native_lights_dirty();
}

/* Publish the light state for a draw: the interpreter's own layout — `n` counts the ambient (so
 * the directional lights are 0..n-2 and the ambient is n-1), the directional coefficients first,
 * and the ambient's COLOUR last. The interpreter's coefficients are computed for
 * 0..current_num_lights-2 (the ambient has none). */
/* The PUBLISHED light state, kept so the state oracle can report what the native draw is drawn
 * with (and so a reader can see the values without re-deriving them). */
static int     s_nat_pub_n = 0;
static float   s_nat_pub_coeff[TUROK_NATIVE_MAX_LIGHTS][3];
static uint8_t s_nat_pub_col[TUROK_NATIVE_MAX_LIGHTS][3];
static int     s_nat_pub_lookat_enabled = 0;
static float   s_nat_pub_lookat[2][3];

/* Counts every republish (every write to the s_nat_pub_* state). An interned pool entry
 * stamped with the current generation therefore holds EXACTLY the published bytes: the
 * intern fast path below can reuse the last entry without the memcmp. Exact by
 * construction — the memcmp would compare equal in precisely these cases. Census
 * (dettick, capture.cfg, 150 frames): the fast path would fire on 35.2% / 41.5% / 65.8%
 * of interns in warps 0 / 4002 / 6000 (442 intern calls/frame in warp 4002), skipping a
 * ~84-byte three-part memcmp each time. Starts at 1 so the zeroed pool entry 0 (stamp 0)
 * never matches a live generation. */
static unsigned long s_pub_gen = 1;

void turok_native_publish_lights(void)
{
    float    coeff[TUROK_NATIVE_MAX_LIGHTS][3];
    uint8_t  col[TUROK_NATIVE_MAX_LIGHTS][3];
    int      n = s_nat_num_lights, i, ndir;

    if (s_nat_pub_valid) return;
    CX_COUNT(publishes);

    /* ★ THE COEFFICIENTS ARE CACHED, AND RECOMPUTED ONLY WHEN THE MODELVIEW (OR THE LIGHT SET)
     * CHANGED — the interpreter's own `lights_changed` semantics (gfx_pc.cpp:1828-1834: recompute
     * when the flag is set, then clear it). Recomputing every time is NOT the same: the
     * interpreter's CACHED coefficients can be older than the live modelview, and a native path
     * that always recomputes disagrees with it on exactly those draws. */
    if (s_nat_mtx_dirty) {
#if !defined(PLATFORM_3DS)
        if (s_nat_mtx_dirty >= NAT_OWED) CX_COUNT(owed_used);
#endif
        turok_native_light_coeffs();
    }
    memcpy(coeff, s_nat_lit_coeff, sizeof coeff);
    memcpy(col, s_nat_lit_col, sizeof col);
    if (n < 0) n = 0;
    if (n > TUROK_NATIVE_MAX_LIGHTS) n = TUROK_NATIVE_MAX_LIGHTS;
    ndir = n - 1;                       /* the ambient is the LAST entry */
    for (i = 0; i < n; i++) { col[i][0] = col[i][1] = col[i][2] = 0; }
    for (i = 0; i < ndir && i < TUROK_NATIVE_MAX_LIGHTS; i++) {
        col[i][0] = s_nat_light[i][0];
        col[i][1] = s_nat_light[i][1];
        col[i][2] = s_nat_light[i][2];
    }
    if (ndir > 0 && ndir < TUROK_NATIVE_MAX_LIGHTS) {
        /* The ambient's colour is the RSP's LAST Light record's `col` — the game emits it as the
         * ambient (gSPSetLights1 emits `&name.a` LAST), and the interpreter reads the ambient from
         * `current_lights[num_lights-1]`. */
        col[ndir][0] = s_nat_light[ndir][0];
        col[ndir][1] = s_nat_light[ndir][1];
        col[ndir][2] = s_nat_light[ndir][2];
    }
    /* ★ NO BACKEND WRITE HERE (perf item 2A). Every staged record snapshots what this publishes and
     * `tgfx_native_replay` hands those values to `tgfx_native_set_lights`/`set_lookat` before it
     * submits the draw, so a stage-time backend write is the same conversion twice. Nothing reads
     * the backend's light state between stage and replay: the only draws submitted there are the
     * replayed ones (each applies its own record first), and the two non-staged fills (`tgfx_2d_fill`
     * on each arm) carry no LIGHTING/TEXGEN flag, so the shader's `u_lit`/`u_texgen` gates never look
     * at them.
     * What MUST stay here is the coefficient cache above and its timing: it is keyed to the modelview
     * at the last invalidation, so skipping this call would change which draws get fresh coefficients. */
    /* The published set every staged record interns (turok_native_light_intern). */
    s_nat_pub_n = n;
    memcpy(s_nat_pub_coeff, coeff, sizeof coeff);
    memcpy(s_nat_pub_col, col, sizeof col);
    s_nat_pub_lookat_enabled = s_nat_lookat_enabled;
    if (s_nat_lookat_enabled) {
        memcpy(s_nat_pub_lookat, s_nat_lookat_coeff, sizeof s_nat_pub_lookat);
    } else {
        memset(s_nat_pub_lookat, 0, sizeof s_nat_pub_lookat);
    }
    s_pub_gen++;
    s_nat_pub_valid = 1;
}

/* ===================== todo 8: fog / combiner / depth / aspect =====================
 * The native path's OWN copies of the last state the interpreter used to publish at the S2
 * marker, fed by the same walk at the same moments (the lights pattern above). The RSP
 * constants are restated locally (gbi.h values) so this TU needs no N64 header:
 *   G_ZBUFFER 0x1, G_FOG 0x10000, G_ZS_PRIM (1<<2), Z_CMP 0x10, Z_UPD 0x20,
 *   ZMODE_DEC 0xc00, cycle field shift 20 (1CYCLE=0, 2CYCLE=1), G_BL_CLR_FOG 3, G_BL_A_FOG 1. */
#define TUROK_G_ZBUFFER   0x00000001u
#define TUROK_G_FOG       0x00010000u
#define TUROK_Z_CMP       0x10u
#define TUROK_Z_UPD       0x20u
#define TUROK_ZMODE_DEC   0xc00u
#define TUROK_CYCLE_SHIFT 20u
#define TUROK_BL_CLR_FOG  3u
#define TUROK_BL_A_FOG    1u

static uint32_t s_nat_geom_mode = 0;
static uint32_t s_last_rm;   /* exact word of the most recent render-mode emit (T3 prep) */
static int      s_last_gf;   /* funnel mirrors of the geometry-mode G_FOG / G_ZBUFFER bits */
static int      s_last_zbuf;

void turok_native_walk_geometry_mode(uint32_t clear, uint32_t set)
{
    s_nat_geom_mode = (s_nat_geom_mode & ~clear) | set;
    /* T3 prep: funnel mirrors for the two geometry bits a migrated draw site needs when it
     * INHERITS its geometry state (e.g. the sky's GEOM_CLR(G_FOG) reaching the particle/fx
     * sites). Exact by construction — every geometry emit routes through here. */
    s_last_gf    = (s_nat_geom_mode & TUROK_G_FOG) ? 1 : 0;
    s_last_zbuf  = (s_nat_geom_mode & TUROK_G_ZBUFFER) ? 1 : 0;
}
void turok_native_walk_render_mode(uint32_t combined)
{
    /* T3 prep: the exact word every render-mode emit fed, kept as a global mirror so a
     * draw site that INHERITS its render mode (one emitted by another TU, or earlier in
     * this TU) can decode its own df/du/dc/zm via tgfx_drawstate_apply_rendermode without
     * reading any inherited walk state. geometry.c's TU-local s_native_staged_rm stays: it is the
     * per-site provenance for sites that emit right before staging. A migrated site may
     * rely on the global mirror only while NO render-mode emit executes between the emit
     * whose word it needs and its stage. */
    s_last_rm = combined;
}
