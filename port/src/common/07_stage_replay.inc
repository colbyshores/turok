/* === 07_stage_replay.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The hoisted section cull, the stage implementation (draws, culled sections, dynamic draws, the
 * tint), the replay with its batch-final tail and the culled-section exit self-test.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ the hoisted section cull (item 1) ============================
 * The slow path (src/PR/tengine/geometry.c CGeometry__DrawSectionSlow) asks this BEFORE it decodes
 * the section's texture or builds its material, so a section outside the view pays for neither.
 *
 * ★ WHY THIS IS THE SAME DECISION, NOT A SECOND ONE. It calls turok_native_mesh_culled with the same
 * MP (turok_native_mtx_get_mp caches it, so the stage call's fetch is a memcpy) and with the frame's
 * own draw state. The test reads exactly four fields of the draw state — arat, afb, ao, asc — and
 * tgfx_drawstate_apply_rendermode, which the stage call applies to its copy, writes only df, du, dc
 * and zm. So the frame state and the staged state agree on every field the test reads, and the two
 * verdicts cannot differ. TUROK_P1VERIFY (below) runs both and reports any frame where they do.
 * Returns 0 when the mesh would not be staged at all (not selected, no bounds, sectcull off), which
 * leaves those sections on the normal path exactly as they are today. */
/* The effects slice (common/08_fx.inc) is included after this one; its stage and replay hooks: */
#include "turok_fx.h"
static void turok_fx_water_stage(TGfxMaterial *mat, TGfxMesh m, uint32_t idx1, const float *mv);
static void turok_fx_water_replay(uint32_t idx1);
/* the classifier's first test, inline at the call: one shift and a mask for every staged mesh while fx_water is on */
#define turok_fx_water_cand(rm) ((rm) < 32u && ((TURFX_XLU_WORLD_MASK >> (rm)) & 1u))
static void turok_fx_gather(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim);
static void turok_fx_heat_replay(uint32_t idx1);   /* common/09_fxheat.inc */
static void turok_fx_grass_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv, int cy2);   /* 09_fxgrass.inc */
static int  s_fxl_nlight;   /* 09_fxlight.inc: the flames that light the world this frame ... */
static int  s_fxl_closed;   /* ... and their pieces are staged: what the world draws now comes too late */
static void turok_fx_light_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv);
static void turok_fx_light_replay(uint32_t idx1);
static int  s_fxs_cur = -1, s_fxs_nzone;   /* 09_fxshadow.inc: the enemy being drawn, last frame's shadows */
static void turok_fx_shadow_collect(TGfxMesh m, const TGfxMaterial *mat, const float *mp, const float *mv);
static void turok_fx_grass_replay(uint32_t idx1);
static void turok_fx_wrefl_replay(uint32_t idx1);  /* common/09_fxwater.inc */
#if !defined(PLATFORM_3DS)
static void turok_fx_wbake_apply(void);             /* common/09_fxwater.inc (the cube bake capture) */
#endif
static void turok_fx_shadow_stretch(float mp[16]);
static const float *s_fx_mp_override;   /* an effect overlay's own matrix (turok_fx_stage_dyn_mp) */
#if !defined(PLATFORM_3DS)
static int s_p1_verify = -1;
static int s_p1_diverge;

static void turok_native_p1_report(void)
{   /* An absent line is not a zero: print the count even when it is 0. */
    fprintf(stderr, "[p1pretest] hoisted-vs-in-stage cull divergences: %d\n", s_p1_diverge);
}
#endif

int tgfx_native_pretest_culled(TGfxMesh m)
{
    if (m == TGFX_NULL) return 0;
    if (!tgfx_native_mesh_selected(m)) return 0;
#if !defined(PLATFORM_3DS)
    if (s_p1_verify < 0) {
        s_p1_verify = turokEnv(TENV_P1VERIFY) ? 1 : 0;
        if (s_p1_verify) atexit(turok_native_p1_report);
    }
#endif
    turok_native_mtx_mp_ready();
    return turok_native_mesh_culled(m, s_nat_mp, &s_frame_state) ? 1 : 0;
}

/* item 1 (docs/merge-evidence/p1-hoisted-cull.md): the cull test hoisted ABOVE the section's texture
 * decode and material build, so a section that is outside the view never pays for either. `pretest`
 * is that hoisted verdict: 0/1 = the caller already tested with tgfx_native_pretest_culled() and the
 * record's kind follows it; -1 = test here, which is what every other caller does.
 *
 * ★ ONE TEST, ONE PLACE. tgfx_native_pretest_culled runs THIS function on the same MP (the
 * turok_native_mtx_get_mp cache makes the second fetch a memcpy) and the same draw state, so hoisting
 * cannot fork the verdict — there is no second cull implementation to drift. The two calls agree by
 * construction because nothing between the pretest site and the stage site writes the matrix stack or
 * the frame draw state (see the proof at the call site, src/PR/tengine/geometry.c, and the runtime
 * falsification below). */
