/* === 06_material_apply.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Applying a plan to citro3d with per-register write dedup (the PICA redundant-write rule), the
 * invalidation hooks the frame and the compatibility program use, tgfx_bind_material.
 * Not a header; the include order in the host file is load-bearing. */
/* Do two blocks of `nwords` 32-bit words differ in any bit? The shadow tests of the native apply:
 * the same answer as memcmp() != 0 over the same bytes, without the call and its per-word branch. */
static inline u32 c3d_words_differ(const void *a, const void *b, unsigned nwords)
{
    const u32 *x = (const u32 *) a, *y = (const u32 *) b;
    u32 d = 0;
    unsigned k;
#pragma GCC unroll 4
    for (k = 0; k < nwords; k++) d |= x[k] ^ y[k];
    return d;
}

/* Apply a plan. ★ Per-draw state DEDUP, deliberately: re-issuing the SAME TEV/blend/depth register
 * writes on every draw is the documented PICA200 quirk that intermittently renders alpha==0 fragments
 * OPAQUE (CLAUDE.md "BILLBOARD/PARTICLE OPACITY BUG — redundant per-draw register-write quirk"), and
 * Turok submits long runs of same-material draws. So the last applied value is shadowed and an
 * unchanged one is not re-sent — identical state, fewer writes. `c3d_mat_invalidate()` drops the
 * shadow when anything else touches C3D state (the Fast3D path, a frame boundary). */
static struct { int valid, blend, bsrc, bdst, bka, dtest, dwrite, cull, aten, atref, dfunc; float dzoff; } s_st;
/* Register-write counters. They exist for ONE reason: "the dedup covers the whole apply path" is a
 * claim about a hardware-only hazard (re-issuing identical state provokes the PICA opaque-alpha
 * quirk), so `tgfx_c3d_hw_selftest` measures it — apply the same plan twice, expect zero writes —
 * instead of a reader having to re-derive it from the branches below. */
static int s_wr_tev, s_wr_state;
static int s_applied_nstages = -1;
static uint32_t s_applied_env[6][5];        /* last TEV stage state, for the stage dedup (sig[4] = the constant) */

void tgfx_mat_invalidate(void) { s_st.valid = 0; s_applied_nstages = -1; }

/* Depth-only invalidation. Used where the other backend programmed ONLY depth (the mid-frame
 * viewmodel depth clear: C3D_DepthMap + C3D_DepthTest). `s_st.valid = 0` would also drop blend /
 * cull / alpha AND (via s_applied_nstages) re-issue every TEV stage — the identical-write burst is
 * the PICA opaque-alpha quirk this dedup exists to prevent, and the clear touched no TEV state. So
 * sentinel only the depth blocker: dtest forces the compare/write-mask branch, dzoff the map. Both
 * sentinels are overwritten with the real plan values on the next c3d_mat_apply. */
static int s_mirror_pass;   /* 2 while the water's mirror image is drawn (gfx_citro3d.cpp), 0 otherwise */
void tgfx_c3d_mirror_pass(int on) { s_mirror_pass = on ? 2 : 0; }
void tgfx_mat_invalidate_depth(void) { s_st.dtest = -1; s_st.dzoff = -1.0f; }

/* Cull-only invalidation. setupPipeline() sets C3D_CullFace(GPU_CULL_NONE) directly every frame; the
 * native plans also cull NONE, so the next native draw re-asserts the same value. */
void tgfx_mat_invalidate_cull(void) { s_st.cull = -1; }

/* Alpha-test-only invalidation: the depth-clear quad writes C3D_AlphaTest(false) directly, so the shadow's
 * aten must not still claim the previous plan's GREATER-0 test is live (the PICA alpha==0 quirk fix). */
void tgfx_mat_invalidate_alpha(void) { s_st.aten = -1; }

