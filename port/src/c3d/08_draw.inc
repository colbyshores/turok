/* === 08_draw.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The native draw's GPU words: the per-eye MVP, the uniform blocks and the fixed state packets
 * written straight into the command buffer, tgfx_c3d_native_draw_arrays and the eye delta.
 * Not a header; the include order in the host file is load-bearing. */
/* ==================== 3DS-3: the draw ====================
 *
 * The transform contract, and the ONE thing a native draw cannot inherit from the GL arm. On PC the
 * GL vertex shader receives the interpreter's `mp` UNCHANGED (`glUniformMatrix4fv(..., GL_FALSE, mp)`),
 * because GL's clip space is the N64's: y up, z in [-w, +w]. PICA is not: the top panel is rotated
 * and its clip z is [-w, 0]. The Fast3D/3DS route solves that with `buildTransform`
 * (gfx_citro3d.cpp:2432) applied to CPU-transformed clip-space geometry; the native path applies the
 * SAME matrix one stage earlier, composed with mp, so the vertex shader stays a single dp4 per row.
 *
 * `mp` is the interpreter's column-major MP_matrix (gfx_pc.cpp gfx_sp_vertex: out.x = mp[0]*x +
 * mp[4]*y + mp[8]*z + mp[12]*w), i.e. GL row i = (mp[i], mp[4+i], mp[8+i], mp[12+i]).
 *
 * ★★ 3DS-5(a) — THE NATIVE STAGE IS `tf x mp`, AND `tf` IS THE FRAME'S OWN PER-EYE TRANSFORM.
 * The Fast3D arm's vertex shader computes `out_i = dot(tf.r[i], c)` where `c = mp * v` is the GL clip
 * position gfx_pc already produced, and `tf` is buildTransform() (gfx_citro3d.cpp:2461) for THIS eye,
 * THIS frame — panel rotation, the stereo shear, and the warp zoom, all live in its rows. So the native
 * arm is exact by construction when it composes the same matrix one stage earlier:
 *     mvp = tf * G          (G = mp re-read as GL rows; out_i = dot(tf.r[i], c))
 * and NOT a re-derived copy of `tf`'s rows.
 * ★ WHAT THE RE-DERIVED COPY COST (found here, not in the probe): this function used to hardcode
 *     out.x = G.row1, out.y = -G.row0, out.z = (G.row2 - G.row3) * 0.5, out.w = G.row3
 * — a snapshot of buildTransform(eyeSign 0, zoom 1) taken when the native path had no stereo. It had
 * DRIFTED on shear and warp zoom, which it carried no terms for at all, and that is what passing `tf` in
 * removes: there is one definition of the transform, in the file that owns the frame.
 *
 * ★★ 3DS-6 CORRECTION — THE DEPTH TERM IT ALSO DROPPED WAS NOT REDUNDANT, AND THAT COST THE WHOLE WORLD.
 * 3DS-5a removed `0.5*(row2-row3)` on the reasoning that gfx_pc already emits the FINAL pre-perspective
 * `z = (z_orig - w)/2` on the CPU for PLATFORM_3DS (gfx_pc.cpp:2132-2138) and tf.r[2] is a pass-through,
 * so re-applying it would compress native depth twice. That holds for the vertices Fast3D's OWN shader
 * receives — they are the CPU-remapped ones. The native arm receives the opposite input: gfx_citro3d
 * replays a queued native cmd with the RAW object/world-space mesh vertices plus `mp`, and the shader does
 * `dp4 mvp[i], inpos` (tgfx_native.v.pica:97-100), so its `c.z` is GL-range `z_orig` in [-w, +w], NOT
 * PICA-range. Feed that to a pass-through tf and z/w lands in [-1, +1] while PICA's clip volume is [-1, 0]:
 * the hardware depth-clips everything past the mid-plane. At Turok's near=4/far=1024 (the draw-distance
 * slider's 1x setting) the mid-plane is about 8 world units out, so essentially the entire level is clipped
 * away and the native world arm draws nothing — the measured 3DS-6 residual (mae 13.71 / bad_pct 51.09 %,
 * 7396 colours collapsing to 485). The probes did not catch it because a probe quad sits at z = 0, i.e.
 * exactly on the far clip edge, where it still rasterizes.
 *
 * THE FIX IS ONE STAGE EARLIER THAN THE OLD COPY HAD IT: remap the INTERPRETER's clip z to PICA range on the
 * INPUT to `tf`, not on the output. `tf` is not only a rotation — its r[1].z carries the stereo shear
 * coefficient, which multiplies `c.z`, and Fast3D's own shader multiplies it by the ALREADY-remapped z
 * (gfx_citro3d.cpp:2497 `m->r[1].z = eyeSign * STEREO_EYE_SIGN * sShearZ * level`). Remapping after the multiply
 * would shear by the un-remapped depth and desync the two eyes' parallax; remapping `g[2]` before the
 * compose makes the native arm bit-for-bit the Fast3D arm's arithmetic.
 *
 * ★ WHY THIS IS ALSO THE REPLAY-SAFETY ANSWER (3DS-5a, vault
 * `citro3d-display-list-stereo-replay-non-fast3d`): the queued native cmd stores RAW object-space
 * vertices + `mp`, never a baked clip-space result, so re-entering it for the second eye with that eye's
 * `tf` is correct by construction. Had the MVP been baked at RECORD time the right eye would have drawn
 * the left eye's parallax. */
