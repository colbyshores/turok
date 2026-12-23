/* === 04_transport.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The staged draw record (TGfxNativeDraw), the light-block pool, the frame draw state and the staging
 * list with its dynamic vertex pool.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ native draw transport (S2) ============================
 * Platform-agnostic staging for the marker/replay draw (see turok_gfx.h). A TGfxMaterial is
 * copied by value so the record is self-contained; tgfx_native_replay() just consults it and
 * calls the backend. Kept in the shared TU so both backends (and the interpreter, which calls
 * the replay) agree on the one list. */
typedef struct {
    TGfxMesh mesh;      /* static section mesh (S1/S2), or TGFX_NULL for a dynamic draw (S6/S8) */
    TGfxMaterial mat;
    int dyn_off;   /* vertex offset into s_dynpool for a dynamic draw; -1 = use `mesh`.
                    * An OFFSET, never a pointer: the pool reallocs as it grows, and a
                    * pointer stored here would dangle for every record staged before a
                    * growth (host probe: staging 3 dyn quads across one relocation left
                    * 2 of 3 records addressing retired storage). Resolved at replay. */
    int ndyn, prim;
    uint8_t kind;       /* TGFX_STAGE_*: a draw, or a stream op (depth reset, sun probe) */
    uint8_t tested;     /* 3DS, cfg stagecull: 1 = the stage cull ran this record's stereo X and near tests (replay
                         * skips them); 0 = not tested */
    uint8_t screen;     /* TGFX_SCREEN_*: the screen this draw was staged for (tgfx_stage_screen) */
    /* The MP captured at STAGE (DL-build) time: modelview * projection in the INTERPRETER's flat
     * layout, so the bytes are identical to the `rsp.MP_matrix` the interpreter hands over
     * (verified element-by-element). The native modelview stack's top is this draw's modelview
     * while the draw is staged, and replay draws with this captured matrix — not a live stack read.
     * That stage-time timing is the one that agrees with the interpreter (the coefficients are a
     * CACHE, keyed to the modelview at the last invalidation, so a per-draw recomputation at replay
     * would NOT agree with it). */
    float    mp[16];
    /* Todo 8/9: fog/combiner/depth/aspect CAPTURED AT STAGE TIME from the native copies.
     * Used only in TUROK_GBI_DL=0 builds, where game sites feed the native copies directly
     * at build time (in stream order, immediately before staging) — there is no walk left
     * to publish at marker time. In DL=1 builds the marker publishes walk-fed state and
     * these fields are unused. */
    uint8_t  st_fog[4]; int16_t st_fmul, st_foff;
    uint8_t  st_gf, st_df, st_cy2, st_dt, st_du, st_dc, st_dsp, st_zm;
    float    st_ao, st_asc, st_arat; int st_afb;
    /* Lights published at STAGE time (DL=0): the coefficient cache applied to the
     * build-time modelview stack, snapshotted. Replay must not recompute from the
     * final stack — per-object (glare) lights would shade with the wrong matrix.
     * The block itself lives in the side pool below; this names it. */
    uint32_t lit_i;
    uint32_t skin;      /* turok_skin.h: 1 + this draw's entry in s_skins, 0 = not skinned */
} TGfxNativeDraw;
#if defined(PLATFORM_3DS)
static void turok_native_sc_mark(TGfxNativeDraw *d, const TGfxDrawState *st);
extern int tgfx_mesh_is_dynamic(TGfxMesh m);   /* tgfx_c3d.c: a morph destination, rewritten in place */
int g_tgfx_near_tested;                       /* the next draw's near test was answered at stage */
extern int g_cfg_stagecull;
#endif
_Static_assert(sizeof(TGfxNativeDraw) == 168,
               "staging record: 168 B with the light block in the side pool (perf item 2B)");

/* ---- skinned actors (turok_skin.h) ----
 * The frame's skinned draws and their bone rows. Records name entries and entries name offsets, never pointers: both pools
 * may move while the frame is staged. They rewind with the staging list. */