/* ★ 3DS-3c — THE STAGE CONSTANT IS A COMBINER OPERAND, NOT A PLACEHOLDER. PICA has ONE constant
 * register per TEV stage, and the N64 combiners Turok actually ships name TWO different ones in the
 * same cycle all the time — `(PRIM-ENV)*TEXEL0+ENV` is G_CC_ROB_SELFILLUM_PSEUDO, used by half the
 * world — so `c3d_plan_stage` records the collision (`const_collide`, first-wins: the same rule the
 * Fast3D route applies at gfx_citro3d.cpp:621 `recConst`) and the VALUE here has to be the folded
 * prim/env byte quadruple rather than the white this used to hardcode. With white the whole
 * prim-coloured half of the game renders as its texture alone — visible, but only as "the world looks
 * flat", which is exactly the kind of defect a probe has to be able to name.
 *
 * ABGR8 is C3D_TexEnvColor's order (`GPU_RGBA8` in memory, 0xAABBGGRR as a word: r is the LOW byte).
 * The four classes the planner can fold in are the only constants a combiner can name that are not
 * the per-vertex shade; C3D_S_CLIT is the literal 1.0 and C3D_S_CZERO the literal 0, which the
 * classifier reaches through G_CCMUX_1 / G_CCMUX_0. */
static uint32_t c3d_const_abgr(int cls, const uint8_t *prim, const uint8_t *env)
{
    switch (cls) {
        case C3D_S_CPRIM:
            return ((uint32_t) prim[3] << 24) | ((uint32_t) prim[2] << 16)
                 | ((uint32_t) prim[1] << 8)  |  (uint32_t) prim[0];
        case C3D_S_CENV:
            return ((uint32_t) env[3] << 24) | ((uint32_t) env[2] << 16)
                 | ((uint32_t) env[1] << 8)  |  (uint32_t) env[0];
        case C3D_S_CZERO: return 0xFFFFFFFFu;   /* literal 0: the operand op is ONE_MINUS_*, so the
                                                 * register must hold all-ones (1 - 1 = 0). It folded
                                                 * 0x00000000 before this fix, which made every
                                                 * literal-0 combiner output WHITE (1 - 0 = 1):
                                                 * the blob shadow (ROB_BLACK_PRIMALPHA: RGB = 0,
                                                 * alpha = texel*prim) rendered as a white radial
                                                 * blob. The Fast3D arm spells the same trick as
                                                 * white-texture + ONE_MINUS (gfx_citro3d.cpp:688). */
        case C3D_S_CLIT:  return 0xFFFFFFFFu;   /* GPU_CONSTANT = 1.0 (no other constant-1 source) */
        default:          return 0xFFFFFFFFu;
    }
}
/* The constant a stage's EFFECTIVE state wants. RGB and alpha can name different classes in one stage
 * (that is the collision the plan records); when they do, first-wins gives the RGB pipe its source and
 * the alpha pipe is left with the same register — the documented residual, not a silent drop. */
static uint32_t s_fx_wlit_abgr = 0xFFFFFFFFu;   /* set by the apply of a water draw, read just below */
static uint32_t c3d_stage_const(const C3dMatPlan *p, int idx, const TGfxMaterial *m, int fog_alpha)
{
    static const uint8_t white[4] = { 255, 255, 255, 255 };
    const C3dTevStage *s = &p->st[idx];
    const uint8_t *prim = m ? m->prim : white;
    const uint8_t *env  = m ? m->env  : white;
    int rc = s->rgb_const, ac = s->a_const;
    uint32_t cv, ca;
    if (rc == C3D_S_UNSUP && ac == C3D_S_UNSUP) return 0xFFFFFFFFu;   /* not read by this stage */
    if (rc == C3D_S_FOG || ac == C3D_S_FOG) {
        /* The appended fog stage: RGB = the frozen G_FOG colour; alpha = the per-DRAW factor when the
         * factor rides CONSTANT (mode 2), otherwise the fog colour's own (unused) alpha. */
        const uint8_t *f = p->fog_rgba;
        cv = ((uint32_t) 255 << 24) | ((uint32_t) f[2] << 16) | ((uint32_t) f[1] << 8) | (uint32_t) f[0];
        ca = (p->fog == 2 && fog_alpha >= 0)
               ? (((uint32_t) (fog_alpha & 0xff) << 24) | 0x00FFFFFFu)
               : cv;
        return (cv & 0x00FFFFFFu) | (ca & 0xFF000000u);
    }
    if (rc == C3D_S_WLIT) return s_fx_wlit_abgr;   /* the water draw's shade (c3d_fx_plan_water) */
    cv = c3d_const_abgr(rc != C3D_S_UNSUP ? rc : ac, prim, env);
    ca = (ac != C3D_S_UNSUP) ? c3d_const_abgr(ac, prim, env) : cv;
    return (cv & 0x00FFFFFFu) | (ca & 0xFF000000u);
}

