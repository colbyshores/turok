/* === 05_combiner_plan.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The material plan: the game's raw combiner selectors classified into PICA TEV sources, the stage
 * chain, fog as a TEV stage, blend, alpha test and depth (c3d_plan_build).
 * Not a header; the include order in the host file is load-bearing. */
/* ==================== 3DS-2: material key -> TEV / blend / depth ====================
 *
 * The combiner fidelity earned on the PC leg (11/11 scenes, bad_pct 0.0000 %) is expressed in
 * `g_turok_cc_selectors[combine][16]` — the game's OWN G_CCMUX_[x] / G_ACMUX_[x] ids for both cycles —
 * and on PC it is evaluated by a GL fragment shader (tgfx_gl.c). On PICA there is no shader for it:
 * the combiner IS the six fixed-function TEV stages. This block is that translation, and it is
 * STRUCTURALLY the same one the Fast3D route already uses (port/fast3d/gfx_citro3d.cpp:683
 * `buildTevChain` — one N64 cycle per TEV stage, chained through GPU_PREVIOUS), so the two 3DS
 * arms are comparable and a divergence is a bug in one of them, not a design difference.
 *
 * ★ Two things are PLANNED rather than applied directly, because both are measurable without a GPU:
 * (a) the stage chain, so `c3d_mat_selftest()` can walk every TGfxCombine and report how many fit
 *     the 6 PICA stages and how many need the white-texture literal or collide on the single
 *     per-stage constant register; (b) blend/depth/cull/alpha-test, mirrored 1:1 from the GL
 *     backend's ground-truth `apply_render_state` (tgfx_gl.c:1228). The draw (3DS-3) then only
 *     has to call `c3d_mat_apply` and submit vertices.
 *
 * ★ PICA has ONE constant register PER STAGE (per pipe pair). Turok's combiners routinely name TWO
 * per-draw constants in one cycle — `(PRIM-ENV)*TEXEL0+ENV` is G_CC_ROB_SELFILLUM_PSEUDO, used by
 * half the world. That is inexpressible in one stage on PICA. The plan records the collision
 * (`const_collide`) instead of silently dropping one, and first-wins (the Fast3D route's own rule,
 * gfx_citro3d.cpp:621 `recConst`). `c3d_mat_selftest` counts them so the size of the problem is a
 * number, not a guess — the same discipline as the S1 texture-LOD finding. */

/* PICA source operand classification for a raw N64 combiner selector.
 * ★ 3DS-3d adds C3D_S_FOG: the constant of the APPENDED fog stage is neither PRIM nor ENV — it is the
 * G_FOG colour (a different register entirely; `tgfx_set_fog`), and for the per-draw path its alpha is
 * that draw's averaged factor. It cannot be folded from the TGfxMaterial, which is why it needs its own
 * rank rather than reusing C3D_S_CENV (the pre-3DS-3d placeholder: a fogged draw then mixed toward the
 * ENVIRONMENT colour, i.e. toward whatever tint that section used). */
enum { C3D_S_UNSUP = 0, C3D_S_TEX0, C3D_S_TEX1, C3D_S_PRIMARY, C3D_S_PREV,
       C3D_S_CPRIM, C3D_S_CENV, C3D_S_CLIT, C3D_S_CZERO, C3D_S_FOG,
       C3D_S_WLIT };   /* the water draw's own shade, moved off the vertex colour (c3d_fx_plan_water) */

/* Raw G_CCMUX_[x] (rgb plane) -> classification. Case ORDER matters: G_CCMUX_1 == G_CCMUX_CENTER == 6
 * and G_CCMUX_0 == 31, exactly as gfx_pc.cpp's `switch (c[i][0][j])` resolves them (that switch is
 * what the Fast3D route feeds its TEV builder), so the literal wins over the texgen centre — Turok
 * never uses centre/scale in a combiner. */
static int c3d_cls_rgb(unsigned a)
{
    switch (a) {
        case G_CCMUX_COMBINED:      return C3D_S_PREV;
        case G_CCMUX_1:             return C3D_S_CLIT;      /* 6: literal 1 (see above) */
        case G_CCMUX_TEXEL0:        return C3D_S_TEX0;
        case G_CCMUX_TEXEL1:        return C3D_S_TEX1;
        case G_CCMUX_PRIMITIVE:     return C3D_S_CPRIM;
        case G_CCMUX_SHADE:         return C3D_S_PRIMARY;   /* the one per-vertex interpolant */
        case G_CCMUX_ENVIRONMENT:   return C3D_S_CENV;
        case G_CCMUX_TEXEL0_ALPHA:  return C3D_S_TEX0;      /* alpha-as-colour: op SRC_ALPHA */
        case G_CCMUX_TEXEL1_ALPHA:  return C3D_S_TEX1;
        case G_CCMUX_PRIMITIVE_ALPHA: return C3D_S_CPRIM;
        case G_CCMUX_SHADE_ALPHA:   return C3D_S_PRIMARY;
        case G_CCMUX_ENV_ALPHA:     return C3D_S_CENV;
        case G_CCMUX_0:             return C3D_S_CZERO;
        default:                    return C3D_S_UNSUP;     /* NOISE/K4/K5/LOD_FRACTION/PRIM_LOD */
    }
}
/* Raw G_ACMUX_[x] (alpha plane). G_ACMUX_COMBINED == G_ACMUX_LOD_FRACTION == 0 and
 * G_ACMUX_1 == G_ACMUX_PRIM_LOD_FRAC == 6; the COMBINED reading is the one Turok uses (same
 * positional disambiguation gfx_pc.cpp applies). */
static int c3d_cls_a(unsigned a)
{
    switch (a) {
        case G_ACMUX_COMBINED:      return C3D_S_PREV;
        case G_ACMUX_TEXEL0:        return C3D_S_TEX0;
        case G_ACMUX_TEXEL1:        return C3D_S_TEX1;
        case G_ACMUX_PRIMITIVE:     return C3D_S_CPRIM;
        case G_ACMUX_SHADE:         return C3D_S_PRIMARY;
        case G_ACMUX_ENVIRONMENT:   return C3D_S_CENV;
        case G_ACMUX_1:             return C3D_S_CLIT;
        case G_ACMUX_0:             return C3D_S_CZERO;
        default:                    return C3D_S_UNSUP;
    }
}

typedef struct {
    int rgb_func, a_func;            /* GPU_REPLACE / MODULATE / INTERPOLATE */
    int rgb_src[3], a_src[3];        /* GPU_TEVSRC */
    int rgb_op[3],  a_op[3];         /* GPU_TEVOP_RGB_* / GPU_TEVOP_A_* */
    int rgb_const, a_const;          /* C3D_S_CPRIM/CENV/CLIT/CZERO folded here, C3D_S_UNSUP = none */
    int a_x4;                        /* the alpha pipe's result times four */
    int const_collide;               /* two different constants wanted by one pipe in this stage */
    int const_collide_alpha;         /* same, for the alpha pipe (the mix split below splits RGB only) */
    /* ★ 3DS-6 (iter 178) — an OPERAND the classifier could not name was SUBSTITUTED with the shade
     * (the `default:` arm of c3d_plan_stage), which is a different event from a constant collision.
     * `unsupported` has always counted only the collision, so every recorded `unsup=0` reads as "no
     * operand was substituted" when it only ever meant "no constant collided" — the census field was
     * narrower than its name. Counted separately and reported separately so recorded artifacts keep
     * their meaning (iter 177 named this defect and deliberately did not redefine `unsupported`). */
    int substituted;                 /* an unnamed selector was drawn as the shade colour */
} C3dTevStage;

