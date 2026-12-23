/* === 07_material_selftest.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Developer self-tests: every combine the game can produce planned against the TEV budget, and the
 * two rules real hardware enforces differently from the emulator (zero-coverage discard, dedup).
 * Not a header; the include order in the host file is load-bearing. */
/* ★ 3DS-2 DEVICE INSTRUMENT — plan every combine the game can produce and report the PICA budget
 * as a NUMBER, with no GPU touched (so it runs at init, before any draw exists). This is the
 * falsifiable claim of this seam: if Turok needed more than 6 stages, or if a large fraction of its
 * combiners collide on the single per-stage constant, the 3DS leg's combiner fidelity has a ceiling
 * that must be designed around — and that is a fact to measure now, not discover on hardware later.
 * Free unless turok.cfg `debug 1`. */
void tgfx_c3d_mat_selftest(void)
{
    extern int g_cfg_debug;
    int comb, maxst = 0, ncoll = 0, nlit = 0, over = 0, two = 0;
    if (!g_cfg_debug) return;
    for (comb = 0; comb < TGFX_CC_COUNT; comb++) {
        for (two = 0; two <= 1; two++) {
            TGfxMaterial m;
            C3dMatPlan p;
            int i, haslit = 0;
            memset(&m, 0, sizeof m);
            m.key.combine = (uint16_t) comb;
            m.key.render = TGFX_RM_FOG_SHADE_A_OPA_SURF_RA;
            c3d_plan_build(&m, g_turok_cc_selectors[comb], two, 1, 1, 1, 0, 0, TGFX_ZMODE_OPA, &p);
            if (p.nstages > maxst) maxst = p.nstages;
            if (p.over_budget) over++;
            if (p.unsupported) ncoll++;
            for (i = 0; i < p.nstages; i++) {
                if (p.st[i].rgb_const == C3D_S_CLIT || p.st[i].rgb_const == C3D_S_CZERO
                    || p.st[i].a_const == C3D_S_CLIT || p.st[i].a_const == C3D_S_CZERO) haslit = 1;
            }
            if (haslit) nlit++;
        }
    }
    {   char line[192];
        snprintf(line, sizeof line,
                 "[tgfx3ds] tev plan: combines=%d (x2 cycle types) maxstages=%d over_budget=%d "
                 "const_collide=%d need_literal=%d",
                 (int) TGFX_CC_COUNT, maxst, over, ncoll, nlit);
        plat3dsBootLog(line);
    }
    /* ★ FOG BOX INSTRUMENT — the same sweep WITH the fog stage appended, over the fog-shade render
     * modes only (the only ones the fog stage can apply to). What this is allowed to claim, and
     * nothing more: (a) does any fogged combiner exceed the 6 stages, (b) how many of them need the
     * per-DRAW factor because their alpha depends on the shade, (c) does c3d_fog_factor() agree with
     * the reference formula the Fast3D per-vertex path bakes. 3DS-2 left the fog path to 3DS-3/4 on
     * the strength of "4 stages are free"; this is that number, stated. */
    {   int fmax = 0, fover = 0, fdraw = 0, fperv = 0, nfog = 0, reclaim = 0, risky = 0;
        int rmx;
        for (rmx = 0; rmx < (int) TGFX_RM_COUNT; rmx++)
        for (comb = 0; comb < TGFX_CC_COUNT; comb++) {
            for (two = 0; two <= 1; two++) {
                TGfxMaterial m;
                C3dMatPlan p;
                memset(&m, 0, sizeof m);
                m.key.combine = (uint16_t) comb;
                /* ★ iter 129: swept over EVERY render mode, not just the opaque one — whether the shade
                 * alpha is SPOKEN FOR depends on whether the material consumes its alpha at all, so an
                 * opaque-only sweep cannot reach the branch it is meant to protect. */
                m.key.render  = (uint16_t) rmx;
                c3d_plan_build(&m, g_turok_cc_selectors[comb], two, 1, 1, 1, 1, 0, TGFX_ZMODE_OPA, &p);
                if (p.fog == 0) continue;
                nfog++;
                if (p.nstages > fmax) fmax = p.nstages;
                if (p.over_budget) fover++;
                if (p.fog == 2) fdraw++; else fperv++;
                /* ★ 3DS-6 (iter 129) — WHAT THE CHANNEL RULE IS WORTH, as a number over the game's
                 * whole (combine x render x cycle) matrix, not as an argument:
                 *   `reclaimed` = plans the OLD rule (alpha pipe reads SHADE, full stop) sent to the
                 *     per-DRAW constant and the new one keeps per-vertex — the fog gradient the
                 *     interpreter interpolates. This is the quantity the fix moves.
                 *   `risky` = a per-VERTEX plan whose RGB pipe reads the shade alpha (G_CCMUX_SHADE_ALPHA),
                 *     i.e. a plan that would paint with a fog factor where the combiner wants a
                 *     coverage alpha. MUST be 0 — that is the direction in which this rule can hurt. */
                if (p.fog == 1 && c3d_sel_alpha_uses_shade(g_turok_cc_selectors[comb], two ? 2 : 1)) reclaim++;
                if (p.fog == 1 && c3d_sel_rgb_uses_shade_alpha(g_turok_cc_selectors[comb], two ? 2 : 1)) risky++;
            }
        }
        {   char line[224];
            /* factor check: zw = 0 -> fo, zw = huge -> 255, and the mid case vs the formula. */
            s_fog_valid = 1; s_fog_mul = 400; s_fog_off = -100;
            snprintf(line, sizeof line,
                     "[tgfx3ds] fog plan: fogged=%d maxstages=%d over_budget=%d perdraw=%d "
                     "pervertex=%d reclaimed=%d risky=%d %s factor(zw=0)=%.3f factor(zw=0.5)=%.3f "
                     "factor(zw=1e9)=%.3f",
                     nfog, fmax, fover, fdraw, fperv, reclaim, risky,
                     risky ? "FAIL" : "PASS",
                     (double) c3d_fog_factor(0.0f), (double) c3d_fog_factor(0.5f),
                     (double) c3d_fog_factor(1e9f));
            plat3dsBootLog(line);
            s_fog_valid = 0; s_fog_mul = 0; s_fog_off = 0;
        }
    }
}