static void c3d_native_mvp(C3D_Mtx *out, const float *mp, const C3D_Mtx *tf)
{
    float g[4][4];   /* g[row][col] = the GL matrix's row `row` */
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) g[i][j] = mp[j * 4 + i];
    /* ★★ 3DS-6: the interpreter's clip z -> PICA clip z, on the INPUT side of `tf` (see the header note).
     * c.z' = (c.z - c.w)/2 is the same expression gfx_pc.cpp:2132-2138 evaluates per vertex for the Fast3D
     * arm; here it folds into row 2 of G, so the vertex shader still costs one dp4 per row. c.w is
     * untouched and rows 0/1 are untouched, which is what keeps the shear term exact. */
    for (j = 0; j < 4; j++) g[2][j] = 0.5f * (g[2][j] - g[3][j]);
    /* out = tf * g: out row i, COMPONENT j (the one multiplying v[j]) = sum_m tf.r[i].m * g[m][j].
     * Checked by tgfx_c3d_stereo_selftest — which caught this composition being written the other way
     * round (sum_m tf.r[i].m * g[0][m]): symmetric for the identity `mp` the probes use, wrong for every
     * real matrix, i.e. undetectable by any probe that draws from an identity MVP. */
    {
        for (i = 0; i < 4; i++) {
            C3D_FVec r;
            r.x = tf->r[i].x * g[0][0] + tf->r[i].y * g[1][0] + tf->r[i].z * g[2][0] + tf->r[i].w * g[3][0];
            r.y = tf->r[i].x * g[0][1] + tf->r[i].y * g[1][1] + tf->r[i].z * g[2][1] + tf->r[i].w * g[3][1];
            r.z = tf->r[i].x * g[0][2] + tf->r[i].y * g[1][2] + tf->r[i].z * g[2][2] + tf->r[i].w * g[3][2];
            r.w = tf->r[i].x * g[0][3] + tf->r[i].y * g[1][3] + tf->r[i].z * g[2][3] + tf->r[i].w * g[3][3];
            out->r[i] = r;
        }
    }
}

/* buildTransform(eyeSign 0, level 0, zoom 1) as a constant — gfx_citro3d.cpp:2481 with the two
 * normalised fullscreen remap constants (kGX/kGY = -1..1, so sxf=syf=1 and oxf=oyf=0) folded in.
 * `r[2]` stays a pass-through because the PICA depth remap now happens to the interpreter's clip z on the
 * INPUT side of the compose (see the note above c3d_native_mvp) — so this constant matches the frame's own
 * `tf` row for row, and the two cannot drift.
 * ★ 3DS-3c: the ONLY callers now are `tgfx_c3d_apply_native_draw`'s `tfm == NULL` fallback and the
 * selftest below. The replay path is HANDED the frame's own `tf`, so a drift between this matrix and
 * buildTransform can never reach the GPU on the path that actually renders. */
static void c3d_native_tf_mono(C3D_Mtx *m)
{
    Mtx_Zeros(m);
    m->r[0].y = 1.0f;      /* out.x =  c.y   (270 deg panel rotation) */
    m->r[1].x = -1.0f;     /* out.y = -c.x */
    m->r[2].z = 1.0f;      /* out.z =  c.z   (PICA-range on the way in, see c3d_native_mvp) */
    m->r[3].w = 1.0f;      /* out.w =  c.w                          */
}

/* Upload every per-draw uniform of the native program. Split out so the probe and the world path
 * cannot drift: both call this, and a term added for one is added for both. `uvx` is passed whole
 * (3 vec4s: uv scale/bias, the integer-texel quantizer, the texgen affine) because the shader selects
 * between them with its own `ifu`s — the CPU only has to fill the lanes the material actually uses.
 *
 * ★ C3D_FVec's component MEMORY order is (w,z,y,x) — PICA's own layout (types.h "Matches PICA
 * layout"). Never memset/float-cast a matrix into it: build each row with FVec4_New(x,y,z,w), which
 * places each component in the slot the hardware reads it from.
 *
 * ★ lights[] is NINE vec4s but C3D_Mtx holds four rows, so it is uploaded from a C3D_FVec[9] through
 * the Nx4 form (contiguous C3D_FVecs == the register block the GPU expects); the same for tgv[2].
 *
 * ★★ 3DS-6 — THE FOG UNIFORMS ARE IN THE SHADER'S OWN DEPTH UNITS, NOT THE PLAN'S. `fog_mul`/`fog_off`
 * arrive RAW (the N64's `fm`/`fo`, and the reference expression `clamp(zw*fm + fo, 0, 255)/255` is indexed
 * by the GL/N64-range `zw` in [-1,+1]). Since 3DS-6 the shader's `r0.z/r0.w` is PICA-range [-1,0] — the
 * range the hardware needs. WHICH side carries the compensation depends on the arm: the SHIPPED arm keeps
 * that range in the shader and folds the remap into this pair ((2*fm, fm+fo)), while the `fogwinv` lever
 * un-remaps in the shader to the raw clip z and therefore takes the raw pair (see the branch below). The
 * plan itself always carries the reference's units, so the selftest's CPU model of the reference expression
 * is unchanged. */
/* Uniform-block dedup: this ran 19 float vectors + 5 bool uniforms into the command
 * stream for EVERY native draw, including the 9 light vectors for draws whose plan
 * has lighting off. Consecutive draws overwhelmingly share uvx/tgv (same texture
 * transform), the whole light block (same light set), the fog pair, and the bools;
 * only the MVP genuinely changes per draw. A shadow of the last-uploaded blocks
 * skips the re-emission when the bytes are unchanged. Safety: citro3d keeps a
 * per-program uniform shadow and re-sends it when a program is re-configured, and
 * this function is the only writer of the native program's uniforms - so a skipped
 * upload always leaves citro3d holding exactly the values the draw needs. The
 * shadow is process-global (not per-eye): eye changes flow through the MVP, which
 * is never deduped. */
static float s_upl_uv[5][4];
static float s_upl_lights[9][4];
static float s_upl_fogv[2];
static int   s_upl_bools = -1, s_upl_valid = 0;

