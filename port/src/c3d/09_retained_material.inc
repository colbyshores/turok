/* === 09_retained_material.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Materials retained per native command: the plan pool keyed by material, frame reset, the
 * per-command material stage, tgfx_c3d_apply_native_draw and tgfx_draw_mesh_mvp (the replay path).
 * Not a header; the include order in the host file is load-bearing. */
/* ==================== 3DS-3c: THE MATERIAL, RETAINED PER NATIVE CMD ====================
 *
 * Until now the C3D world draw was unreachable for a second, ordering-independent reason: the plan was
 * applied at the ONLY place tgfx_bind_material is called (record time), while the draw executes at
 * REPLAY time, and gfx_citro3d ALSO replays the frame twice per eye. Applying the plan at record time
 * therefore programs state for whatever the LAST record call was, not for the cmd being replayed — and
 * the vertex/uv uniforms cannot be written at record time at all (replayRange uploads the eye's own
 * transform). So the material travels WITH the cmd: `c3d_native_stage_mat` freezes a plan (the plan
 * depends on live per-draw interpreter state — cycle type, depth, fog — which is only valid now) plus a
 * copy of the TGfxMaterial (so the folded PRIM/ENV constant is the one THIS draw was staged with), and
 * `tgfx_c3d_apply_native_draw` applies both at replay time.
 *
 * ★ WHY A COPY OF THE MATERIAL AND NOT JUST ITS PRIM/ENV: the caller's TGfxMaterial lives on the game
 * thread's stack (tgfx_common.c stages one per draw), so retaining a pointer would be a use-after-scope
 * the moment the frame's staging loop advanced. The struct is ~48 B; the array is reset per frame.
 * ★ WHY THE PLAN IS FROZEN AND NOT REBUILT AT REPLAY: rebuilding needs s_cycle_2cyc / s_dp_* / s_fog_*,
 * which the interpreter publishes per DRAW at the marker; by replay time the next frame's values may
 * already be in them (the second eye replays after the whole record phase). Freeze at record = the same
 * decision the Fast3D arm makes, made once.
 * The per-draw UV quantizer and bias, the reflect-map (TEXGEN) axes, the LIGHT set and the fog uniforms
 * are recorded (`tgfx_native_set_lights`/`set_lookat`) and uploaded with the material at replay time, in
 * the units the PICA program documents (see tgfx_c3d_apply_native_draw). */
/* The per-draw fog factor (plan fog mode 2). A material whose combiner already spends the shade alpha
 * (foliage `texel.a * shade.a`, the shade-alpha blends) cannot carry the fog factor there, so the factor
 * rides the appended fog stage's constant alpha. A TEV constant is per draw, so this reduces the draw's
 * vertices (format `vf`, TGFX3DS_VF_*) to one byte at record time; replay stays a pure playback. The
 * transform is the mono one: the byte is shared by both eyes, whose z/w differ only by the stereo shear.
 * Sampling every k-th vertex bounds the cost at 32 vertices.
 * Out of line: only fog mode 2 draws call it, and c3d_native_stage_mat runs for every draw. */
static __attribute__((noinline)) int c3d_nat_fog_alpha(const void *v, int vf, int n, const float *mp)
{
    C3D_Mtx mvp, mono;
    float sum = 0.0f;
    int i, cnt = 0, step, out;
    if (!v || n <= 0 || !mp) return -1;
    c3d_native_tf_mono(&mono);
    c3d_native_mvp(&mvp, mp, &mono);
    step = (n > 32) ? (n / 32) : 1;
    for (i = 0; i < n; i += step) {
        float x, y, z, cw, cz;
        if (vf == TGFX3DS_VF_MESH) {
            const TGfxVtxN64 *p = &((const TGfxVtxN64 *) v)[i];
            x = (float) p->x; y = (float) p->y; z = (float) p->z;
            if (g_tgfx_skin_rows) {   /* its heavier bone is enough for an average */
                const float (*r)[4] = &g_tgfx_skin_rows[(p->flag & 31) * 3];
                const float px = x, py = y, pz = z;
                x = r[0][0] * px + r[0][1] * py + r[0][2] * pz + r[0][3];
                y = r[1][0] * px + r[1][1] * py + r[1][2] * pz + r[1][3];
                z = r[2][0] * px + r[2][1] * py + r[2][2] * pz + r[2][3];
            }
        } else {
            const TGfxVtxDyn *p = &((const TGfxVtxDyn *) v)[i];
            x = p->x; y = p->y; z = p->z;
        }
        cw = mvp.r[3].x * x + mvp.r[3].y * y + mvp.r[3].z * z + mvp.r[3].w;
        cz = mvp.r[2].x * x + mvp.r[2].y * y + mvp.r[2].z * z + mvp.r[2].w;
        if (cw == 0.0f) continue;
        /* ★ 3DS-6: c3d_native_mvp now yields PICA-range z/w ([-1,0]); c3d_fog_factor is the REFERENCE
         * expression, which indexes fog with the GL/N64-range z/w ([-1,+1], near=-1 far=+1). Convert
         * back so this per-draw reduction scores the same factor the per-vertex Fast3D arm bakes. */
        sum += c3d_fog_factor(2.0f * (cz / cw) + 1.0f) * 255.0f;
        cnt++;
    }
    if (!cnt) return -1;
    out = (int) (sum / (float) cnt + 0.5f);
    if (out < 0) out = 0;
    if (out > 255) out = 255;
    return out;
}

#define MAX_NAT_MATS TGFX3DS_FRAME_DRAWS   /* initial record capacity; grows on demand */
#define MAX_NAT_MATS_HARD 16384  /* growth ceiling: the command queue's own (MAX_DRAW_CMDS) */
/* ★★★ 3DS-6 (iter 156) — THE LIGHT SET IS MODELVIEW-DEPENDENT, SO IT MUST BE FROZEN WITH THE DRAW.
 * `tgfx_native_set_lights` publishes `rsp.current_lights_coeffs`, and those coeffs are NOT the light's
 * stored direction: `calculate_normal_dir` transforms `light->dir` by the CURRENT modelview and
 * normalises (gfx_pc.cpp:1435-1440), recomputed whenever a MODELVIEW matrix lands (:1534,
 * `rsp.lights_changed = 1`). So the object-space light direction a draw must be shaded with belongs to
 * THAT draw's transform, and it is published at the record-time marker.
 * The two arms then differ in WHEN they consume it: the GL arm applies the staged draw inline, inside the
 * `gfx_flush()` that follows the marker (tgfx_common.c:902 <- gfx_pc.cpp marker handler), so it reads the
 * coeffs of its own draw; this backend is record/REPLAY, so `tgfx_c3d_apply_native_draw` runs at the end
 * of the frame (gfx_citro3d.cpp:3139) and every native draw would read the LAST marker's coeffs — i.e. one
 * object's rotation applied to every other object. With `thelight` = ambient 0x38 + white 0xFF directional
 * (dlists.c:24), shade is `56 + 255*max(n.l,0)` clamped, so a wrongly-rotated direction does not perturb a
 * lit part by a few levels: it flips it between the ambient-only 0.22 and 1.0 — a ±200-level step whose
 * SIGN depends on which way that part's normals face. That is the measured shape of the `cc=13`
 * (SHADE-using) outliers (findings/3ds6-the-covering-set-is-refuted-...-§4), and it is why the unlit
 * `cc=12` world is not affected at all. Same argument for the reflect-map axes (TEXGEN), which the marker
 * publishes from the same modelview.
 * Frozen at RECORD like the plan, for the same reason the plan is (see the staging comment). */