typedef struct {
    int          nstages, over_budget, unsupported;
    int          subst;          /* stages whose operand was substituted (see C3dTevStage.substituted) */
    int          fog;            /* 0 = none, 1 = per-vertex (PRIMARY.a), 2 = per-draw (CONSTANT.a) */
    int          fog_stage;      /* index of the appended fog stage, -1 when fog == 0 */
    /* ★ 3DS-3d — the fog is FROZEN with the plan, like the material. `fog_rgba` is the G_FOG colour
     * that was live when this draw was RECORDED (the appended stage's constant reads it, C3D_S_FOG), and
     * `fog_mul`/`fog_off` are the RAW fm/fo the vertex shader's factor needs. Reading them at replay time
     * would use whichever section was recorded LAST, which is the same class of bug 3DS-3c fixed for the
     * TEV plan. `fog_alpha` is the per-DRAW factor for mode 2 (0..255): the shade alpha is already spoken
     * for on those materials, so the factor rides the fog constant's alpha instead. */
    uint8_t      fog_rgba[4];
    float        fog_mul, fog_off;
    int          fog_alpha;
    C3dTevStage  st[6];
    /* render-mode state, mirrored from tgfx_gl.c apply_render_state */
    int blend, blend_src, blend_dst, depth_test, depth_write, cull;
    /* `at_en` = the cutoff is ON, `at_ref` = its THRESHOLD (0..255). Before iter 160 `at_ref` was a
     * second copy of the enable bit and every test ran at ref 0; see the 3DS-6 note where they are set. */
    int at_en, at_ref;
    /* ★★★ 3DS-6 (iter 130) — THE TEXTURE WRAP, RESOLVED AT PLAN TIME AND RE-ASSERTED PER DRAW.
     * The wrap is a property of the C3D_Tex OBJECT, which this backend shares by CONTENT HASH
     * (`tgfx_tex_lookup`), and the upload stamps it once as GPU_REPEAT/GPU_REPEAT
     * (tgfx_c3d.c, tgfx_c3d_tex_create). So a per-material `G_TX_CLAMP` / `G_TX_MIRROR` request has
     * nowhere to live unless the DRAW re-asserts it — this is the same "a lever written at create time
     * is overwritten per draw" defect class the HUD point sampler, `TGFX_MF_CULL_BACK` and the world
     * sampler each already paid for (CLAUDE.md §10), and the Fast3D 3DS arm solved it the same way:
     * snapshot the draw's wrap per cmd and re-apply it before the bind
     * (gfx_citro3d.cpp:2318-2324 records, :2773-2778 re-asserts). `wrap_s`/`wrap_t` hold
     * GPU_TEXTURE_WRAP_PARAM values so replay is pure playback, like every other plan field. */
    int wrap_s, wrap_t;
    /* ★★★ 3DS-6 ROOT CAUSE (iter 128) — THE DEPTH COMPARE FUNCTION, carried in the plan.
     * `c3d_mat_apply` used to emit `s_dp_cmp ? GPU_GEQUAL : GPU_LEQUAL`, on the comment's claim of
     * "default GEQUAL, as the Fast3D path seeds" (tgfx_c3d.c, the s_dp_* block). MEASURED: that claim is
     * false — GEQUAL appears NOWHERE in the Fast3D 3DS path. It derives `!compare ? GPU_ALWAYS :
     * (decal||inter||src_prim) ? GPU_LEQUAL : GPU_LESS` (gfx_citro3d.cpp:2606-2616), i.e. LESS for opaque
     * geometry, in a window-depth space where the frame clear writes FAR = 1.0
     * (gfx_citro3d.cpp:3667, `C3D_RenderTargetClear(..., 0xFFFFFFFF)`) and the map is `z_ndc + 1`
     * (gfx_citro3d.cpp:2626). Under GEQUAL a fragment is kept only when its depth is >= the buffer's, so
     * against a far-cleared buffer every FIRST-cover fragment is rejected and nothing ever paints. That is
     * the eraser: probe mode 10 (the world's own draws, the shipped plan state, TEV = REPLACE(TEXTURE0))
     * produced a frame pixel-identical to the failing arm (485 colours, one flat fill), while relaxing the
     * depth test alone (mode 9) painted the world's whole 79 % silhouette.
     * `depth_func`/`depth_zoff` are resolved at PLAN time for the same reason every other plan field is:
     * replay must be pure playback. `depth_zoff` is the Fast3D map offset (1.0, and 1.0-0.0015 for a
     * ZMODE_DEC decal's near-bias, gfx_citro3d.cpp:2625) — carried here so the native arm programs the
     * depth MAP it depends on instead of inheriting whatever the last Fast3D draw or the mid-frame clear
     * quad left behind (the clear quad leaves `(0, 1)`, gfx_citro3d.cpp:3088). The map is now reversed
     * (near 1, far 0): the compare is GREATER / GEQUAL and `depth_zoff` 0, or +0.0015 for a decal. */
    int depth_func;
    float depth_zoff;
    int   decal;         /* 1 = ZMODE_DEC, the offset is a decal's pull */
    /* ★ 3DS-5(c) — PICA ZERO-COVERAGE DISCARD: a rule about SILICON, not about the frame.
     * On real PICA200 the SRC_ALPHA / 1-SRC_ALPHA blend intermittently renders alpha==0 fragments as
     * OPAQUE (angle/scene/frame dependent), so an alpha-blended draw with fully transparent texels can
     * flicker its transparent regions to a solid coloured quad. Mandarine's HLE blend always honours
     * alpha 0, so the rule can NEVER be falsified where it is written — it is the same hardware-only
     * class the Fast3D arm's torch-flame "yellow square" turned out to be (CLAUDE.md, commit
     * `4510566`; `port/fast3d/gfx_citro3d.cpp:2616-2633`). `zero_cov` records that this plan carries
     * the discard so `tgfx_c3d_hw_selftest` can assert it is on EVERY blended plan. */
    int zero_cov;
    int water;   /* the water reflection stage is in this plan (c3d_fx_plan_water); 0 for every other plan */
    int blend_keep_a;   /* 1: the alpha pipe blends ZERO, ONE: the framebuffer's alpha is kept (the FX modes); 2: so is its
                         * colour, and of the two alphas the smaller stays */
} C3dMatPlan;

/* One TEV stage from one N64 cycle: c[4] = {a,b,c,d} raw selectors, `alpha` picks the classifier.
 * Formula is the N64's own (a-b)*c+d, which PICA expresses as INTERPOLATE(a,b,c) when d==b
 * (do_mix), MODULATE(a,c) when b==d==0 (do_multiply), and REPLACE(d) when c==0 (do_single) — the
 * same three specialisations gfx_cc.cpp:50-56 derives and gfx_citro3d.cpp:636 applies. */
/* ★ 3DS-6 (iter 129) — TEXEL1 IS THE SECOND TILE, AND WHEN THERE IS NO SECOND TILE IT IS THE FIRST.
 * The interpreter's combiner reads TEXEL1 from tile 1, and its GL twin collapses the sample explicitly:
 * `t1 = (u_useTex1 == 1) ? texture(u_tex1, v_uv) : t0` (tgfx_gl.c:492) — because a one-tile material
 * that still names TEXEL1 (Turok's `G_CC_TRILERP`, the dominant world combiner, is `TEXEL1, TEXEL0,
 * LOD_FRACTION, TEXEL0`) must reduce to |t0 - t0|*f + t0 = TEXEL0, not to "whatever tile 1 holds".
 * `u_useTex1` is `TGFX_MF_TEX1`, so the plan mirrors it exactly instead of assuming two tiles exist.
 * MEASURED BEFORE THIS RULE (`warp 2000`, arm B): the native frame carried full-height FLAT surfaces at
 * (223,209,158) and (5,7,9) where the reference is a uniform dark wall — a second texture unit that this
 * backend never binds (`C3D_TexBind` is called for unit 0 only).
 * When the material DOES carry TEX1 the selector stays on unit 1, which is the honest mapping until
 * 3DS-4 grows a second tile upload; no native seam sets the flag today (only onscrn.c's HUD does, and
 * S10 is not native on this backend), so this cannot silently substitute one texture for another. */