/* The next record of the list as a mesh draw (not counted yet), or NULL when there is no room. */
static inline TGfxNativeDraw *turok_native_open_mesh(TGfxMesh m, const TGfxMaterial *mat)
{
    TGfxNativeDraw *d;
    if (g_tgfx_stage_covered && s_native_count >= TGFX_COVERED_DRAWS) return NULL;
    if (!native_draws_ensure((int) s_native_count + 1)) return NULL;
    if (!turok_native_light_room()) return NULL;
    d = &s_native_draws[s_native_count];
    d->mesh = m;
    d->mat  = *mat;
    d->dyn_off = -1;
    d->ndyn = 0;
    d->prim = TGFX_PRIM_TRIS;
    d->kind = TGFX_STAGE_DRAW;
    d->tested = 0;
    d->screen = (uint8_t) g_tgfx_stage_screen;
    d->skin = s_skin_next;
    return d;
}

static float s_fxr_sun[2], s_fxr_color[3];   /* the light shafts (09_fxrays.inc): this frame's, read by the ops at replay */
static int   s_fx_mirror_stage;      /* the mirrored walk is staging (09_fxwater.inc) */
static float s_fx_mirror_clip[4];    /* the water plane in the mirrored clip space: dot(clip, position) >= 0 is above it */
static uint8_t s_fx_mirror_fog[3];   /* what the image starts as: the colour the frame does */
static uint32_t turok_native_stage_impl(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st,
                                        int pretest)
{
    TGfxNativeDraw *d;
    if (m == TGFX_NULL || mat == NULL || st == NULL) return 0;
    if (!tgfx_native_mesh_selected(m)) return 0;
    d = turok_native_open_mesh(m, mat);
    if (!d) return 0;
    HWI_ZONE_BEGIN(capture);
    turok_native_mtx_get_mp(d->mp);
    /* the blob shadow (its own combiner, used by nothing else), stretched away from the sun before the cull */
    if (g_cfg_fx_shadows && mat->key.combine == TGFX_CC_BLACK_PRIMALPHA_PASS2) turok_fx_shadow_stretch(d->mp);
#if !defined(PLATFORM_3DS)
    /* TUROK_P1VERIFY: run the in-stage test anyway and report any disagreement with the hoisted one.
     * turok_native_mesh_culled is pure, so this is a free oracle for the identity claim. */
    if (pretest >= 0 && s_p1_verify == 1) {
        int here = turok_native_mesh_culled(m, d->mp, st);
        if (here != pretest && s_p1_diverge++ < 8)
            fprintf(stderr, "[p1pretest] DIVERGE f=%u m=%u hoisted=%d instage=%d\n",
                    s_frame_no, (unsigned) m, pretest, here);
    }
#endif
    if (pretest >= 0 ? pretest : turok_native_mesh_culled(m, d->mp, st)) {
        d->kind = TGFX_STAGE_CULLED;
        d->lit_i = TGFX_LIGHT_NONE;
        turok_native_fill_state(d, st);
        turok_native_publish_lights();
    } else {
        turok_native_capture_state(d, st);
        turok_native_sc_mark(d, st);
        if (s_fx_mirror_stage) goto staged;   /* no effect collects a mirrored draw */
        if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(d->mat.key.render)) turok_fx_water_stage(&d->mat, m, s_native_count + 1, s_nmtx_stack[s_nmtx_depth]);
        if (g_cfg_fx_grass) turok_fx_grass_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth], d->st_cy2);
        if (s_fxl_nlight && !s_fxl_closed) turok_fx_light_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth]);
        if (g_cfg_fx_shadows >= 2 && (s_fxs_cur >= 0 || s_fxs_nzone)) turok_fx_shadow_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth]);
    }
staged:
    HWI_ZONE_END(capture);
#if !defined(PLATFORM_3DS)
    tbd_draw(m, mat, st, s_nmtx_stack[s_nmtx_depth], s_nmtx_proj, d->kind == TGFX_STAGE_CULLED,
             s_nat_pub_n, s_nat_pub_coeff, s_nat_pub_col, s_nat_pub_lookat_enabled, s_nat_pub_lookat);   /* banner/ */
#endif
    /* ★ THE TRANSFORM AND THE LIGHT STATE ARE CAPTURED AT STAGE (DL-BUILD) TIME, NOT AT REPLAY
     * TIME: the native modelview stack's top is this draw's modelview while the draw is being
     * staged, and replay only restores the captured values in stream order. */
    return ++s_native_count;   /* 1-based so 0 can mean "no draw" */
}

uint32_t tgfx_native_stage_state(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st)
{
    return turok_native_stage_impl(m, mat, st, -1);
}

/* The staged-record entry for a caller that already ran tgfx_native_pretest_culled() and passes its
 * verdict (`pretest` 0/1). The record's kind follows that verdict; the test is not run again. */
uint32_t tgfx_native_stage_state_pre(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st,
                                     int pretest)
{
    return turok_native_stage_impl(m, mat, st, pretest ? 1 : 0);
}

/* ── the batch-final state of a culled section that staged no record ──
 * A culled staged record is skipped at replay UNLESS it is the last record of the batch, in which
 * case its fog/combiner/depth/aspect state outlives the batch (see tgfx_native_replay). The culled
 * exit (tgfx_native_stage_culled) stages no record, so the stream stays untouched and s_tail
 * remembers, outside the list, the state the last culled section would have carried:
 *   - `s_tail.pos` is the staged count when the tail was produced: the tail sits where record
 *     `s_tail.pos + 1` would have been;
 *   - a later tail overwrites an earlier one (only the last culled section can be batch-final);
 *   - any real record staged after the tail makes it unreachable (that batch ends at >= pos+1);
 *   - replay_all applies it iff a batch ends exactly at `s_tail.pos`, and CONSUMES it, so a
 *     following empty batch cannot apply it twice.
 * Its existence condition mirrors turok_native_stage_impl's own failure conditions (draw-pool
 * room, light-pool room), so "no record would have been staged here" and "no tail was recorded"
 * coincide instead of diverging at a pool limit. The tail is noted as TAIL_LAZY and written into
 * s_tail_rec only when it is needed (turok_native_tail_materialise).
 */
