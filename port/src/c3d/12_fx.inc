/* === 12_fx.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * What the effects' draws (effects/c3d/) ask of the backend: the texture units, the stencil test, the screen's rows, the packets of a grass draw;
 * and what an ordinary draw after them has to undo.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ the texture units ============================ */
static const void *s_fx_u1;      /* what an effect last bound to unit 1 (NULL = unknown, or not an effect's) */
static int         s_fx_u1_used, s_fx_u2_used;   /* unit 1, 2 holds an effect's texture: the next ordinary draw puts a small white one there */
static void c3d_fx_u1_foreign(void) { s_fx_u1 = NULL; s_fx_u1_used = 0; }   /* the material's second texture took unit 1 */
static int  c3d_fx_u1_taken(void) { return s_fx_u1 != NULL; }
void c3d_fx_bind0(const void *tex)
{
    if (!tex || s_bind0_tex == tex) return;
    C3D_TexBind(0, (C3D_Tex *) tex);
    s_bind0_tex = tex; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
}
void c3d_fx_bind1(const void *tex, GPU_TEXTURE_WRAP_PARAM wrap)
{
    if (s_fx_u1 != tex) {
        C3D_TexSetWrap((C3D_Tex *) tex, wrap, wrap);
        C3D_TexSetFilter((C3D_Tex *) tex, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) tex);
        s_fx_u1 = tex;
    }
    s_fx_u1_used = 1;
}
void c3d_fx_unit1_used(void) { s_fx_u1_used = 1; }
void c3d_fx_bind2(const void *tex)
{
    C3D_TexSetWrap((C3D_Tex *) tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter((C3D_Tex *) tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexBind(2, (C3D_Tex *) tex);
    s_fx_u2_used = 1;
}

/* An ordinary draw after an effect's; two tests otherwise.
 * A unit with a texture bound is sampled by every fragment after it: leave a small one. Never NULL on units 1 and 2: citro3d's C3D_TexBind reads
 * the texture's type there, so a NULL is a data abort on the console (the emulator reads 0 and carries on). White is also what the rest of the
 * frame has on unit 2 (gfx_citro3d.cpp setupPipeline). */
static __attribute__((noinline)) void c3d_fx_none(void)
{
    if (s_upl_fx_on) c3d_fx_upload(C3D_FX_NONE, NULL);
    if (s_fx_u2_used || s_fx_u1_used) {
        C3D_Tex *white = tgfx_c3d_white_tex();
        if (white && s_fx_u2_used) C3D_TexBind(2, white);
        if (white && s_fx_u1_used) { C3D_TexBind(1, white); s_fx_u1 = white; }
        s_fx_u2_used = s_fx_u1_used = 0;
    }
}

/* ============================ the stencil ============================ */
/* Drop the shadow of its state: something else wrote it, or a draw needs it re-sent. */
#define C3D_FX_STEN_UNKNOWN 0x100
void tgfx_mat_invalidate_stencil(void) { s_fx_sten = C3D_FX_STEN_UNKNOWN; }
/* A quad drawn outside the native apply (depth clear, light shafts) must not meet a flame's or a shadow's test. */
void tgfx_c3d_stencil_off(void) { c3d_fx_stencil_off(); }
void c3d_fx_stencil_off(void)
{
    if (!s_fx_sten) return;
    C3D_StencilTest(false, GPU_ALWAYS, 0, 0xFF, 0);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_KEEP);
    s_fx_sten = 0;
}
/* The grass marks its pixels (bit TURFX_GRASS_BIT); a light or a shadow takes each pixel once by its own bit, `over`: of those
 * the grass marked. Once per run of draws, not per draw: every stencil call makes citro3d re-send its whole effect block (alpha
 * test, blend, depth), and an unchanged one re-sent per draw is what turns transparent texels opaque on the console
 * (06_material_apply.inc). */
void c3d_fx_stencil_on(int bit, int over)
{
    const int want = bit | (over << 8);
    if (s_fx_sten == want) return;
    if (over) C3D_StencilTest(true, GPU_EQUAL, TURFX_GRASS_BIT, TURFX_GRASS_BIT | bit, bit);
    else C3D_StencilTest(true, bit == TURFX_GRASS_BIT ? GPU_ALWAYS : GPU_NOTEQUAL, bit, bit, bit);
    C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, over ? GPU_STENCIL_INVERT : GPU_STENCIL_REPLACE);
    s_fx_sten = want;
}