/* ==================== 3DS-5(c): HARDWARE-ONLY RULES, ASSERTED WHERE THEY CAN BE ====================
 *
 * The emulator is not a hardware oracle. This file contains two decisions that REAL PICA silicon makes
 * for itself and that Mandarine cannot disagree with, so neither can be verified where it is developed:
 *
 *  A. ZERO-COVERAGE DISCARD (`C3dMatPlan.zero_cov`). On hardware, an alpha==0 fragment of a
 *     SRC_ALPHA-blended draw intermittently renders OPAQUE; in the emulator it always blends away. The
 *     plan therefore enables the alpha test on every blended draw, and the sweep below is what keeps
 *     that true for the WHOLE game — a new blended render mode added without the discard shows up as
 *     `NO_DISCARD>0` at boot instead of as a flickering quad on a console, months later.
 *  B. WRITE-FREQUENCY DEDUP. The same quirk is provoked by re-ISSUING identical register state, which
 *     is why `c3d_mat_apply` shadows it. That shadow is only worth having if it covers the whole path,
 *     so it is measured: apply one plan, then apply it again, and require ZERO GPU writes.
 *
 * Both are falsifiable without a GPU, which is the entire point of putting them here rather than in a
 * note. What this CANNOT say is that hardware renders correctly — that is a device run, and the class
 * is recorded in the hardware-oracle register (docs/gbi-free/HW_ORACLE.md).
 *
 * Free unless `turok.cfg debug 1` (like every other 3DS-side instrument), because part B issues real
 * register writes and a normal boot should keep its hands off the GPU. */
void tgfx_c3d_hw_selftest(void)
{
    extern int g_cfg_debug;
    int rm, comb, two, nblend = 0, ndisc = 0, ncut = 0, nodisc = 0, dedup_wr = -1;
    if (!g_cfg_debug) return;

    /* ---- A. the sweep: every (render mode x combine x cycle count) the game can produce. */
    for (rm = 0; rm < (int) TGFX_RM_COUNT; rm++) {
        for (comb = 0; comb < TGFX_CC_COUNT; comb++) {
            for (two = 0; two <= 1; two++) {
                TGfxMaterial m;
                C3dMatPlan p;
                memset(&m, 0, sizeof m);
                m.key.combine = (uint16_t) comb;
                m.key.render  = (uint16_t) rm;
                c3d_plan_build(&m, g_turok_cc_selectors[comb], two, 1, 1, 1, 0, 0, TGFX_ZMODE_OPA, &p);
                if (!p.blend) continue;
                nblend++;
                if (p.zero_cov) ndisc++;
                else if (p.at_en) ncut++;
                else nodisc++;
            }
        }
    }

    /* ---- B. the dedup, measured. An XLU material is the case the hardware quirk hit first. */
    {   TGfxMaterial m;
        C3dMatPlan p;
        int w0;
        memset(&m, 0, sizeof m);
        m.key.combine = TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_PASS2;   /* id 0: the species/particle combine */
        m.key.render  = TGFX_RM_XLU_SURF;
        c3d_plan_build(&m, g_turok_cc_selectors[TGFX_CC_SELFILLUM_PSEUDO_SHADEALPHA_PASS2], 0, 1, 1, 1, 0, 0, TGFX_ZMODE_OPA, &p);
        tgfx_mat_invalidate();
        c3d_mat_apply(&p, &m, p.fog_alpha, p.depth_zoff);       /* first apply: fills the shadow */
        w0 = s_wr_tev + s_wr_state;
        c3d_mat_apply(&p, &m, p.fog_alpha, p.depth_zoff);       /* identical plan: must write nothing */
        dedup_wr = (s_wr_tev + s_wr_state) - w0;
        tgfx_mat_invalidate();                    /* leave no shadow for the first real frame */
    }

    {   char line[224];
        snprintf(line, sizeof line,
                 "[tgfx3ds] hw oracle: blended=%d discard=%d cutout=%d NO_DISCARD=%d "
                 "dedup_rewrites=%d -> %s",
                 nblend, ndisc, ncut, nodisc, dedup_wr,
                 (nodisc == 0 && dedup_wr == 0) ? "PASS" : "FAIL");
        plat3dsBootLog(line);
    }
    /* The dedup count is also a *witness*: 0 rewrites on a second identical apply means the shadow
     * really covers the TEV stages AND the five state blocks. Raise it here if a future field is added
     * to the plan and applied without a shadow. */
    s_wr_tev = 0; s_wr_state = 0;
}