static TGfxNativeDraw s_tail_rec;   /* TAIL_FULL: the state s_tail stands for */

static void __attribute__((noinline)) turok_native_tail_materialise(void)
{
    turok_native_fill_from_frame(&s_tail_rec, s_tail.rm, s_tail.gf);
    s_tail.valid = TAIL_FULL;
}

/* ── a culled replay stages no record ──────────────────────────────────────────────────────────
 * The section replays (geometry.c turokSectReplay, the CGeometry__RetainReplay stage loop) know a
 * section's mesh, material and mode words before they stage it. For a section the cull test rejects,
 * the record was a copy of all of that which the replay then skips; the only parts of it anything can
 * observe are the light publish (it advances the coefficient cache) and, when it is the last record of
 * its batch, its state. tgfx_native_stage_culled does exactly those two and stages nothing. The publish
 * itself is only marked as owed (NAT_OWED): the next matrix load usually makes it moot.
 *
 * A REAL record is still staged while somebody reads the list by position: a WORLD-RETAIN capture
 * (s_keep_culled, set by geometry.c together with its capture slot: turokRetainSect reads the record
 * back and RetainEnd counts them) and the host instruments in turok_cullexit_level(). Both callers
 * run only with fx_mode NONE. The flag is read on the culled path only.
 *
 * -DTUROK_CULLEXIT=0 (3DS) / TUROK_CULLEXIT=0 in the environment (host) restores the record. */
static int __attribute__((noinline)) turok_native_stage_culled_record(TGfxMesh m, const TGfxMaterial *mat,
                                                                      uint32_t rm, int gf)
{
    TGfxDrawState st = s_frame_state;
    tgfx_drawstate_apply_rendermode(&st, rm);
    st.gf = (uint8_t) gf;
    return (int) turok_native_stage_impl(m, mat, &st, 1);
}

/* A section already known to be culled. -1 = answered without a record, else the index of the culled
 * record (0 = no room). */
int __attribute__((noinline)) tgfx_native_stage_culled(TGfxMesh m, const TGfxMaterial *mat, uint32_t rm, int gf)
{
    if (turok_cullexit_level() == 0 || s_keep_culled)
        return turok_native_stage_culled_record(m, mat, rm, gf);
    /* The record this replaces was refused when a pool could not grow; then there is no publish and no
     * tail either, and the batch keeps the previous record's state. */
    if (!native_draws_ensure((int) s_native_count + 1) || !turok_native_light_room())
        return 0;
    if (turok_cullexit_level() == 1)
        turok_native_publish_lights();
    else if (s_nat_mtx_dirty == NAT_DIRTY) {
        s_nat_mtx_dirty = NAT_OWED + s_nmtx_depth;
        CX_COUNT(owed);
    }
    s_tail.rm    = rm;
    s_tail.gf    = gf;
    s_tail.pos   = (int) s_native_count;
    s_tail.valid = TAIL_LAZY;
    CX_COUNT(exits); CX_COUNT(tails);
    return -1;
}

/* Stage a replayed section, its state being the frame's plus its own render-mode word and G_FOG: the
 * same test and the same record as tgfx_native_stage_state, with the test run before the record is
 * written. Returns the record index, 0 = not staged, -1 = culled without a record. */
int tgfx_native_stage_or_cull(TGfxMesh m, const TGfxMaterial *mat, uint32_t rm, int gf)
{
    TGfxNativeDraw *d;
    int idx;
    if (m == TGFX_NULL || !tgfx_native_mesh_selected(m)) return 0;
    HWI_ZONE_BEGIN(capture);
    turok_native_mtx_mp_ready();
    if (turok_native_mesh_culled(m, s_nat_mp, &s_frame_state)) {
        idx = tgfx_native_stage_culled(m, mat, rm, gf);
        HWI_ZONE_END(capture);
        return idx;
    }
    d = turok_native_open_mesh(m, mat);
    if (!d) { HWI_ZONE_END(capture); return 0; }
    memcpy(d->mp, s_nat_mp, sizeof d->mp);
    turok_native_fill_from_frame(d, rm, gf);
    turok_native_capture_lights(d);
    turok_native_sc_mark(d, &s_frame_state);
    if (s_fx_mirror_stage) goto staged;   /* no effect collects a mirrored draw */
    if ((g_cfg_fx_water | g_cfg_fx_water_warp) && turok_fx_water_cand(d->mat.key.render)) turok_fx_water_stage(&d->mat, m, s_native_count + 1, s_nmtx_stack[s_nmtx_depth]);
    if (g_cfg_fx_grass) turok_fx_grass_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth], d->st_cy2);
    if (s_fxl_nlight && !s_fxl_closed) turok_fx_light_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth]);
    if (g_cfg_fx_shadows >= 2 && (s_fxs_cur >= 0 || s_fxs_nzone)) turok_fx_shadow_collect(m, &d->mat, d->mp, s_nmtx_stack[s_nmtx_depth]);