static void c3d_plan_stage(C3dTevStage *s, const unsigned char c[4], int alpha, int have_tex1)
{
    int cls[4], i;
    int do_single, do_multiply, do_mix;
    int func, *fsrc, *fop, *fconst;

    for (i = 0; i < 4; i++) cls[i] = alpha ? c3d_cls_a(c[i]) : c3d_cls_rgb(c[i]);
    /* `cls[i] == C3D_S_CZERO` in the C slot is the do_single form (gfx_cc.cpp: c[..][2]==SHADER_0). */
    do_single   = (cls[2] == C3D_S_CZERO);
    do_multiply = (cls[1] == C3D_S_CZERO && cls[3] == C3D_S_CZERO);
    do_mix      = (cls[1] == cls[3]);

    if (alpha) { func = 0; fsrc = s->a_src; fop = s->a_op; fconst = &s->a_const; }
    else       { func = 0; fsrc = s->rgb_src; fop = s->rgb_op; fconst = &s->rgb_const; }

    if (do_single)        func = GPU_REPLACE;
    else if (do_multiply) func = GPU_MODULATE;
    else if (do_mix)      func = GPU_INTERPOLATE;
    else                  func = GPU_MODULATE;   /* (a-b)*c+d -> MODULATE(a,c); b,d dropped */

    {   int pick[3] = { 0, 0, 0 };
        if (do_single)        pick[0] = 3;
        else if (do_multiply) { pick[0] = 0; pick[1] = 2; }
        else if (do_mix)      { pick[0] = 0; pick[1] = 1; pick[2] = 2; }
        else                  { pick[0] = 0; pick[1] = 2; }
        for (i = 0; i < 3; i++) {
            int k = pick[i], cl = cls[k];
            int srcc = GPU_PRIMARY_COLOR, op = alpha ? GPU_TEVOP_A_SRC_ALPHA : GPU_TEVOP_RGB_SRC_COLOR;
            switch (cl) {
                case C3D_S_TEX0: srcc = GPU_TEXTURE0;
                                 if (!alpha && (c[k] == G_CCMUX_TEXEL0_ALPHA)) op = GPU_TEVOP_RGB_SRC_ALPHA;
                                 break;
                case C3D_S_TEX1: srcc = have_tex1 ? GPU_TEXTURE1 : GPU_TEXTURE0;
                                 if (!alpha && (c[k] == G_CCMUX_TEXEL1_ALPHA)) op = GPU_TEVOP_RGB_SRC_ALPHA;
                                 break;
                case C3D_S_PRIMARY: srcc = GPU_PRIMARY_COLOR; break;
                case C3D_S_PREV:    srcc = GPU_PREVIOUS; break;
                case C3D_S_CPRIM:
                case C3D_S_CENV: case C3D_S_CLIT: case C3D_S_CZERO:
                    srcc = GPU_CONSTANT;
                    if (cl == C3D_S_CZERO) op = alpha ? GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA
                                                      : GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR;
                    /* ONE constant register per stage: first-wins, and SAY SO. */
                    if (*fconst == C3D_S_UNSUP) { *fconst = cl; }
                    else if (*fconst != cl) { s->const_collide = 1; if (alpha) s->const_collide_alpha = 1; }
                    break;
                default:
                    /* NOISE/K4/K5/LOD/centre: not modelled. Draw as the shade colour rather than
                     * as black, and SAY SO (`substituted`) instead of letting the constant-collision
                     * counter stand in for it (iter 178 — `unsupported` never counted this). */
                    s->substituted = 1;
                    srcc = GPU_PRIMARY_COLOR; break;
            }
            fsrc[i] = srcc; fop[i] = op;
        }
        for (; i < 3; i++) {
            fsrc[i] = GPU_PRIMARY_COLOR;
            fop[i]  = alpha ? GPU_TEVOP_A_SRC_ALPHA : GPU_TEVOP_RGB_SRC_COLOR;
        }
    }
    if (alpha) s->a_func = func; else s->rgb_func = func;
}

/* Does the material's OUTPUT ALPHA depend on the SHADE (the interpolated per-vertex colour)? That is
 * the one question that picks the fog factor's channel: if it does, PRIMARY.a is already spoken for
 * and the factor must ride the fog constant's alpha (per-draw) instead. Scans the ALPHA pipe of every
 * live cycle — the same `G_ACMUX_SHADE` the classifiers above map to C3D_S_PRIMARY. */
static int c3d_sel_alpha_uses_shade(const unsigned char sel[16], int ncyc)
{
    int cyc, i;
    for (cyc = 0; cyc < ncyc; cyc++)
        for (i = 0; i < 4; i++)
            if (sel[cyc * 8 + 4 + i] == G_ACMUX_SHADE) return 1;
    return 0;
}

/* ★ 3DS-6 (iter 129) — THE CHANNEL DECISION NEEDS TWO MORE FACTS, and without them it sent the whole
 * opaque world through the PER-DRAW constant.
 *
 * `c3d_sel_alpha_uses_shade` above answers "does the ALPHA PIPE read the shade". That is necessary, not
 * sufficient. The fog factor riding PRIMARY.a is safe when the shade alpha's value cannot reach a
 * pixel, which is two independent conditions:
 *
 *   (a) the material's OUTPUT alpha is CONSUMED — a blend reads it as a factor, an alpha test as a
 *       cutoff. An opaque, unblended, untested draw (the world terrain: `blend=0 at=0/0 zc=0` in the
 *       boot log) writes its alpha and never reads it, so a combiner that computes `alpha = SHADE`
 *       (G_CC_MODULATERGB2's cycle 2, which is EVERY `cc=12` section) constrains nothing at all.
 *   (b) the material's RGB pipe does not read the shade ALPHA (`G_CCMUX_SHADE_ALPHA`, 11) — that feeds
 *       the COLOUR, so PRIMARY.a is spoken for whatever the alpha pipe does.
 *
 * MEASURED (`warp 2000`, the first three native draws): `mat 1 cc=12 blend=0 at=0/0 zc=0 fog=2` — the
 * largest draw in the frame carried a per-DRAW average factor where the interpreter applies a per-VERTEX
 * distance gradient (`c3d_nat_fog_alpha` reduces the span to one byte). That is not a rendering bug the
 * mask can hide: it is the difference between "fog" and "a flat tint", and it is exactly the shape of
 * the residual 3DS-6 was measuring. */
static int c3d_plan_alpha_consumed(const C3dMatPlan *p) { return (p->blend || p->at_en) ? 1 : 0; }

/* ★ 3DS-6 (iter 130) — the wrap mapping is the Fast3D 3DS arm's, verbatim (`cmToPica`,
 * gfx_citro3d.cpp:1745-1756), because that is the mapping this game's textures are already rendered
 * with on this hardware:
 *   NOMIRROR|CLAMP -> CLAMP_TO_EDGE     MIRROR|WRAP -> MIRRORED_REPEAT
 *   NOMIRROR|WRAP  -> REPEAT           MIRROR|CLAMP -> MIRRORED_REPEAT  (PICA has no clamp-mirror;
 *                                                                        the reference collapses it too)
 * The GL arm derives the same three states from the same two bits (tgfx_gl.c:1459-1462). */
static int c3d_wrap_of(int mirror, int clamp)
{
    if (mirror) return (int) GPU_MIRRORED_REPEAT;
    return clamp ? (int) GPU_CLAMP_TO_EDGE : (int) GPU_REPEAT;
}

/* The RGB-pipe half of (b): the same `G_ACMUX_SHADE` id space does not apply here — the RGB selectors are
 * G_CCMUX_*, where the shade's alpha is `G_CCMUX_SHADE_ALPHA`. Scans all four slots of every live cycle
 * (slot 3, `d`, is the one the a==b / c==0 normalisation KEEPS, so it must not be skipped). */
static int c3d_sel_rgb_uses_shade_alpha(const unsigned char sel[16], int ncyc)
{
    int cyc, i;
    for (cyc = 0; cyc < ncyc; cyc++)
        for (i = 0; i < 4; i++)
            if (sel[cyc * 8 + i] == G_CCMUX_SHADE_ALPHA) return 1;
    return 0;
}

/* Append the fog stage (see the FOG block above). PICA INTERPOLATE(a,b,c) = (a-b)*c + b, so
 *   a = the fog COLOUR (the stage constant), b = PREVIOUS, c = the factor.
 * The factor's source is the whole decision: PRIMARY (op SRC_ALPHA) is per-vertex and free, while
 * CONSTANT (op SRC_ALPHA) is per-draw but keeps a shade-alpha combiner's alpha intact — both read
 * alpha, so the RGB function needs op[2] = SRC_ALPHA on whichever source carries it. The alpha pipe
 * passes PREVIOUS through untouched: the fog must not change the material's alpha. */