typedef struct { TGfxMesh mesh; TGfxTex tex; int row, nrows, clip; } TGfxSkinDraw;
static TGfxSkinDraw *s_skins;
static int           s_nskins, s_capskins;
static float       (*s_skin_rows)[4];
static int           s_nskinrows, s_capskinrows;
static int           s_skin_actor;     /* between tgfx_skin_actor_begin and _end: the actor's box has been tested */
static float         s_skin_box[2][3];     /* that box, in the space of the matrix the actor is staged under ... */
static float         s_skin_mv[16];        /* ... which is this one (a look's body adds a scale of its own later) */
static uint32_t      s_skin_next;      /* what the next staged mesh record is drawn as */
const float        (*g_tgfx_skin_rows)[4];
int                  g_tgfx_skin_nrows, g_tgfx_skin_at, g_tgfx_skin_clip;
static int           s_skin_clip;      /* tgfx_skin_box_visible's last box crosses the near plane */
const float (*tgfx_skin_rows(int at))[4] { return (const float (*)[4]) &s_skin_rows[at]; }

/* Frame-owned explicit state. tengine calls frame_init() with the frame's initial RSP state
 * (rspinit_dl: G_ZBUFFER, 1-cycle) and mirrors every frame-level feed it drives (fog, cycle,
 * depth source).
 *
 * INVARIANT (T2, updated T6): the base is valid at a stage site only while every frame-level
 * feed executed since frame_init that touches fog/cycle/depth-source has a frame mirror. That
 * is TRUE TODAY for the two world-pass sites in geometry.c by call-graph ordering — scene.c
 * stages terrain/objects/shadows BEFORE the sky's reference 1CYCLE op (its walk feed was
 * removed in T6), and the weapon z-clear re-aligns 2CYCLE (tengine.c) after the particle/fx
 * feeds — and the mirror is complete in tengine.c itself. It is NOT a global property: the
 * map/pause/fx/particle/onscrn sites derive cy2/dt/gf from their OWN ops (map clears
 * G_ZBUFFER and runs 1-cycle; the sky runs 1-cycle)
 * instead of trusting this base. */
static TGfxDrawState s_frame_state;
static uint32_t      s_frame_cycle;   /* raw 2-bit G_CYC_* index */
static int           s_frame_zbuf = 1;

/* The batch-final state tail (its contract is at s_tail_rec). TAIL_LAZY holds only
 * what a culled section contributes, the render-mode word and G_FOG; the rest of its state IS
 * s_frame_state, which is therefore copied only when a batch really ends on the tail, or just before
 * something rewrites s_frame_state: every writer below calls tail_keep first. */
enum { TAIL_NONE = 0, TAIL_FULL, TAIL_LAZY };
static struct {
    int      valid;    /* TAIL_* */
    int      pos;      /* staged count when noted: the tail sits where record pos + 1 would be */
    uint32_t rm;       /* TAIL_LAZY only */
    int      gf;
} s_tail;
static void turok_native_tail_materialise(void);
static void turok_native_apply_state(const TGfxNativeDraw *rd);
static inline void turok_native_tail_keep(void)
{
    if (s_tail.valid == TAIL_LAZY) turok_native_tail_materialise();
}

static void turok_frame_recalc(void)
{
    s_frame_state.cy2 = (s_frame_cycle == 1u) ? 1 : 0;
    /* G6 note: the reference depth predicate (gfx_pc.cpp:1740, retained worktree copy) is
     * (zbuf||dsp) with NO cycle restriction — its `(other_mode_h & G_CYC_1CYCLE)==G_CYC_1CYCLE`
     * disjunct is vacuously true because G_CYC_1CYCLE==0. The cycle gate below is therefore a
     * deliberate extra restriction that is UNREACHABLE today: every explicit-state draw stages
     * at cycle raw 0/1, and after T6 no walker can move the frame cycle to FILL/COPY. If a
     * future site stages under FILL/COPY, drop the gate to match the reference. */
    s_frame_state.dt  = (((s_frame_zbuf || s_frame_state.dsp)) &&
                         (s_frame_cycle == 0u || s_frame_cycle == 1u)) ? 1 : 0;
}