staged:
    HWI_ZONE_END(capture);
#if !defined(PLATFORM_3DS)
    {   /* banner/: this path stages without turok_native_stage_impl, so it reports the draw itself */
        TGfxDrawState st = s_frame_state;
        tgfx_drawstate_apply_rendermode(&st, rm);
        st.gf = (uint8_t) gf;
        tbd_draw(m, mat, &st, s_nmtx_stack[s_nmtx_depth], s_nmtx_proj, 0,
                 s_nat_pub_n, s_nat_pub_coeff, s_nat_pub_col, s_nat_pub_lookat_enabled, s_nat_pub_lookat);
    }
#endif
    return (int) ++s_native_count;
}

/* S6/S8: stage a per-frame dynamic draw (sky fan today, particles/fx later). The vertices are
 * COPIED into the frame pool, so a caller may keep reusing its own scratch buffer while the
 * rest of the display list is built. Returns idx+1 like the other stage entry points (0 = failed). */
static uint32_t turok_native_stage_dyn_impl(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat,
                                            int prim, const TGfxDrawState *st)
{
    uint32_t idx;
    if (v == NULL || mat == NULL || st == NULL) return 0;
    if (prim == TGFX_PRIM_LINES) { if (nv < 2) return 0; }
    else if (nv < 3) return 0;
    if (!native_draws_ensure((int) s_native_count + 1)) return 0;
    if (!turok_native_light_room()) return 0;
    if ((g_cfg_fx_glow || g_cfg_fx_heat) && !s_fx_mirror_stage) turok_fx_gather(v, nv, mat, prim);   /* the effects' source list (08_fx.inc) */
    if (s_dynn + nv > s_dyncap) {
        int nc = (s_dynn + nv) * 2;
        TGfxVtxDyn *nd;
        if (nc < TGFX_DYNPOOL_INIT) nc = TGFX_DYNPOOL_INIT;
        nd = (TGfxVtxDyn *) realloc(s_dynpool, (size_t) nc * sizeof(*nd));
        if (nd == NULL) { s_stage_refused++; return 0; }
        s_dynpool = nd; s_dyncap = nc;
    }
    memcpy(&s_dynpool[s_dynn], v, (size_t) nv * sizeof(TGfxVtxDyn));
    s_native_draws[s_native_count].mesh = TGFX_NULL;
    s_native_draws[s_native_count].mat  = *mat;
    s_native_draws[s_native_count].mat.key.flags &= ~(uint32_t) (TGFX_MF_HEATSRC | TGFX_MF_HEATLAVA | TGFX_MF_HEATSHOT | TGFX_MF_NOGLOW | TGFX_MF_GLOWFORCE);   /* the gather's tags: no backend sees them */
    s_native_draws[s_native_count].dyn_off = s_dynn;
    s_native_draws[s_native_count].skin = 0;
    s_native_draws[s_native_count].ndyn = nv;
    s_native_draws[s_native_count].prim = prim;
    s_native_draws[s_native_count].kind = TGFX_STAGE_DRAW;
    s_native_draws[s_native_count].screen = (uint8_t) g_tgfx_stage_screen;
    HWI_ZONE_BEGIN(capture);
    turok_native_capture_state(&s_native_draws[s_native_count], st);
    if (s_fx_mp_override) memcpy(s_native_draws[s_native_count].mp, s_fx_mp_override, sizeof s_native_draws[0].mp);
    else
    turok_native_mtx_get_mp(s_native_draws[s_native_count].mp);
    HWI_ZONE_END(capture);
#if !defined(PLATFORM_3DS)
    tbd_dyn(v, nv, mat, prim, st, s_nmtx_stack[s_nmtx_depth], s_nmtx_proj);   /* banner/ */
#endif
    s_dynn += nv;
    idx = ++s_native_count;     /* 1-based so 0 can mean "no draw" */
    return idx;
}

uint32_t tgfx_native_stage_dyn_state(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat,
                                     int prim, const TGfxDrawState *st)
{
    return turok_native_stage_dyn_impl(v, nv, mat, prim, st);
}

/* ---- the second screen (turok_gfx.h) ---- */
void tgfx_stage_screen(int screen, int user)
{
    if (screen == TGFX_SCREEN_BOTTOM) {
        g_tgfx_stage_screen = TGFX_SCREEN_BOTTOM;
        s_bottom_users |= (unsigned) user;
    } else
        g_tgfx_stage_screen = TGFX_SCREEN_TOP;
}

int tgfx_bottom_taken(unsigned users)
{
    return (s_bottom_users & ~users) != 0;
}

int tgfx_has_bottom_screen(void)
{
#if defined(PLATFORM_3DS)
    return 1;
#else
    return 0;
#endif
}

int tgfx_bottom_keep(unsigned users)
{
    if (s_bottom_owner != users) return 0;   /* the panel holds no picture of this set's */
#if defined(PLATFORM_3DS)
    extern int gfx_citro3d_bottom_keep(void);
    return gfx_citro3d_bottom_keep();
#else
    s_host_bottom_keep = 1;
    return s_host_bottom_holds;
#endif
}