/* Plan item 37 step 2: the native program's uniforms are not handed to citro3d's dirty flags.
 * The values still live in citro3d's own arrays (C3D_FVUnif, C3D_BoolUnifs: its public record, so
 * whatever citro3d re-sends later is current), but which blocks changed is kept here, and the draw
 * (tgfx_c3d_native_draw_arrays) writes them itself instead of citro3d scanning 96 flags per shader
 * stage per draw. s_ublk is the float blocks in ascending register order, as citro3d's scan meets
 * them; bit i of s_unif_dirty is block i, C3D_UB_BOOL the bool register. */
#define C3D_FX_ROWS 9
enum { C3D_UB_MVP, C3D_UB_UVX, C3D_UB_TGV, C3D_UB_LIGHTS, C3D_UB_FOGV, C3D_UB_FX, C3D_UB_COUNT, C3D_UB_BOOL = C3D_UB_COUNT };
static struct { uint8_t reg, n; } s_ublk[C3D_UB_COUNT];
static uint8_t  s_ubit[C3D_UB_COUNT];   /* block kind -> its bit in s_unif_dirty */
static unsigned s_unif_dirty;

/* Called once the uniform locations are known. */
static void c3d_unif_blocks_init(void)
{
    const int reg[C3D_UB_COUNT] = { s_nat_u.mvp, s_nat_u.uvx, s_nat_u.tgv, s_nat_u.lights, s_nat_u.fogv, s_nat_u.fx };
    static const uint8_t n[C3D_UB_COUNT] = { 4, 3, 2, 9, 1, C3D_FX_ROWS };   /* vec4s c3d_native_upload / c3d_fx_upload write */
    int i, j;
    for (i = 0; i < C3D_UB_COUNT; i++) {
        int pos = 0;
        for (j = 0; j < C3D_UB_COUNT; j++) if (reg[j] < reg[i]) pos++;
        s_ublk[pos].reg = (uint8_t) reg[i];
        s_ublk[pos].n = n[i];
        s_ubit[i] = (uint8_t) (1u << pos);
    }
}

static inline void c3d_bool_put(int id, int value)   /* C3D_BoolUnifSet without its dirty flag */
{
    if (value) C3D_BoolUnifs[GPU_VERTEX_SHADER] |= (u16) BIT(id - 0x68);
    else       C3D_BoolUnifs[GPU_VERTEX_SHADER] &= (u16) ~BIT(id - 0x68);
}

/* The draw's MVP is composed in place: c3d_native_mvp writes these four registers. */
static inline C3D_Mtx *c3d_unif_mvp(void)
{
    return (C3D_Mtx *) &C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.mvp];
}

static void c3d_native_upload(const float uvx[3][4], const float tgv[2][4],
                              const float lights[9][4], float fog_mul, float fog_off,
                              int uv_quant, int texgen_en, int light_en, int fog_en, int eye3d)
{
    C3D_FVec *a;
    int i;
    s_unif_dirty |= s_ubit[C3D_UB_MVP];          /* the caller wrote it through c3d_unif_mvp() */
    if (!s_upl_valid || (c3d_words_differ(s_upl_uv, uvx, 3 * 4) | c3d_words_differ(s_upl_uv + 3, tgv, 2 * 4))) {
        a = &C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.uvx];
        for (i = 0; i < 3; i++) a[i] = FVec4_New(uvx[i][0], uvx[i][1], uvx[i][2], uvx[i][3]);
        a = &C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.tgv];
        for (i = 0; i < 2; i++) a[i] = FVec4_New(tgv[i][0], tgv[i][1], tgv[i][2], tgv[i][3]);
        s_unif_dirty |= s_ubit[C3D_UB_UVX] | s_ubit[C3D_UB_TGV];
        memcpy(s_upl_uv, uvx, 3 * sizeof(float[4]));
        memcpy(s_upl_uv + 3, tgv, 2 * sizeof(float[4]));
    }
    if (!s_upl_valid || c3d_words_differ(s_upl_lights, lights, 9 * 4)) {
        a = &C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.lights];
        for (i = 0; i < 9; i++) a[i] = FVec4_New(lights[i][0], lights[i][1], lights[i][2], lights[i][3]);
        s_unif_dirty |= s_ubit[C3D_UB_LIGHTS];
        memcpy(s_upl_lights, lights, sizeof s_upl_lights);
    }
    /* The shader keeps the remapped z/w and reads (2*fm, fm+fo): the fold that makes
     * 2*fm*z'/w + (fm+fo) equal the reference's fm*(z/w) + fo. */
    { float f0 = 2.0f * fog_mul;
      float f1 = fog_mul + fog_off;
      int bools = (uv_quant ? 1 : 0) | (texgen_en ? 2 : 0) | (light_en ? 4 : 0)
                | (fog_en ? 8 : 0) | (eye3d ? 32 : 0)
                | ((light_en & 3) > 1 ? 64 : 0) | (light_en & 4 ? 128 : 0);   /* light_en: 1 = one directional light, 2 = more, + 4 = baked colours */
      if (!s_upl_valid || s_upl_fogv[0] != f0 || s_upl_fogv[1] != f1) {
          C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.fogv] = FVec4_New(f0, f1, 0.0f, 0.0f);
          s_unif_dirty |= s_ubit[C3D_UB_FOGV];
          s_upl_fogv[0] = f0; s_upl_fogv[1] = f1;
      }
      if (!s_upl_valid || (bools & 207) != (s_upl_bools & 207)) {
          c3d_bool_put(s_nat_u.uv_quant,  uv_quant);
          c3d_bool_put(s_nat_u.texgen_en, texgen_en);
          c3d_bool_put(s_nat_u.light_en,  light_en != 0);
          c3d_bool_put(s_nat_u.light_baked, (light_en & 4) != 0);
          c3d_bool_put(s_nat_u.fog_en,    fog_en);
          c3d_bool_put(s_nat_u.light_more, (light_en & 3) > 1);
          s_unif_dirty |= 1u << C3D_UB_BOOL;
      }
      if (!s_upl_valid || (bools & 32) != (s_upl_bools & 32)) {
          c3d_bool_put(s_nat_u.eye3d, eye3d);
          s_unif_dirty |= 1u << C3D_UB_BOOL;
      }
      s_upl_bools = bools; }
    s_upl_valid = 1;
}