void tgfx_drawstate_frame_init(void)
{
    /* rdpinit_dl resets NO depth source (guiltless-sidewalk/dlists.c:40-59), so the
     * ZS_PIXEL bit persists across frames once the viscvg cheats set it (tengine.c's two
     * G_ZS_PRIM feeds are the only writers and nothing ever clears it). The frame base must
     * persist the same way or the explicit records would say dsp=0 for every frame after a
     * cheat (adversarial review MINOR-1). */
    int dsp = s_frame_state.dsp;
    turok_native_tail_keep();
    memset(&s_frame_state, 0, sizeof s_frame_state);
    s_frame_state.fog[3] = 255;
    s_frame_state.asc = 1.0f;
    s_frame_state.arat = 1.0f;
    s_frame_state.dsp = dsp;
    s_frame_cycle = 0u;   /* G_CYC_1CYCLE */
    s_frame_zbuf = 1;     /* rspinit_dl sets G_ZBUFFER */
    turok_frame_recalc();
}

void tgfx_drawstate_frame_fog(uint8_t r, uint8_t g, uint8_t b, int gf)
{
    turok_native_tail_keep();
    s_frame_state.fog[0] = r; s_frame_state.fog[1] = g; s_frame_state.fog[2] = b;
    s_frame_state.fog[3] = 255;
    s_frame_state.gf = gf ? 1 : 0;
}

void tgfx_drawstate_frame_fog_position(int min, int max)
{
    /* gSPFogPosition's moveword arithmetic, verbatim (gbi.h:2704). The max == min early-out
     * leaves the previous fog position in force, whereas the retired interpreter's
     * gSPFogPosition would have divided by zero. */
    if (max == min) return;
    turok_native_tail_keep();
    s_frame_state.fmul = (int16_t)(128000 / (max - min));
    s_frame_state.foff = (int16_t)(((500 - min) * 256) / (max - min));
}

void tgfx_drawstate_frame_cycle(uint32_t cyc)
{
    turok_native_tail_keep();
    s_frame_cycle = (cyc >> TUROK_CYCLE_SHIFT) & 3u;
    turok_frame_recalc();
}

void tgfx_drawstate_frame_depth_source(int prim)
{
    turok_native_tail_keep();
    s_frame_state.dsp = prim ? 1 : 0;
    turok_frame_recalc();
}

const TGfxDrawState *tgfx_drawstate_get_frame(void) { return &s_frame_state; }

/* The exact word of the most recent render-mode emit (see the note in
 * turok_native_walk_render_mode). Initial value 0 matches the RSP's reset other_mode_l. */
uint32_t tgfx_drawstate_last_rendermode(void) { return s_last_rm; }
/* Funnel mirrors of the walk's geometry-mode G_FOG / G_ZBUFFER bits (see the note in
 * turok_native_walk_geometry_mode). rspinit_dl's Set(G_ZBUFFER) rides the funnel, so the
 * zbuf mirror reads 1 from the first frame on. */
int tgfx_drawstate_last_geomfog(void) { return s_last_gf; }
int tgfx_drawstate_last_zbuf(void) { return s_last_zbuf; }

void tgfx_drawstate_apply_rendermode(TGfxDrawState *s, uint32_t word)
{
    if (s == NULL) return;
    s->df = (((word >> 30) == TUROK_BL_CLR_FOG) ||
             ((word >> 26) == TUROK_BL_A_FOG)) ? 1 : 0;
    s->du = ((word & TUROK_Z_UPD) == TUROK_Z_UPD) ? 1 : 0;
    s->dc = ((word & TUROK_Z_CMP) == TUROK_Z_CMP) ? 1 : 0;
    s->zm = (uint8_t)((word & TUROK_ZMODE_DEC) >> 10);
}

/* Fill a staged record's fog/combiner/depth/aspect fields from the explicit per-draw state. */
static void turok_native_fill_state(TGfxNativeDraw *d, const TGfxDrawState *st)
{
    memcpy(d->st_fog, st->fog, sizeof d->st_fog);
    d->st_fmul = st->fmul; d->st_foff = st->foff;
    d->st_gf = st->gf; d->st_df = st->df; d->st_cy2 = st->cy2;
    d->st_dt = st->dt; d->st_du = st->du; d->st_dc = st->dc;
    d->st_dsp = st->dsp; d->st_zm = st->zm;
    d->st_ao = st->ao; d->st_asc = st->asc; d->st_arat = st->arat; d->st_afb = st->afb;
}