/* Replay: the following records go to `screen`. The 3DS backend switches its queue; the host drops them. */
static void turok_native_replay_screen(int screen)
{
    s_replay_screen = screen;
#if defined(PLATFORM_3DS)
    { extern void tgfx_c3d_set_screen(int); tgfx_c3d_set_screen(screen); }
#endif
}

/* An effect overlay staged with its own matrix (the world projection for world-space quads), so the
 * overlay point does not have to touch the native modelview stack the game's draws are fed by. */
static uint32_t turok_fx_stage_dyn_mp(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim,
                                      const TGfxDrawState *st, const float *mp)
{
    uint32_t idx;
    s_fx_mp_override = mp;
    idx = turok_native_stage_dyn_impl(v, nv, mat, prim, st);
    s_fx_mp_override = NULL;
    return idx;
}

/* An effect's retained mesh staged with its own matrix (the heat volume's chunks: the chunk origin folded into
 * the world projection), so the overlay point does not touch the native modelview stack either. No cull test:
 * the caller has culled its chunks against the same projection. */
static uint32_t turok_fx_stage_mesh_mp(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st,
                                       const float *mp)
{
    TGfxNativeDraw *d;
    if (m == TGFX_NULL || mat == NULL || st == NULL || mp == NULL) return 0;
    d = turok_native_open_mesh(m, mat);
    if (!d) return 0;
    memcpy(d->mp, mp, sizeof d->mp);
    turok_native_capture_state(d, st);
    return ++s_native_count;
}

/* S4 — the mid-frame depth reset, as a staged OP. `CEngineApp__ClearZBuffer` records the rect
 * (`tgfx_clear_depth_rect`) and calls this at the point in the DL where the fill rect used to be;
 * the replay at that marker runs `tgfx_clear_depth_apply()`, i.e. AFTER the world's native draws
 * (already submitted) and BEFORE the weapon's (staged after this index) — exactly the position the
 * interpreter gives the fill. Returns idx+1 for the caller's TGFX_NATIVE_TAG, 0 on failure. */
static uint32_t turok_native_stage_op(uint8_t kind)
{
    TGfxNativeDraw *d;
    if (!native_draws_ensure((int) s_native_count + 1)) return 0;
    if (!turok_native_light_room()) return 0;   /* the zeroed record names pool entry 0 */
    d = &s_native_draws[s_native_count];
    memset(d, 0, sizeof *d);
    d->mesh = TGFX_NULL;
    d->dyn_off = -1;
    d->kind = kind;
    return ++s_native_count;   /* 1-based, same contract as the draw entry points */
}

uint32_t tgfx_native_stage_depth_clear(void)
{
    s_stage_gun = 1;
    return turok_native_stage_op(TGFX_STAGE_DEPTH_CLEAR);
}

/* S12 — the sun probe, as a staged OP for the same reason as the depth reset: the depth it reads exists
 * only between the world's draws and the weapon's reset, so it must sit at its own stream position. The
 * points are kept here (one probe per frame), as tgfx_clear_depth_rect keeps its rect. */
static float s_sun_probe_ndc[TGFX_SUN_PROBE_MAX][2];
static int   s_sun_probe_n;

uint32_t tgfx_native_stage_sun_probe(const float ndc[][2], int n)
{
    if (n < 1 || n > TGFX_SUN_PROBE_MAX) return 0;
    memcpy(s_sun_probe_ndc, ndc, (size_t) n * sizeof ndc[0]);
    s_sun_probe_n = n;
    return turok_native_stage_op(TGFX_STAGE_SUN_PROBE);
}

/* turok_fx.h seam 6 — the scene-colour copy, as a staged OP for the same reason as the sun probe: the picture
 * it copies exists only between the world's draws and the weapon's. One per frame; the extent is kept here. */
static float s_scene_copy_x[2];
static int s_scene_copy_n;   /* copies staged this frame (the water reflection shares the heat warp's) */
uint32_t tgfx_native_stage_scene_copy(float x0, float x1)
{
    s_scene_copy_n++;
    s_scene_copy_x[0] = TURFX_LT(x0, -1.0f) ? -1.0f : x0;
    s_scene_copy_x[1] = TURFX_LT(1.0f, x1) ? 1.0f : x1;
    return turok_native_stage_op(TGFX_STAGE_SCENE_COPY);
}

/* An N64 fill rect (the gDPScisFillRectangle corners, N64 px) -> NDC: tgfx_hud_ndc's aspect adjustment and
 * 2-D pillarbox, except that a fill spanning the full N64 WIDTH spans the whole target width. That is the
 * interpreter's fill broaden (gfx_dp_fill_rectangle, fd7ecb67): a full-width fill is a screen dim / fade /
 * backdrop, not a HUD block, so pillarboxing it leaves the widescreen side bands un-dimmed. Y needs no
 * broaden in NDC: a full-height fill already maps to -1..1. Cold (a few box fills per frame). */
void tgfx_fill_rect_ndc(float x1, float y1, float x2, float y2, float *ox0, float *oy0, float *ox1, float *oy1)
{
    tgfx_hud_ndc(x1, y1, ox0, oy0);
    tgfx_hud_ndc(x2, y2, ox1, oy1);
    if (x1 <= 0.0f && x2 >= (float) (TGFX_SCREEN_WD - 1)) { *ox0 = -1.0f; *ox1 = 1.0f; }
}

