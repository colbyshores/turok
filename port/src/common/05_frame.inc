/* === 05_frame.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The frame-clear intent and its bands, the culled-section exit level, the stage hash, the staged-list
 * rewind and tgfx_native_end_frame, the per-mesh isolation probes.
 * Not a header; the include order in the host file is load-bearing. */
/* ================= S4: frame clear intent + executor contract =================
 * Storage + policy only; the GPU half is per-backend (`tgfx_frame_clear_apply`). Everything is
 * inert while `tgfx_frame_owned()` is 0, i.e. while Fast3D still executes the clear fill rects. */
/* TUROK_GBI_DL is pinned 0 by every build (tools/build_port.sh, Makefile.3ds);
 * this TU takes no force-include, so it relies on the explicit define. There is
 * no fallback: the =1 interpreter the old default protected no longer exists. */

static TGfxFrameClear s_fc;
static int            s_fc_valid = 0;

/* The native path owns the frame clear exactly when the build compiled the interpreter's fill rects
 * out (TUROK_GBI_DL=0), so ownership and the emit are one fact. */
int tgfx_frame_owned(void)
{
    return TUROK_GBI_DL ? 0 : 1;
}

void tgfx_set_frame_clear(const TGfxFrameClear *c)
{
    if (!c) { s_fc_valid = 0; return; }
    s_fc = *c;
    s_fc_valid = 1;
}

int tgfx_frame_clear_read(TGfxFrameClear *out)
{
    if (!s_fc_valid) return 0;
    if (out) *out = s_fc;
    return 1;
}

/* The band decomposition (ONE implementation shared by both backends).
 *  in:  fog band [lb_top, lb_bottom) in 320x240 display space, fill5551 = the fog colour.
 *  out: 0 bands when the band is empty (nothing visible to fill — the caller must still clear
 *       depth), 1 band = fog everywhere, 3 bands = black above, fog inside, black below.
 * Bands are non-overlapping and gap-free by construction; the self-test proves it. */
int tgfx_frame_clear_bands(const TGfxFrameClear *c, TGfxClearBand *out, int max)
{
    int n = 0, top, bot;
    if (!c || max < 1) return 0;
    top = c->lb_top;
    bot = c->lb_bottom;
    if (top < 0) top = 0;
    if (bot > TGFX_SCREEN_HT) bot = TGFX_SCREEN_HT;
    if (bot <= top) return 0;
    if (top == 0 && bot == TGFX_SCREEN_HT) {
        out[n].x0 = 0; out[n].y0 = 0; out[n].x1 = TGFX_SCREEN_WD; out[n].y1 = TGFX_SCREEN_HT;
        out[n].fill5551 = c->fill5551; n++;
        return n;
    }
    if (top > 0) {           /* the game fills the letterbox with opaque black (GPACK_RGBA5551(0,0,0,0)) */
        if (n >= max) return n;
        out[n].x0 = 0; out[n].y0 = 0; out[n].x1 = TGFX_SCREEN_WD; out[n].y1 = top;
        out[n].fill5551 = 0x00000000u; n++;
    }
    if (n >= max) return n;
    out[n].x0 = 0; out[n].y0 = top; out[n].x1 = TGFX_SCREEN_WD; out[n].y1 = bot;
    out[n].fill5551 = c->fill5551; n++;
    if (bot < TGFX_SCREEN_HT) {
        if (n >= max) return n;
        out[n].x0 = 0; out[n].y0 = bot; out[n].x1 = TGFX_SCREEN_WD; out[n].y1 = TGFX_SCREEN_HT;
        out[n].fill5551 = 0x00000000u; n++;
    }
    return n;
}

/* Falsifiable without a GPU, a capture or a device ("a probe that cannot fail is not evidence",
 * 30-architecture/patterns/a-probe-that-cannot-fail-is-not-evidence.md): the band list must
 * cover every row exactly once, in top-to-bottom order, with the fog colour on the visible band.
 * TUROK_SELFTEST=frame */
