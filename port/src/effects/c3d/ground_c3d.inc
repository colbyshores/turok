/* === ground_c3d.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The ground detail on the PICA.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ the shell grass (turok_fx.h seam 7) ============================
 * ONE record per grass section, drawn as several draw packets: per shell, the chunk runs near enough for it.
 * Between shells only the fx block's row 6 (one vec4) and the alpha-test reference change, so a shell after
 * the first costs 8 + 2 command words plus 22 per run: no material apply, no MVP compose, no queued command.
 * The record's own apply (c3d_fx_grass_apply) binds the ramp on unit 1 (the noise is the material's texture on
 * unit 0), uploads the block with shell 0's row and sets shell 0's reference; tgfx_c3d_native_draw_arrays
 * then sees the pending grass and emits the packets (c3d_fx_grass_draws). Both eyes: the packets are inside
 * the left eye's list, which the right eye resubmits with its own delta, so the shells cost CPU once. */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    float       shell[TURFX_GRASS_SHELLS_MAX][4];
    int32_t     ref[TURFX_GRASS_SHELLS_MAX];        /* the alpha references, 0..255 (made at stage time) */
    int         nshell, nck;
    uint16_t    ck[TURFX_GRASS_CK_MAX * 3];         /* (first triangle, triangles, shells) per chunk */
    const void *ramp;                               /* the ramp's C3D_Tex */
    const void *mask;                               /* the baked mask's C3D_Tex (unit 2), NULL without */
} C3dFxGrass;
static C3dFxGrass s_fx_gd[TURFX_GRASS_MAX];
static int        s_fx_gd_n;
static const C3dFxGrass *s_fxg_pend;               /* applied, not drawn yet */
static void c3d_fx_grass_reset(void) { s_fx_gd_n = 0; s_fxg_pend = NULL; }

/* Stage time: copy the draw's side-table entry (the common pool is reset before the eyes replay). */
static __attribute__((noinline)) int c3d_fx_grass_stage(const TGfxMaterial *m)
{
    const TurokFxGrassDraw *g = g_turok_fx_grass_cur;
    C3dFxGrass *e;
    float us = 1.0f, vs = 1.0f;
    TGfxTex ramp;
    int k;
    if (!g || s_fx_gd_n >= TURFX_GRASS_MAX || g->nck > TURFX_GRASS_CK_MAX || g->nshell < 1
        || g->nshell > TURFX_GRASS_SHELLS_MAX) return -1;
    ramp = turok_fx_grass_ramp_tex();
    e = &s_fx_gd[s_fx_gd_n];
    if (ramp == TGFX_NULL || !tgfx_c3d_tex_gpu(ramp, &e->ramp, &us, &vs) || !e->ramp) return -1;
    e->mask = NULL;
    if ((m->key.flags & TGFX_MF_GRASSMASK)
        && (g->mask == TGFX_NULL || !tgfx_c3d_tex_gpu(g->mask, &e->mask, &us, &vs) || !e->mask)) return -1;
    if (e->mask) c3d_tex_hold(g->mask);
    memcpy(e->fx, g->fx, sizeof e->fx);
    memcpy(e->shell, g->shell, sizeof e->shell);
    for (k = 0; k < TURFX_GRASS_SHELLS_MAX; k++) {
        int32_t r = turok_fx_f2i(g->shell[k][3] * 255.0f);   /* no vcvt (9c R2) */
        e->ref[k] = r < 0 ? 0 : (r > 255 ? 255 : r);
    }
    e->nshell = g->nshell;
    e->nck = g->nck;
    memcpy(e->ck, g->ck, (size_t) g->nck * 3 * sizeof e->ck[0]);
    memcpy(e->fx[6], e->shell[0], sizeof e->fx[6]);
    c3d_tex_hold(ramp);
    return s_fx_gd_n++;
}