static void c3d_plan_fog(C3dMatPlan *p, int mode)
{
    C3dTevStage *s;
    if (mode == 0 || p->nstages >= 6) return;
    s = &p->st[p->nstages];
    memset(s, 0, sizeof *s);
    s->rgb_func = GPU_INTERPOLATE;
    s->rgb_src[0] = GPU_CONSTANT;                                  /* the fog colour */
    s->rgb_op[0]  = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[1] = GPU_PREVIOUS;
    s->rgb_op[1]  = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[2] = (mode == 2) ? GPU_CONSTANT : GPU_PRIMARY_COLOR; /* the factor */
    s->rgb_op[2]  = GPU_TEVOP_RGB_SRC_ALPHA;
    s->rgb_const  = C3D_S_FOG;             /* the G_FOG colour (frozen in the plan, see C3dMatPlan) */
    s->a_func     = GPU_REPLACE;
    s->a_src[0]   = GPU_PREVIOUS;
    s->a_op[0]    = GPU_TEVOP_A_SRC_ALPHA;
    s->a_src[1]   = GPU_PREVIOUS; s->a_src[2] = GPU_PREVIOUS;
    s->a_op[1]    = GPU_TEVOP_A_SRC_ALPHA; s->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    s->a_const    = C3D_S_UNSUP;
    p->fog_stage  = p->nstages++;
    p->fog        = mode;
    if (p->nstages > 6) p->over_budget = 1;
}

/* The water reflection (turok_fx.h seam 2), for a TGFX_MF_WATER material only. The vertex program puts
 * the reflection weight in the shade colour, so a combiner stage that reads the shade RGB reads a stage
 * constant instead (C3D_S_WLIT: the draw's shade, which is constant across a flat water section and is
 * evaluated on the CPU at stage time), and one stage is added in front of the fog:
 *     rgb = TEXTURE1 * PRIMARY + PREVIOUS    (the sky on unit 1, times the weight; alpha passes through)
 * Any plan this cannot be done to exactly (the shade read through its alpha, a stage whose constant is
 * already taken, no room for two more stages) keeps its normal form and `water` stays 0. */
static int c3d_fx_nsrc(int func)   /* how many of a stage's three sources its function reads */
{
    if (func == GPU_REPLACE) return 1;
    if (func == GPU_INTERPOLATE || func == GPU_MULTIPLY_ADD || func == GPU_ADD_MULTIPLY) return 3;
    return 2;
}
static void c3d_fx_plan_water(C3dMatPlan *p)
{
    int i, k, pass;
    C3dTevStage *w;
    if (p->nstages > 4) return;                    /* the reflection and the fog stage must both fit */
    for (pass = 0; pass < 2; pass++) {             /* pass 0 checks, pass 1 rewrites */
        for (i = 0; i < p->nstages; i++) {
            C3dTevStage *s = &p->st[i];
            const int n = c3d_fx_nsrc(s->rgb_func);
            int uses = 0;
            for (k = 0; k < n; k++) {
                if (s->rgb_src[k] != GPU_PRIMARY_COLOR) continue;
                if (s->rgb_op[k] == GPU_TEVOP_RGB_SRC_ALPHA || s->rgb_op[k] == GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA)
                    continue;                      /* the shade alpha: the vertex program leaves it alone */
                if (s->rgb_op[k] != GPU_TEVOP_RGB_SRC_COLOR && s->rgb_op[k] != GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR)
                    return;                        /* a single shade channel: not expressible */
                uses = 1;
                if (pass) s->rgb_src[k] = GPU_CONSTANT;
            }
            if (!uses) continue;
            if (!pass) {   /* the stage's one constant register must be free: no used source reads it */
                const int na = c3d_fx_nsrc(s->a_func);
                for (k = 0; k < n; k++) if (s->rgb_src[k] == GPU_CONSTANT) return;
                for (k = 0; k < na; k++) if (s->a_src[k] == GPU_CONSTANT) return;
            }
            if (pass) { s->rgb_const = C3D_S_WLIT; s->a_const = C3D_S_UNSUP; }
        }
    }
    w = &p->st[p->nstages++];
    memset(w, 0, sizeof *w);
    w->rgb_func = GPU_MULTIPLY_ADD;
    w->rgb_src[0] = GPU_TEXTURE1;      w->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
    w->rgb_src[1] = GPU_PRIMARY_COLOR; w->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
    w->rgb_src[2] = GPU_PREVIOUS;      w->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
    w->a_func = GPU_REPLACE;
    w->a_src[0] = w->a_src[1] = w->a_src[2] = GPU_PREVIOUS;
    w->a_op[0] = w->a_op[1] = w->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    w->rgb_const = C3D_S_UNSUP; w->a_const = C3D_S_UNSUP;
    p->water = 1;
}

/* The heat warp (turok_fx.h seam 6): ONE stage, whatever the material's combiner said. RGB = the scene copy
 * (unit 0, projective) x the tint constant (PRIM: white, or the warm grade at fx_heat 3); alpha = the noise
 * gate (unit 1's alpha, the gate baked into the texture) x the vertex alpha. The GL twin is the native
 * program's u_fxh branch. Blend, depth and the zero-coverage discard stay the render mode's. */
static void c3d_fx_plan_heat(C3dMatPlan *p)
{
    C3dTevStage *s = &p->st[0];
    memset(s, 0, sizeof *s);
    s->rgb_func = GPU_MODULATE;
    s->rgb_src[0] = GPU_TEXTURE0; s->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[1] = GPU_CONSTANT; s->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[2] = GPU_PREVIOUS; s->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
    s->a_func = GPU_MODULATE;
    s->a_src[0] = GPU_TEXTURE1;      s->a_op[0] = GPU_TEVOP_A_SRC_ALPHA;
    s->a_src[1] = GPU_PRIMARY_COLOR; s->a_op[1] = GPU_TEVOP_A_SRC_ALPHA;
    s->a_src[2] = GPU_PREVIOUS;      s->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    s->rgb_const = C3D_S_CPRIM; s->a_const = C3D_S_UNSUP;
    p->nstages = 1;
    p->unsupported = 0;
    p->subst = 0;
}

/* The shell grass (turok_fx.h seam 7): THREE stages, whatever the ground's combiner said (the stage constants are
 * the material's ENV = 0.5 grey and PRIM = twice the ground combiner's colour, evaluated on the CPU at stage time):
 *   0  rgb = INTERPOLATE(TEXTURE0, CONSTANT, TEXTURE1.rgb): the noise's colour variation (stored at half) faded to
 *            0.5 by the ramp's rgb (the distance's colour fade; 1 near, 0 far)
 *      a   = TEXTURE0.a (the blade rank) - (1 - TEXTURE1.a) (the ramp: waterline and distance)
 *   1  rgb = PREVIOUS x PRIMARY (the vertex shade x the shell's shade, itself faded to 1 by the vertex program)
 *      a   = PREVIOUS, or with a baked mask (TGFX_MF_GRASSMASK) PREVIOUS - (1 - TEXTURE2.a)
 *   2  rgb = PREVIOUS x CONSTANT  (twice the ground's colour, so tips can pass it; far: 0.5 x 2 = the ground)
 *      a   = PREVIOUS
 * The plan's alpha test keeps a > the shell's reference (set per shell by the draw, c3d_fx_grass_apply); the fog
 * stage is appended after these as for any material (4 of 6 stages; the PICA runs all six whatever the count). The
 * GL twin is the native program's u_fxg branch. */
static void c3d_fx_plan_grass(C3dMatPlan *p, int mask)
{
    C3dTevStage *s = &p->st[0];
    memset(&p->st[0], 0, 3 * sizeof p->st[0]);
    s->rgb_func = GPU_INTERPOLATE;
    s->rgb_src[0] = GPU_TEXTURE0;      s->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[1] = GPU_CONSTANT;      s->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[2] = GPU_TEXTURE1;      s->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
    s->a_func = GPU_SUBTRACT;
    s->a_src[0] = GPU_TEXTURE0;        s->a_op[0] = GPU_TEVOP_A_SRC_ALPHA;
    s->a_src[1] = GPU_TEXTURE1;        s->a_op[1] = GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA;
    s->a_src[2] = GPU_PREVIOUS;        s->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    s->rgb_const = C3D_S_CENV; s->a_const = C3D_S_UNSUP;
    s = &p->st[1];
    s->rgb_func = GPU_MODULATE;
    s->rgb_src[0] = GPU_PREVIOUS;      s->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[1] = GPU_PRIMARY_COLOR; s->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[2] = GPU_PREVIOUS;      s->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
    s->a_func = GPU_REPLACE;
    s->a_src[0] = s->a_src[1] = s->a_src[2] = GPU_PREVIOUS;
    s->a_op[0] = s->a_op[1] = s->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    if (mask) {   /* the baked mask (unit 2): a -= 1 - mask, in the same stage (no extra stage) */
        s->a_func = GPU_SUBTRACT;
        s->a_src[1] = GPU_TEXTURE2; s->a_op[1] = GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA;
    }
    s->rgb_const = C3D_S_UNSUP; s->a_const = C3D_S_UNSUP;
    s = &p->st[2];
    s->rgb_func = GPU_MODULATE;
    s->rgb_src[0] = GPU_PREVIOUS;      s->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[1] = GPU_CONSTANT;      s->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
    s->rgb_src[2] = GPU_PREVIOUS;      s->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
    s->a_func = GPU_REPLACE;
    s->a_src[0] = s->a_src[1] = s->a_src[2] = GPU_PREVIOUS;
    s->a_op[0] = s->a_op[1] = s->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
    s->rgb_const = C3D_S_CPRIM; s->a_const = C3D_S_UNSUP;
    p->nstages = 3;
    p->unsupported = 0;
    p->subst = 0;
    p->blend = 0;
    p->zero_cov = 0;
    p->at_en = 1;
    p->at_ref = 0;           /* the draw sets each shell's reference */
}