int tgfx_frameclear_selftest(void)
{
    static const struct { int top, bot, depth; int want_n; } cases[] = {
        {    0, 240, 1, 1 },   /* plain full screen                        */
        {   48, 192, 0, 3 },   /* cinematic letterbox (camera.c band)      */
        {    0, 192, 1, 2 },   /* partial (only the bottom bar): fog + black */
        {    0,   0, 1, 0 },   /* degenerate band -> nothing to fill       */
        {  240, 240, 1, 0 },   /* inverted/degenerate                      */
    };
    int fails = 0, i;
    const uint32_t fog = 0x6b9f0501u;   /* arbitrary non-zero, non-black fog colour */
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        TGfxFrameClear c; TGfxClearBand b[4]; int n, j, row = 0;
        c.fill5551 = fog; c.depth = cases[i].depth;
        c.lb_top = cases[i].top; c.lb_bottom = cases[i].bot;
        n = tgfx_frame_clear_bands(&c, b, 4);
        if (n != cases[i].want_n) {
            fprintf(stderr, "[frametest] case %d: %d bands, want %d\n", i, n, cases[i].want_n);
            fails++; continue;
        }
        /* coverage: contiguous, ordered, in screen space, fog colour where visible */
        for (j = 0; j < n; j++) {
            if (b[j].y0 != row) { fprintf(stderr, "[frametest] case %d band %d: gap at row %d (y0=%d)\n", i, j, row, b[j].y0); fails++; }
            if (b[j].y1 <= b[j].y0) { fprintf(stderr, "[frametest] case %d band %d: empty\n", i, j); fails++; }
            if (b[j].x0 != 0 || b[j].x1 != TGFX_SCREEN_WD) { fprintf(stderr, "[frametest] case %d band %d: not full width\n", i, j); fails++; }
            if (b[j].y1 > TGFX_SCREEN_HT) { fprintf(stderr, "[frametest] case %d band %d: past the screen\n", i, j); fails++; }
            row = b[j].y1;
        }
        /* total coverage must reach the bottom of the screen (the letterbox is black, not a gap) */
        if (n && row != TGFX_SCREEN_HT) {
            fprintf(stderr, "[frametest] case %d: covers to %d, want %d\n", i, row, TGFX_SCREEN_HT);
            fails++;
        }
        /* the fog band (the widest one) must carry the fog colour; the rest black */
        for (j = 0; j < n; j++) {
            int is_fog = (b[j].y0 == c.lb_top && b[j].y1 == c.lb_bottom);
            uint32_t want = is_fog ? fog : 0u;
            if (b[j].fill5551 != want) {
                fprintf(stderr, "[frametest] case %d band %d: fill %08x want %08x\n", i, j,
                        (unsigned)b[j].fill5551, (unsigned)want);
                fails++;
            }
        }
    }
    fprintf(stderr, "[frametest] %d cases, %d failures: %s\n", (int)(sizeof cases / sizeof cases[0]),
            fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}


static unsigned s_frame_no;

/* Frame ordinal for the PIXEL-WATCH probe (port/src/tgfx_gl.c pixwatch_draw). This is the
 * only place in the HAL that is guaranteed to run exactly once per replayed frame, so it is
 * where the frame number comes from: s_frame_no counts replays-completed frames and
 * is monotonic from 0. A probe that wants "the draw that painted pixel p of frame N" has to be
 * able to name the frame; without it every readback in the run would have to be logged. */
unsigned tgfx_native_frame_no(void) { return s_frame_no; }

/* Residency class request for the next tgfx_tex_create (turok_gfx.h). */
int g_tgfx_tex_evictable;

/* The culled-section exit (tgfx_native_stage_culled): 0 = off, a culled section stages a record;
 * 1 = it stages none; 2 = nor does it compute the light coefficients (see NAT_OWED). */
#ifndef TUROK_CULLEXIT
#define TUROK_CULLEXIT 2
#endif
static int s_keep_culled;
void tgfx_native_keep_culled(int on) { s_keep_culled = on; }