/* Replay time, after the plan is applied: unit 1 = the ramp (clamped), the fx block with shell 0, its reference. */
static __attribute__((noinline)) void c3d_fx_grass_apply(int fxg_i)
{
    if (turok_fx_grass_marks()) c3d_fx_stencil_on(TURFX_GRASS_BIT, 0); else if (s_fx_sten) c3d_fx_stencil_off();
    const C3dFxGrass *e = &s_fx_gd[fxg_i];
    if (s_fx_u1 != e->ramp) {
        C3D_TexSetWrap((C3D_Tex *) e->ramp, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexSetFilter((C3D_Tex *) e->ramp, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) e->ramp);
        s_fx_u1 = e->ramp;
    }
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    if (e->mask) {
        C3D_TexSetWrap((C3D_Tex *) e->mask, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexSetFilter((C3D_Tex *) e->mask, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(2, (C3D_Tex *) e->mask);
        s_fx_u2 = 1;
    }
    c3d_fx_upload(3, (const float (*)[4]) e->fx);
    if (s_st.aten != 1 || s_st.atref != e->ref[0]) {
        C3D_AlphaTest(true, GPU_GREATER, e->ref[0]);
        s_st.aten = 1; s_st.atref = e->ref[0];
    }
    s_fxg_pend = e;
}

static int c3d_fx_grass_pending(void) { return s_fxg_pend != NULL; }

/* Between two shells: row 6 of the fx block and the alpha-test reference, as direct command words when the
 * buffer has room and citro3d has nothing pending (else through citro3d: its next draw sends them). citro3d's own
 * records follow (C3D_FVUnif holds the row written; the alpha record is put back after the last shell). */
static int c3d_fx_grass_shell(const C3dFxGrass *e, int k)
{
    const int reg = s_nat_u.fx + 6;
    C3D_FVec *row = &C3D_FVUnif[GPU_VERTEX_SHADER][reg];
    const u32 at = 1u | ((u32) GPU_GREATER << 4) | ((u32) e->ref[k] << 8);
    *row = FVec4_New(e->shell[k][0], e->shell[k][1], e->shell[k][2], e->shell[k][3]);
    memcpy(s_upl_fx[6], e->shell[k], sizeof s_upl_fx[6]);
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
    C3D_AlphaTest(true, GPU_GREATER, e->ref[k]);
    return 0;                         /* the rest of this record goes through citro3d, which sends both */
}

static __attribute__((noinline)) void c3d_fx_grass_draws(uint32_t first)
{
    const C3dFxGrass *e = s_fxg_pend;
    int k, c, drawn = 0, direct = 1;
    s_fxg_pend = NULL;
    for (k = 0; k < e->nshell; k++) {
        if (k && !c3d_fx_grass_shell(e, k)) direct = 0;
        for (c = 0; c < e->nck; c++) {
            const uint32_t f0 = e->ck[c * 3];
            uint32_t n = 0;
            while (c < e->nck && e->ck[c * 3 + 2] > k && e->ck[c * 3] == f0 + n) { n += e->ck[c * 3 + 1]; c++; }
            if (!n) continue;
            if (!drawn) c3d_native_draw_one(first + f0 * 3u, n * 3u);
            else if (direct) c3d_native_draw_again(first + f0 * 3u, n * 3u);
            else        { c3d_unif_to_citro(); C3D_DrawArrays(GPU_TRIANGLES, (int) (first + f0 * 3u), (int) (n * 3u)); }
            drawn = 1;
            c--;
        }
    }
    /* citro3d's alpha record still says shell 0 (C3D_AlphaTest above): put the GPU back to it, so a later
     * re-send and the GPU agree; the native shadow (s_st) says the same. */
    if (e->nshell > 1) {
        if (!(*g_c3d_ctx.flags & ~(u32) (C3DCTX_F_ACTIVE | C3DCTX_F_DRAWUSED)) && gpuCmdBuf
            && gpuCmdBufOffset + 2 <= gpuCmdBufSize) {
            gpuCmdBuf[gpuCmdBufOffset] = 1u | ((u32) GPU_GREATER << 4) | ((u32) e->ref[0] << 8);
            gpuCmdBuf[gpuCmdBufOffset + 1] = C3D_HDR(GPUREG_FRAGOP_ALPHA_TEST, 0xF);
            gpuCmdBufOffset += 2;
        } else {
            C3D_AlphaTest(true, GPU_GREATER, e->ref[0]);
        }
    }
}