/* Full plan for a material. `sel` = the 16 raw selectors (g_turok_cc_selectors[combine]).
 * `fog_mode`: 0 = no fog stage, 1 = per-vertex factor, 2 = per-draw factor (see c3d_plan_fog). */
static void c3d_fx_plan_wrefl(C3dMatPlan *p, uint32_t flags);   /* the water reflection overlay, below */
static void c3d_fx_plan_light(C3dMatPlan *p);                   /* a flame's light on the world, below */
static void c3d_fx_plan_shade(C3dMatPlan *p, int reach);        /* a shaped shadow, below */
static void c3d_plan_build(const TGfxMaterial *m, const unsigned char sel[16], int two_cyc,
                          int dp_test, int dp_write, int dp_cmp, int fog_mode,
                          int dp_srcprim, TGfxZMode dp_zmode,
                          C3dMatPlan *p)
{
    int cyc, i, ncyc = two_cyc ? 2 : 1;
    int at_ref_019 = 0;   /* S11: this render id's cutout is the REFERENCE's 0.19, not the HW 0xC0 */
    /* ★ The material's own second-tile flag, resolved ONCE (see c3d_plan_stage). */
    const int have_tex1 = (m->key.flags & TGFX_MF_TEX1) ? 1 : 0;

    memset(p, 0, sizeof *p);
    p->fog_stage = -1;
    /* 3DS-3d: freeze the fog STATE with the plan (see C3dMatPlan). Defaults make a fog-less plan harmless:
     * white colour, zero slope, zero factor — a stage that is never appended reads none of them. */
    p->fog_rgba[0] = p->fog_rgba[1] = p->fog_rgba[2] = p->fog_rgba[3] = 255;
    if (fog_mode) {
        memcpy(p->fog_rgba, s_fog_rgba, 4);
        p->fog_rgba[3] = 255;                       /* the fog stage never writes alpha (a_func=REPLACE(PREV)) */
        p->fog_mul = (float) s_fog_mul;
        p->fog_off = (float) s_fog_off;
    }
    p->fog_alpha = -1;
    for (cyc = 0; cyc < ncyc; cyc++) {
        C3dTevStage *s = &p->st[p->nstages++];
        unsigned char rgb[4], al[4];
        for (i = 0; i < 4; i++) { rgb[i] = sel[cyc * 8 + i]; al[i] = sel[cyc * 8 + 4 + i]; }
        s->rgb_const = C3D_S_UNSUP; s->a_const = C3D_S_UNSUP;
        /* Normalisation, mirrored from gfx_pc.cpp gfx_generate_cc:677-686 — (a-b)*c+d with a==b OR
         * c==0 reduces to `d`, so a, b and c are zeroed and **d is kept**.
         * ★ 3DS-3c CORRECTED THIS: the mirror used to zero slot 3 as well, which turns the reduction
         * into REPLACE(0) = BLACK. a==b is the common case, not an edge case — G_CC_PRIMITIVE,
         * G_CC_SHADE, G_CC_DECALRGBA… all write a=b=0 — so EVERY material the planner built came out
         * black, and `c3d_stage_const` folded CZERO (`cval=00000000`). Latent since 3DS-2 because
         * nothing drew through the planner until 3DS-3c's probe; found by that probe reporting the
         * folded constant instead of assuming it. */
        if (rgb[0] == rgb[1] || rgb[2] == G_CCMUX_0) { rgb[0] = rgb[1] = rgb[2] = G_CCMUX_0; }
        if (al[0] == al[1] || al[2] == G_ACMUX_0)    { al[0] = al[1] = al[2] = G_ACMUX_0; }
        c3d_plan_stage(s, rgb, 0, have_tex1);
        {   const int rgb_collide = s->const_collide;
            c3d_plan_stage(s, al, 1, have_tex1);
            /* ★ Two-constant mix split. The do_mix form (A-B)*C+B with A and B two DISTINCT
             * material constants (PRIM/ENV) cannot live in one PICA stage: the stage has ONE
             * constant register, first-wins, so it evaluated (A-A)*C+A — measured as the boss
             * bar rendering as flat ENV (193,172,106) instead of its (ENV-PRIM)*TEXEL1+PRIM
             * gradient, while the GL arm (two uniforms) rendered it correctly. Decompose into
             * two stages, each with its own constant: S0 = REPLACE(B) (the cycle's alpha pipe
             * stays here, its constant packing is independent), S1 = INTERPOLATE(A, PREVIOUS,
             * C). Restricted to A,B in {PRIM, ENV} with C non-constant (the CZERO operand
             * uses the ONE_MINUS op trick and keeps the old first-wins behaviour), and to a
             * free stage slot; anything else keeps the counted first-wins fallback. */
            if (rgb_collide && !s->const_collide_alpha && rgb[1] == rgb[3] && p->nstages < 6) {
                const int acls = c3d_cls_rgb(rgb[0]), bcls = c3d_cls_rgb(rgb[1]);
                const int ccls = c3d_cls_rgb(rgb[2]);
                if ((acls == C3D_S_CPRIM || acls == C3D_S_CENV)
                    && (bcls == C3D_S_CPRIM || bcls == C3D_S_CENV) && acls != bcls
                    && ccls != C3D_S_CPRIM && ccls != C3D_S_CENV
                    && ccls != C3D_S_CLIT && ccls != C3D_S_CZERO) {
                    C3dTevStage *s1 = &p->st[p->nstages++];
                    memset(s1, 0, sizeof *s1);
                    /* S1: (A - PREVIOUS) * C + PREVIOUS, constant = A; alpha passes through. */
                    s1->rgb_func = GPU_INTERPOLATE;
                    s1->rgb_src[0] = GPU_CONSTANT;  s1->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
                    s1->rgb_src[1] = GPU_PREVIOUS;  s1->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
                    s1->rgb_src[2] = s->rgb_src[2]; s1->rgb_op[2] = s->rgb_op[2];
                    s1->rgb_const  = acls;
                    s1->a_func     = GPU_REPLACE;
                    s1->a_src[0]   = GPU_PREVIOUS;  s1->a_op[0] = GPU_TEVOP_A_SRC_ALPHA;
                    s1->a_src[1]   = GPU_PREVIOUS;  s1->a_op[1] = GPU_TEVOP_A_SRC_ALPHA;
                    s1->a_src[2]   = GPU_PREVIOUS;  s1->a_op[2] = GPU_TEVOP_A_SRC_ALPHA;
                    s1->a_const    = C3D_S_UNSUP;
                    /* S0 becomes REPLACE(B): rgb = the B constant; alpha as already planned. */
                    s->rgb_func = GPU_REPLACE;
                    s->rgb_src[0] = GPU_CONSTANT;  s->rgb_op[0] = GPU_TEVOP_RGB_SRC_COLOR;
                    s->rgb_src[1] = GPU_PREVIOUS;  s->rgb_op[1] = GPU_TEVOP_RGB_SRC_COLOR;
                    s->rgb_src[2] = GPU_PREVIOUS;  s->rgb_op[2] = GPU_TEVOP_RGB_SRC_COLOR;
                    s->rgb_const  = bcls;
                    s->const_collide = 0;
                }
            }
        }
        if (s->const_collide) p->unsupported++;
        if (s->substituted)   p->subst++;
    }
    /* (the fog STAGE is appended after the render-mode block below: whether the factor may ride the
     * shade alpha depends on `blend`/`at_en`, i.e. on state this function resolves a few lines later —
     * see c3d_plan_alpha_consumed.) */

    /* ---- render-mode state: a 1:1 mirror of the GL backend's ground truth (tgfx_gl.c:1228).
     * Two states are deliberately NOT taken from the render id:
     *   depth test/write  <- tgfx_set_depth_state() (the interpreter's live decision), and
     *   the compare func  <- the N64 z-mode, which the port seeds to GEQUAL everywhere.
     * The render id only decides BLEND, depth-WRITE (XLU vs OPA), cull and the alpha-test cutout. ---- */
    switch (m->key.render) {
        case TGFX_RM_FOG_SHADE_A_OPA_DECAL: case TGFX_RM_FOG_SHADE_A_OPA_INTER_AA:
        case TGFX_RM_FOG_SHADE_A_OPA_INTER_RA: case TGFX_RM_FOG_SHADE_A_OPA_SURF_AA:
        case TGFX_RM_FOG_SHADE_A_OPA_SURF_RA:
            p->blend = 0; p->depth_write = 1; break;
        case TGFX_RM_PASS_XLU_SURF: case TGFX_RM_FOG_SHADE_A_XLU_SURF:
        case TGFX_RM_PASS_ZB_XLU_SURF: case TGFX_RM_FOG_SHADE_A_XLU_DECAL:
        case TGFX_RM_FOG_SHADE_A_ZB_XLU_DECAL: case TGFX_RM_XLU_INTER:
        case TGFX_RM_XLU_SURF: case TGFX_RM_ZB_XLU_DECAL: case TGFX_RM_PCL_SURF_BLEND:
        case TGFX_RM_XLU_SURF_NODEPTH:
        case TGFX_RM_PASS_ZB_CLD_SURF: case TGFX_RM_ZB_CLD_SURF: case TGFX_RM_CLD_SURF:
        case TGFX_RM_FOG_SHADE_A_ZB_CLD_SURF:
        case TGFX_RM_PASS_XLU_SURF_2D: case TGFX_RM_PASS_CLD_SURF_2D:
            p->blend = 1; p->depth_write = 0; break;
        case TGFX_RM_FOG_SHADE_A_XLU_SURF_ZUPD:
            p->blend = 1; p->depth_write = 1; break;
        case TGFX_RM_FOG_SHADE_A_TEX_EDGE: case TGFX_RM_TEX_EDGE:
            p->blend = 1; p->depth_write = 1; p->at_en = 1; break;
        case TGFX_RM_TEX_EDGE_NODEPTH:
            p->blend = 1; p->depth_write = 0; p->at_en = 1; break;
        /* ★ S11 (3DS-7d) — the automap's line quads: the reference's texedge rule is a COVERAGE test
         * that leaves the survivors OPAQUE (`alpha > 0.19 -> alpha = 1.0`, so the blend it leaves on
         * multiplies by 1). Two facts stop TEX_EDGE_NODEPTH from being that on this backend: its cutout
         * is the HW-confirmed 0xC0 foliage rule (not 0.19), and it cannot also force the TEV alpha to 1
         * — so a dim map region (map.c authors opac down to 75) would be DISCARDED, i.e. missing.
         * The preset is therefore "cutout at the reference's own 0.19, then write it opaque": blend
         * off + a 0x30 threshold. 0.19*255 = 48.45, so `alpha > 48` is `alpha > 0.19` exactly. */
        case TGFX_RM_TEX_EDGE_OPAQUE_NODEPTH:
            p->blend = 0; p->depth_write = 0; p->at_en = 1; at_ref_019 = 1; break;
        case TGFX_RM_NOOP: case TGFX_RM_VISCVG:
            p->blend = 0; p->depth_write = 0; break;
        case TGFX_RM_FX_ADD: case TGFX_RM_FX_ADD_NODEPTH:   /* effect overlays: additive, blend_dst below;
            * the alpha pipe keeps the destination (additive light never writes alpha — see the GL twin) */
            p->blend = 1; p->depth_write = 0; p->blend_keep_a = 1; break;
        case TGFX_RM_FX_LIGHT:                              /* a flame's light: dst * (1 + src), blend factors below */
        case TGFX_RM_FX_BLEND:                              /* distortion overlay: the alpha pipe keeps dst */
            p->blend = 1; p->depth_write = 0; p->blend_keep_a = 1; break;
        default:
            p->blend = 0; p->depth_write = 1; break;
    }
    p->blend_src = GPU_SRC_ALPHA; p->blend_dst = GPU_ONE_MINUS_SRC_ALPHA;
    if (m->key.render == TGFX_RM_FX_ADD || m->key.render == TGFX_RM_FX_ADD_NODEPTH) p->blend_dst = GPU_ONE;
    if (m->key.render == TGFX_RM_FX_LIGHT) { p->blend_src = GPU_DST_COLOR; p->blend_dst = GPU_ONE; }
    if (m->key.flags & TGFX_MF_SHADE) { p->blend_src = GPU_ZERO; p->blend_dst = GPU_ONE_MINUS_SRC_COLOR; }
    p->depth_test  = dp_test;
    if (!dp_write) p->depth_write = 0;               /* the interpreter's word wins over the id */
    /* PICA compare is a GL-style LEqual/Gequal; the port's z-mode is GEQUAL everywhere (the depth
     * clamp in tgfx_gl's apply_depth_state), so LEQUAL from N64 LESS is the only flip. */
    /* ★ 3DS-5(c): every alpha-blended plan that is not already a cutout gets the zero-coverage
     * discard (`C3dMatPlan.zero_cov`). It is a MATHEMATICAL NO-OP for a correct blend — an alpha==0
     * fragment contributes src*0 + dst*(1-0) = dst, so discarding it yields the identical pixel — so it
     * cannot harden a soft edge or erase anything that was visible; it only removes the PICA
     * wrong-opaque artifact. The exclusion the Fast3D arm carries (`!cmd->modulate`) has NO analogue
     * here yet, and that is a fact about this planner rather than an omission: every blended material
     * gets SRC_ALPHA/1-SRC_ALPHA above, so the native arm has no destination-multiply blend for the
     * discard to break. `G_MODULATE_EXT` is not in the material key at all (`gfx_pc.cpp:1981` reads it
     * from the geometry mode), so when the native arm learns modulate it must clear `zero_cov` for
     * those draws and teach the selftest assertion the case. */
    p->zero_cov = (p->blend && !p->at_en) ? 1 : 0;
    /* ★★★ 3DS-6 (iter 160) — THE ALPHA CUTOFF IS A NUMBER, and that number is the reference's.
     * `at_ref` used to be a 0/1 FLAG whose only meaning was "enable the test at DEFAULT ref 0", so a
     * `TGFX_RM_TEX_EDGE` draw discarded only `alpha == 0`. The Fast3D arm this path is measured against
     * does something quite different on the same draws
     * (`port/fast3d/gfx_citro3d.cpp:2431`, `:2425`):
     *     cmd->alphaTest = prg->cc.opt_texture_edge || prg->cc.opt_alpha_threshold;
     *     cmd->alphaRef  = prg->cc.opt_texture_edge ? 0xC0 : 0x08;
     * i.e. a texedge draw discards `alpha <= 0xC0` — the project's HW-confirmed foliage anti-rim fix
     * (CLAUDE.md §10, "3DS FOLIAGE BLUE RIM": raise the cutout so the bilinear faded-alpha edge the
     * combiner tints toward ENV/PRIM is dropped instead of blended in). The native arm kept every
     * fragment with `alpha > 0`, i.e. if it ever replaced Fast3D for foliage the faded leaf edge would
     * come back as a rim ON THE CONSOLE — a class Mandarine's HLE blend cannot show, which is why this
     * rule is carried for hardware rather than for the emulator.
     * ★ HONEST SCOPE (iter 160, measured): this was ALSO tried as the explanation of 3DS-6's foliage
     * stripe and it is NOT — the device A/B moved 72 of 96 000 px for `mae` unchanged, and the census
     * shows why (`natatc cut=3 of 32`): the cutoff's population is 3 draws. The change is kept for the
     * hardware rule, not for a parity win. See
     * docs/gbi-free/findings/3ds6-the-texedge-cutoff-is-not-the-stripe-and-its-population-is-three-draws.md.
     * The two inputs the reference branches on map 1:1 onto the two facts this planner already has, so
     * the cutoff is resolved here for the same reason every other plan field is (replay must be pure
     * playback):
     *     TGFX_RM_*_TEX_EDGE / _NODEPTH  (opt_texture_edge)  -> 0xC0
     *     TGFX_MF_ALPHA_MASK             (opt_alpha_threshold)-> 0x08
     *     zero-coverage discard (3DS-5c, no coverage at all)-> 0x00
     * `at_en` is the ENABLE and `at_ref` the threshold, so the dedup keys on both. */
    if (p->at_en)                               p->at_ref = at_ref_019 ? 0x30 : 0xC0;
    else if (p->zero_cov)                       p->at_ref = 0x00;
    else if (m->key.flags & TGFX_MF_ALPHA_MASK) p->at_ref = 0x08;
    else                                        p->at_ref = 0x00;
    if (p->zero_cov || (m->key.flags & TGFX_MF_ALPHA_MASK)) p->at_en = 1;
    /* ★ 3DS-6 (iter 129) — the fog factor's channel, decided with every fact in hand (see
     * c3d_plan_alpha_consumed). Mode 1 (per-vertex, riding PRIMARY.a) is the faithful one: it is the same
     * distance gradient the interpreter interpolates. Mode 2 (per-draw constant alpha) only exists for the
     * draws that genuinely cannot spare the shade alpha. `c3d_plan_alpha_bad_channel` in the selftest
     * counts the plans that would take mode 2 without needing it, so the sweep fails at boot if a future
     * render mode or combiner re-opens this hole. */
    if (fog_mode && (c3d_sel_rgb_uses_shade_alpha(sel, ncyc)
                     || (c3d_plan_alpha_consumed(p) && c3d_sel_alpha_uses_shade(sel, ncyc))))
        fog_mode = 2;
    /* Fog applies to the FINAL combiner RGB in both PC arms - Fast3D's generated
     * shader mixes after the cycles (gfx_opengl.cpp: 'mix(texel.rgb, vFog.rgb,
     * vFog.a)' with texel = the combiner result) and the native GL shader does
     * the same ('c.rgb = mix(c.rgb, u_fogColor.rgb, v_fog)' after cc_cycle,
     * tgfx_gl.c). There is therefore NO TEXEL0 gate here: a fogged solid-color
     * material (e.g. the black blob shadow, RGB = 0) fogs toward the fog colour
     * on every arm. (This block previously gated the stage off for combiners
     * whose RGB omits TEXEL0, on a reading of the Fast3D shader that mistook
     * its output variable for the texture sample; the independent review
     * caught it by reading both PC implementations.) */
    if (m->key.flags & TGFX_MF_WATER) c3d_fx_plan_water(p);
    if (m->key.flags & TGFX_MF_HEAT) { c3d_fx_plan_heat(p); fog_mode = 0; }
    if (m->key.flags & TGFX_MF_GRASS) { c3d_fx_plan_grass(p, (m->key.flags & TGFX_MF_GRASSMASK) != 0); if (fog_mode) fog_mode = 1; }
    if (m->key.flags & TGFX_MF_GLOWLIGHT) {
        if (m->key.flags & TGFX_MF_SHADE) c3d_fx_plan_shade(p, (m->key.flags & TGFX_MF_REACH) != 0); else c3d_fx_plan_light(p);
        fog_mode = 0;
    }
    if (m->key.flags & TGFX_MF_WREFL) { c3d_fx_plan_wrefl(p, m->key.flags); fog_mode = 0; }
    c3d_plan_fog(p, fog_mode);
    if (p->nstages > 6) p->over_budget = 1;
    /* ★ 3DS-6 (iter 130) — the wrap pair, resolved here for the same reason as everything else in this
     * plan: replay must not read live material state (see the C3dMatPlan.wrap_s comment). */
    p->wrap_s = c3d_wrap_of((m->key.flags & TGFX_MF_MIRROR_S) ? 1 : 0,
                            (m->key.flags & TGFX_MF_CLAMP_S)  ? 1 : 0);
    p->wrap_t = c3d_wrap_of((m->key.flags & TGFX_MF_MIRROR_T) ? 1 : 0,
                            (m->key.flags & TGFX_MF_CLAMP_T)  ? 1 : 0);
    /* ★★★ 3DS-6 ROOT CAUSE (iter 128) — THE COMPARE FUNCTION WAS INVERTED. Resolved here so the plan owns
     * it (see the `depth_func` field comment for the measurement). The port's rule is the Fast3D 3DS
     * backend's: no compare → ALWAYS; otherwise LESS, because the depth buffer is cleared to FAR = 1.0 and
     * the map makes near = 0.
     * ★ The LEQUAL branch is now reproduced (it was recorded as the next refinement): the
     * staged record's z-mode/src-prim arrive via tgfx_set_depth_state, and DEC/INTER/src-prim
     * draws take LEQUAL exactly as the Fast3D arm does (gfx_citro3d.cpp:2606-2616). With
     * LESS, a translucent overlay at the same depth as its surface (the key-intro dust
     * over the temple stone) was rejected on the tie and the surface read as a black
     * rectangle; LEQUAL keeps the first fragment, as the reference does. */
    /* The map is reversed (tgfx_depth3ds.h), so LESS/LEQUAL above are GREATER/GEQUAL here. */
    p->depth_func = !dp_cmp ? (int) GPU_ALWAYS
                  : (dp_srcprim || dp_zmode == TGFX_ZMODE_DEC || dp_zmode == TGFX_ZMODE_INTER)
                      ? (int) TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL : (int) TGFX3DS_DEPTH_TEST_NEARER;
    /* The Fast3D arm's decal near-bias (gfx_citro3d.cpp:2796): a ZMODE_DEC draw gets a
     * 0.0015 window-depth pull so a coplanar decal (blob shadow, blood pool) does not sit at
     * exactly its surface's depth under LEQUAL and flicker per-pixel as the camera moves.
     * This was 1.0 unconditionally before: the bias the field comment above describes was
     * never implemented, so native decals tied with their floor and z-fought while the
     * GBI arm did not. (A constant stored-depth offset is distance-blind - huge in world
     * terms at range, small up close; it is kept because it is the reference arm's own
     * mechanism and therefore the parity-correct one, cf. mdk-sdl ad997c4f, which chose
     * the distance-proportional pull where its oracle offered one.) */
    p->depth_zoff = (dp_zmode == TGFX_ZMODE_DEC) ? TGFX3DS_DEPTH_OFFSET + TGFX3DS_DEPTH_DECAL_BIAS
                                                 : TGFX3DS_DEPTH_OFFSET;
    p->decal = dp_zmode == TGFX_ZMODE_DEC;
    /* Back faces, per material as on the PC arm (gl/07_draw_mesh.inc) and the N64's G_CULL_BACK. Drawn, they showed the
     * inside of whatever the camera entered, and where two solid pieces touch, a hidden back face shares its plane with
     * a visible front face and the two fought over the pixels. The panel rotation keeps the winding; the mirror image
     * turns it round (06_material_apply.inc). */
    p->cull = (m->key.flags & TGFX_MF_CULL_BACK) ? GPU_CULL_BACK_CCW : GPU_CULL_NONE;
}