/* ★★ S13 — the fullscreen tint. `CEngineApp__RenderTint` emits
 * `gDPScisFillRectangle(0,0,SCREEN_WD,SCREEN_HT)` under G_CC_PRIMITIVE + G_RM_CLD_SURF
 * (tengine.c:2007): one whole-viewport fill of the PRIM colour, SRC_ALPHA/1-SRC_ALPHA, depth off.
 * The native equivalent is a single NDC quad spanning the WHOLE viewport — deliberately NOT the
 * 4:3 pillarbox that `tgfx_hud_ndc` would give a 2-D draw, because the interpreter BROADENS a
 * full-screen fill to the whole widescreen output (gfx_pc.cpp gfx_dp_fill_rectangle), so the
 * reference tint covers the letterbox/pillarbox area too and the two arms must agree there.
 * STAGED, not immediate: the tint is emitted from the DL BUILD phase, mid-frame, so it must replay
 * at its marker — calling a draw now would paint it under the world it is supposed to fade. */
uint32_t tgfx_native_stage_tint_state(const uint8_t rgba[4], const TGfxDrawState *st)
{
    TGfxVtxDyn   v[4];
    TGfxMaterial mat;
    int          i;
    if (rgba == NULL) return 0;
    /* ul, ll, ur, lr — the TRIANGLE_STRIP order tgfx_draw_dyn_mvp's QUADS_NDC branch expects. */
    for (i = 0; i < 4; i++) {
        v[i].x = (i == 0 || i == 1) ? -1.0f : 1.0f;
        v[i].y = (i == 0 || i == 2) ? -1.0f : 1.0f;
        v[i].z = 0.0f;
        v[i].u = 0.0f; v[i].v = 0.0f;
        v[i].rgba[0] = v[i].rgba[1] = v[i].rgba[2] = v[i].rgba[3] = 255;
    }
    memset(&mat, 0, sizeof mat);
    mat.key.combine = (uint16_t) TGFX_CC_PRIMITIVE;    /* G_CC_PRIMITIVE: rgb AND alpha = PRIM   */
    mat.key.render  = (uint16_t) TGFX_RM_PASS_CLD_SURF_2D;  /* blend on, depth off (the 2-D pair) */
    mat.key.flags   = 0u;                              /* no texture, no clamp, no texgen       */
    mat.tex         = TGFX_NULL;
    mat.tex1        = TGFX_NULL;
    memcpy(mat.prim, rgba, 4);
    mat.env[0] = mat.env[1] = mat.env[2] = mat.env[3] = 255;
    mat.prim_lod    = 0;
    mat.tex_scale_s = 1.0f; mat.tex_scale_t = 1.0f;
    /* MUST be initialised even though QUADS_NDC never quantises: upload_uv_uniforms() reads
     * tex_q_* unconditionally for the bound material (see the same note in on16_stage_uv). */
    mat.tex_q_s     = 0.0f; mat.tex_q_t     = 0.0f;
    return tgfx_native_stage_dyn_state(v, 4, &mat, TGFX_PRIM_QUADS_NDC, st);
}

#if !defined(PLATFORM_3DS)
/* Diagnostic: TUROK_NATIVE_RANGE=a,b draws ONLY staged records [a,b) so a bad draw can be
 * bisected out of a frame with plain captures (no rebuild per probe). */
static int s_rng0 = -1, s_rng1 = 1 << 30;
static void rng_parse(void)
{
    static int done = 0;
    const char *v;
    if (done) return; done = 1;
    v = turokEnv(TENV_NATIVE_RANGE);
    if (v && *v) { int a = 0, b = 0; if (sscanf(v, "%d,%d", &a, &b) == 2) { s_rng0 = a; s_rng1 = b; } }
}

/* Isolation probes and the culled exit do not mix. TUROK_NATIVE_RANGE bisects a frame by RECORD
 * INDEX, and a culled section that stages no record moves every index after it, so the probe would
 * bisect a different stream than the one it names. turok_cullexit_level asks this and stages culled
 * records while a probe is armed. (TUROK_NATIVE_ONLYMESH is covered the same way.) */
int tgfx_native_debug_isolation_active(void)
{
    extern int tgfx_native_onlymesh_active(void);
    rng_parse();
    return (s_rng0 > 0 || s_rng1 < (1 << 30) || tgfx_native_onlymesh_active()) ? 1 : 0;
}
#endif

/* Finale (DL=0): replay every staged draw in stage order — the staged list IS the
 * native ordered command stream, so no display list and no marker walk are needed.
 * Each record carries the lights captured at its own stage time.
 * The game submits several gfx tasks per frame, so replay only the draws staged
 * since the last task (a watermark), exactly as markers replayed once each. */
void tgfx_native_replay_all(void)
{
    uint32_t i, n = s_native_count;
    for (i = s_replay_watermark + 1; i <= n; i++) {
        /* No publish_lights() here: each record carries the lights published at
         * its own stage time, and replay applies them (see the DL=0 block in
         * tgfx_native_replay). Publishing here would recompute coefficients
         * from the final modelview stack for every draw. */
        tgfx_native_replay(i, NULL);
    }
    s_replay_watermark = n;
    /* This batch ended exactly where the last culled section's record would have sat, so that
     * section's state — not the last staged record's — is what outlives the batch. Apply it once. The renderstub suppresses GPU-side work, and a real culled-last record applies
     * nothing under the stub, so the tail must not either. */
    if (s_tail.valid && s_tail.pos == (int) n) {
        extern int g_cfg_renderstub;
        turok_native_tail_keep();
        s_tail.valid = TAIL_NONE;
        CX_COUNT(tails_applied);
        if (!g_cfg_renderstub) turok_native_apply_state(&s_tail_rec);
    }
}