/* The same fields for a section whose state is the frame's plus its own render-mode word and G_FOG. */
static void turok_native_fill_from_frame(TGfxNativeDraw *d, uint32_t rm, int gf)
{
    TGfxDrawState st = s_frame_state;
    tgfx_drawstate_apply_rendermode(&st, rm);
    st.gf = (uint8_t) gf;
    turok_native_fill_state(d, &st);
}

/* The light block a staged draw is drawn with, kept OUT of the record (perf item 2B). Consecutive
 * records repeat it almost always (light colours identical in ~100% of consecutive pairs, light +
 * lookat coefficients in 29-54%), so the record carries an index and the pool keeps one entry per
 * CHANGE. Entry 0 is the all-zero set: a zero-initialised record (the S4 depth-clear op) names it,
 * so that op replays `set_lights(0)`/`set_lookat(0)` exactly as when the block was inline. The pool
 * is frame-scoped like the staging list and rewinds with it (PD failure-catalogue #7, the same rule
 * as s_dynpool).
 * THE INVARIANT: an entry a live record names is never rewritten. Interning only ever APPENDS at
 * `s_lightn` (a match reuses the last entry, it does not overwrite it), and the pool rewinds only with
 * the whole staging list in tgfx_native_end_frame — so a read through a record yields the same bytes
 * for the whole frame, which is what makes the STAGEHASH oracle read by value. A record's index is NOT
 * monotonic along the list: the S4 depth-clear op is a zeroed record and names entry 0 in the middle
 * of a run of high indices. */
typedef struct {
    int      lit_n, la_en;
    float    lit_coeff[TUROK_NATIVE_MAX_LIGHTS][3];
    uint8_t  lit_col[TUROK_NATIVE_MAX_LIGHTS][3];
    float    la_coeff[2][3];
    /* PERF (item 3A): generation stamp of the published state this entry's bytes were
     * interned at (see s_pub_gen). Bookkeeping only: the stagehash oracle and the replay
     * read the fields above individually, never the raw struct, so this byte is invisible
     * to both. Entry 0 (the zero set) keeps stamp 0 and never matches a live generation. */
    unsigned long gen;
} TGfxLightSet;
#define TGFX_LIGHT_NONE     0xFFFFFFFFu  /* a culled record carries no lights: replay never reads it */
#define TGFX_LIGHT_POOL_MAX 65535        /* one entry per staged draw (TGFX_NATIVE_MAX_DRAWS) + entry 0 */

static TGfxLightSet *s_lightpool;
static int           s_lightn, s_lightcap;
/* First allocation of the three per-frame pools: above the largest frame measured over nine levels and the
 * title demos (1369 records, 581 light sets, 920 dynamic vertices; 2026-12), so the frame loop does not
 * grow them in play. About 525 KB, which the heavy levels reached anyway by doubling. They still grow if
 * a frame needs more. */
#define TGFX_NATIVE_INIT_DRAWS 2048
/* The world under a fully black fade stops at this many records. A level's first frames are drawn from the last level's
 * camera, which can see most of the level (2,417 draws measured, where play stays under 800): the per-frame lists
 * here and in the 3DS backend doubled for a picture nobody sees, and kept 1.4 MB of the 3DS's main heap. */
#define TGFX_COVERED_DRAWS     960   /* with the overlays still under 1,024, where the 3DS lists double */
#define TGFX_LIGHT_POOL_INIT   1024
#define TGFX_DYNPOOL_INIT      2048
/* Stages refused because a pool could not grow (or hit its ceiling): the draw is missing from the frame.
 * Reported by tgfx_native_end_frame. */
static uint32_t s_stage_refused;

static const TGfxLightSet s_light_zero;   /* all-zero set: the DEFINED read for a record naming no live entry */

/* Every read of a record's light block goes through here, so a record that names a truncated or
 * absent entry reads zeros instead of whatever the realloc'd pool happens to hold there. The
 * invariant above rules that out; the read stays total so that it never can. */
static const TGfxLightSet *turok_native_record_lights(const TGfxNativeDraw *d)
{
    return (d->lit_i < (uint32_t) s_lightn) ? &s_lightpool[d->lit_i] : &s_light_zero;
}