#if defined(PLATFORM_3DS)
static inline int turok_cullexit_level(void) { return TUROK_CULLEXIT; }
#else
/* By value, so both arms run in one binary (a cross-binary comparison moves texture handles). Off
 * under the instruments that address the staged stream by record: the gate of geometry.c's
 * turokNodeCullOn, plus the census and the hoisted-cull verifier, which read the culled records. */
static int s_cullexit = -1;
static int turok_cullexit_level(void)
{
    if (s_cullexit < 0) {
        extern int turok_nc_on(void);
        const char *rc = turokEnv(TENV_RETAIN_CHECK);
        const char *sc = turokEnv(TENV_SECT_CHECK);
        s_cullexit = TUROK_CULLEXIT;
        if (tgfx_native_debug_isolation_active() || (rc && atoi(rc) == 1) || (sc && atoi(sc) == 1)
            || turok_nc_on() || turokEnv(TENV_P1VERIFY)
            || turokEnv(TENV_BANNER_DUMP))   /* banner/: the dump lists culled sections too */
            s_cullexit = 0;
    }
    return s_cullexit;
}
#endif

#if !defined(PLATFORM_3DS)
/* TUROK_STAGEHASH: 64-bit FNV-1a over everything the backends consume from the game for one frame.
 * Fields are hashed one by one, never as struct bytes (producers leave padding and an unused tex1). */