/* The effects' vertex uniforms (turok_fx.h seams 2, 2b, 6 and 7): the fx block and the water_en / heat_en /
 * grass_en / wrefl_en bools, deduplicated like the blocks above. `on` 0 = none, 1 = the water reflection, 2 = the
 * heat warp, 3 = the shell grass, 4 = the water's scene reflection overlay, 5 = the same from a baked map (heat_en,
 * grass_en and wrefl_en are read only under water_en, in that order; wbaked_en only under wrefl_en). Called for every native draw only while an effect draw has
 * run since the list began (s_upl_fx_on); a frame without one never reaches it. */
static float s_upl_fx[C3D_FX_ROWS][4];
static int   s_upl_skin_at = -1, s_upl_skin_n;   /* the bones the fx registers hold (c3d_skin_upload): their place in the frame's pool */
static int   s_upl_fx_valid, s_upl_fx_on, s_upl_fx_heat, s_upl_fx_grass, s_upl_fx_wrefl;
static void c3d_fx_upload(int on, const float fx[C3D_FX_ROWS][4])
{
    if (on && (!s_upl_fx_valid || c3d_words_differ(s_upl_fx, fx, C3D_FX_ROWS * 4))) {
        C3D_FVec *a = &C3D_FVUnif[GPU_VERTEX_SHADER][s_nat_u.fx];
        int i;
        for (i = 0; i < C3D_FX_ROWS; i++) a[i] = FVec4_New(fx[i][0], fx[i][1], fx[i][2], fx[i][3]);
        s_unif_dirty |= s_ubit[C3D_UB_FX];
        memcpy(s_upl_fx, fx, sizeof s_upl_fx);
        s_upl_fx_valid = 1;
        s_upl_skin_at = -1;
    }
    if ((on != 0) != (s_upl_fx_on != 0)) {
        c3d_bool_put(s_nat_u.water_en, on != 0);
        s_unif_dirty |= 1u << C3D_UB_BOOL;
    }
    s_upl_fx_on = on;
    if (on && (on == 2) != s_upl_fx_heat) {
        c3d_bool_put(s_nat_u.heat_en, on == 2);
        s_unif_dirty |= 1u << C3D_UB_BOOL;
        s_upl_fx_heat = (on == 2);
    }
    if (on && (on == 3) != s_upl_fx_grass) {   /* 3 = the shell grass (water_en on, heat_en off, grass_en on) */
        c3d_bool_put(s_nat_u.grass_en, on == 3);
        s_unif_dirty |= 1u << C3D_UB_BOOL;
        s_upl_fx_grass = (on == 3);
    }
    if (on && (on >= 4 ? on : 0) != s_upl_fx_wrefl) {   /* 4, 5 = the water's scene reflection (seam 2b; grass_en off) */
        c3d_bool_put(s_nat_u.wrefl_en, on >= 4);
        c3d_bool_put(s_nat_u.wbaked_en, on == 5);
        s_unif_dirty |= 1u << C3D_UB_BOOL;
        s_upl_fx_wrefl = on >= 4 ? on : 0;
    }
}

/* A skinned draw's bones (turok_skin.h), into the fx registers: no effect draw is skinned, and the next one re-sends its own
 * rows. Written here and at once, never through citro3d's dirty flags or c3d_unif_emit: one citro3d run of dirty registers is
 * one packet whose length field ends at 256 words, and the first draw after a program bind has the program's constants dirty
 * beside these registers, so a full skin would overflow it. Packets of 8 bones stay far inside. */
#define C3D_SKIN_PACKET_ROWS 24
static int s_upl_skin;
static void c3d_skin_upload(int pool_at, int n)
{
    const float (*rows)[4];
    int at, k;
    if ((n > 0) != s_upl_skin) {
        s_upl_skin = n > 0;
        c3d_bool_put(s_nat_u.skin_en, s_upl_skin);
        s_unif_dirty |= 1u << C3D_UB_BOOL;
    }
    if (!n || (pool_at == s_upl_skin_at && n == s_upl_skin_n)) return;
    s_upl_skin_at = pool_at;
    s_upl_skin_n = n;
    s_upl_fx_valid = 0;
    rows = tgfx_skin_rows(pool_at);
    for (at = 0; at < n; at += C3D_SKIN_PACKET_ROWS) {
        const int m = (n - at < C3D_SKIN_PACKET_ROWS) ? n - at : C3D_SKIN_PACKET_ROWS;
        u32 w[C3D_SKIN_PACKET_ROWS * 4];
        const u32 *s = (const u32 *) &rows[at][0];
        for (k = 0; k < m * 4; k += 4) {   /* a register is sent w first */
            w[k] = s[k + 3]; w[k + 1] = s[k + 2]; w[k + 2] = s[k + 1]; w[k + 3] = s[k];
        }
        GPUCMD_AddWrite(GPUREG_VSH_FLOATUNIFORM_CONFIG, 0x80000000 | (u32) (s_nat_u.fx + at));
        GPUCMD_AddWrites(GPUREG_VSH_FLOATUNIFORM_DATA, w, (u32) m * 4);
    }
}

/* ---- Plan item 37 DIRECT-CMD: a native draw writes its own PICA command words -------------------
 * Every packet below is transcribed from the vendored citro3d (lib/citro3d/source, v1.7.1) and from
 * libctru's GPUCMD_Add layout: first parameter, header, the remaining parameters, and one zero pad
 * word when the parameter count is even. CMDLIST-GATE (tools/pica_cmd_diff.py) compares the result
 * with citro3d's own words. */
#define C3D_HDR(reg, mask)  ((u32) GPUCMD_HEADER(0, (mask), (reg)))   /* GPUCMD_AddMaskedWrite */
#define C3D_HDR_INC(reg)    ((u32) GPUCMD_HEADER(1, 0xF, (reg)))      /* GPUCMD_AddIncrementalWrites */