/* ============================ resets ============================ */
static void c3d_fx_frame_reset(void)
{
    s_fx_u1 = NULL; s_bind1_tex = NULL;
    g_c3d_fx_draws = NULL;
    c3d_fx_water_reset(); c3d_fx_heat_reset(); c3d_fx_light_reset(); c3d_fx_grass_reset();
}
/* The left eye's list must not depend on state set before it (tgfx_c3d_native_list_begin). */
static void c3d_fx_list_begin(void)
{
    s_upl_fx_valid = 0;
    c3d_bool_put(s_nat_u.water_en, 0);
    c3d_bool_put(s_nat_u.heat_en, 0);
    c3d_bool_put(s_nat_u.grass_en, 0);
    c3d_bool_put(s_nat_u.wrefl_en, 0);
    c3d_bool_put(s_nat_u.wbaked_en, 0);
    c3d_bool_put(s_nat_u.wcopy_en, 0);
    s_upl_fx_wrefl = 0;
    s_upl_fx_on = 0;
    s_upl_fx_heat = 0;
    s_upl_fx_grass = 0;
    s_fx_sten = C3D_FX_STEN_UNKNOWN;
    s_fx_u1 = NULL; s_bind1_tex = NULL;
    s_fx_u2_used = 1;     /* unknown before the list: the first ordinary draw settles unit 2 */
}

/* ============================ the screen's rows ============================
 * The scene copy is the portrait target copied raw into a texture: 240x400 into 256x512, or (800px wide mode,
 * issue #8) 240x800 into 256x1024. Its rows are the panel's columns (c3d_top_fb_word): memory row
 * r = landscape x, and a texture's memory row r is t = 1 - r/H (the native program's 1 - v), so viewport y
 * (= topH - landscape x) maps to t = (y + H - topH) / H; viewport x is the memory column, s = x / 256. The
 * portrait viewport is applyViewport's, from the same logical rect.
 * The OUTPUTS stay in PHYSICAL 400x240 units (lines <= 240, columns <= 400): in wide mode the logical
 * landscape x is twice the physical column, so py and lw scale by 1/2 on the way in (in float: an odd
 * logical edge keeps its half) — and with H = 1024 = 2x512 and
 * topH = 800 = 2x400 the normalized t of the wide texture is the same number as the physical formula, so
 * the /256 and /512 below stand for both modes. */
void c3d_fx_screen_rows(float s[4], float t[4], float *lines, float *columns)
{
    const int topH = gfx3dsTopHeight();   /* the logical landscape width: 400, or 800 in wide mode */
    const float phys = (topH == 800) ? 0.5f : 1.0f;  /* logical landscape x -> physical column: a float
                                                      * scale, not a shift — an odd logical edge must not
                                                      * truncate; and no runtime divide (R11) */
    float vx = 0.0f, vy = 0.0f, vw = 240.0f, vh = 400.0f;
    if (s_vp[2] > 0 && s_vp[3] > 0) {
        int lx = s_vp[0], ly = s_vp[1], lw = s_vp[2], lh = s_vp[3], py;
        if (lx + lw > topH) lw = topH - lx;
        if (ly + lh > 240) lh = 240 - ly;
        if (lw < 0) lw = 0;               /* a viewport past the panel's edge holds nothing */
        py = topH - (lx + lw);
        if (py < 0) py = 0;
        /* scaled by phys (a multiply, never a runtime divide: the ARM11 has no divide instruction and
         * check_fx_arm_ops flags idiv in this per-frame function), and in FLOAT so an odd logical edge
         * keeps its half — 101 logical rows are 50.5 physical, not 50. */
        vx = (float) ly; vy = (float) py * phys; vw = (float) lh; vh = (float) lw * phys;
    }
    s[0] = 0.5f * vw * (1.0f / 256.0f); s[3] = (vx + 0.5f * vw) * (1.0f / 256.0f);
    t[1] = 0.5f * vh * (1.0f / 512.0f); t[3] = (vy + 0.5f * vh + 112.0f) * (1.0f / 512.0f);
    *lines = vw; *columns = vh;
}

/* ============================ a water draw's shade ============================ */
/* The shade the vertex program would have produced for the first vertex (the section is flat, so every
 * vertex has the same normal), from the draw's frozen light set: ambient + sum max(n.dir/127, 0) * col. */