typedef struct {
    int   n;              /* s_light_n at record (includes the ambient slot at n-1) */
    float dir[4][3];      /* object-space direction coeffs, already /127 + normalised */
    float col[4][3];      /* 0..255 */
    float amb[3];         /* 0..255 */
    int   lk_valid;       /* the reflect-map axes were live at record */
    float lk[2][3];
} C3dLitSet;
/* ---- the plan pool ----
 * A plan is a pure function of the material key and of the draw state c3d_plan_build reads
 * (C3dPlanKey), so it is built once and kept across frames. No draw looks one up: a mesh remembers the
 * pool slot of its previous draw (C3dMesh.pm), the dynamic transport remembers its own (s_dyn_pm), and
 * a draw whose key equals that slot's key uses the slot as it is. Only a draw whose key changed asks
 * the pool (c3d_plan_intern). Records name slots by index: the pool may move when it grows. */
typedef struct {
    uint16_t combine, render;            /* TGfxMaterialKey */
    uint32_t flags;
    int      fogm;                       /* the fog mode asked of the planner, 0 = none */
    uint8_t  cy2, dt, du, dc;            /* 2-cycle; depth test, write, compare */
    uint8_t  dsp, zm;                    /* depth source prim; z mode */
    uint8_t  fog_rgb[3], pad[3];         /* fog colour, then slope and offset: zero unless fogm */
    int16_t  fmul, foff;
} C3dPlanKey;
_Static_assert(sizeof(C3dPlanKey) == 28, "C3dPlanKey is compared and hashed as 7 words, no padding");
typedef struct { C3dPlanKey key; C3dMatPlan plan; } C3dPlanSlot;
#define C3D_PLAN_MAX  512         /* pool ceiling (power of two); a draw that needs slot 513 is rejected */
_Static_assert(C3D_PLAN_MAX < 0xFFFF, "a pool slot index (+1) fits s_plan_tab, C3dPlanMemo.plan and C3dNatMat.plan_i (uint16_t)");
#define C3D_PLAN_TRIM 256         /* a pool above this is emptied at the frame boundary */
static C3dPlanSlot *s_plans;
static int          s_nplans, s_capplans;
static uint16_t     s_plan_tab[C3D_PLAN_MAX * 2];   /* open addressing over s_plans: slot + 1, 0 = empty */
static uint32_t     s_plan_gen = 1;      /* a memo of another generation is dead */
static C3dPlanMemo  s_dyn_pm;            /* the dynamic transport's previous plan */

static void c3d_plan_pool_reset(void)
{
    s_nplans = 0;
    memset(s_plan_tab, 0, sizeof s_plan_tab);
    s_plan_gen++;
}

/* The fog mode a draw of `m` asks of the planner: the material and the draw's fog bits decide. */
static int c3d_plan_fogm(const TGfxMaterial *m)
{
    return c3d_mat_wants_fog(m) ? 1 : 0;
}

/* c3d_plan_build for a draw of `m` under the state published for it. */
static void c3d_plan_build_now(const TGfxMaterial *m, int fogm, C3dMatPlan *p)
{
    c3d_plan_build(m, g_turok_cc_selectors[m->key.combine], s_cycle_2cyc,
                   s_dp_test, s_dp_write, s_dp_cmp, fogm,
                   s_dp_srcprim, s_dp_zmode, p);
}

/* Find or build the pool slot for `k`. Returns its index, or -1 when the pool is full or the heap
 * refuses. Runs only for a draw whose key differs from its memo's. */
/* #25 diagnostic: why a plan was refused, and the largest pool seen. A refusal at the ceiling and a refusal
 * because the heap would not grow were indistinguishable from a record-table refusal in the log. */
static unsigned s_plan_refused_cap, s_plan_refused_heap, s_plan_peak;
static __attribute__((noinline)) int c3d_plan_intern(const C3dPlanKey *k, const TGfxMaterial *m)
{
    const unsigned mask = C3D_PLAN_MAX * 2 - 1;
    unsigned slot = matreg_finish(matreg_hash_words(MATREG_SEED, k, sizeof *k), 0) & mask;
    C3dPlanSlot *s;
    for (; s_plan_tab[slot]; slot = (slot + 1) & mask)
        if (memcmp(&s_plans[s_plan_tab[slot] - 1].key, k, sizeof *k) == 0) return (int) s_plan_tab[slot] - 1;
    if (s_nplans >= s_capplans) {
        int nc = s_capplans ? s_capplans * 2 : 32;
        C3dPlanSlot *np;
        if (nc > C3D_PLAN_MAX) nc = C3D_PLAN_MAX;
        if (s_nplans >= nc) { s_plan_refused_cap++; return -1; }
        np = (C3dPlanSlot *) realloc(s_plans, (size_t) nc * sizeof *np);
        if (!np) { s_plan_refused_heap++; return -1; }
        s_plans = np; s_capplans = nc;
    }
    s = &s_plans[s_nplans];
    memcpy(&s->key, k, sizeof *k);
    c3d_plan_build_now(m, k->fogm, &s->plan);
    s_plan_tab[slot] = (uint16_t) (s_nplans + 1);
    if ((unsigned) s_nplans + 1u > s_plan_peak) s_plan_peak = (unsigned) s_nplans + 1u;
    return s_nplans++;
}

/* The pool slot holding the plan for a draw of `m` (the canonical material) under the state published
 * for it, or -1. `pm` is the memo of the draw's source. */
static int c3d_plan_get(C3dPlanMemo *pm, const TGfxMaterial *m)
{
    C3dPlanKey k;
    int pi;
    memset(&k, 0, sizeof k);
    k.combine = m->key.combine; k.render = m->key.render; k.flags = m->key.flags;
    k.fogm = c3d_plan_fogm(m);
    k.cy2 = (uint8_t) (s_cycle_2cyc ? 1 : 0);
    k.dt = (uint8_t) (s_dp_test ? 1 : 0); k.du = (uint8_t) (s_dp_write ? 1 : 0);
    k.dc = (uint8_t) (s_dp_cmp ? 1 : 0);
    k.dsp = (uint8_t) (s_dp_srcprim ? 1 : 0); k.zm = (uint8_t) s_dp_zmode;
    if (k.fogm) {
        k.fog_rgb[0] = s_fog_rgba[0]; k.fog_rgb[1] = s_fog_rgba[1]; k.fog_rgb[2] = s_fog_rgba[2];
        k.fmul = (int16_t) s_fog_mul; k.foff = (int16_t) s_fog_off;
    }
    if (pm->gen == s_plan_gen && memcmp(&s_plans[pm->plan].key, &k, sizeof k) == 0) {
        pi = pm->plan;
    } else {
        pi = c3d_plan_intern(&k, m);
        if (pi < 0) return -1;
        pm->gen = s_plan_gen; pm->plan = (uint16_t) pi;
    }
    return pi;
}

/* One record per queued native draw: the pool slot of its plan, its own fog factor, the canonical
 * material and the light set it was staged with. Nothing is keyed or shared: the apply shadows GPU
 * state by value (c3d_mat_apply, c3d_native_upload), so equal records emit the same commands whether
 * or not they are one record. */