static uint64_t sh_u(uint64_t h, uint64_t v, int nbytes)
{
    while (nbytes-- > 0) { h ^= (uint8_t) v; h *= 1099511628211ull; v >>= 8; }
    return h;
}
static uint64_t sh_f(uint64_t h, float f)
{
    uint32_t u; memcpy(&u, &f, sizeof u);
    return sh_u(h, u, 4);
}
static uint64_t sh_tex(uint64_t h, TGfxTex t, int canon)
{
    if (!canon) return sh_u(h, t, 4);
    h = sh_u(h, (uint32_t) (tgfx_tex_hash(t) >> 32), 4);
    return sh_u(h, (uint32_t) tgfx_tex_hash(t), 4);
}
static uint64_t sh_mat(uint64_t h, const TGfxMaterial *m, int canon)
{
    int j;
    h = sh_u(h, m->key.combine, 2); h = sh_u(h, m->key.render, 2);
    h = sh_u(h, m->key.flags, 4);
    h = sh_tex(h, m->tex, canon);
    if (m->key.flags & TGFX_MF_TEX1) h = sh_tex(h, m->tex1, canon);
    for (j = 0; j < 4; j++) h = sh_u(h, m->prim[j], 1);
    for (j = 0; j < 4; j++) h = sh_u(h, m->env[j], 1);
    h = sh_u(h, m->prim_lod, 1);
    h = sh_f(h, m->tex_scale_s); h = sh_f(h, m->tex_scale_t);
    h = sh_f(h, m->tex_q_s);     h = sh_f(h, m->tex_q_t);
    return h;
}
static uint64_t sh_state(uint64_t h, const TGfxNativeDraw *d)   /* the MP and every st_* field */
{
    int j;
    for (j = 0; j < 16; j++) h = sh_f(h, d->mp[j]);
    for (j = 0; j < 4; j++) h = sh_u(h, d->st_fog[j], 1);
    h = sh_u(h, (uint16_t) d->st_fmul, 2); h = sh_u(h, (uint16_t) d->st_foff, 2);
    h = sh_u(h, d->st_gf, 1); h = sh_u(h, d->st_df, 1); h = sh_u(h, d->st_cy2, 1);
    h = sh_u(h, d->st_dt, 1); h = sh_u(h, d->st_du, 1); h = sh_u(h, d->st_dc, 1);
    h = sh_u(h, d->st_dsp, 1); h = sh_u(h, d->st_zm, 1);
    h = sh_f(h, d->st_ao); h = sh_f(h, d->st_asc); h = sh_f(h, d->st_arat);
    return sh_u(h, (uint32_t) d->st_afb, 4);
}
static uint64_t sh_dyn(uint64_t h, const TGfxVtxDyn *v)
{
    int k;
    h = sh_f(h, v->x); h = sh_f(h, v->y); h = sh_f(h, v->z);
    h = sh_f(h, v->u); h = sh_f(h, v->v);
    for (k = 0; k < 4; k++) h = sh_u(h, v->rgba[k], 1);
    return h;
}
static int s_sh_canon = -1;   /* TUROK_STAGEHASH=canon: hash texture CONTENT, not the handle */
static uint64_t stagehash_range(uint32_t from)
{
    uint64_t h = 14695981039346656037ull;
    uint32_t i; int j, k;
    if (s_sh_canon < 0) { const char *v = turokEnv(TENV_STAGEHASH); s_sh_canon = (v && v[0] == 'c') ? 1 : 0; }
    for (i = from; i < s_native_count; i++) {
        const TGfxNativeDraw *d = &s_native_draws[i];
        const TGfxLightSet *L;
        h = sh_u(h, d->mesh, 4);
        /* A CULLED record carries neither lights nor material: it is never drawn, and the only two
         * readers of a staged material (turokRetainSect, turokSectNote) are excluded from the deferred
         * path, so a section culled by the hoisted test (item 1) legitimately stores a zeroed material
         * where a section culled by the in-stage test still carries the one its caller built. The
         * material is therefore not part of what a culled record promises; the lights already were not. */
        if (d->kind != TGFX_STAGE_CULLED) {
            /* TUROK_STAGEHASH=canon hashes the texture's CONTENT instead of its handle. A handle is an
             * allocation position, so it moves whenever the set of decoded textures changes — which is
             * exactly what a change that decodes less (item 1) does. Canonicalised, the hash compares what
             * a draw samples, not where the registry happened to put it. */
            h = sh_mat(h, &d->mat, s_sh_canon);
        }
        h = sh_u(h, (uint32_t) d->dyn_off, 4); h = sh_u(h, (uint32_t) d->ndyn, 4);
        h = sh_u(h, (uint32_t) d->prim, 4);    h = sh_u(h, d->kind, 1);
        h = sh_state(h, d);
        if (d->kind == TGFX_STAGE_CULLED) continue;   /* a culled record carries no lights */
        L = turok_native_record_lights(d);
        h = sh_u(h, (uint32_t) L->lit_n, 4); h = sh_u(h, (uint32_t) L->la_en, 4);
        for (j = 0; j < TUROK_NATIVE_MAX_LIGHTS; j++)
            for (k = 0; k < 3; k++) h = sh_f(h, L->lit_coeff[j][k]);
        for (j = 0; j < TUROK_NATIVE_MAX_LIGHTS; j++)
            for (k = 0; k < 3; k++) h = sh_u(h, L->lit_col[j][k], 1);
        for (j = 0; j < 2; j++)
            for (k = 0; k < 3; k++) h = sh_f(h, L->la_coeff[j][k]);
    }
    for (j = (from ? s_dynn : 0); j < s_dynn; j++) h = sh_dyn(h, &s_dynpool[j]);
    return h;
}
static uint64_t stagehash_frame(void) { return stagehash_range(0); }

/* geometry.c's tracker census asks whether a drawn-record hash is being written; none exists. */
int turok_drawnhash_on(void) { return 0; }
/* WORLD-RETAIN check mode: hash of the records staged since `from`; rewind drops them again. */
uint64_t tgfx_native_stagehash_since(uint32_t from) { return stagehash_range(from); }
static unsigned s_light_trips;            /* tripwire reports printed, capped like the other check instruments */
void tgfx_native_staged_rewind(uint32_t n)
{
    uint32_t k, hi = 0;
    int found = 0;
    if (n >= s_native_count) return;
    s_native_count = n;
    s_tail.valid = TAIL_NONE;         /* a rewind invalidates any pending batch-final tail (check oracles) */
    /* The pool rewinds with the list, down to one past the HIGHEST index any kept record names.
     * There is no shortcut (see the invariant above): a depth-clear record names entry 0 between
     * high indices, and after a rewind the next intern appends where the truncation left the pool,
     * so the newest record is not the highest one. Truncating below a live index lets the next
     * intern overwrite an entry an earlier kept draw still names, and that draw then replays with
     * another draw's lights. Rewind only runs in the host replay-vs-slow-path check modes, so the
     * full scan costs nothing where it runs. */
    for (k = 0; k < n; k++)
        if (s_native_draws[k].lit_i != TGFX_LIGHT_NONE &&
            (!found || s_native_draws[k].lit_i > hi)) { hi = s_native_draws[k].lit_i; found = 1; }
    s_lightn = found ? (int) hi + 1 : 1;
    /* Tripwire, not a second opinion on `hi`: if this reconstruction is ever broken again the check
     * modes print their MISMATCH token instead of quietly rendering a frame with wrong lights. */
    for (k = 0; k < n; k++) {
        uint32_t i = s_native_draws[k].lit_i;
        if (i == TGFX_LIGHT_NONE || i < (uint32_t) s_lightn) continue;
        if (s_light_trips++ < 8)
            fprintf(stderr, "[lightpool] MISMATCH kept record %u names entry %u, pool holds %d\n",
                    k, i, s_lightn);
        if ((int) i < s_lightcap) s_lightn = (int) i + 1;   /* keep the kept records' reads in bounds */
    }
}
#endif