/* The water's reflection overlay (turok_fx.h seam 2b). The mirror: the reflection over the water by the Fresnel weight (the
 * vertex program's r4.x, read through A_SRC_R) times PRIM alpha (the strength and the group's fog fade); PRIM rgb
 * = the sky tint. Units: 0 = the mirror image (WR_MIRROR; the sky is in it), 1 = the sky plane (without the image), 2 = the
 * scene copy at the vertex's own point, shifted (WR_WARP).
 *   sky         s0 rgb = TEX1 * PRIM                                                       alpha = F * PRIM.a
 *   mirror      s0 rgb = TEX0                                                              alpha = F * PRIM.a
 *   + warp      last: rgb = lerp(PREV, TEX2, PREV.a) (the sky alone: TEX2 + PREV * PREV.a, added as fx_water 1
 *               adds it); alpha = PREV.a + (1 - PREV.a) = 1 (the shifted copy replaces the water's pixel)
 * The baked map (WR_BAKED, unit 0), over the sky the water draw already added; r4.y = F * strength * fade * the cell's share:
 *   map         s0 rgb = TEX1 * PRIM, alpha = TEX0.a * r4.y    s1 rgb = PREV * (1 - F)    s2 rgb = TEX0 - PREV
 *   + warp      last: rgb = lerp(TEX2, PREV, PREV.a); alpha = r4.z, the cell's share
 * At most four stages. The GL twin is the native program's u_fxw == 2 branch. Blend: TGFX_RM_FX_BLEND. */