/* `fog_alpha` is the draw's own factor for a fog-mode-2 plan (0..255, -1 = none): plans are shared
 * between draws, so the factor travels beside the plan, not in it. */
/* The offset of a draw's stored depth: the plan's, for a decal at most what pulls it DECAL_PULL units towards the eye where
 * it lies (stored = near / distance). `mp` = its matrix, whose last element is the view depth of the mesh's origin. */
static float c3d_depth_offset(const C3dMatPlan *p, const float *mp)
{
    extern float g_cfg_nearclip;
    const float d = mp[15];
    float most;
    if (!p->decal || !TURFX_LT(1.0f, d)) return p->depth_zoff;
    most = TGFX3DS_DEPTH_DECAL_PULL * g_cfg_nearclip / (d * d);
    return TGFX3DS_DEPTH_OFFSET + (TURFX_LT(most, TGFX3DS_DEPTH_DECAL_BIAS) ? most : TGFX3DS_DEPTH_DECAL_BIAS);
}

static void c3d_mat_apply(const C3dMatPlan *p, const TGfxMaterial *m, int fog_alpha, float zoff)
{
    int i, any_stage = 0;
    for (i = 0; i < 6; i++) {
        if (i >= p->nstages) break;
        {   const C3dTevStage *s = &p->st[i];
            uint32_t sig[5];
            uint32_t cval;
            cval = c3d_stage_const(p, i, m, fog_alpha);

            /* Signature of the stage's EFFECTIVE state (funcs, sources, ops, constant rank). */
            sig[0] = (uint32_t) (s->rgb_func | (s->a_func << 8) | (s->a_x4 << 16));
            sig[1] = (uint32_t) (s->rgb_src[0] | (s->rgb_src[1] << 8) | (s->rgb_src[2] << 16));
            sig[2] = (uint32_t) (s->a_src[0] | (s->a_src[1] << 8) | (s->a_src[2] << 16));
            sig[3] = (uint32_t) ((s->rgb_const & 0xff) | ((s->a_const & 0xff) << 8)
                                 | ((s->rgb_op[0] & 0xf) << 16) | ((s->rgb_op[1] & 0xf) << 20)
                                 | ((s->rgb_op[2] & 0xf) << 24) | ((s->a_op[0] & 0xf) << 28));
            /* The CONSTANT is part of the signature: two draws can share a combiner and differ only in
             * PRIM (a lit section next to a tinted one), and a dedup that ignored it would silently keep
             * the previous draw's colour. */
            sig[4] = cval;
            if (i >= s_applied_nstages || c3d_words_differ(sig, s_applied_env[i], 5)) {
                C3D_TexEnv env;
                C3D_TexEnvInit(&env);
#ifdef TUROK_CMDDUMP_PERTURB
                { /* CMDLIST-GATE self-test: flip one TEV constant bit in the Nth env write of the dump frame. */
                  extern int g_turok_cmddump_live; static int n_env;
                  if (!g_turok_cmddump_live) n_env = 0;
                  else if (++n_env == TUROK_CMDDUMP_PERTURB) cval ^= 0x00010000u; }
#endif
                C3D_TexEnvColor(&env, cval);
                C3D_TexEnvFunc(&env, C3D_RGB,   (GPU_COMBINEFUNC) s->rgb_func);
                C3D_TexEnvSrc (&env, C3D_RGB,   (GPU_TEVSRC) s->rgb_src[0],
                                                (GPU_TEVSRC) s->rgb_src[1], (GPU_TEVSRC) s->rgb_src[2]);
                C3D_TexEnvOpRgb(&env, (GPU_TEVOP_RGB) s->rgb_op[0],
                                      (GPU_TEVOP_RGB) s->rgb_op[1], (GPU_TEVOP_RGB) s->rgb_op[2]);
                C3D_TexEnvFunc(&env, C3D_Alpha, (GPU_COMBINEFUNC) s->a_func);
                C3D_TexEnvSrc (&env, C3D_Alpha, (GPU_TEVSRC) s->a_src[0],
                                                (GPU_TEVSRC) s->a_src[1], (GPU_TEVSRC) s->a_src[2]);
                C3D_TexEnvOpAlpha(&env, (GPU_TEVOP_A) s->a_op[0],
                                        (GPU_TEVOP_A) s->a_op[1], (GPU_TEVOP_A) s->a_op[2]);
                if (s->a_x4) C3D_TexEnvScale(&env, C3D_Alpha, GPU_TEVSCALE_4);
                C3D_SetTexEnv(i, &env);
                s_wr_tev++;
                memcpy(s_applied_env[i], sig, sizeof sig);
                any_stage = 1;
            }
        }
    }
    /* (s_applied_nstages is deliberately NOT advanced here: the tail pass-through below is decided
     * against the chain the GPU was holding BEFORE this apply, and the final assignment is after it.) */
    /* ★ 3DS-3c — THE STAGES PAST THE PLAN'S LAST ONE ARE NOT "UNUSED", THEY ARE THE NEXT COMBINER.
     * PICA always evaluates all six TEV stages; the chain's end is whatever the LAST issued stage
     * leaves, and citro3d's default stage is MODULATE(TEXTURE0, PREVIOUS) — so a 1-stage plan that
     * writes only stage 0 gets multiplied by whatever unit 0 happened to hold (the scene's last
     * texture) before it reaches the framebuffer. Measured: a REPLACE(prim 64,128,255) quad rendered
     * as the scene's own (80,80,64) fog-ish colour, i.e. the plan's stage was correct and the OUTPUT
     * was not the plan's. The plan is the authority, so the tail of the chain is explicitly made a
     * pass-through (REPLACE(PREVIOUS) on both pipes).
     * Only re-written when the shadow says the GPU may hold something else. */
    if (i < 6 && (s_applied_nstages < 0 || s_applied_nstages > i)) {
        for (; i < 6; i++) {
            C3D_TexEnv env;
            C3D_TexEnvInit(&env);
            C3D_TexEnvSrc (&env, C3D_Both, GPU_PREVIOUS, GPU_PREVIOUS, GPU_PREVIOUS);
            C3D_TexEnvFunc(&env, C3D_Both, GPU_REPLACE);
            C3D_SetTexEnv(i, &env);
            s_wr_tev++;
        }
    }
    s_applied_nstages = p->nstages;

    if (!s_st.valid || s_st.blend != p->blend || s_st.bsrc != p->blend_src || s_st.bdst != p->blend_dst
        || s_st.bka != (p->blend_keep_a | s_mirror_pass)) {
        if (s_mirror_pass)      /* the mirror image: its alpha is what still shows through, 1 = nothing drawn */
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, p->blend ? (GPU_BLENDFACTOR) p->blend_src : GPU_ONE,
                           p->blend ? (GPU_BLENDFACTOR) p->blend_dst : GPU_ZERO,
                           GPU_ZERO, p->blend ? GPU_ONE_MINUS_SRC_ALPHA : GPU_ZERO);
        else if (p->blend_keep_a == 2) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_MIN, GPU_ZERO, GPU_ONE, GPU_ONE, GPU_ONE);
        else if (p->blend) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                                     (GPU_BLENDFACTOR) p->blend_src, (GPU_BLENDFACTOR) p->blend_dst,
                                     p->blend_keep_a ? GPU_ZERO : (GPU_BLENDFACTOR) p->blend_src,
                                     p->blend_keep_a ? GPU_ONE : (GPU_BLENDFACTOR) p->blend_dst);
        else          C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        s_st.blend = p->blend; s_st.bsrc = p->blend_src; s_st.bdst = p->blend_dst; s_st.bka = p->blend_keep_a | s_mirror_pass;
        s_wr_state++;
    }
    if (!s_st.valid || s_st.dtest != p->depth_test || s_st.dwrite != p->depth_write || s_st.dfunc != p->depth_func) {
        /* ★★★ 3DS-6 ROOT CAUSE (iter 128) — THE WRITE MASK. `GPU_WRITEMASK` is a BITFIELD over the
         * buffers a fragment may write, not a "depth yes/no" flag: GPU_WRITE_COLOR = 0x0F (RGBA),
         * GPU_WRITE_DEPTH = 0x10 (depth only), GPU_WRITE_ALL = 0x1F (both),
         * `/opt/devkitpro/libctru/include/3ds/gpu/enums.h:227-231`. This used to pass GPU_WRITE_DEPTH when
         * the material wrote depth — which MASKS THE COLOUR OFF, so every depth-writing native draw wrote
         * its depth and not one pixel: the world was fully rasterized, depth-tested and TEV-evaluated, and
         * then discarded at the framebuffer merge. Fast3D passes `depthMask ? GPU_WRITE_ALL :
         * GPU_WRITE_COLOR` (gfx_citro3d.cpp:2614) and that is the rule here too.
         * MEASURED (probe mode 11, which reproduced the bug by accident): flat red TEV, cull off, depth
         * test ON / compare ALWAYS, mask GPU_WRITE_DEPTH produced a frame BIT-IDENTICAL to the failing arm
         * (483 colours, modal 72.48 %) — the compare cannot reject anything there, so the only remaining
         * term was the mask. Mode 9 / `tgfx_c3d_relax_depth` pass GPU_WRITE_ALL and paint 79 %. */
        C3D_DepthTest(p->depth_test ? true : false,
                      (GPU_TESTFUNC) p->depth_func,
                      p->depth_write ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
        s_st.dtest = p->depth_test; s_st.dwrite = p->depth_write; s_st.dfunc = p->depth_func;
        s_wr_state++;
    }
    /* ★ 3DS-6 — program the depth MAP the compare reads. Until this existed the native arm inherited
     * whatever the last Fast3D draw left (normally `(1, 1)` = `z_ndc + 1`, but the mid-frame viewmodel
     * clear quad leaves `(0, 1)` = window depth 1.0 for every fragment, gfx_citro3d.cpp:3088), so the same
     * plan could compare against two different spaces depending on what preceded it. Same dedup discipline
     * as the rest: re-issuing an identical register write is the documented PICA hazard. */
    if (!s_st.valid || s_st.dzoff != zoff) {
        C3D_DepthMap(true, TGFX3DS_DEPTH_SCALE, zoff);
        s_st.dzoff = zoff;
        s_wr_state++;
    }
    {   const int cull = (s_mirror_pass && p->cull == GPU_CULL_BACK_CCW) ? GPU_CULL_FRONT_CCW : p->cull;
        if (!s_st.valid || s_st.cull != cull) {
            C3D_CullFace((GPU_CULLMODE) cull);
            s_st.cull = cull;
            s_wr_state++;
        } }
    if (!s_st.valid || s_st.aten != p->at_en || s_st.atref != p->at_ref) {
        if (p->at_en) C3D_AlphaTest(true, GPU_GREATER, p->at_ref);
        else          C3D_AlphaTest(false, GPU_ALWAYS, 0);
        s_st.aten = p->at_en; s_st.atref = p->at_ref;
        s_wr_state++;
    }
    s_st.valid = 1;
}

