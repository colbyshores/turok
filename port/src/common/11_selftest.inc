/* === 11_selftest.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The renderer's self-tests on the PC (developer builds): TUROK_SELFTEST=cullexit,stagecull, which tools/check.sh runs.
 * Not a header; the include order in the host file is load-bearing. */
#if TUROK_DEV && !defined(PLATFORM_3DS)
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

/* TUROK_SELFTEST=cullexit — the culled-section exit against an eager reference, on a random event
 * stream. The game never sends some of the events the exactness argument has to cover (a light record
 * without a NUMLIGHT, PUSH|PROJECTION after a POP), so no scene can falsify them; this can. Pass 0
 * publishes at every culled section, pass 1 goes through tgfx_native_stage_culled; every visible
 * publish must yield the same light set. The lazy tail is compared at every batch end with the state
 * copied when it was noted. */
static uint32_t cxt_seed;
static uint32_t cxt_rnd(uint32_t n)
{
    cxt_seed ^= cxt_seed << 13; cxt_seed ^= cxt_seed >> 17; cxt_seed ^= cxt_seed << 5;   /* xorshift32 */
    return (cxt_seed >> 4) % n;
}
static int tgfx_cullexit_selftest(void)
{
    enum { EVENTS = 200000 };
    extern int g_turok_proj_is_2d;
    const struct { void *p; size_t n; } st[] = {
#define CXT(v) { &v, sizeof v }
        CXT(s_nmtx_stack), CXT(s_nmtx_depth), CXT(s_nmtx_proj), CXT(s_nat_mtx_dirty), CXT(s_nat_pub_valid),
        CXT(s_nat_mp_valid), CXT(s_nat_num_lights), CXT(s_nat_lit_coeff), CXT(s_nat_lookat_coeff),
        CXT(s_nat_light), CXT(s_nat_lookat), CXT(s_nat_lookat_enabled), CXT(s_frame_state),
        CXT(s_frame_cycle), CXT(s_tail), CXT(g_turok_proj_is_2d), CXT(s_cx),
#undef CXT
    };
    enum { NST = (int) (sizeof st / sizeof st[0]) };
    static uint64_t ref[EVENTS];
    static unsigned char save[sizeof s_nmtx_stack + 4096];
    size_t o = 0;
    int pass, i, j, k, nref = 0, nvis, bad = 0, tailbad = 0, ntail = 0;
    unsigned long used = 0, forced = 0, dropped = 0;

    for (i = 0; i < NST; i++) { memcpy(save + o, st[i].p, st[i].n); o += st[i].n; }
    for (pass = 0; pass < 2; pass++) {
        TGfxNativeDraw want;
        int have = 0;
        cxt_seed = 12345u; nvis = 0;
        for (o = 0, i = 0; i < NST; i++) { memcpy(st[i].p, save + o, st[i].n); o += st[i].n; }
        memset(&s_cx, 0, sizeof s_cx);
        for (i = 0; i < EVENTS; i++) {
            const uint32_t ev = cxt_rnd(16), batch_end = !cxt_rnd(8);   /* drawn in both passes: one stream */
            uint8_t rec[TUROK_N64_LIGHT_SZ];
            float m[16];
            for (j = 0; j < 16; j++) m[j] = ((float) cxt_rnd(2001) - 1000.0f) / 1000.0f;
            for (j = 0; j < TUROK_N64_LIGHT_SZ; j++) rec[j] = (uint8_t) cxt_rnd(cxt_rnd(4) ? 256 : 1);
            switch (ev) {
            case 0: case 1: turok_native_walk_matrix(TUROK_G_MTX_LOAD, m); break;
            case 2: turok_native_walk_matrix(0, m); break;
            case 3: turok_native_walk_matrix(TUROK_G_MTX_PUSH | (cxt_rnd(2) ? TUROK_G_MTX_LOAD : 0), m); break;
            case 4: turok_native_walk_matrix(TUROK_G_MTX_PROJECTION | TUROK_G_MTX_LOAD
                                             | (cxt_rnd(2) ? TUROK_G_MTX_PUSH : 0), m); break;
            case 5: case 6: turok_native_walk_pop(); break;
            case 7: if (!cxt_rnd(4)) turok_native_walk_num_lights(1 + (int) cxt_rnd(5)); break;
            case 8: turok_native_walk_light((int) cxt_rnd(5), rec); break;
            case 9: if (!cxt_rnd(4)) turok_native_walk_lookat((int) cxt_rnd(2), rec); break;
            case 10: s_nat_pub_valid = 0; break;                             /* the frame end */
            case 11:                                                         /* a frame-state writer */
                switch (cxt_rnd(5)) {
                case 0: tgfx_drawstate_frame_fog(rec[0], rec[1], rec[2], rec[3] & 1); break;
                case 1: tgfx_drawstate_frame_fog_position(rec[0], rec[1]); break;
                case 2: tgfx_drawstate_frame_cycle((uint32_t) (rec[0] & 3) << TUROK_CYCLE_SHIFT); break;
                case 3: tgfx_drawstate_frame_depth_source(rec[0] & 1); break;
                default: tgfx_drawstate_frame_init(); break;
                }
                break;
            case 12: case 13: case 14: {
                const uint32_t rm = cxt_rnd(1u << 24) << 8 | cxt_rnd(256);
                const int gf = (int) cxt_rnd(2);
                if (pass == 0) { turok_native_publish_lights(); break; }
                turok_native_fill_from_frame(&want, rm, gf); have = 1;
                tgfx_native_stage_culled(1, NULL, rm, gf);
                break; }
            default: {                                                       /* a visible section */
                uint64_t h = 14695981039346656037ull;
                turok_native_publish_lights();
                h = sh_u(h, (uint32_t) s_nat_pub_n, 4);
                for (j = 0; j < s_nat_pub_n; j++)
                    for (k = 0; k < 3; k++) {
                        if (j < s_nat_pub_n - 1) h = sh_f(h, s_nat_pub_coeff[j][k]);
                        h = sh_u(h, s_nat_pub_col[j][k], 1);
                    }
                h = sh_u(h, (uint32_t) s_nat_pub_lookat_enabled, 4);
                for (j = 0; j < 2; j++) for (k = 0; k < 3; k++) h = sh_f(h, s_nat_pub_lookat[j][k]);
                if (pass == 0) ref[nref++] = h;
                else if (nvis >= nref || ref[nvis] != h) bad++;
                nvis++;
                break; }
            }
            if (have && batch_end) {                                         /* a batch ends on the tail */
                turok_native_tail_keep();
                memcpy(want.mp, s_tail_rec.mp, sizeof want.mp);              /* a tail carries no MP */
                if (sh_state(0, &s_tail_rec) != sh_state(0, &want)) tailbad++;
                ntail++; have = 0;
                s_tail.valid = TAIL_NONE;
            }
        }
        used = s_cx.owed_used; forced = s_cx.owed_forced; dropped = s_cx.owed_dropped;
    }
    for (o = 0, i = 0; i < NST; i++) { memcpy(st[i].p, save + o, st[i].n); o += st[i].n; }
    s_nat_pub_valid = 0;
    fprintf(stderr, "[cullexittest] %d visible publishes, %d differ; %d tails, %d differ;"
            " owed used=%lu forced=%lu dropped=%lu -> %s\n", nref, bad, ntail, tailbad, used, forced, dropped,
            (bad || tailbad || !used || !forced || !dropped) ? "FAIL" : "PASS");
    return bad + tailbad;
}

void tgfx_selftests(void)
{
    if (turokEnvHasWord(TENV_SELFTEST, "cullexit"))  tgfx_cullexit_selftest();
    if (turokEnvHasWord(TENV_SELFTEST, "stagecull")) tgfx_stagecull_selftest();
}
#endif