/* Room for one more entry, and entry 0 in place before any record can name it. Every staging entry
 * point calls this next to native_draws_ensure, so a stage either gets both or fails both. */
static int turok_native_light_room(void)
{
    int nc;
    TGfxLightSet *np;
    if (!s_lightpool) {
        nc = TGFX_LIGHT_POOL_INIT;
        np = (TGfxLightSet *) malloc((size_t) nc * sizeof *np);
        if (!np) { nc = 2; np = (TGfxLightSet *) malloc((size_t) nc * sizeof *np); }
        if (!np) { s_stage_refused++; return 0; }
        memset(np, 0, 2 * sizeof *np);
        s_lightpool = np; s_lightcap = nc; s_lightn = 1;
        return 1;
    }
    if (s_lightn + 1 <= s_lightcap) return 1;
    if (s_lightcap >= TGFX_LIGHT_POOL_MAX) { s_stage_refused++; return 0; }
    nc = s_lightcap * 2;
    if (nc < s_lightn + 1) nc = s_lightn + 1;
    if (nc > TGFX_LIGHT_POOL_MAX) nc = TGFX_LIGHT_POOL_MAX;
    np = (TGfxLightSet *) realloc(s_lightpool, (size_t) nc * sizeof *np);
    if (!np) { s_stage_refused++; return 0; }
    s_lightpool = np; s_lightcap = nc;
    return 1;
}

/* Intern the published light set: reuse the last entry when nothing changed (the common case),
 * otherwise append. Requires turok_native_light_room() to have succeeded for this record. */
static void turok_native_light_intern(TGfxNativeDraw *d)
{
    TGfxLightSet *e = &s_lightpool[s_lightn - 1];
    if (e->gen == s_pub_gen) {
        /* Nothing has republished since this entry was interned: its bytes ARE the
         * published state, so the memcmp below would match. Reuse it. */
    }
    else if (e->lit_n != s_nat_pub_n || e->la_en != s_nat_pub_lookat_enabled ||
        memcmp(e->lit_coeff, s_nat_pub_coeff, sizeof e->lit_coeff) ||
        memcmp(e->lit_col,   s_nat_pub_col,   sizeof e->lit_col) ||
        memcmp(e->la_coeff,  s_nat_pub_lookat, sizeof e->la_coeff)) {
        e = &s_lightpool[s_lightn++];
        e->lit_n = s_nat_pub_n;
        e->la_en = s_nat_pub_lookat_enabled;
        memcpy(e->lit_coeff, s_nat_pub_coeff, sizeof e->lit_coeff);
        memcpy(e->lit_col,   s_nat_pub_col,   sizeof e->lit_col);
        memcpy(e->la_coeff,  s_nat_pub_lookat, sizeof e->la_coeff);
        e->gen = s_pub_gen;
    }
    else e->gen = s_pub_gen;   /* bytes equal at THIS generation: stamp so the next intern hits the fast path */
    d->lit_i = (uint32_t) (s_lightn - 1);
}

/* Publish (advancing the coefficient cache exactly as the marker would) and intern what was
 * published, so replay draws with THIS draw's lights. Skipping it would drift the cache timing. */
static void turok_native_capture_lights(TGfxNativeDraw *d)
{
    turok_native_publish_lights();
    turok_native_light_intern(d);
}

static void turok_native_capture_state(TGfxNativeDraw *d, const TGfxDrawState *st)
{
    turok_native_fill_state(d, st);
    turok_native_capture_lights(d);
}

/* The staging list is not only draws: the mid-frame depth reset (`CEngineApp__ClearZBuffer`) has
 * to happen at its own position in the stream, so it rides the same marker/replay transport as
 * one more staged OP rather than a second mechanism (vault
 * 30-architecture/patterns/the-command-stream-is-the-ordering-authority.md — the DL position IS the
 * ordering, so anything that must happen "between the world and the weapon" must be a stream
 * entry, not a call from the build phase). */