/* Is this material fogged RIGHT NOW? The material key says the combiner is a fog-shade one; the
 * interpreter's live geom/blend-derived bits say whether the RDP had fog on for this draw. Both are
 * consulted exactly as the Fast3D path does it — a fog-shade combiner with fog disabled must render
 * UNFOGGED, not fogged-to-the-fog-colour. */
static int c3d_mat_wants_fog(const TGfxMaterial *m)
{
    if (!s_fog_valid) return 0;
    if (!(m->key.flags & TGFX_MF_FOG)) return 0;
    /* The gate is the draw's own G_FOG geometry bit, a stable per-draw enable. The blend-derived bit
     * is not usable here: OR-ing it in fogs unfogged-blend draws (a blue over-tint), and AND-ing it
     * (the GL expression) flickers near terrain and reads 0 for the shadow decal's blend mode.
     * (vault: turok/findings/blend-derived-fog-gate-and-trilerp-collapse) */
    return s_fog_geom ? 1 : 0;
}

void tgfx_bind_material(const TGfxMaterial *m)
{
    C3dMatPlan p;
    if (!m) return;
    if (m->key.combine >= TGFX_CC_COUNT) return;
    c3d_plan_build(m, g_turok_cc_selectors[m->key.combine], s_cycle_2cyc,
                   s_dp_test, s_dp_write, s_dp_cmp,
                   c3d_mat_wants_fog(m) ? 1 : 0, s_dp_srcprim, s_dp_zmode, &p);
    c3d_mat_apply(&p, m, p.fog_alpha, p.depth_zoff);
}