typedef struct {
    uint16_t     plan_i;      /* pool slot of the draw's plan */
    int16_t      fog_alpha;   /* the draw's factor for a fog-mode-2 plan (0..255), else -1 */
    TGfxMaterial mat;         /* canonical */
    C3dLitSet    lit;         /* written for a lit or texgen material */
    int16_t      fx_i;        /* the water draw's entry in c3d/12_fx.inc, -1 for every other draw */
    int16_t      fxh_i;       /* the heat-warp draw's entry in c3d/12_fx.inc, -1 for every other draw */
    int16_t      fxg_i;       /* the shell-grass draw's entry in c3d/12_fx.inc, -1 for every other draw */
    int16_t      fxl_i;       /* a flame's lit piece: its entry in c3d/12_fx.inc (seam 9), else -1 */
    int16_t      fxw_i;       /* the water reflection overlay's entry in c3d/12_fx.inc (seam 2b), else -1 */
    int16_t      skin_n;      /* bone rows of a skinned draw (turok_skin.h), 0 = not skinned */
    int          skin_at;     /* ... and where they are (tgfx_skin_rows) */
} C3dNatMat;
/* The graphics effects slice (c3d/12_fx.inc, included after this one). */
static void c3d_fx_frame_reset(void);
static void c3d_fx_water_admit(TGfxMaterial *m);
static int  c3d_fx_water_stage(const C3dMatPlan *p, const C3dLitSet *lit, const TGfxMaterial *m, const void *v, int vf);
static void c3d_fx_water_preapply(int fx_i);
static void c3d_fx_water_apply(int fx_i);
static void c3d_fx_list_begin(void);
static void c3d_fx_u1_foreign(void);
static int  c3d_fx_u1_taken(void);
static int  c3d_fx_heat_stage(const TGfxMaterial *m);
static int  c3d_fx_heat_ready(int fxh_i);
static void c3d_fx_heat_apply(int fxh_i);
static int  c3d_fx_grass_stage(const TGfxMaterial *m);
static void c3d_fx_grass_apply(int fxg_i);
static int  c3d_fx_wrefl_stage(const TGfxMaterial *m);
static int  c3d_fx_light_stage(void);
static int  c3d_fx_light_ready(int fxl_i);
static void c3d_fx_light_apply(int fxl_i);
static void c3d_fx_stencil_off(void);
static int  s_fx_sten;       /* what the stencil test was left on by a flame's light, a shadow or the grass, 0 = it is off (12_fx.inc) */
static int  c3d_fx_wrefl_ready(int fxw_i);
static void c3d_fx_wrefl_apply(int fxw_i, const C3D_Mtx *tf);
#define C3D_NM_PLAN(e) (&s_plans[(e)->plan_i].plan)
/* The table grows geometrically to MAX_NAT_MATS_HARD; beyond that draws are rejected and counted
 * (s_nat_mat_rejects), never silently dropped. */
static C3dNatMat *s_nat_mats;
static int       s_nat_mat_count;
static int       s_nat_mat_cap;
static unsigned  s_nat_mat_rejects;
/* Per-frame ordinal of the staged draw (1-based) and the cap on the "NO PLAN" boot-log line; both
 * are cleared at the frame boundary so a debug line names this frame's draws. */
static int       s_frame_draw;
static int       s_noplan_log;
/* The near-plane leg (see tgfx_draw_mesh_mvp): draws dropped / counted, cleared per frame. */
static int       s_near_skip, s_near_strad;

/* The port's RENDER frame index (port/src/turok_gfx.c) — the index `turok.cfg capture_frame` and the
 * PC `TUROK_CAPTURE_FRAME` are both keyed to, so a per-frame instrument can name the captured frame. */
extern int turokGfxRenderFrame(void);

/* Called by gfx_citro3d.cpp beside `sNatDrawCount = 0`: the material records are per frame. */
/* Frame-scoped texture owner: staged draws adopt their textures under this token so a texture named by
 * a queued draw keeps a reference while its cmds can still run. The owner flush (tgfx_native_end_frame)
 * runs after C3D_FrameEnd, while the GPU executes this frame. The token is released by this reset, after
 * the next C3D_FrameBegin(SYNCDRAW) has waited for that frame, and the release is only QUEUED; the refs
 * drop at the following owner flush, after that frame's staged draws have re-adopted what they still
 * use. tgfx_tex_release defers an image held in the current generation (c3d_tex_free_image). */
static const char s_frame_tex_owner_token;
#define C3D_FRAME_TEX_OWNER ((const void *) &s_frame_tex_owner_token)
/* Advanced each time the frame owner is released. The ledger keeps one record per (owner, handle), so
 * once the frame owner holds a texture every further adopt until that release finds the record and
 * changes nothing: a texture stamped with the current value needs no ledger call. A texture slot is
 * zeroed when it is created, and 0 is never the current value. */
static uint32_t s_tex_hold = 1;

/* A queued draw names texture `h`: keep it resident and alive until the frame's cmds have executed.
 * Only a handle naming a live backend slot is held. */
static void c3d_tex_hold(TGfxTex h)
{
    int ti = (int) h - 1;
    C3dTex *t;
    if (ti < 0 || ti >= s_ntex || !s_textures[ti].used) return;
    t = &s_textures[ti];
    tgfx_resid_use(TGFX_RK_TEX, ti, s_texpool_frame);   /* a texture a queued draw names is never evicted */
    if (t->held != s_tex_hold) {
        t->held = s_tex_hold;
        if (tgfx_owner_adopt_as(C3D_FRAME_TEX_OWNER, TGFX_RES_TEX, (uint32_t) h)) t->refs++;
    }
}

void tgfx_c3d_native_frame_reset(void)
{
    HWI_COUNT(mats, s_nat_mat_count);       /* read before the clear below */
    HWI_COUNT(behind, s_near_skip);
    tgfx_owner_release(C3D_FRAME_TEX_OWNER);
    s_tex_hold++;
    c3d_texpool_frame();
    c3d_ret_reclaim();
    /* A draw refused by the record table or the plan pool (ceiling or heap) is
     * counted in s_nat_mat_rejects and otherwise leaves only a capped NO PLAN line.
     * Report every change in the rejection total at the frame boundary (the
     * boot log itself is debug-gated, so play builds stay silent). */
    { static unsigned s_rej_reported, s_plan_reported_pk, s_plan_reported_rf;
      if (s_nat_mat_rejects != s_rej_reported) {
          char lb[160];
          snprintf(lb, sizeof lb, "[tgfx3ds] natmat rejects=%u cap=%d live=%d",
                   s_nat_mat_rejects, s_nat_mat_cap, s_nat_mat_count);
          plat3dsBootLog(lb);
          s_rej_reported = s_nat_mat_rejects;
      }
      /* #25: report a new pool peak (in steps of 64) or any plan refusal; silent otherwise */
      if ((s_plan_peak >= s_plan_reported_pk + 64u) || (s_plan_refused_cap + s_plan_refused_heap) != s_plan_reported_rf) {
          char lb[160];
          snprintf(lb, sizeof lb, "[tgfx3ds] plans peak=%u refusedCap=%u refusedHeap=%u (ceiling %d)",
                   s_plan_peak, s_plan_refused_cap, s_plan_refused_heap, C3D_PLAN_MAX);
          plat3dsBootLog(lb);
          s_plan_reported_pk = s_plan_peak; s_plan_reported_rf = s_plan_refused_cap + s_plan_refused_heap;
      } }
    s_nat_mat_count = 0;
    if (!++s_str_gen) s_str_gen = 1;
    s_upl_skin_at = -1;      /* the bone pool starts over: the same place holds another pose (mono has no list begin) */
    c3d_fx_frame_reset();
    /* No record names a pool slot here, so this is where the pool may be emptied when it has
     * outgrown C3D_PLAN_TRIM (fog fades mint keys every frame). */
    if (s_nplans > C3D_PLAN_TRIM) c3d_plan_pool_reset();
    s_near_skip = 0; s_near_strad = 0;
    s_frame_draw = 0; s_noplan_log = 0;
}