static void c3d_tev_set(C3dTevStage *s, int rf, int r0, int o0, int r1, int o1, int r2, int o2,
                        int af, int a0, int p0, int a1, int p1, int a2, int p2)
{
    memset(s, 0, sizeof *s);
    s->rgb_func = rf; s->rgb_src[0] = r0; s->rgb_op[0] = o0; s->rgb_src[1] = r1; s->rgb_op[1] = o1;
    s->rgb_src[2] = r2; s->rgb_op[2] = o2;
    s->a_func = af; s->a_src[0] = a0; s->a_op[0] = p0; s->a_src[1] = a1; s->a_op[1] = p1; s->a_src[2] = a2; s->a_op[2] = p2;
    s->rgb_const = C3D_S_CPRIM; s->a_const = C3D_S_CPRIM;
}
/* A flame's light (turok_fx.h seam 9): the disc (unit 0) x the strip (unit 1), x the colour (PRIM). */
static void c3d_fx_plan_light(C3dMatPlan *p)
{
    const int C = GPU_TEVOP_RGB_SRC_COLOR, Al = GPU_TEVOP_A_SRC_ALPHA;
    c3d_tev_set(&p->st[0], GPU_MODULATE, GPU_TEXTURE0, C, GPU_TEXTURE1, C, GPU_PREVIOUS, C,
                GPU_MODULATE, GPU_TEXTURE0, GPU_TEVOP_A_SRC_R, GPU_TEXTURE1, GPU_TEVOP_A_SRC_R, GPU_PREVIOUS, Al);
    p->at_en = 1; p->at_ref = 2;     /* empty: the pixel stays free for the next one (stencil) */
    c3d_tev_set(&p->st[1], GPU_MODULATE, GPU_PREVIOUS, C, GPU_CONSTANT, C, GPU_PREVIOUS, C,
                GPU_REPLACE, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al);
    p->st[0].rgb_const = p->st[0].a_const = C3D_S_UNSUP;
    p->nstages = 2;
    p->unsupported = 0;
    p->subst = 0;
}
/* A shaped shadow (turok_fx.h seam 10, blend factors above): the outline (unit 0) x the strip (unit 1), gone where the
 * pixel lies farther along the way (the strip's alpha) than the light gets (the image's alpha), x its depth (PRIM). The
 * material's ENV alpha is the bias times four. `reach`: the draw that makes the image's alpha. */