/* WORLD-RETAIN: read back a staged mesh draw (its mesh and material are all a replay needs). */
uint32_t tgfx_native_staged_count(void) { return s_native_count; }
uint32_t tgfx_native_geom_mode(void) { return s_nat_geom_mode; }
int tgfx_native_staged_get(uint32_t idx1, TGfxMesh *m, TGfxMaterial *mat)
{
    const TGfxNativeDraw *d;
    if (idx1 == 0 || idx1 > s_native_count) return 0;
    d = &s_native_draws[idx1 - 1];
    if (d->mesh == TGFX_NULL || (d->kind != TGFX_STAGE_DRAW && d->kind != TGFX_STAGE_CULLED)) return 0;
    *m = d->mesh; *mat = d->mat;
    return 1;
}

/* Rewind the staging list AFTER the frame has been submitted/replayed — NOT at start-of-frame.
 * PD failure-catalogue #7 / pdgfx.h:630-638: the game stages the list BEFORE the interpreter
 * runs, and on the C3D stereo path the interpreter replays every staged draw once per eye
 * inside end_frame. Rewinding at start-of-frame would drop slots the second eye (or the GPU
 * work behind a SYNCDRAW fence) still references. Callers invoke this from turokGfxEndFrame
 * immediately after gfx_end_frame(). */