/* A packet of the state tables below: its header and how many consecutive parameter words it takes. */
typedef struct { u32 hdr; u32 n; } C3dPkt;

/* Append the packets of `t`, their parameters taken in order from `par`, in GPUCMD_Add's layout:
 * first parameter, header with (n - 1) in bits 20-27, the other parameters, and a zero pad word when
 * n is even. Returns the next free word. Every call names a constant table and count, and both loops
 * are unrolled, so a block compiles to its stores: the table is where the registers are written
 * down, not something walked per draw. */
static inline __attribute__((always_inline)) u32 *c3d_put(u32 *restrict p, const C3dPkt *t, const int npkt,
                                                          const u32 *restrict par)
{
    int i;
#pragma GCC unroll 16
    for (i = 0; i < npkt; i++) {
        const u32 n = t[i].n;
        u32 k;
        p[0] = par[0];
        p[1] = t[i].hdr | ((n - 1) << 20);
#pragma GCC unroll 8
        for (k = 1; k < n; k++) p[1 + k] = par[k];
        p += 1 + n;
        if (!(n & 1)) *p++ = 0;
        par += n;
    }
    return p;
}

/* The state blocks of C3Di_UpdateContext (lib/citro3d/source/base.c) a native draw can have pending,
 * each as the packets citro3d's bind function writes for it. */
/* viewport: GPUCMD_AddIncrementalWrites(GPUREG_VIEWPORT_WIDTH, ctx->viewport, 4) + GPUREG_VIEWPORT_XY */
static const C3dPkt s_pkt_viewport[2] = {
    { C3D_HDR_INC(GPUREG_VIEWPORT_WIDTH), 4 }, { C3D_HDR(GPUREG_VIEWPORT_XY, 0xF), 1 },
};
/* scissor: GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, ctx->scissor, 3) */
static const C3dPkt s_pkt_scissor[1] = { { C3D_HDR_INC(GPUREG_SCISSORTEST_MODE), 3 } };
/* C3Di_EffectBind (effect.c); the parameters come from c3d_ctx_effect_params in the same order */
static const C3dPkt s_pkt_effect[14] = {
    { C3D_HDR(GPUREG_DEPTHMAP_ENABLE, 0xF), 1 },   { C3D_HDR(GPUREG_FACECULLING_CONFIG, 0xF), 1 },
    { C3D_HDR_INC(GPUREG_DEPTHMAP_SCALE), 2 },     { C3D_HDR_INC(GPUREG_FRAGOP_ALPHA_TEST), 4 },
    { C3D_HDR(GPUREG_GAS_DELTAZ_DEPTH, 0x8), 1 },  { C3D_HDR(GPUREG_BLEND_COLOR, 0xF), 1 },
    { C3D_HDR(GPUREG_BLEND_FUNC, 0xF), 1 },        { C3D_HDR(GPUREG_LOGIC_OP, 0xF), 1 },
    { C3D_HDR(GPUREG_COLOR_OPERATION, 7), 1 },     { C3D_HDR(GPUREG_FRAGOP_SHADOW, 0xF), 1 },
    { C3D_HDR(GPUREG_EARLYDEPTH_TEST1, 1), 1 },    { C3D_HDR(GPUREG_EARLYDEPTH_TEST2, 0xF), 1 },
    { C3D_HDR(GPUREG_EARLYDEPTH_FUNC, 1), 1 },     { C3D_HDR(GPUREG_EARLYDEPTH_DATA, 0x7), 1 },
};
/* The per-unit and per-stage blocks have one shape each and differ in their registers only, so
 * their tables hold the headers (parameter count included) and the shape is written out once. */
#define C3D_HDR_INC_N(reg, n)  (C3D_HDR_INC(reg) | (((n) - 1u) << 20))
/* C3Di_SetTex (texture.c), a 2-D texture: border colour, dimensions, parameters, LOD and address as
 * five incremental writes, then the format */
static const u32 s_hdr_tex[3][2] = {
    { C3D_HDR_INC_N(GPUREG_TEXUNIT0_BORDER_COLOR, 5), C3D_HDR(GPUREG_TEXUNIT0_TYPE, 0xF) },
    { C3D_HDR_INC_N(GPUREG_TEXUNIT1_BORDER_COLOR, 5), C3D_HDR(GPUREG_TEXUNIT1_TYPE, 0xF) },
    { C3D_HDR_INC_N(GPUREG_TEXUNIT2_BORDER_COLOR, 5), C3D_HDR(GPUREG_TEXUNIT2_TYPE, 0xF) },
};
/* C3Di_TexEnvBind (texenv.c): a stage's five words; stages 4 and 5 sit two register blocks further up */
static const u32 s_hdr_texenv[6] = {
    C3D_HDR_INC_N(GPUREG_TEXENV0_SOURCE, 5), C3D_HDR_INC_N(GPUREG_TEXENV1_SOURCE, 5),
    C3D_HDR_INC_N(GPUREG_TEXENV2_SOURCE, 5), C3D_HDR_INC_N(GPUREG_TEXENV3_SOURCE, 5),
    C3D_HDR_INC_N(GPUREG_TEXENV4_SOURCE, 5), C3D_HDR_INC_N(GPUREG_TEXENV5_SOURCE, 5),
};
/* Words the blocks come to when every one is pending: viewport 8, scissor 4, effect 34, three texture
 * units of 8, the texture-status block's three single writes, six stages of 6. */
enum { C3D_STATE_MAX_WORDS = 8 + 4 + 34 + 3 * 8 + 3 * 2 + 6 * 6 };

/* C3D_DrawArrays' own packets (lib/citro3d/source/drawArrays.c, after its C3Di_UpdateContext call):
 * eleven single-parameter writes, as (parameter, header) pairs. The vertex count and the first
 * vertex are patched into the copy. */