static void c3d_fx_plan_shade(C3dMatPlan *p, int reach)
{
    const int C = GPU_TEVOP_RGB_SRC_COLOR, Al = GPU_TEVOP_A_SRC_ALPHA, P = GPU_PREVIOUS;
    int i;
    p->unsupported = 0;
    p->subst = 0;
    if (reach) {
        c3d_tev_set(&p->st[0], GPU_REPLACE, GPU_TEXTURE1, C, P, C, P, C, GPU_REPLACE, GPU_TEXTURE1, Al, P, Al, P, Al);
        p->st[0].rgb_const = p->st[0].a_const = C3D_S_UNSUP;
        p->blend_keep_a = 2;
        p->nstages = 1;
        return;
    }
    c3d_tev_set(&p->st[0], GPU_MODULATE, GPU_TEXTURE0, C, GPU_TEXTURE1, C, P, C,
                GPU_SUBTRACT, GPU_TEXTURE1, Al, GPU_TEXTURE0, Al, P, Al);
    c3d_tev_set(&p->st[1], GPU_REPLACE, P, C, P, C, P, C, GPU_SUBTRACT, P, Al, GPU_CONSTANT, Al, P, Al);
    c3d_tev_set(&p->st[2], GPU_MODULATE, P, C, P, GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA, P, C,
                GPU_MODULATE, P, GPU_TEVOP_A_SRC_R, P, GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA, P, Al);
    c3d_tev_set(&p->st[3], GPU_MODULATE, P, C, GPU_CONSTANT, C, P, C, GPU_REPLACE, P, Al, P, Al, P, Al);
    for (i = 0; i < 3; i++) p->st[i].rgb_const = p->st[i].a_const = C3D_S_UNSUP;
    p->st[0].a_x4 = p->st[1].a_x4 = 1;
    p->st[1].a_const = C3D_S_CENV;
    p->at_en = 1; p->at_ref = 2;     /* empty: the pixel stays free for the next one (stencil) */
    p->nstages = 4;
}
static void c3d_fx_plan_wrefl(C3dMatPlan *p, uint32_t flags)
{
    const int mirror = (flags & TGFX_MF_WR_MIRROR) != 0, warp = (flags & TGFX_MF_WR_WARP) != 0;
    const int C = GPU_TEVOP_RGB_SRC_COLOR, Al = GPU_TEVOP_A_SRC_ALPHA;
    int n = 0;
    if (flags & TGFX_MF_WR_BAKED) {
        c3d_tev_set(&p->st[0], GPU_MODULATE, GPU_TEXTURE1, C, GPU_CONSTANT, C, GPU_PREVIOUS, C,
                    GPU_MODULATE, GPU_TEXTURE0, Al, GPU_PRIMARY_COLOR, GPU_TEVOP_A_SRC_G, GPU_PREVIOUS, Al);
        c3d_tev_set(&p->st[1], GPU_MODULATE, GPU_PREVIOUS, C, GPU_PRIMARY_COLOR, GPU_TEVOP_RGB_ONE_MINUS_SRC_R, GPU_PREVIOUS, C,
                    GPU_REPLACE, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al);
        c3d_tev_set(&p->st[2], GPU_SUBTRACT, GPU_TEXTURE0, C, GPU_PREVIOUS, C, GPU_PREVIOUS, C,
                    GPU_REPLACE, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al);
        c3d_tev_set(&p->st[3], GPU_INTERPOLATE, GPU_PREVIOUS, C, GPU_TEXTURE2, C, GPU_PREVIOUS, GPU_TEVOP_RGB_SRC_ALPHA,
                    GPU_REPLACE, GPU_PRIMARY_COLOR, GPU_TEVOP_A_SRC_B, GPU_PREVIOUS, Al, GPU_PREVIOUS, Al);
        for (n = 1; n < 4; n++) p->st[n].rgb_const = p->st[n].a_const = C3D_S_UNSUP;
        p->nstages = warp ? 4 : 3;
        p->unsupported = 0;
        p->subst = 0;
        return;
    }
    c3d_tev_set(&p->st[n++], mirror ? GPU_REPLACE : GPU_MODULATE, mirror ? GPU_TEXTURE0 : GPU_TEXTURE1, C, GPU_CONSTANT, C, GPU_PREVIOUS, C,
                GPU_MODULATE, GPU_PRIMARY_COLOR, GPU_TEVOP_A_SRC_R, GPU_CONSTANT, Al, GPU_PREVIOUS, Al);
    if (warp) {
        if (!mirror)        /* the sky alone (fx_water 0/1 + warp): added over the shifted copy */
            c3d_tev_set(&p->st[n], GPU_MULTIPLY_ADD, GPU_PREVIOUS, C, GPU_PREVIOUS, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEXTURE2, C,
                        GPU_ADD, GPU_PREVIOUS, Al, GPU_PREVIOUS, GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA, GPU_PREVIOUS, Al);
        else                /* a reflection laid over the shifted copy by F */
            c3d_tev_set(&p->st[n], GPU_INTERPOLATE, GPU_PREVIOUS, C, GPU_TEXTURE2, C, GPU_PREVIOUS, GPU_TEVOP_RGB_SRC_ALPHA,
                        GPU_ADD, GPU_PREVIOUS, Al, GPU_PREVIOUS, GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA, GPU_PREVIOUS, Al);
        p->st[n].rgb_const = p->st[n].a_const = C3D_S_UNSUP;
        n++;
    }
    p->nstages = n;
    p->unsupported = 0;
    p->subst = 0;
}