static __attribute__((noinline)) uint32_t c3d_fx_flat_shade(const C3dLitSet *lit, uint32_t flags, const TGfxVtxN64 *v0)
{
    float c[3];
    int i, k;
    if ((flags & TGFX_MF_LIGHTING) && lit->n > 1) {
        int nr[3];
        for (k = 0; k < 3; k++) {            /* a baked colour lit as a normal is clamped, as in the vertex program */
            nr[k] = (flags & TGFX_MF_LITBAKED) ? v0->cn.rgba[k] : v0->cn.nrm[k];
            if (nr[k] > 127) nr[k] = 127;
        }
        const float n0 = (float) nr[0] * (1.0f / 127.0f);
        const float n1 = (float) nr[1] * (1.0f / 127.0f);
        const float n2 = (float) nr[2] * (1.0f / 127.0f);
        int ndir = lit->n - 1;
        if (ndir > 4) ndir = 4;
        for (k = 0; k < 3; k++) c[k] = lit->amb[k];
        for (i = 0; i < ndir; i++) {
            float d = lit->dir[i][0] * n0 + lit->dir[i][1] * n1 + lit->dir[i][2] * n2;
            if (TURFX_LT(0.0f, d)) for (k = 0; k < 3; k++) c[k] += d * lit->col[i][k];
        }
    } else {
        for (k = 0; k < 3; k++) c[k] = (float) v0->cn.rgba[k];
    }
    {   int32_t q[3];   /* clamped after the conversion, in integers: no vcmp/vmrs, no vcvt */
        for (k = 0; k < 3; k++) {
            q[k] = turok_fx_f2i(c[k]);   /* nearest */
            if (q[k] < 0) q[k] = 0;
            if (q[k] > 255) q[k] = 255;
        }
        return 0xFF000000u | ((uint32_t) q[2] << 16) | ((uint32_t) q[1] << 8) | (uint32_t) q[0];
    }
}

/* ============================ the packets of a grass draw ============================ */
void c3d_fx_alpha_ref(int ref)
{
    if (s_st.aten == 1 && s_st.atref == ref) return;
    C3D_AlphaTest(true, GPU_GREATER, ref);
    s_st.aten = 1; s_st.atref = ref;
}
/* As direct command words when the buffer has room and citro3d has nothing pending, else through citro3d, whose next draw sends them. citro3d's own
 * records follow (C3D_FVUnif holds the row written; the alpha record is put back after the last shell). */
int c3d_fx_next_shell(const float v[4], int ref)
{
    const int reg = s_nat_u.fx + 6;
    C3D_FVec *row = &C3D_FVUnif[GPU_VERTEX_SHADER][reg];
    const u32 at = 1u | ((u32) GPU_GREATER << 4) | ((u32) ref << 8);
    *row = FVec4_New(v[0], v[1], v[2], v[3]);
    memcpy(s_upl_fx[6], v, sizeof s_upl_fx[6]);
    if (!(*g_c3d_ctx.flags & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) && gpuCmdBuf
        && gpuCmdBufOffset + 10 <= gpuCmdBufSize) {
        const u32 *src = (const u32 *) row;
        u32 *d = &gpuCmdBuf[gpuCmdBufOffset];
        d[0] = 0x80000000u | (u32) reg;                                  /* float uniform config: 32-bit, register */
        d[1] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_CONFIG, 0xF);
        d[2] = src[0];
        d[3] = C3D_HDR(GPUREG_VSH_FLOATUNIFORM_DATA, 0xF) | (3u << 20);
        d[4] = src[1]; d[5] = src[2]; d[6] = src[3];
        d[7] = 0;
        d[8] = at;                                                       /* alpha test: on, GREATER, reference */
        d[9] = C3D_HDR(GPUREG_FRAGOP_ALPHA_TEST, 0xF);
        gpuCmdBufOffset += 10;
        return 1;
    }
    C3D_FVUnifDirty[GPU_VERTEX_SHADER][reg] = true;
    C3D_AlphaTest(true, GPU_GREATER, ref);
    return 0;
}
/* citro3d's alpha record still says shell 0: put the GPU back to it, so a later re-send and the GPU agree; s_st says the same. */
void c3d_fx_last_shell(int ref)
{
    if (!(*g_c3d_ctx.flags & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) && gpuCmdBuf
        && gpuCmdBufOffset + 2 <= gpuCmdBufSize) {
        gpuCmdBuf[gpuCmdBufOffset] = 1u | ((u32) GPU_GREATER << 4) | ((u32) ref << 8);
        gpuCmdBuf[gpuCmdBufOffset + 1] = C3D_HDR(GPUREG_FRAGOP_ALPHA_TEST, 0xF);
        gpuCmdBufOffset += 2;
    } else {
        C3D_AlphaTest(true, GPU_GREATER, ref);
    }
}