enum { C3D_DRAW_WORDS = 22, C3D_DRAW_W_COUNT = 6, C3D_DRAW_W_FIRST = 8 };
static const u32 s_draw_words[C3D_DRAW_WORDS] = {
    GPU_TRIANGLES, C3D_HDR(GPUREG_PRIMITIVE_CONFIG, 2),      /* primitive type */
    1,             C3D_HDR(GPUREG_RESTART_PRIMITIVE, 0xF),   /* start a new primitive */
    0x80000000,    C3D_HDR(GPUREG_INDEXBUFFER_CONFIG, 0xF),  /* unused by an array draw, still required */
    0,             C3D_HDR(GPUREG_NUMVERTICES, 0xF),         /* [C3D_DRAW_W_COUNT] */
    0,             C3D_HDR(GPUREG_VERTEX_OFFSET, 0xF),       /* [C3D_DRAW_W_FIRST] */
    1,             C3D_HDR(GPUREG_GEOSTAGE_CONFIG2, 1),      /* array drawing mode on */
    0,             C3D_HDR(GPUREG_START_DRAW_FUNC0, 1),      /* drawing mode */
    1,             C3D_HDR(GPUREG_DRAWARRAYS, 0xF),          /* trigger */
    1,             C3D_HDR(GPUREG_START_DRAW_FUNC0, 1),      /* configuration mode */
    0,             C3D_HDR(GPUREG_GEOSTAGE_CONFIG2, 1),      /* array drawing mode off */
    1,             C3D_HDR(GPUREG_VTX_FUNC, 0xF),            /* clear the post-vertex cache */
};

/* The dirty native uniforms, as C3D_UpdateUniforms(GPU_VERTEX_SHADER) writes them
 * (lib/citro3d/source/uniforms.c): per run of consecutive dirty registers one
 * GPUREG_VSH_FLOATUNIFORM_CONFIG write (0x80000000 | first register: 32-bit float mode) and one
 * GPUREG_VSH_FLOATUNIFORM_DATA packet of four words per register, in ascending register order;
 * then the bool register. A run joins adjacent blocks exactly when citro3d's register scan would.
 * Appends at `p` and returns the next free word; the caller has made room for C3D_UNIF_MAX_WORDS. */
enum { C3D_UNIF_VEC4S = 4 + 3 + 2 + 9 + 1 + C3D_FX_ROWS,   /* the blocks' sizes, as c3d_unif_blocks_init lists them */
       C3D_UNIF_MAX_WORDS = C3D_UB_COUNT * 4 + C3D_UNIF_VEC4S * 4 + 2 };   /* every block its own run, + the bool write */
_Static_assert(C3D_UNIF_VEC4S * 4 <= 256, "one run fits one GPUCMD_Add packet (256 parameters)");
static u32 *c3d_unif_emit(u32 *p)
{
    const unsigned m = s_unif_dirty;
    int i = 0;
    s_unif_dirty = 0;
    while (i < C3D_UB_COUNT) {
        unsigned reg, end, nw, k;
        const u32 *restrict src;
        u32 *restrict d;
        if (!(m & (1u << i))) { i++; continue; }
        reg = s_ublk[i].reg;
        end = reg + s_ublk[i].n;
        for (i++; i < C3D_UB_COUNT && (m & (1u << i)) && s_ublk[i].reg == end; i++) end += s_ublk[i].n;
        nw = (end - reg) * 4;                      /* a multiple of 4: the packet ends in one pad word */
        src = (const u32 *) &C3D_FVUnif[GPU_VERTEX_SHADER][reg];
        d = p;
        d[0] = 0x80000000 | reg;
        d[1] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_CONFIG, 0xF);
        d[2] = src[0];
        d[3] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_DATA, 0xF) | ((nw - 1) << 20);
        d[4] = src[1]; d[5] = src[2]; d[6] = src[3];
        for (k = 4; k < nw; k += 4) {              /* the remaining registers, a vec4 per pass */
            d[3 + k] = src[k];     d[4 + k] = src[k + 1];
            d[5 + k] = src[k + 2]; d[6 + k] = src[k + 3];
        }
        d[3 + nw] = 0;
        p += 4 + nw;
    }
    if (m & (1u << C3D_UB_BOOL)) {
        p[0] = 0x7FFF0000 | C3D_BoolUnifs[GPU_VERTEX_SHADER];
        p[1] = C3D_HDR(GPUREG_VSH_BOOLUNIFORM, 0xF);
        p += 2;
    }
    return p;
}

/* Hand the dirty native uniforms to citro3d instead: its next context update writes them, merged
 * with whatever else it has pending. */
static __attribute__((noinline)) void c3d_unif_to_citro(void)
{
    const unsigned m = s_unif_dirty;
    int i, k;
    s_unif_dirty = 0;
    for (i = 0; i < C3D_UB_COUNT; i++)
        if (m & (1u << i))
            for (k = 0; k < s_ublk[i].n; k++) C3D_FVUnifDirty[GPU_VERTEX_SHADER][s_ublk[i].reg + k] = true;
    if (m & (1u << C3D_UB_BOOL)) C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] = true;
}

/* The pending state blocks of citro3d's context, written as C3Di_UpdateContext writes them and in
 * its order: viewport, scissor, effect, texture units and their status, combiner stages. `*pf` is the
 * context's flag word; the served bits are cleared in it. citro3d's setters stay the record of this
 * state (the native apply and the replay still call them); only the flush is here.
 * Returns the next free word, or NULL, with nothing changed, when a unit to be re-sent holds a
 * texture that is not 2-D (C3Di_SetTex writes six addresses for a cube): that draw is citro3d's. */