/* Grow the record table. Records are addressed by index, so a move is safe at any point of the frame.
 * Returns 0 (and counts the rejection) at the ceiling or when the heap refuses. */
static int c3d_nat_mats_grow(void)
{
    int nc = s_nat_mat_cap ? s_nat_mat_cap * 2 : MAX_NAT_MATS;
    C3dNatMat *nm;
    if (nc > MAX_NAT_MATS_HARD) nc = MAX_NAT_MATS_HARD;
    if (s_nat_mat_count >= nc) { s_nat_mat_rejects++; return 0; }
    nm = (C3dNatMat *) realloc(s_nat_mats, (size_t) nc * sizeof(C3dNatMat));
    if (!nm && nc > s_nat_mat_count + 128)      /* no room for twice as many: the frame's last draws are its enemies */
        nm = (C3dNatMat *) realloc(s_nat_mats, (size_t) (nc = s_nat_mat_count + 128) * sizeof(C3dNatMat));
    if (!nm) { s_nat_mat_rejects++; return 0; }
    s_nat_mats = nm; s_nat_mat_cap = nc;
    { static int s_growlog; if (s_growlog++ < 8) { char lb[128];
        snprintf(lb, sizeof lb, "[tgfx3ds] natmat records grew to %d entries", nc);
        plat3dsBootLog(lb); } }
    return 1;
}

/* Build the material record of a queued native draw. Returns its 1-based index (0 = not stageable),
 * which is what the queued cmd carries. `v`/`n`/`mp` are the draw's vertices (format `vf`,
 * TGFX3DS_VF_*) and matrix: the per-draw fog factor is a function of them. */
static int c3d_native_stage_mat(C3dPlanMemo *pm, const TGfxMaterial *m, const void *v, int vf, int n,
                                const float *mp)
{
    C3dNatMat *e;
    const C3dMatPlan *p;
    int i, pi;
    if (!m || m->key.combine >= TGFX_CC_COUNT) return 0;
    if (s_nat_mat_count >= s_nat_mat_cap && !c3d_nat_mats_grow()) return 0;
    e = &s_nat_mats[s_nat_mat_count];
    /* The canonical material: fields are copied one by one into a zeroed record. Producers build
     * TGfxMaterial on the stack and may leave tex1 and the padding after prim_lod unset; tex1 survives
     * only when TGFX_MF_TEX1 says the combiner samples TEXEL1, so stack residue never becomes an
     * owner-ledger handle or a unit-1 binding. */
    memset(&e->mat, 0, sizeof e->mat);
    e->mat.key = m->key;
    e->mat.tex = m->tex;
    e->mat.tex1 = (m->key.flags & TGFX_MF_TEX1) ? m->tex1 : TGFX_NULL;
    memcpy(e->mat.prim, m->prim, sizeof e->mat.prim);
    memcpy(e->mat.env, m->env, sizeof e->mat.env);
    e->mat.prim_lod = m->prim_lod;
    e->mat.tex_scale_s = m->tex_scale_s;
    e->mat.tex_scale_t = m->tex_scale_t;
    e->mat.tex_q_s = m->tex_q_s;
    e->mat.tex_q_t = m->tex_q_t;
    if (e->mat.key.flags & TGFX_MF_WATER) c3d_fx_water_admit(&e->mat);
    m = &e->mat;
    pi = c3d_plan_get(pm, m);
    if (pi < 0) { s_nat_mat_rejects++; return 0; }
    e->plan_i = (uint16_t) pi;
    p = &s_plans[pi].plan;
    /* The per-draw fog factor, only for the plan that needs it (fog mode 2). */
    e->fog_alpha = -1;
    if (p->fog == 2) e->fog_alpha = (int16_t) c3d_nat_fog_alpha(v, vf, n, mp);
    e->skin_at = g_tgfx_skin_at;
    e->skin_n = (int16_t) (g_tgfx_skin_rows ? g_tgfx_skin_nrows : 0);
    /* The light set and the reflect-map axes published for this draw: they depend on its modelview,
     * so they are frozen here (see C3dLitSet). The apply reads them only under these two flags. */
    if (m->key.flags & (TGFX_MF_LIGHTING | TGFX_MF_TEXGEN)) {
        e->lit.n = s_light_n;
        e->lit.amb[0] = s_lit_amb[0]; e->lit.amb[1] = s_lit_amb[1]; e->lit.amb[2] = s_lit_amb[2];
        for (i = 0; i < 4; i++) {
            e->lit.dir[i][0] = s_lit_coeff[i][0]; e->lit.dir[i][1] = s_lit_coeff[i][1];
            e->lit.dir[i][2] = s_lit_coeff[i][2];
            e->lit.col[i][0] = s_lit_col[i][0];   e->lit.col[i][1] = s_lit_col[i][1];
            e->lit.col[i][2] = s_lit_col[i][2];
        }
        e->lit.lk_valid = s_lookat_valid;
        memcpy(e->lit.lk, s_lookat, sizeof e->lit.lk);
    }
    e->fx_i = (m->key.flags & TGFX_MF_WATER) ? (int16_t) c3d_fx_water_stage(p, &e->lit, m, v, vf) : (int16_t) -1;
    e->fxh_i = -1;
    if (m->key.flags & TGFX_MF_HEAT) {   /* a heat draw without its parameters is not drawn at all */
        e->fxh_i = (int16_t) c3d_fx_heat_stage(m);
        if (e->fxh_i < 0) { s_nat_mat_rejects++; return 0; }
    }
    e->fxg_i = -1;
    if (m->key.flags & TGFX_MF_GRASS) {   /* a grass draw without its shells is not drawn at all */
        e->fxg_i = (int16_t) c3d_fx_grass_stage(m);
        if (e->fxg_i < 0) { s_nat_mat_rejects++; return 0; }
    }
    e->fxl_i = -1;
    if (m->key.flags & TGFX_MF_GLOWLIGHT) {
        e->fxl_i = (int16_t) c3d_fx_light_stage();
        if (e->fxl_i < 0) { s_nat_mat_rejects++; return 0; }
    }
    e->fxw_i = -1;
    if (m->key.flags & TGFX_MF_WREFL) {  /* nor a water reflection overlay without its own */
        e->fxw_i = (int16_t) c3d_fx_wrefl_stage(m);
        if (e->fxw_i < 0) { s_nat_mat_rejects++; return 0; }
    }
    s_nat_mat_count++;
    /* Hold this draw's textures until the queued cmds have executed (see C3D_FRAME_TEX_OWNER): a
     * texture whose creating owner is evicted between staging and execution would otherwise be freed
     * and the draw would sample nothing. */
    if (m->tex > TGFX_NULL) c3d_tex_hold(m->tex);
    if ((m->key.flags & TGFX_MF_TEX1) && m->tex1 > TGFX_NULL) c3d_tex_hold(m->tex1);
    return s_nat_mat_count;
}

/* Apply a retained material and upload this draw's vertex uniforms. Called by replayRange at REPLAY
 * time with the frame's render target bound and this cmd's viewport already set.
 * `tfm` is the eye transform of the pass being replayed (3DS-5a). */
/* ★ 3DS-7c — "this replayed draw is 2-D". Set by the replay (gfx_citro3d.cpp) immediately before
 * `tgfx_c3d_apply_native_draw` for a cmd carrying TGFX3DS_NATF_2D, cleared right after. It exists
 * instead of a fourth parameter because the ONE thing it changes inside the material apply is the
 * half-texel centre bias lane, and threading a flag through the signature for a single
 * `bs = bt = 0` would make every caller state a 2-D-ness it may not have. Reset to 0 at the end
 * of every apply, so a later 3-D draw can never inherit it. */