/* The state half of a record, applied to the backend. Shared by tgfx_native_replay and the
 * batch-final tail above so the two can never disagree about what "apply a record's state" means. */
static void turok_native_apply_state(const TGfxNativeDraw *rd)
{
    tgfx_set_fog(rd->st_fog, rd->st_fmul, rd->st_foff);
    tgfx_set_geom_fog(rd->st_gf);
    tgfx_set_draw_fog(rd->st_df);
    tgfx_set_cycle_2cyc(rd->st_cy2);
    tgfx_set_depth_state(rd->st_dt, rd->st_du, rd->st_dc, rd->st_dsp, (TGfxZMode) rd->st_zm);
    tgfx_native_set_aspect(rd->st_ao, rd->st_asc, rd->st_arat, rd->st_afb);
}

void tgfx_native_replay(uint32_t idx, const float *mp_unused)
{
    /* THE STATE THIS DRAW IS DRAWN WITH IS THE ONE CAPTURED AT STAGE TIME (the record's note),
     * not the interpreter's live values: the native modelview stack is a BUILD-time structure and
     * by replay time its top is not this draw's modelview. The `mp` argument is kept only so the
     * call site (and the =1 reference arm) is unchanged. */
    const float *mp = mp_unused;
    if (idx >= 1 && idx <= s_native_count) {
        /* DL=0: the record's mp was captured at STAGE time from the build-fed stack. */
        mp = s_native_draws[idx - 1].mp;
    }
    if (idx == 0 || idx > s_native_count) return;
#if defined(PLATFORM_3DS)
    g_tgfx_near_tested = 0;   /* per record: the returns below must not leak it into the next one */
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_DRAW && s_native_draws[idx - 1].mesh != TGFX_NULL) {
        TGfxNativeDraw *d = &s_native_draws[idx - 1];
        /* tested at stage, and not rewritten since: neither replay test can reject it. A skinned draw never comes back to
         * them: d->mesh is only the section it stands in for, unposed, and its box would hide the whole actor. */
        if (d->tested == 1 && (d->skin || !tgfx_mesh_is_dynamic(d->mesh)))
            g_tgfx_near_tested = 1;
        else {
            if (turok_native_stereo_x_culled(d)) d->kind = TGFX_STAGE_CULLED;
        }
    }
#endif
    /* A culled record is skipped unless it ends the batch (see the section cull's note). */
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_CULLED && idx != s_native_count) return;
    /* The second screen: the backend learns the screen when it changes (one compare per record). */
    if (s_native_draws[idx - 1].screen != s_replay_screen) turok_native_replay_screen(s_native_draws[idx - 1].screen);
#if !defined(PLATFORM_3DS)
    if (s_replay_screen != TGFX_SCREEN_TOP) { s_host_bottom_drawn = 1; return; }   /* no second screen here */
#endif
#if !defined(PLATFORM_3DS)
    rng_parse();
    if ((int)(idx - 1) < s_rng0 || (int)(idx - 1) >= s_rng1) return;
#endif
    /* ★ P0.2 RENDER STUB, NATIVE PATH. The three Fast3D-backend stub sites do not
     * cover this path (cycle F: stub on/off gave identical gfx — a null experiment).
     * Suppress ALL GPU-side work here — state apply, texture bind/upload, VBO fill,
     * C3D draws — while staging, state records and the game sim keep running. */
    { extern int g_cfg_renderstub; if (g_cfg_renderstub) return; }
    /* ★ THE LIGHT STATE COMES FROM THE RECORD, and the record's copy was published at STAGE time by
     * `turok_native_publish_lights()` — the RSP's timing, and the only timing that agrees with the
     * interpreter (the coefficients are a CACHE, keyed to the modelview at the last invalidation, so
     * a per-draw recomputation here would NOT agree with it). The publish no longer writes the
     * backend itself (perf item 2A): this is the ONE place a staged draw's lights reach the backend,
     * and the culled record that ends a batch deliberately sends none. */
    /* DL=0: no walk publishes at the marker, so the draw is drawn with the state captured
     * into its record at stage time (game sites fed the native copies in stream order). */
    if (idx >= 1 && idx <= s_native_count) {
        const TGfxNativeDraw *rd = &s_native_draws[idx - 1];
        turok_native_apply_state(rd);
        /* The last record of a batch, culled: its state outlives the batch; it has no lights. */
        if (rd->kind == TGFX_STAGE_CULLED) return;
        {   /* the light block lives in the side pool, named by the record (perf item 2B) */
            const TGfxLightSet *L = turok_native_record_lights(rd);
            tgfx_native_set_lights(L->lit_n, &L->lit_coeff[0][0], &L->lit_col[0][0]);
            tgfx_native_set_lookat(L->la_en, L->la_en ? L->la_coeff : NULL);
        }
    }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_DEPTH_CLEAR) {
        /* The interpreter already `gfx_flush()`ed the queued Fast3D triangles before calling us,
         * and every earlier staged native draw has been submitted to the GPU, so the depth reset
         * lands exactly where the display list put it. */
        s_replay_gun = 1;
        tgfx_clear_depth_apply();
        return;
    }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_SUN_PROBE) {
        tgfx_sun_probe_apply((const float (*)[2]) s_sun_probe_ndc, s_sun_probe_n);
        return;
    }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_MIRROR_ON) { tgfx_mirror_on(s_fx_mirror_clip, s_fx_mirror_fog); return; }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_MIRROR_OFF) { tgfx_mirror_off(); return; }