static inline u32 *c3d_state_emit(u32 *restrict p, u32 *pf)
{
    const C3dCtx *const cx = &g_c3d_ctx;
    u32 f = *pf;
    int i;
    if (f & C3DCTX_F_VIEWPORT) p = c3d_put(p, s_pkt_viewport, 2, cx->viewport);
    if (f & C3DCTX_F_SCISSOR)  p = c3d_put(p, s_pkt_scissor, 1, cx->scissor);
    if (f & C3DCTX_F_EFFECT) {
        u32 fx[C3DCTX_FX_PARAMS];
        c3d_ctx_effect_params(fx);
        p = c3d_put(p, s_pkt_effect, 14, fx);
    }
    if (f & C3DCTX_F_TEXALL) {
        u32 units = 0, cfg;
        for (i = 0; i < 3; i++) {
            C3D_Tex *const t = cx->tex[i];
            if (!t) continue;
            units |= BIT(i);
            if (f & (C3DCTX_F_TEX0 << i)) {
                if (C3D_TexGetType(t) != GPU_TEX_2D) return NULL;
                p[0] = t->border;
                p[1] = s_hdr_tex[i][0];
                p[2] = t->dim;
                p[3] = t->param;
                p[4] = t->lodParam;
                p[5] = osConvertVirtToPhys(t->data) >> 3;
                p[6] = t->fmt;
                p[7] = s_hdr_tex[i][1];
                p += 8;
            }
        }
        /* Enable the bound units and ask for a texture-cache clear, as base.c does; the clear goes
         * out after the unit configuration, and the record keeps the word without the request. */
        cfg = (*cx->texConfig & ~(7u | BIT(16))) | units;
        *cx->texConfig = cfg;
        p[0] = cfg | BIT(16);
        p[1] = C3D_HDR(GPUREG_TEXUNIT_CONFIG, 0xB);
        p[2] = BIT(16);
        p[3] = C3D_HDR(GPUREG_TEXUNIT_CONFIG, 0x4);
        p[4] = *cx->texShadow;
        p[5] = C3D_HDR(GPUREG_TEXUNIT0_SHADOW, 0xF);
        p += 6;
    } else if (f & C3DCTX_F_TEXSTATUS) {
        /* The status block alone: the unit word, the cache clear if the record asks for one, the shadow word. */
        const u32 cfg = *cx->texConfig;
        p[0] = cfg;
        p[1] = C3D_HDR(GPUREG_TEXUNIT_CONFIG, 0xB);
        p += 2;
        if (cfg & BIT(16)) {
            *cx->texConfig = cfg & ~BIT(16);
            p[0] = BIT(16);
            p[1] = C3D_HDR(GPUREG_TEXUNIT_CONFIG, 0x4);
            p += 2;
        }
        p[0] = *cx->texShadow;
        p[1] = C3D_HDR(GPUREG_TEXUNIT0_SHADOW, 0xF);
        p += 2;
    }
    if (f & C3DCTX_F_TEXENVALL)
        for (i = 0; i < 6; i++)
            if (f & (C3DCTX_F_TEXENV0 << i)) {
                const u32 *const e = (const u32 *) &cx->texEnv[i];
                p[0] = e[0];
                p[1] = s_hdr_texenv[i];
                p[2] = e[1];
                p[3] = e[2];
                p[4] = e[3];
                p[5] = e[4];
                p += 6;
            }
    *pf = f & ~(C3DCTX_F_VIEWPORT | C3DCTX_F_SCISSOR | C3DCTX_F_EFFECT | C3DCTX_F_TEXALL
                | C3DCTX_F_TEXSTATUS | C3DCTX_F_TEXENVALL);
    return p;
}

/* Every flag C3Di_UpdateContext acts on that c3d_state_emit does not serve means the draw is
 * citro3d's: a render-target or program switch, the attribute or buffer record, the fog unit's
 * registers, procedural textures, gas, the light environment. */
#define C3D_NAT_FLAGS (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED | C3DCTX_F_VIEWPORT | C3DCTX_F_SCISSOR | C3DCTX_F_EFFECT \
                       | C3DCTX_F_TEXALL | C3DCTX_F_TEXSTATUS | C3DCTX_F_TEXENVALL | C3DCTX_F_FOGLUT)

/* Can this draw's context update be written here? Only when everything citro3d has pending is one
 * of the blocks above and the native uniforms. The tests follow C3Di_UpdateContext line by line:
 *  - a flag outside C3D_NAT_FLAGS;
 *  - a queued fog table while the fog unit is on (with the unit off citro3d leaves it queued), or
 *    the unit in gas mode, which citro3d updates on every draw;
 *  - a bound light environment (updated on every draw) or a dirty fixed attribute;
 *  - uniform words of citro3d's own: a program bind queues the program's constants and the bool
 *    register (C3Di_LoadShaderUniforms sets C3D_BoolUnifsDirty on every bind, which is the test),
 *    and the compatibility program's transform shares registers with the native MVP. That is the
 *    first native draw after any compatibility draw and the first of every replayed range; citro3d
 *    then merges the native blocks into its own runs as it always did. Nothing else writes a
 *    citro3d uniform between two native draws: tgfx_c3d_native_eye's callers flush it with
 *    C3Di_UpdateContext or start a range;
 *  - less than a draw's worth of room in the command buffer, so that a full buffer is met by
 *    GPUCMD_Add's own test. */
static inline int c3d_draw_is_native(u32 f)
{
    const C3dCtx *const cx = &g_c3d_ctx;
    const u32 fog = *cx->texEnvBuf & 7;
    if (f & ~(u32) C3D_NAT_FLAGS) return 0;
    if (fog == GPU_GAS || ((f & C3DCTX_F_FOGLUT) && fog != GPU_NO_FOG)) return 0;
    if (*cx->lightEnv || *cx->fixedAttribDirty) return 0;
    if (C3D_BoolUnifsDirty[GPU_VERTEX_SHADER]) return 0;
    if (!gpuCmdBuf || gpuCmdBufOffset + C3D_STATE_MAX_WORDS + C3D_UNIF_MAX_WORDS + C3D_DRAW_WORDS > gpuCmdBufSize)
        return 0;
    return 1;
}