static int s_nd2d;
void tgfx_c3d_native_draw_2d(int on) { s_nd2d = on ? 1 : 0; }

/* The transform the next draws are applied with has z' -> a z' + b w folded in (gfx_citro3d.cpp, the weapon and its shots
 * in the deep 3D). It is there for the eyes' shift alone, so the fog's terms and the depth map take it back out. */
static int   s_sq;
static float s_sq_a = 1.0f, s_sq_b;
void tgfx_c3d_native_squeeze(int on, float a, float b) { s_sq = on; s_sq_a = a; s_sq_b = b; }

/* Per-draw texture-bind dedup (the Forsaken draw-dedupe pattern, 0b5f1726 there):
 * consecutive native draws that bind the same unit-0 texture with the same
 * wrap/filter/LOD re-assert nothing - the GPU holds the binding, and the wrap/
 * filter values live on the shared texture object, which only the bind site in
 * tgfx_c3d_apply_native_draw writes. The replay drops this shadow wherever a
 * non-native draw may have bound unit 0 (tgfx_c3d_texbind_invalidate, called
 * from gfx_citro3d's replay at pass start and after every Fast3D draw).
 * Measured on the appliance temple scene: staging 358 -> 258 ms (same frame
 * #94 A/B); the saving is the skipped TexBind command traffic plus the
 * unconditional TexSetWrap/TexSetFilter writes this replaces. */
static const void *s_bind0_tex;
static int s_bind0_ws, s_bind0_wt, s_bind0_f;
static const void *s_bind1_tex;   /* unit 1, when this file bound it and no effect has since (s_fx_u1 is then NULL) */
static int s_bind1_sig;           /* ... with this wrap and filter */
void tgfx_c3d_texbind_invalidate(void) { s_bind0_tex = NULL; s_bind1_tex = NULL; }

/* Explicit vertex-program ownership, shared by this backend and the replay in
 * gfx_citro3d.cpp. Until now every native apply called C3D_BindProgram
 * unconditionally. Citro3D avoids the shader-code reconfigure for a same-program
 * bind, but still reloads embedded float constants and re-dirties bool uniforms:
 * host measurement with the assembled shaders put a redundant bind at 98 -> 42
 * words, a 224-byte saving per repeated native draw per eye. The replay already
 * keeps the native program selected across consecutive draws; this owner makes
 * the native side obey the same rule. Compatibility selections made by the
 * replay must call the note function so the next native draw re-selects once. */
static int s_prog_native;
void tgfx_c3d_program_bind_native(void)
{
    if (!s_prog_native) {
        C3D_BindProgram(&s_nat_prog);
        s_prog_native = 1;
    }
}
void tgfx_c3d_program_note_compat(void) { s_prog_native = 0; }
int tgfx_c3d_program_is_native(void) { return s_prog_native; }

/* Make the next native draws re-send everything they read: material state, every uniform block and
 * the program. The stereo replay records the left eye's command list once and submits it again for
 * the right eye, so that list must not depend on GPU state written before it. The caller selects the
 * compatibility program next, which leaves a program switch pending whichever program draws first.
 * Returns 0 when the native program is not ready. */
int tgfx_c3d_native_list_begin(void)
{
    if (!s_nat_ready) return 0;
    tgfx_mat_invalidate();
    s_upl_valid = 0;
    s_upl_skin_at = -1;   /* a new list, and a new frame's pool */
    c3d_fx_list_begin();
    C3D_BindProgram(&s_nat_prog);
    s_prog_native = 1;
    return 1;
}