#if !defined(PLATFORM_3DS)
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_WATER_BAKE) { turok_fx_wbake_apply(); return; }
#endif
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_SIL_ON) { tgfx_sil_on(s_native_draws[idx - 1].dyn_off); return; }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_SIL_OFF) { tgfx_sil_off(); return; }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_RAYS_MASK) { tgfx_rays_mask(s_fxr_sun); return; }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_RAYS_DRAW) { tgfx_rays_draw(s_fxr_color); return; }
    if (s_native_draws[idx - 1].kind == TGFX_STAGE_SCENE_COPY) {
        tgfx_scene_copy_apply(s_scene_copy_x[0], s_scene_copy_x[1]);
        return;
    }
    if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_GRASS) {
        /* a shell-grass draw: its shells, chunks and ramp ride g_turok_fx_grass_cur for this call only */
        turok_fx_grass_replay(idx);
        if (g_turok_fx_grass_cur)
            tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
        g_turok_fx_grass_cur = NULL;
        return;
    }
    if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_GLOWLIGHT) {
        /* a lit piece of the world: the light's rows ride g_turok_fx_light_cur for this call only */
        turok_fx_light_replay(idx);
        if (g_turok_fx_light_cur) tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
        g_turok_fx_light_cur = NULL;
        return;
    }
    if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_WREFL) {
        /* the water's scene reflection: its parameters ride g_turok_fx_wrefl_cur for this call only */
        turok_fx_wrefl_replay(idx);
        if (g_turok_fx_wrefl_cur) tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
        g_turok_fx_wrefl_cur = NULL;
        return;
    }
    if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_HEAT) {
        /* a heat-warp draw (mesh or dynamic): its parameters ride g_turok_fx_heat_cur for this call only */
        turok_fx_heat_replay(idx);
        if (s_native_draws[idx - 1].dyn_off >= 0)
            tgfx_draw_dyn_mvp(&s_dynpool[s_native_draws[idx - 1].dyn_off], s_native_draws[idx - 1].ndyn,
                              &s_native_draws[idx - 1].mat, mp, s_native_draws[idx - 1].prim);
        else
            tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
        g_turok_fx_heat_cur = NULL;
        return;
    }
    if (s_native_draws[idx - 1].dyn_off >= 0) {
        /* Resolve the pool address HERE, at consumption: the pool may have been
         * reallocated any number of times since this record was staged. */
        const TGfxVtxDyn *dv = &s_dynpool[s_native_draws[idx - 1].dyn_off];
        HWI_ZONE_BEGIN(stage);
        tgfx_draw_dyn_mvp(dv, s_native_draws[idx - 1].ndyn,
                          &s_native_draws[idx - 1].mat, mp, s_native_draws[idx - 1].prim);
        HWI_ZONE_END(stage);
        return;
    }
    HWI_ZONE_BEGIN(stage);
    if (s_native_draws[idx - 1].mat.key.flags & TGFX_MF_WATER) {
        turok_fx_water_replay(idx);   /* the backend reads g_turok_fx_water_cur for this draw only */
        tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
        g_turok_fx_water_cur = NULL;
    } else if (s_native_draws[idx - 1].skin) {   /* the bone rows ride g_tgfx_skin_rows for this call only */
        const TGfxSkinDraw *sk = &s_skins[s_native_draws[idx - 1].skin - 1];
        g_tgfx_skin_at = sk->row;
        g_tgfx_skin_rows = tgfx_skin_rows(sk->row);
        g_tgfx_skin_nrows = sk->nrows;
        g_tgfx_skin_clip = sk->clip;
        if (sk->tex != TGFX_NULL) {   /* here, not at the stage: the section path keeps the staged material for its own replays */
            TGfxMaterial mat = s_native_draws[idx - 1].mat;
            mat.tex = sk->tex;
            mat.tex_scale_s = mat.tex_scale_t = 1.0f / 32767.0f;
            mat.tex_q_s = mat.tex_q_t = 0.0f;
            tgfx_draw_mesh_mvp(sk->mesh, &mat, mp);
        } else
        tgfx_draw_mesh_mvp(sk->mesh, &s_native_draws[idx - 1].mat, mp);
        g_tgfx_skin_rows = NULL;
    } else
    tgfx_draw_mesh_mvp(s_native_draws[idx - 1].mesh, &s_native_draws[idx - 1].mat, mp);
    HWI_ZONE_END(stage);
#if defined(PLATFORM_3DS)
    g_tgfx_near_tested = 0;   /* nor into a direct tgfx_draw_mesh_mvp caller */
#endif
}

#if !defined(PLATFORM_3DS)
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
        CXT(s_frame_cycle), CXT(s_tail), CXT(s_cullexit), CXT(g_turok_proj_is_2d), CXT(s_cx),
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
        s_cullexit = 2;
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
#endif