void tgfx_native_end_frame(void)
{
    s_nat_pub_valid = 0;   /* the replay overwrote the backend's published lights */
    {   /* at most one line per 64 frames while stages are being refused; silent otherwise */
        static uint32_t said, said_frame;
        if (s_stage_refused != said && (said == 0 || s_frame_no - said_frame >= 64)) {
#if defined(PLATFORM_3DS)
            extern void plat3dsBootLog(const char *);
#endif
            char b[128];
            said = s_stage_refused; said_frame = s_frame_no;
            snprintf(b, sizeof b, "[tgfx] frame %u: %u stages refused so far (draws cap %d, light cap %d)",
                     s_frame_no, (unsigned) said, s_native_cap, s_lightcap);
#if defined(PLATFORM_3DS)
            plat3dsBootLog(b);
#else
            fprintf(stderr, "%s\n", b);
#endif
        }
    }
#if !defined(PLATFORM_3DS)
    {   /* TUROK_STAGEHASH: one line per replayed frame (docs/PERF_O3DS_60FPS_PLAN.md item 36). */
        static int s_sh = -1;
        if (s_sh < 0) s_sh = turokEnv(TENV_STAGEHASH) ? 1 : 0;
        if (s_sh)
            fprintf(stderr, "[stagehash] f=%u n=%u h=%016llx\n", s_frame_no, s_native_count,
                    (unsigned long long) stagehash_frame());
    }
    {   /* TUROK_DRAWSTATS: the load of the frame just replayed: staged draws, dynamic draws and their
         * vertices (the world meshes' own vertex counts are not tracked here). */
        static int s_ds = -1;
        if (s_ds < 0) s_ds = turokEnv(TENV_DRAWSTATS) ? 1 : 0;
        if (s_ds && s_native_count) {
            uint32_t i, ndyn = 0, nculled = 0;
            for (i = 0; i < s_native_count; i++) {
                if (s_native_draws[i].kind == TGFX_STAGE_DRAW && s_native_draws[i].ndyn > 0) ndyn++;
                if (s_native_draws[i].kind == TGFX_STAGE_CULLED) nculled++;
            }
            fprintf(stderr, "[drawstats] f=%u draws=%u dyn=%u dynverts=%d culled=%u\n",
                    s_frame_no, s_native_count - nculled, ndyn, s_dynn, nculled);
        }
    }
#endif
#if !defined(PLATFORM_3DS)
    {   /* TUROK_NODECENSUS: the frame's staged list is complete here (attribution lives in
         * geometry.c; it reads records through tgfx_nc_kind/tgfx_nc_state_eq). */
        extern int turok_nc_on(void);
        if (turok_nc_on()) {
            extern void turok_nc_frame_end(uint32_t);
            turok_nc_frame_end(s_frame_no);
        }
    }
#endif
#if !defined(PLATFORM_3DS)
    {   /* TUROK_NCSTATE: the frame's state fingerprint (self-gated; see geometry.c) */
        extern void turok_ncstate_frame_end(uint32_t);
        turok_ncstate_frame_end(s_frame_no);
    }
#endif
    s_frame_no++;
    s_native_count = 0;
    s_replay_watermark = 0;     /* DL=0 finale: the next frame's tasks replay from draw 1 */
    s_dynn = 0;                 /* the dynamic vertex pool rewinds with the staging list */
    s_lightn = 1;               /* so does the light pool, down to entry 0 (the zero set it starts with) */
    /* S4: the recorded frame-clear intent covers exactly the frame just replayed (both eyes on
     * 3DS). Dropping it here — not at start-of-frame — is the same rule as the staging rewind
     * (PD failure-catalogue #7): the build of the NEXT frame happens before its present. */
    s_fc_valid = 0;
    s_tail.valid = TAIL_NONE;         /* the batch-final tail covers exactly the frame just replayed */
    /* PD-revision 4: the staged draws are gone, so handles whose owning cart block was evicted
     * during this frame's build phase can now be destroyed for real. */
    tgfx_owner_flush();
}

/* Per-draw parity isolation (TUROK_NATIVE_ONLYMESH="185,195"): stage native draws ONLY for the
 * listed mesh handles and let every other section fall through to its `gSPDisplayList`, so the
 * interpreter renders the whole frame except the probed meshes. Diffing that frame against the
 * pure-interpreter frame isolates ONE mesh's native-vs-GBI rendering with everything else held
 * identical (PD `44_kill_the_gbi_log.md` per-subject instrumenting; gdx-3ds `gdx3ds_verify.h`).
 * Empty/unset = every section is native-capable (the normal S2 behaviour). */
int tgfx_native_onlymesh_active(void);
int tgfx_native_mesh_selected(TGfxMesh m)
{
    static char s_list[1024]; static int s_on = -1;
    char buf[1024], *p;
    if (s_on < 0) {
        const char *v = turokEnv(TENV_NATIVE_ONLYMESH);
        s_on = 0;
        if (v && *v) { snprintf(s_list, sizeof s_list, "%s", v); s_on = 1; }
    }
    if (!s_on) return 1;
    snprintf(buf, sizeof buf, "%s", s_list);
    for (p = strtok(buf, ","); p; p = strtok(NULL, ","))
        if (atoi(p) == (int) m) return 1;
    return 0;
}

/* Is the ONLYMESH filter armed? Its `s_on` is a function-local static; the nodecull gate needs to
 * know without re-reading the environment (see tgfx_native_debug_isolation_active). */
int tgfx_native_onlymesh_active(void)
{
    static int cached = -1;
    if (cached < 0) { const char *v = turokEnv(TENV_NATIVE_ONLYMESH); cached = (v && *v) ? 1 : 0; }
    return cached;
}