int tgfx_c3d_apply_native_draw(int matIdx, const float *mp, const void *tfm)
{
    C3D_Mtx mono;
    float uvx[3][4], tgv[2][4], lights[9][4];
    const C3dNatMat *nm;
    const C3dMatPlan *pl;
    const void *gtex = NULL;
    float us = 1.0f, vs = 1.0f, bs = 0.0f, bt = 0.0f;
    float qs, qt, ss, st, fm, fo;
    int uv_quant = 0, texgen_en = 0, light_en = 0, fog_en = 0, ti;
    if (!s_nat_ready || !mp) return 0;
    if (matIdx <= 0 || matIdx > s_nat_mat_count) return 0;
    nm = &s_nat_mats[matIdx - 1];
    pl = C3D_NM_PLAN(nm);
    fm = pl->fog_mul; fo = pl->fog_off;
    /* Explicit required-texture policy: a material that names a texture but has
     * no GPU image (permanent rejection, transient OOM, not yet hydrated) must
     * not be drawn against whatever texture happens to remain bound on unit 0.
     * Return 0 before touching GPU state and let the replay skip the draw -
     * the same missing-texture = no-show rule the Fast3D arm states. */
    if (nm->mat.tex > TGFX_NULL) {
        const void *needtex = NULL; float nus = 1.0f, nvs = 1.0f;
        if (!tgfx_c3d_tex_gpu(nm->mat.tex, &needtex, &nus, &nvs) || !needtex) {
            s_nd2d = 0;
            s_texpool_untex++;
            return 0;
        }
    }
    if (!c3d_fx_heat_ready(nm->fxh_i)) { s_nd2d = 0; return 0; }   /* this eye took no scene copy */
    if (!c3d_fx_wrefl_ready(nm->fxw_i) || !c3d_fx_light_ready(nm->fxl_i)) { s_nd2d = 0; return 0; }
    if (!tfm) { c3d_native_tf_mono(&mono); tfm = &mono; }
    /* TEV + blend/depth/cull/alpha from the material's own plan (3DS-2), with the folded constant. */
    c3d_fx_water_preapply(nm->fx_i);
    const float zoff = c3d_depth_offset(pl, mp);
    c3d_mat_apply(pl, &nm->mat, nm->fog_alpha, zoff);
    if (s_sq) {
        C3D_DepthMap(true, TGFX3DS_DEPTH_SCALE / s_sq_a, zoff - TGFX3DS_DEPTH_SCALE * s_sq_b / s_sq_a);
        tgfx_mat_invalidate_depth();
    }
    ti = (int) nm->mat.tex - 1;
    if (nm->mat.tex > TGFX_NULL) tgfx_c3d_tex_gpu(nm->mat.tex, &gtex, &us, &vs);
    if (gtex) {
        /* Bind dedup: same texture + wrap + filter as the previous native draw means the
         * GPU already holds this binding and the shared texture object already carries these
         * params (only this site writes them) - skip the re-assert and the TexBind entirely. */
        GPU_TEXTURE_FILTER_PARAM fbind = (nm->mat.key.flags & TGFX_MF_TEX_POINT)
                                     ? (GPU_TEXTURE_FILTER_PARAM) GPU_NEAREST
                                     : (GPU_TEXTURE_FILTER_PARAM) GPU_LINEAR;
        int bind_stale = (gtex != s_bind0_tex || pl->wrap_s != s_bind0_ws
                          || pl->wrap_t != s_bind0_wt || (int) fbind != s_bind0_f);
        if (bind_stale) {
        /* ★ 3DS-6 (iter 130) — re-assert THIS draw's wrap BEFORE the bind, because the parameter lives on
         * the shared (content-hash keyed) texture object and the previous draw may have left its own
         * there. Unconditional rather than deduped, exactly like the Fast3D arm's replay re-assert
         * (gfx_citro3d.cpp:2775): the shadow would have to be keyed by (texture, wrapS, wrapT) and the
         * mutation is a couple of ALU ops on a word, so a shadow here buys nothing and can go stale. */
        C3D_TexSetWrap((C3D_Tex *) gtex, (GPU_TEXTURE_WRAP_PARAM) pl->wrap_s,
                                        (GPU_TEXTURE_WRAP_PARAM) pl->wrap_t);
        /* ★ 3DS-6 (iter 181) — THE PER-DRAW SAMPLER FILTER (`nativepoint 1`). Same site and same reason
         * as the wrap pair directly above: the filter is a property of the
         * shared `C3D_Tex`, so the material's `TGFX_MF_TEX_POINT` cannot live at create time — whichever
         * draw wrote it last would own it. The reference resolves the bit per draw from `other_mode_h`
         * and re-applies it before its own bind (gfx_citro3d.cpp:1809-1814).
         * ★ ARMED ⇒ ASSERTED FOR BOTH STATES: skipping the LINEAR case would leave a point draw's
         * GPU_NEAREST on the texture for the next linear draw — the same shared-object trap the wrap
         * comment names.
         * ★ The flag-driven assert is now UNCONDITIONAL (it was gated on the `nativepoint` cfg
         * lever): both reference arms resolve this bit per draw with no off switch — GL from the
         * material flag at bind (tgfx_gl.c, `TGFX_MF_TEX_POINT` => NEAREST), the GBI Citro3D arm
         * from `other_mode_h` before its bind (gfx_citro3d.cpp:2700) — so a native build that
         * sampled a point material LINEARLY by default could never match either on the HUD/font
         * draws that carry the flag. The lever global is left in config for the boot-log record;
         * it no longer gates the assert. */
        {
            GPU_TEXTURE_FILTER_PARAM f = (nm->mat.key.flags & TGFX_MF_TEX_POINT)
                                         ? (GPU_TEXTURE_FILTER_PARAM) GPU_NEAREST
                                         : (GPU_TEXTURE_FILTER_PARAM) GPU_LINEAR;
            C3D_TexSetFilter((C3D_Tex *) gtex, f, f);
        }
        C3D_TexBind(0, (C3D_Tex *) gtex);
        s_bind0_tex = gtex; s_bind0_ws = pl->wrap_s; s_bind0_wt = pl->wrap_t;
        s_bind0_f = (int) fbind;
        }
    }
    /* ★ 3DS-7c — UNIT 1, the second TILE. Until now this backend bound unit 0 only, so a material that
     * named `TEXEL1` had to be mapped onto unit 0 (see the `c3d_plan_stage` note at :1349) — correct for
     * the world, whose `G_CC_TRILERP` names a tile it does not have, and WRONG for the one seam that
     * genuinely uses two tiles: the HUD's two-unit glyph combiner (`G_CC_MULTIBIT_ALPHA`, staged by
     * onscrn.c as `TGFX_CC_MULTIBIT_ALPHA_PASS2` + `TGFX_MF_TEX1`). S10 becomes native on this backend in
     * this change, so the bind lands with it — the vertex stage already writes `outtc1` (same uv, exactly
     * as the RDP drives both tiles from one s/t) and `c3d_plan_stage` already resolves a `C3D_S_TEX1`
     * selector to `GPU_TEXTURE1`, so the missing half was this one register write. The per-draw wrap
     * re-assert is unconditional for the same reason as unit 0's: the parameters live on a texture object
     * shared by content hash. A material without `TEX1` leaves unit 1 alone — its plan never reads
     * `GPU_TEXTURE1`, so a stale binding there cannot substitute a texture. */
    if ((nm->mat.key.flags & TGFX_MF_TEX1) && nm->mat.tex1 > TGFX_NULL) {
        const void *gtex1 = NULL;
        float us1 = 1.0f, vs1 = 1.0f;
        tgfx_c3d_tex_gpu(nm->mat.tex1, &gtex1, &us1, &vs1);
        const int sig1 = pl->wrap_s | (pl->wrap_t << 4) | ((nm->mat.key.flags & TGFX_MF_TEX_POINT) ? 0x100 : 0);
        if (gtex1 && (gtex1 != s_bind1_tex || sig1 != s_bind1_sig || c3d_fx_u1_taken())) {
            C3D_TexSetWrap((C3D_Tex *) gtex1, (GPU_TEXTURE_WRAP_PARAM) pl->wrap_s,
                                        (GPU_TEXTURE_WRAP_PARAM) pl->wrap_t);
            /* Same per-draw point/linear assert as unit 0 (the GBI arm asserts filt1 too). */
            {
                GPU_TEXTURE_FILTER_PARAM f = (nm->mat.key.flags & TGFX_MF_TEX_POINT)
                                             ? (GPU_TEXTURE_FILTER_PARAM) GPU_NEAREST
                                             : (GPU_TEXTURE_FILTER_PARAM) GPU_LINEAR;
                C3D_TexSetFilter((C3D_Tex *) gtex1, f, f);
            }
            C3D_TexBind(1, (C3D_Tex *) gtex1);
            c3d_fx_u1_foreign();
            s_bind1_tex = gtex1; s_bind1_sig = sig1;
        }
    }
    if (s_fx_sten && nm->fxl_i < 0 && nm->fxg_i < 0) c3d_fx_stencil_off();
    if (nm->fxl_i >= 0) c3d_fx_light_apply(nm->fxl_i);
    else if (nm->fxg_i >= 0) c3d_fx_grass_apply(nm->fxg_i);
    else if (nm->fxh_i >= 0) c3d_fx_heat_apply(nm->fxh_i);
    else if (nm->fxw_i >= 0) c3d_fx_wrefl_apply(nm->fxw_i, (const C3D_Mtx *) tfm);
    else c3d_fx_water_apply(nm->fx_i);
    memset(uvx, 0, sizeof uvx); memset(tgv, 0, sizeof tgv); memset(lights, 0, sizeof lights);
    /* ---- 3DS-3d: the UV path, transcribed from tgfx_gl.c:1362-1395 so the two arms are ONE function ----
     * scale  = the material's u_texScale (multU/multV folded with the tile SHIFT) x the padded-dimension
     *          correction (us/vs = w/pw, h/ph), exactly as the 3DS-4 probe does it;
     * bias   = the half-TEXEL centre offset the interpreter adds before dividing by the texture size
     *          (gfx_pc.cpp:2072-2079). In padded-normalised texture space 0.5/w x (w/pw) == 0.5/pw, so the
     *          bias lane is 0.5/pw directly and needs no second correction.
     * quant  = Fast3D's integer-texel truncation: floor(s * q) * (tex_scale/q). q == 0 on either axis
     *          means "no quantizer" (the GL arm requires BOTH, so this arm must too). */
    uvx[0][0] = nm->mat.tex_scale_s * us;
    uvx[0][1] = nm->mat.tex_scale_t * vs;
    if (gtex && ti >= 0 && ti < s_ntex) {
        if (s_textures[ti].bw > 0) bs = 0.5f / (float) s_textures[ti].bw;
        if (s_textures[ti].bh > 0) bt = 0.5f / (float) s_textures[ti].bh;
    }
    /* ★ 3DS-7c — the 2-D (texrect twin) convention: NO half-texel centre bias. The interpreter builds a
     * texrect's four verts straight from the U10.2 coordinates and samples the texel corner
     * (gfx_pc.cpp gfx_dp_texture_rectangle; the GL arm zeroes its uvBias for the same draw class at
     * tgfx_gl.c:2785). A 3-D draw keeps the bias — its texcoords are continuous and the half-texel
     * centre is what the reference's `+0.5f` corner->centre correction produces there. */
    if (s_nd2d) { bs = 0.0f; bt = 0.0f; }
    uvx[0][2] = bs;
    uvx[0][3] = bt;
    qs = nm->mat.tex_q_s; qt = nm->mat.tex_q_t;
    if (qs != 0.0f && qt != 0.0f) {
        uv_quant = 1;
        ss = (nm->mat.tex_scale_s / qs) * us;      /* == 1/(32*width) in image space, then padded */
        st = (nm->mat.tex_scale_t / qt) * vs;
        uvx[1][0] = qs; uvx[1][1] = qt;
        uvx[1][2] = ss; uvx[1][3] = st;
    }
    /* ---- TEXGEN: the interpreter's live lookat axes + the material's reflect-map affine ----
     * GL: `(dot(n,axis)/127 + 1) * 0.25 * texScale * 65536 + bias`, and the 65536 is load-bearing (the
     * reflect path has no `>>16` in the interpreter — tgfx_gl.c:349-368). The PICA shader takes Ks/Kt and
     * the intercept as uvx[2].xyz/w, so K already carries the 0.25/65536/scale product and the padded
     * correction, and the intercept is the same half-texel bias as the ordinary path. */
    if ((nm->mat.key.flags & TGFX_MF_TEXGEN) && nm->lit.lk_valid) {
        texgen_en = 1;
        uvx[2][0] = 0.25f * nm->mat.tex_scale_s * 65536.0f * us;
        uvx[2][1] = 0.25f * nm->mat.tex_scale_t * 65536.0f * vs;
        uvx[2][2] = bs;
        uvx[2][3] = bt;
        tgv[0][0] = nm->lit.lk[0][0]; tgv[0][1] = nm->lit.lk[0][1]; tgv[0][2] = nm->lit.lk[0][2];
        tgv[1][0] = nm->lit.lk[1][0]; tgv[1][1] = nm->lit.lk[1][1]; tgv[1][2] = nm->lit.lk[1][2];
    }
    /* ---- LIGHTS: ambient (index 0), then 4 direction/colour pairs, in the shader's 0..255 units ----
     * ★★★ 3DS-6 (iter 156): read from the draw's FROZEN set (`nm->lit`), never the live globals — those
     * hold the last marker's modelview-transformed directions by replay time (see C3dLitSet). */
    if ((nm->mat.key.flags & TGFX_MF_LIGHTING) && nm->lit.n > 1) {
        int i, ndir = nm->lit.n - 1;
        if (ndir > 4) ndir = 4;              /* the program has registers for 4 lights */
        /* 2 = lights 1..3 are present and the program runs them; absent ones stay zero below and
         * would add exactly 0, so with one light the program skips them. */
        light_en = (ndir > 1) ? 2 : 1;
        if (nm->mat.key.flags & TGFX_MF_LITBAKED) light_en |= 4;
        lights[0][0] = nm->lit.amb[0]; lights[0][1] = nm->lit.amb[1]; lights[0][2] = nm->lit.amb[2];
        for (i = 0; i < ndir; i++) {
            lights[1 + i][0] = nm->lit.dir[i][0];
            lights[1 + i][1] = nm->lit.dir[i][1];
            lights[1 + i][2] = nm->lit.dir[i][2];
            lights[5 + i][0] = nm->lit.col[i][0];
            lights[5 + i][1] = nm->lit.col[i][1];
            lights[5 + i][2] = nm->lit.col[i][2];
        }
    }
    /* ---- FOG: the factor the plan chose, with the fm/fo + colour FROZEN with the plan ----
     * mode 1 -> the shader writes the factor into the shade alpha (PRIMARY.a), so fog_en = 1;
     * mode 2 -> the factor is the stage constant's alpha (see c3d_nat_fog_alpha), so the shader must leave
     *           the vertex's own alpha alone (fog_en = 0) or the TEV would read a per-vertex factor from a
     *           channel that material is using for coverage. */
    if (pl->fog == 1) fog_en = 1;
    if (s_sq) {   /* 2 fm z' + (fm + fo) w, written on a z' + b w */
        fm = pl->fog_mul / s_sq_a;
        fo = pl->fog_mul + pl->fog_off - 2.0f * fm * s_sq_b - fm;
    }
    c3d_native_mvp(c3d_unif_mvp(), mp, (const C3D_Mtx *) tfm);
    tgfx_c3d_program_bind_native();
    c3d_native_upload((const float (*)[4]) uvx, (const float (*)[4]) tgv,
                      (const float (*)[4]) lights, fm, fo,
                      uv_quant, texgen_en, light_en, fog_en, !s_nd2d);
    c3d_skin_upload(nm->skin_at, nm->skin_n);
    s_nd2d = 0;   /* 3DS-7c: the flag is per DRAW — never let the next replayed draw inherit it */
    return 1;
}