#define TGFX_STAGE_DRAW        0
#define TGFX_STAGE_DEPTH_CLEAR 1
/* The depth clear has been staged / replayed this frame: what follows is the weapon in hand, whose stereo depth is its own. */
static int s_stage_gun, s_replay_gun;
#define TGFX_STAGE_CULLED      2   /* a mesh draw outside the view volume (stage_impl): never drawn */
#define TGFX_STAGE_SUN_PROBE   3   /* S12: the depth at the sun, read between the world and the weapon */
#define TGFX_STAGE_SCENE_COPY  4   /* turok_fx.h seam 6: the scene-colour copy the distortion effects sample */
#define TGFX_STAGE_MIRROR_ON   5   /* turok_fx.h seam 2b: the draws up to MIRROR_OFF go into the water's mirror image */
#define TGFX_STAGE_RAYS_MASK  7   /* turok_fx.h seam 8: the open-sky mask of the light shafts */
#define TGFX_STAGE_RAYS_DRAW  8   /* ... and the shafts over the picture */
#define TGFX_STAGE_SIL_ON     9   /* turok_fx.h seam 10: the draws up to SIL_OFF go into an outline image */
#define TGFX_STAGE_SIL_OFF    10
#define TGFX_STAGE_MIRROR_OFF  6
#define TGFX_STAGE_WATER_BAKE  11  /* turok_fx.h seam 2b, host build tool: the cube bake capture */

#define TGFX_NATIVE_MAX_DRAWS 65534   /* index+1 must fit the 16-bit tag payload (hard sanity ceiling) */
/* The staging table grows geometrically from 512 records instead of reserving the
 * ceiling statically: 65534 x 312B was 19.50 MiB of BSS reserved before the heap
 * split, on every boot, for a high-water real frames never approach (temple
 * cinematic ~600 draws). Records are addressed by index everywhere (staging,
 * replay watermark, replay), never by held pointer across a stage call, so a
 * realloc move is safe: growth copies the records and every later access
 * re-indexes. Forsaken applied the same worst-case-static-storage removal to
 * its per-level texture groups/model headers. */
static TGfxNativeDraw *s_native_draws;
static int             s_native_cap;
static uint32_t        s_native_count;
static int native_draws_ensure(int need) {
    int nc;
    TGfxNativeDraw *nd;
    if (need <= s_native_cap) return 1;
    if (need > TGFX_NATIVE_MAX_DRAWS) { s_stage_refused++; return 0; }
    nc = s_native_cap ? s_native_cap : TGFX_NATIVE_INIT_DRAWS;
    while (nc < need) nc *= 2;
    if (nc > TGFX_NATIVE_MAX_DRAWS) nc = TGFX_NATIVE_MAX_DRAWS;
    nd = (TGfxNativeDraw *) realloc(s_native_draws, (size_t) nc * sizeof(TGfxNativeDraw));
    if (!nd && !s_native_cap && nc > need) {   /* the reservation is a preference, not a requirement */
        nc = need > 512 ? need : 512;
        nd = (TGfxNativeDraw *) realloc(s_native_draws, (size_t) nc * sizeof(TGfxNativeDraw));
    }
    if (!nd) { s_stage_refused++; return 0; }
    s_native_draws = nd; s_native_cap = nc;
    return 1;
}
static uint32_t       s_replay_watermark;   /* DL=0 finale: draws already replayed this frame */

/* The second screen (turok_gfx.h). s_stage_screen is what the next staged draw is tagged with;
 * s_replay_screen is what the backend is currently queueing for. Both return to the top at frame end. */
int g_tgfx_stage_screen;
int g_tgfx_stage_covered;
static int s_replay_screen;
static unsigned s_bottom_users;   /* bit per TGFX_BOTTOM_* user that staged for the bottom screen this frame */
static unsigned s_bottom_owner;   /* the users whose picture the bottom panel was last drawn with */
static void turok_native_replay_screen(int screen);   /* 07_stage_replay.inc */
#if !defined(PLATFORM_3DS)
/* The host has no second screen, but it keeps the same retained-picture bookkeeping as the 3DS backend so a
 * caller that redraws the bottom screen on a cadence follows the same control flow on both (the state A/B). */
static int s_host_bottom_drawn, s_host_bottom_keep, s_host_bottom_holds;
#endif

/* Vertex pool for the dynamic staged draws. Owned by the staging list, so it rewinds with it
 * (end-of-frame, after both stereo eyes replay — the same PD failure-catalogue #7 rule). */
static TGfxVtxDyn   *s_dynpool; static int s_dynn, s_dyncap;