/* C3D_DrawArrays(GPU_TRIANGLES, first, count) for a native draw. What citro3d's context update would
 * write for this draw is written here from citro3d's own record, in its order - the pending state
 * blocks, then the native uniforms (the last thing a context update writes) - followed by the draw
 * packets from the table. No dirty-flag scan, no GPUCMD_Add call chain. C3D_DrawArrays also marks
 * the context "draw used"; C3Di_SplitFrame and a render-target switch read that mark to flush the
 * framebuffer caches, so it is set here the same way.
 * A draw c3d_draw_is_native or c3d_state_emit refuses goes to citro3d whole, native uniforms
 * included: nothing has been written or changed for it at that point. */
static int  c3d_fx_grass_pending(void);              /* c3d/12_fx.inc: a grass draw is applied and not drawn yet */
static void c3d_fx_grass_draws(uint32_t first);      /* ... its shells and chunk runs, from the span at `first` */
static void c3d_native_draw_one(uint32_t first, uint32_t count);
void tgfx_c3d_native_draw_arrays(uint32_t first, uint32_t count)
{
    if (c3d_fx_grass_pending()) { c3d_fx_grass_draws(first); return; }
    c3d_native_draw_one(first, count);
}

/* A draw packet only, for the second and later packets of one record (the shell grass): the state and the uniforms
 * were written by the record's first packet, so C3D_DrawArrays's words follow directly. Through citro3d when the
 * buffer has no room for them (its own test then splits) or when citro3d has state pending. */
static void c3d_native_draw_again(uint32_t first, uint32_t count)
{
    const u32 f = *g_c3d_ctx.flags;
    if ((f & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) || C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] || s_unif_dirty
        || !gpuCmdBuf || gpuCmdBufOffset + C3D_DRAW_WORDS > gpuCmdBufSize) {
        c3d_unif_to_citro();
        C3D_DrawArrays(GPU_TRIANGLES, (int) first, (int) count);
        return;
    }
    {   u32 *restrict d = &gpuCmdBuf[gpuCmdBufOffset];
        int k;
#pragma GCC unroll 22
        for (k = 0; k < C3D_DRAW_WORDS; k++) d[k] = s_draw_words[k];
        d[C3D_DRAW_W_COUNT] = count;
        d[C3D_DRAW_W_FIRST] = first;
        gpuCmdBufOffset += C3D_DRAW_WORDS;
    }
    *g_c3d_ctx.flags = f | C3DCTX_F_DRAWUSED;
}

static void c3d_native_draw_one(uint32_t first, uint32_t count)
{
    u32 f = *g_c3d_ctx.flags;
    u32 *p = NULL;
    if (c3d_draw_is_native(f)) p = c3d_state_emit(&gpuCmdBuf[gpuCmdBufOffset], &f);
    if (!p) {
        c3d_unif_to_citro();
        C3D_DrawArrays(GPU_TRIANGLES, (int) first, (int) count);
        return;
    }
    p = c3d_unif_emit(p);
    {   u32 *restrict d = p;
        int k;
#pragma GCC unroll 22
        for (k = 0; k < C3D_DRAW_WORDS; k++) d[k] = s_draw_words[k];
        d[C3D_DRAW_W_COUNT] = count;
        d[C3D_DRAW_W_FIRST] = first;
    }
    gpuCmdBufOffset = (u32) (p + C3D_DRAW_WORDS - gpuCmdBuf);
    *g_c3d_ctx.flags = f | C3DCTX_F_DRAWUSED;
}

/* Set the per-eye clip-y delta the shader adds to 3-D draws: y += dz * z + dw * w. Zero for the left
 * eye and for mono; the right eye's replay of the left eye's command list sets it once. */
void tgfx_c3d_native_eye(float dz, float dw)
{
    if (s_nat_ready) C3D_FVUnifSet(GPU_VERTEX_SHADER, s_nat_u.eye, 0.0f, 0.0f, dz, dw);
}

/* ★ 3DS-3c REMOVED the direct-draw entry that used to live here (`c3d_native_draw_mesh`, which swapped
 * citro3d's GLOBAL AttrInfo/BufInfo mid-frame and drew a retained mesh with DrawElements). Every world
 * draw now goes through tgfx_draw_mesh_mvp -> the replay queue below, so this backend has exactly ONE
 * native draw path and it runs against the single attribute layout gfx_citro3d_init installs once. The
 * retained per-mesh C3D_BufInfo in C3dMesh is now unused by the draw (kept: it is what proved the PICA
 * attribute layout in 3DS-3, and `bi_ok` is still the readiness gate). */


/* ★ GBI-free 3DS-3c — the backend's queue entry (defined in gfx_citro3d.cpp). `matIdx` names a
 * material this file retained for the frame (`c3d_native_stage_mat`), 0 = a probe with no material.
 * Declared HERE, above its first use, because the world record path below is what fills it. */
extern int gfx_citro3d_native_queue(const void *v, int vf, int nverts, const float *mp,
                                   uint32_t color, uint32_t flags, const void *tex, float us, float vs,
                                   int vpX, int vpY, int vpW, int vpH, const int *sc, int matIdx);
/* VBO-RETAIN: same, but the TGFX3DS_VF_MESH span is already resident at vertex index `first` of the
 * linear heap. */
extern uint32_t gfx_citro3d_native_last_first(void);          /* the first vertex of the span the last queued draw reads */
extern const void *gfx_citro3d_lin_ptr(uint32_t first);      /* the TGFX3DS_VF_MESH vertex at that index */
extern int gfx_citro3d_native_queue_retained(uint32_t first, int nverts, const float *mp,
                                   uint32_t color, uint32_t flags, const void *tex, float us, float vs,
                                   int vpX, int vpY, int vpW, int vpH, const int *sc, int matIdx);