/* The de-index scratch of a mesh draw that has no resident span: the queue copies from it into the
 * streaming buffer. */
static TGfxVtxN64 *s_exp;
static int    s_exp_cap;
static int    s_exp_bad;

void tgfx_draw_mesh_mvp(TGfxMesh m, const TGfxMaterial *mat, const float *mp)
{
    int idx = (int)m - 1, mi, ni;
    int didx;
    const C3dMesh *me;
    if (!mp || !s_nat_ready) return;
    didx = ++s_frame_draw;   /* iter 157: this draw's ordinal within the frame (0 resets it) */
    if (idx < 0 || idx >= s_nmesh || !s_meshes[idx].used) {
        /* TEMP 3DS-6 diagnostic: a staged draw whose handle is no longer live is exactly the
         * "marker replaced the display list, then nothing drew" failure. Log a few, with the
         * slot state, so the reason is observed instead of inferred. */
        static int s_bad;
        extern int g_cfg_debug;
        if (g_cfg_debug && s_bad < 8) {
            char line[160];
            snprintf(line, sizeof line,
                     "[tgfx3ds] native draw INVALID mesh=%d idx=%d nmesh=%d used=%d",
                     (int)m, idx, s_nmesh,
                     (idx >= 0 && idx < s_nmesh) ? s_meshes[idx].used : -1);
            plat3dsBootLog(line);
            s_bad++;
        }
        return;
    }
    me = &s_meshes[idx];
    ni = me->ni;
    if (ni <= 0 || !me->idx || !me->verts) return;
    /* ★ 3DS-6 (iter 137) — THE NEAR-PLANE LEG THE OTHER NATIVE ARM ALREADY CONSUMES.
     * tgfx_gl's native draw classifies the mesh against the interpreter's eye plane and DROPS
     * `TGFX_NEAR_BEHIND` outright (tgfx_gl.c:2479-2483); this backend stored the same per-mesh AABB
     * "for the near-plane straddle test" (C3dMesh.mn/mx) and never called it, so a section wholly
     * behind the eye was expanded and submitted every frame. The measured size of that class is not
     * a corner case: `findings/pd-revision-3-native-near-clip.md` §census has warp 6000 at
     * **35/126 draws fully behind** (and 12/126 straddling), warp 2000 at 0 behind / 1 straddle.
     *
     * BEHIND is EXACT, not conservative: every one of the 8 AABB corners fails z + w*(1+GB) >= 0, and
     * the predicate is linear over the convex hull, so every triangle inside it is entirely outside
     * the near plane and cannot produce a visible fragment. Dropping it is therefore a pure draw cut,
     * and it is the same predicate (tgfx_mesh_near_state -> tgfx_clip_near_tri, tgfx_common.c) the GL
     * arm takes — one implementation, two consumers.
     *
     * STRADDLE is only COUNTED here. Cutting those triangles on the CPU needs clip-space vertices
     * with interpolated uv/colour (the GL arm's ClipVtx path), which is a different attribute layout
     * from this program's object-space s16 + per-draw mvp, so that leg stays handed over rather than
     * half-implemented; the count makes "this scene has straddlers" a logged fact for the next reader.
     * No behaviour changes on the shipped configuration unless a mesh really is wholly behind. */
    extern int g_tgfx_near_tested;
    switch ((g_tgfx_near_tested || g_tgfx_skin_rows) ? TGFX_NEAR_IN : tgfx_mesh_near_state(m, mp)) {
        case TGFX_NEAR_BEHIND:   s_near_skip++; return;
        case TGFX_NEAR_STRADDLE: s_near_strad++; break;
        default: break;
    }
    /* The expansion is a pure function of the mesh (object-space raw values; the vertex shader does
     * transform/lighting/fog per draw), so a static mesh keeps it resident in the linear heap and is
     * drawn from there. Invalidation happens at the only points the source can change:
     * tgfx_mesh_update_verts (morph destinations rewrite the retained verts through that API),
     * tgfx_mesh_release, and slot reuse (create memsets the record). A mesh without a resident span
     * is expanded into the shared scratch below, which produces the same bytes for this draw. */
    const TGfxVtxN64 *exp = me->exp;
    if (!exp && !me->noretain) {
        C3dMesh *mw = (C3dMesh *) me;
        TGfxVtxN64 *ne = c3d_exp_alloc_lin(mw, ni);
        if (ne) {
            c3d_expand(ne, me, ni);
            GSPGPU_FlushDataCache(ne, (size_t) ni * sizeof *ne);
            mw->exp = ne; exp = ne;
        }
    }
    if (exp) tgfx_resid_use(TGFX_RK_SPAN, (int) (me - s_meshes), s_texpool_frame);
    const int streamed = !exp && me->str_gen == s_str_gen;
    if (streamed) exp = (const TGfxVtxN64 *) gfx_citro3d_lin_ptr(me->str_first);
    if (!exp) {
        if (ni > s_exp_cap) {
            TGfxVtxN64 *ne = (TGfxVtxN64 *) realloc(s_exp, (size_t) ni * sizeof *ne);
            if (!ne) { if (!s_exp_bad++) plat3dsBootLog("[tgfx3ds] native mesh: expansion alloc FAILED"); return; }
            s_exp = ne; s_exp_cap = ni;
        }
        c3d_expand(s_exp, me, ni);
        exp = s_exp;
    }
    /* 3DS-3d: the plan is staged AFTER the expansion because the per-draw fog factor (plan mode 2) is a
     * function of this draw's own vertices and mp — the material alone cannot produce it. */
    { static int s_mplog; extern int g_cfg_debug;
      if (g_cfg_debug && s_mplog < 3) {
          char lb[256];
          snprintf(lb, sizeof(lb),
                   "[tgfx3ds] native mp[%d]: %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f",
                   s_mplog, mp[0],mp[1],mp[2],mp[3], mp[4],mp[5],mp[6],mp[7],
                   mp[8],mp[9],mp[10],mp[11], mp[12],mp[13],mp[14],mp[15]);
          plat3dsBootLog(lb); s_mplog++;
      } }
    HWI_ZONE_BEGIN(mat);
    mi = c3d_native_stage_mat(&((C3dMesh *) me)->pm, mat, exp, TGFX3DS_VF_MESH, ni, mp);
    HWI_ZONE_END(mat);
    if (!mi) {
        extern int g_cfg_debug;
        if (g_cfg_debug && s_noplan_log < 8) {
            char line[160];
            snprintf(line, sizeof line,
                     "[tgfx3ds] native draw NO PLAN d=%d f=%d combine=%u matcount=%d",
                     didx, turokGfxRenderFrame(), (unsigned) mat->key.combine, s_nat_mat_count);
            plat3dsBootLog(line);
            s_noplan_log++;
        }
        return;
    }
    /* ★★★ 3DS-6 (iter 132) — THE CLIP RECT IS THE GAME'S, NOT THE FULL PANEL.
     * This queued `0,0,0,0` (= applyViewport's full-panel default) while every Fast3D cmd in the same
     * replay pass carried the RDP viewport/scissor — the last named per-draw divergence left in the 3DS-6
     * residual, and its shape (interior exact, border bands 10-20) is what a wrong clip rect looks like.
     * The seam to fix it already existed on BOTH arms and was fed by the game (`camera.c:1160-1166`, S4:
     * `tgfx_set_viewport`/`tgfx_set_scissor` with the interpreter's OWN N64->backend conversion,
     * `gfx_pc.cpp:2524` `turok_gfx_viewport_rect`); `tgfx_gl.c:2540-2542` consumes it at draw time, and
     * `tgfx_c3d.c` stored it and consumed nothing. Now it consumes it, identically — and the 3DS A/B mask
     * has to carry `s4` for the game to publish it at all (a mask without S4 leaves these at zero, which
     * falls back to the previous full-panel behaviour, so the arm cannot change silently). */
    {
        int vpx = s_vp[0], vpy = s_vp[1], vpw = s_vp[2], vph = s_vp[3];
        const int *sc = (s_sc[2] > 0 && s_sc[3] > 0) ? s_sc : NULL;
        if (vpw <= 0 || vph <= 0) { vpx = vpy = vpw = vph = 0; }   /* un-fed mask ⇒ the old default */
        { extern int g_cfg_debug; static int s_vplog;
          if (g_cfg_debug && s_vplog < 1) {
              char lb[160];
              snprintf(lb, sizeof lb, "[tgfx3ds] natvp vp=%d,%d,%d,%d sc=%s%d,%d,%d,%d (S4)",
                       vpx, vpy, vpw, vph, sc ? "" : "none ",
                       sc ? s_sc[0] : 0, sc ? s_sc[1] : 0, sc ? s_sc[2] : 0, sc ? s_sc[3] : 0);
              plat3dsBootLog(lb); s_vplog++;
          } }
        int queued;
        if (me->exp || streamed) {
            queued = gfx_citro3d_native_queue_retained(me->exp ? me->exp_first : me->str_first, ni, mp, 0xFFFFFFFFu, TGFX3DS_NATF_WORLD, NULL, 1.0f, 1.0f,
                                                       vpx, vpy, vpw, vph, sc, mi);
        } else {
            queued = gfx_citro3d_native_queue(exp, TGFX3DS_VF_MESH, ni, mp, 0xFFFFFFFFu, TGFX3DS_NATF_WORLD, NULL, 1.0f, 1.0f,
                                              vpx, vpy, vpw, vph, sc, mi);
            if (queued) { ((C3dMesh *) me)->str_gen = s_str_gen; ((C3dMesh *) me)->str_first = gfx_citro3d_native_last_first(); }
        }
        if (!queued) {
            if (!s_exp_bad++) plat3dsBootLog("[tgfx3ds] native mesh: QUEUE REJECTED (cmd/vbo budget)");
        } else {
            static int s_ok;
            extern int g_cfg_debug;
            if (g_cfg_debug && s_ok < 8) {
                char line[160];
                snprintf(line, sizeof line,
                         "[tgfx3ds] native draw QUEUED mesh=%d nv=%d ni=%d mat=%d",
                         (int) m, me->nv, ni, mi);
                plat3dsBootLog(line);
                s_ok++;
            }
        }
    }
}
