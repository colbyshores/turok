/* === 01_pool.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Handle tables, the retained-expansion spans and their linear-heap budget, the texture pool (LRU
 * eviction, the retire list that frees an image only after the GPU frame that names it) and the
 * developer [memw] line.
 * Not a header; the include order in the host file is load-bearing. */
/* The plan pool slot a draw source used last (see the plan pool): valid while `gen` is the pool's. */
typedef struct { uint32_t gen; uint16_t plan; } C3dPlanMemo;

/* ============================ handle tables ============================ */
typedef struct {
    TGfxVtxN64 *verts; int nv;
    uint16_t  *idx;    int ni;
    TGfxVtxN64 *exp;      /* resident de-indexed expansion in the linear heap (VBO-RETAIN), or NULL */
    uint32_t   exp_first; /* vertex index of `exp` from the linear heap base (valid when exp) */
    uint32_t   str_gen, str_first;   /* == s_str_gen: this frame's streaming buffer already holds the expansion, from vertex str_first */
    uint8_t    noretain;  /* morph destination: its expansion is rewritten, so it never lives in the linear heap */
    uint64_t   hash;   int used;
    int        refs;   /* PD-revision 4: owners sharing this content hash (dedup) */
    /* PD-revision 3: object-space AABB for the near-plane straddle test. */
    float      mn[3], mx[3];
    /* 3DS-3: the GPU's view of this mesh. `bi` is built ONCE, at create, and never edited
     * afterwards — vault `citro3d-bufinfo-edits-after-the-first-draw-are-never-sent`: a BufInfo
     * mutated after it has been submitted keeps the OLD configuration on the GPU, silently.
     * Note the current draw does NOT submit `bi`; it expands `verts` on the CPU each frame
     * (tgfx_c3d.c, the draw's per-vertex peek/poke). `verts` is therefore written through by
     * tgfx_mesh_update_verts() for morph destinations, while `bi` stays build-once. If the
     * BufInfo draw is ever revived, that write-through needs a GSPGPU_FlushDataCache (the ARM
     * D-cache is not coherent with PICA DMA; create has the same latent gap today).
     * `bi_ok` being 0 means the linearAlloc failed: the draw then skips this mesh rather than
     * submitting a BufInfo that points at nothing (a silent GPU hang class). */
    C3D_BufInfo bi;
    int        bi_ok;
    C3dPlanMemo pm;    /* the plan of this mesh's previous draw */
} C3dMesh;
static C3dMesh *s_meshes; static int s_nmesh, s_capmesh;
static uint32_t s_str_gen = 1;   /* the streaming buffer's frame; a mesh's str_gen of 0 names none */

/* ============================ VBO-RETAIN ============================
 * A static mesh's de-indexed expansion is allocated in the linear heap, flushed once, and drawn in place
 * (gfx_citro3d_native_queue_retained) instead of being copied into the streaming VBO each frame.
 * Never written after the flush; freed only through the retire list, drained once C3D_FrameBegin(SYNCDRAW)
 * has returned (GPU idle), so a span queued in frame N is never freed or reused while frame N is in flight.
 * The linear heap is the only home of an expansion: a mesh without a resident span (morph destination,
 * budget full, heap reserve reached) is expanded into the streaming buffer once a frame, and the frame's other
 * draws of it (the water's mirror, a flame's light, a shadow) use that copy. No expansion lives in
 * the malloc heap, which on the Old 3DS is 10 MB shared with the audio banks and every registry.
 * The budget follows the drawn set: when a mesh is refused, spans that have gone undrawn for
 * C3D_RET_IDLE_AGE frames are released at the frame boundary (c3d_ret_reclaim). */
#define C3D_RET_RESERVE_KB 4096   /* keep at least this much linear heap free for textures */
#define C3D_RET_BUDGET_KB  2048   /* hard cap on retained expansions: a long session crossing levels retained
                                   * ~6.7 MB and starved texture uploads (objects vanished); the timedemo win
                                   * needs ~0.5 MB. Past the cap a mesh takes the streaming path. */
#define C3D_RET_IDLE_AGE   120u   /* frames undrawn before a span yields to a refused mesh */
extern int g_cfg_debug;
extern int g_cfg_selftest;
extern uint32_t gfx_citro3d_lin_first(const void *p);
/* The two layouts the GPU reads native vertices in (TGFX3DS_VF_MESH, TGFX3DS_VF_DYN) are these structs. */
_Static_assert(sizeof(TGfxVtxN64) == 16 && offsetof(TGfxVtxN64, flag) == 6 && offsetof(TGfxVtxN64, s) == 8 &&
               offsetof(TGfxVtxN64, cn) == 12, "TGFX3DS_VF_MESH layout");
_Static_assert(sizeof(TGfxVtxDyn) == 24 && offsetof(TGfxVtxDyn, u) == 12 && offsetof(TGfxVtxDyn, rgba) == 20,
               "TGFX3DS_VF_DYN layout");
typedef struct { void *p; uint32_t bytes; } C3dRetire;
static C3dRetire *s_retire; static int s_nretire, s_capretire;
/* Resident spans are TGFX_RK_SPAN residency records (slot = mesh slot, GPU heap, evictable); a dropped
 * span keeps its linear bytes until the retire list frees it, so the budget counts both. */
static uint32_t s_ret_retire_b, s_ret_peak_b, s_ret_logged_b, s_ret_fail, s_ret_refused;
static int s_ret_want;   /* a mesh was refused a span since the last frame boundary */
static uint32_t c3d_ret_bytes(void) { return tgfx_resid_total(TGFX_RK_SPAN, TGFX_HEAP_GPU) + s_ret_retire_b; }

static void c3d_ret_log(const char *why) {
    char b[200];
    snprintf(b, sizeof b, "[tgfx3ds] vboretain %s: live=%u meshes %uKB peak=%uKB refused=%u failed=%u linFreeKB=%u",
             why, (unsigned)s_nretire + (unsigned)tgfx_resid_live(TGFX_RK_SPAN), (unsigned)(c3d_ret_bytes() >> 10),
             (unsigned)(s_ret_peak_b >> 10),
             (unsigned)s_ret_refused, (unsigned)s_ret_fail, (unsigned)(linearSpaceFree() >> 10));
    plat3dsBootLog(b);
}
static int c3d_retire_reserve(int extra);
static TGfxVtxN64 *c3d_exp_alloc_lin(C3dMesh *m, int ni) {
    size_t bytes = (size_t)ni * sizeof(TGfxVtxN64);
    uint32_t first; TGfxVtxN64 *p;
    const int slot = (int) (m - s_meshes);
    if (c3d_ret_bytes() + bytes > ((size_t)C3D_RET_BUDGET_KB << 10) ||
        (size_t)linearSpaceFree() < bytes + ((size_t)C3D_RET_RESERVE_KB << 10)) {
        s_ret_refused++; s_ret_want = 1;
        return NULL;
    }
    /* #29: guarantee this span a way to retire BEFORE it exists (it is about to become a live span). */
    if (!c3d_retire_reserve(1)) { s_ret_fail++; return NULL; }
    p = (TGfxVtxN64 *)linearAlloc(bytes);
    if (!p) { s_ret_fail++; return NULL; }
    first = gfx_citro3d_lin_first(p);
    if (first == 0xFFFFFFFFu) { linearFree(p); s_ret_fail++; return NULL; }
    m->exp_first = first;
    tgfx_resid_track(TGFX_RK_SPAN, slot, TGFX_RC_EVICTABLE);
    tgfx_resid_set_bytes(TGFX_RK_SPAN, slot, TGFX_HEAP_GPU, (uint32_t)bytes);
    if (c3d_ret_bytes() > s_ret_peak_b) s_ret_peak_b = c3d_ret_bytes();
    if (s_ret_peak_b >= s_ret_logged_b + (512u << 10)) { s_ret_logged_b = s_ret_peak_b; if (g_cfg_debug) c3d_ret_log("grow"); }
    return p;
}
/* #29: retiring a span must not be able to fail. The span used to be untracked from the residency ledger
 * first and the retire list grown second; a failed realloc then leaked the linear bytes AND made the budget
 * forget them. The retire list now always has room for every span that could still be live plus those
 * already waiting: the room is reserved BEFORE a span is published (c3d_exp_alloc_lin refuses a span it
 * cannot guarantee a way to retire), so c3d_exp_drop below only ever copies into reserved storage. */
static int c3d_retire_reserve(int extra) {
    int need = s_nretire + tgfx_resid_live(TGFX_RK_SPAN) + extra;
    if (need <= s_capretire) return 1;
    {
        int nc = s_capretire ? s_capretire * 2 : 256;
        C3dRetire *a;
        while (nc < need) nc *= 2;
        a = (C3dRetire *)realloc(s_retire, (size_t)nc * sizeof *a);
        if (!a) return 0;
        s_retire = a; s_capretire = nc;
    }
    return 1;
}
/* Drop a mesh's resident expansion: the span waits on the retire list. */
static void c3d_exp_drop(C3dMesh *m) {
    if (m->exp) {
        /* Ownership moves live -> pending in ONE step: the retire record is written before the residency
         * record is dropped, into storage c3d_retire_reserve guaranteed at publish time. The grow below is
         * only reachable if that invariant was broken; it then leaks (never frees under the GPU) and counts. */
        if (s_nretire == s_capretire && !c3d_retire_reserve(0)) {
            s_ret_fail++;                       /* invariant violated: leak, do not free under the GPU */
            tgfx_resid_untrack(TGFX_RK_SPAN, (int) (m - s_meshes));
            goto done;
        }
        tgfx_resid_untrack(TGFX_RK_SPAN, (int) (m - s_meshes));
        s_retire[s_nretire].p = m->exp;
        s_retire[s_nretire].bytes = (uint32_t)m->ni * sizeof(TGfxVtxN64);
        s_ret_retire_b += s_retire[s_nretire].bytes;
        s_nretire++;
    }
done:
    m->exp = NULL; m->exp_first = 0;
}
static void c3d_tex_retire_drain(void);
/* Called right after C3D_FrameBegin(SYNCDRAW) has returned: no frame is in flight, so everything retired
 * before it (spans and texture images) is dead. */
void tgfx_c3d_retire_drain(void) {
    int i;
    for (i = 0; i < s_nretire; i++) {
        linearFree(s_retire[i].p);
        s_ret_retire_b -= s_retire[i].bytes;
    }
    s_nretire = 0;
    c3d_tex_retire_drain();
}
/* De-index a mesh into TGFX3DS_VF_MESH vertices: the source vertex with `flag` holding the position's w.
 * The PICA reads x,y,z,flag as four s16 and converts them to float exactly, so the shader's position is
 * (x, y, z, 1). A skinned mesh keeps its bone codes there (turok_skin.h). */
static void c3d_expand(TGfxVtxN64 *ne, const C3dMesh *me, int ni) {
    int k;
    for (k = 0; k < ni; k++) {
        ne[k] = me->verts[me->idx[k]];
        if (!g_tgfx_skin_rows) ne[k].flag = 1;
    }
}
typedef struct {
    int w, h; int fmt; uint64_t hash; int used; int refs;
    /* 3DS-4: the GPU's view of this texture. `ok` = C3D_TexInit succeeded and `tex.data` is a
     * PICA-TILED ABGR8 image; citro3d OWNS that allocation, so it is released with C3D_TexDelete
     * and must never be linearFree'd a second time here (C3D_TexDelete already does it).
     * `pw`/`ph` are the dimensions actually uploaded — PICA tiles are fixed 8x8, so a size that is
     * not a multiple of 8 is rounded UP and `us`/`vs` (= w/pw, h/ph) is the uv correction the
     * sampler applies so the padding is never sampled. */
    C3D_Tex tex;
    int     ok;
    int     perm_fail;   /* unsupported fmt/dimensions: never retry this content */
    /* Class, last use and image bytes are the slot's TGFX_RK_TEX residency record (tgfx_resid.h). */
    uint32_t held;       /* == s_tex_hold while the frame owner already holds it (c3d_tex_hold) */
    int     pw, ph;
    float   us, vs;
    int     bw, bh;   /* texel grid of the half-texel uv bias: pw/ph, or the N64 size an HD image replaces */
} C3dTex;

static unsigned s_reg_fail;   /* creates refused because the texture or mesh registry could not grow */
static uint32_t s_tex_hold;   /* the frame-hold generation; defined with C3D_FRAME_TEX_OWNER */
/* Textures outrank retained expansions: on a texture-upload OOM, queue every retained span for release
 * (freed after the next C3D_FrameBegin, so nothing in flight is touched). Those meshes fall back to the
 * streaming path on their next draw; the texture retries a few frames later into the freed space. */
extern int turokGfxRenderFrame(void);
static void c3d_ret_shed(void) {
    static int s_shed_rf = -1;
    int i, rf = turokGfxRenderFrame();
    if (rf >= 0) {                       /* at most one sweep per render frame: a repeat finds nothing left to drop */
        if (rf == s_shed_rf) return;
        s_shed_rf = rf;
    }
    for (i = 0; i < s_nmesh; i++)
        if (s_meshes[i].used && s_meshes[i].exp) c3d_exp_drop(&s_meshes[i]);
}
static C3dTex  *s_textures; static int s_ntex, s_captex;
/* TEXLOOKUP-O1: content-hash registry index (tgfx_hashidx.h; 8 KB heads + 13 B/slot, grown with
 * the slot table). Linked at the one create point where a slot becomes used, unlinked at release,
 * reset at shutdown. s_texidx_bad latches on an insert OOM; lookups then fall back to the scan. */
static TGfxHashIdx s_texidx;
static int s_texidx_bad;

/* ============================ texture residency ============================
 * LRU eviction of GPU images, by budget and under linear-heap pressure. Each slot's class (pinned or
 * evictable), image bytes and last use are its TGFX_RK_TEX record in the residency owner (tgfx_resid.h).
 * Eviction frees only the image: the slot, handle, hash, owner refs and perm_fail stay, `ok` drops to 0
 * so tgfx_tex_alive is false, and the texture loader's next create re-uploads into the same slot (the
 * hydrate branch of tgfx_tex_create). Only TGFX_RC_EVICTABLE textures are candidates.
 * Frame order: the frame reset (after C3D_FrameBegin(SYNCDRAW) has drained the GPU), then the game's
 * build phase (texture loader: tgfx_tex_create / tgfx_tex_alive), then the stage that replays and
 * queues the draws, executed in end_frame (see os_shim.c, the present sequence). Build-phase uses stamp
 * C3D_TEXPOOL_NEXT, the replay they feed; staging stamps the current frame. An image unused for
 * C3D_TEXPOOL_MIN_AGE frames has no draw queued and none in flight.
 * (vault: turok/findings/texture-residency-lru-eviction) */
#define C3D_TEXPOOL_MIN_AGE    2u     /* this frame and last frame are never evicted */
#define C3D_TEXPOOL_IDLE_AGE   120u   /* proactive eviction takes only images unused this many frames */
#define C3D_TEXPOOL_LOW_KB     6144u  /* proactive eviction runs below this much free linear heap... */
#define C3D_TEXPOOL_HIGH_KB    8192u  /* ...and stops once this much is free */
#define C3D_TEXPOOL_FRAME_MAX  32     /* proactive evictions per frame */
/* The texture budget is what the linear heap holds at the first frame boundary, less the retained-span
 * budget and this reserve (the pressure low-water mark plus mesh sources and staging). */
#define C3D_TEXPOOL_RESERVE_KB 8192u
#define C3D_TEXPOOL_MIN_BUDGET_KB 4096u
#ifdef TUROK_TEXPOOL_STRESS
#define C3D_TEXPOOL_PROOF 1           /* the residency regression build (Makefile.3ds TEXPOOL_STRESS=1) */
#define C3D_TEXPOOL_MEMW_EVERY 30u    /* the proof run reads the eviction count before its capture frame */
#else
#define C3D_TEXPOOL_MEMW_EVERY 600u   /* frames between [memw] lines (debug 1) */
#endif
static uint32_t s_texpool_frame = C3D_TEXPOOL_MIN_AGE;   /* the replaying frame; advanced at frame reset */
#define C3D_TEXPOOL_NEXT (s_texpool_frame + 1u)          /* the replay a build-phase use feeds */
static uint32_t s_texpool_budget;     /* bytes; set at the first frame boundary */
static unsigned s_texpool_ev_oom;     /* evictions made to admit an upload that did not fit */
static unsigned s_texpool_oom;        /* uploads that failed after eviction ran out of candidates */
static unsigned s_texpool_untex;      /* replayed draws skipped because their texture has no image */
extern int turokGfxRenderFrame(void);

static uint32_t c3d_texpool_price(int pw, int ph, int bpp) {
    return (uint32_t) (pw * ph * bpp);
}
static int c3d_tex_slot(const C3dTex *t) { return (int) (t - s_textures); }
/* Mark the slot image-less; the caller has freed or retired `t->tex`. */
static void c3d_texpool_drop(C3dTex *t) {
    t->ok = 0;
    tgfx_resid_set_bytes(TGFX_RK_TEX, c3d_tex_slot(t), TGFX_HEAP_GPU, 0);
    tgfx_resid_note_evict(TGFX_RK_TEX);
    tgfx_c3d_texbind_invalidate();   /* the slot keeps its C3D_Tex address; drop the bind shadow */
}
static void c3d_tex_free_image(C3dTex *t);
static void c3d_texpool_evict_one(C3dTex *t) {
    c3d_tex_free_image(t);
    c3d_texpool_drop(t);
}
static void c3d_texpool_evict_slot(int slot) { c3d_texpool_evict_one(&s_textures[slot]); }

/* ============================ texture image retire list ============================
 * The GPU executes frame N from C3D_FrameEnd until the next C3D_FrameBegin(SYNCDRAW) returns, while the
 * CPU runs the game phase of frame N+1. An image a queued draw names must not be freed in that window:
 * linearFree hands the bytes to the next C3D_TexInit, whose texels the in-flight frame would sample.
 * An image that may still be read is copied onto this list and freed by tgfx_c3d_retire_drain, right
 * after the next C3D_FrameBegin(SYNCDRAW) (the same rule as the retained spans above). */
static C3D_Tex *s_tex_retired; static int s_tex_nretired, s_tex_capretired;
static unsigned s_tex_retire_n;   /* images that had to wait for the frame boundary ([memw] texRet) */
/* Defer `t`'s image to the next frame boundary; the caller then marks the slot image-less. On a list
 * allocation failure the image is leaked rather than freed under the GPU. */
/* #29: room for every image that could still be live plus those already waiting, reserved BEFORE an image
 * is created (c3d_tex_upload), so retiring one cannot fail. The bound is the registry size (every image
 * belongs to a registry slot), which only ever over-reserves. */
static int c3d_tex_retire_reserve(void) {
    int need = s_tex_nretired + s_ntex + 1;
    if (need <= s_tex_capretired) return 1;
    {
        int nc = s_tex_capretired ? s_tex_capretired * 2 : 64;
        C3D_Tex *r;
        while (nc < need) nc *= 2;
        r = (C3D_Tex *) realloc(s_tex_retired, (size_t) nc * sizeof *r);
        if (!r) return 0;
        s_tex_retired = r; s_tex_capretired = nc;
    }
    return 1;
}
static void c3d_tex_retire(C3dTex *t) {
    s_tex_retire_n++;
    if (s_tex_nretired == s_tex_capretired && !c3d_tex_retire_reserve()) {
        /* invariant violated (reserve happens at upload): leak the image rather than free it under the
         * GPU, and do not let the caller believe it was retired */
        s_reg_fail++; t->tex.data = NULL; return;
    }
    s_tex_retired[s_tex_nretired++] = t->tex;
}
static void c3d_tex_retire_drain(void) {
    int i;
    for (i = 0; i < s_tex_nretired; i++) C3D_TexDelete(&s_tex_retired[i]);
    s_tex_nretired = 0;
}
/* Free `t`'s image now, or at the next frame boundary when a draw of the current frame names it (held
 * under the frame owner, see C3D_FRAME_TEX_OWNER: its cmds may be queued or executing). Eviction never
 * picks such an image (C3D_TEXPOOL_MIN_AGE) and the frame hold keeps its refcount above zero, so this
 * is the guard behind both rules; texRet counts the times it deferred. */
static void c3d_tex_free_image(C3dTex *t) {
    if (t->held == s_tex_hold) c3d_tex_retire(t);
    else C3D_TexDelete(&t->tex);
}
#ifdef C3D_TEXPOOL_PROOF
/* Proof builds only: while s_texpool_touch_on, drop an evictable image at its first build-phase use of
 * the frame, so every use re-uploads through the hydrate branch. The previous replay may still be
 * reading it on the GPU, so the image goes through the retire list. */
static int s_texpool_touch_on;
static void c3d_texpool_stress_touch(C3dTex *t) {
    const int slot = c3d_tex_slot(t);
    if (!s_texpool_touch_on) return;
    if (!t->ok || tgfx_resid_class(TGFX_RK_TEX, slot) != TGFX_RC_EVICTABLE
        || tgfx_resid_last_use(TGFX_RK_TEX, slot) == C3D_TEXPOOL_NEXT) return;
    c3d_tex_retire(t);
    c3d_texpool_drop(t);
}
#endif
/* C3D_TexInit (with `max_level` mip levels below the base), evicting least-recently-used images until the
 * allocation succeeds. */
static int c3d_texpool_admit(C3D_Tex *tex, int pw, int ph, GPU_TEXCOLOR fmt, int max_level, size_t need) {
    const C3D_TexInitParams p = { (u16) pw, (u16) ph, (u8) max_level, fmt, GPU_TEX_2D, false };
    const int *c;
    int n, k;
    if (C3D_TexInitWithParams(tex, NULL, p)) return 1;
    n = tgfx_resid_lru(TGFX_RK_TEX, TGFX_HEAP_GPU, C3D_TEXPOOL_MIN_AGE, &c);
    for (k = 0; k < n; k++) {
        c3d_texpool_evict_slot(c[k]);
        s_texpool_ev_oom++;
        if ((size_t) linearSpaceFree() >= need && C3D_TexInitWithParams(tex, NULL, p)) return 1;
    }
    return 0;
}
#if TUROK_DEV
/* The line also watches the malloc heap: its largest free block is what a registry growth or a decode
 * buffer needs, and free bytes alone do not show a heap split into small holes. regFail counts texture
 * and mesh creates refused because their registry could not grow. The residency columns: texBudKB is the
 * texture budget, meshKB the linear bytes of mesh sources, lvl the level boundaries seen, ledger the live
 * owner records, texPkKB / meshPkKB the highest texture / mesh-source bytes since the last level boundary. */
static void c3d_texpool_memw(void) {
    int i, live = 0, gpu = 0, own_live = 0, own_cap = 0;
    TGfxResStats rs;
    char b[400];
    for (i = 0; i < s_ntex; i++) if (s_textures[i].used) { live++; if (s_textures[i].ok) gpu++; }
    tgfx_resid_stats(&rs);
    tgfx_owner_stats(&own_live, &own_cap);
    snprintf(b, sizeof b, "[memw] f=%d linFreeKB=%u liveTex=%d gpuTex=%d texKB=%u retKB=%u texOOM=%u "
             "evicted=%u evOOM=%u untex=%u liveMesh=%d regFail=%u mainUsedKB=%u mainBigKB=%u "
             "texBudKB=%u meshKB=%u lvl=%u ledger=%d texPkKB=%u meshPkKB=%u texRet=%u",
             turokGfxRenderFrame(), (unsigned) (linearSpaceFree() >> 10),
             live, gpu, (unsigned) (tgfx_resid_total(TGFX_RK_TEX, TGFX_HEAP_GPU) >> 10),
             (unsigned) (c3d_ret_bytes() >> 10),
             s_texpool_oom, rs.evicted[TGFX_RK_TEX], s_texpool_ev_oom, s_texpool_untex,
             rs.live[TGFX_RK_MESH], s_reg_fail,
             (unsigned) mallinfo().uordblks >> 10, plat3dsHeapLargestFree() >> 10,
             (unsigned) (s_texpool_budget >> 10),
             (unsigned) (tgfx_resid_total(TGFX_RK_MESH, TGFX_HEAP_GPU) >> 10),
             rs.levels, own_live,
             (unsigned) (rs.peak[TGFX_RK_TEX][TGFX_HEAP_GPU] >> 10),
             (unsigned) (rs.peak[TGFX_RK_MESH][TGFX_HEAP_GPU] >> 10), s_tex_retire_n);
    plat3dsBootLog(b);
}
#endif
/* Frame boundary (after C3D_FrameBegin(SYNCDRAW): the GPU is idle). Images past the texture budget and,
 * under linear pressure, images idle for C3D_TEXPOOL_IDLE_AGE frames are evicted oldest first, so uploads
 * rarely have to evict mid-frame. TUROK_TEXPOOL_STRESS instead evicts every evictable image not used this
 * frame and re-uploads every used one on its first use: its output must equal a normal build's, which
 * proves rehydration exact. */
static void c3d_texpool_frame(void) {
    extern int g_cfg_debug;
    const int *c;
    int n, k;
    s_texpool_frame++;
    tgfx_resid_set_now(s_texpool_frame);
    if (!s_texpool_budget) {
        const uint64_t room = (uint64_t) linearSpaceFree() + tgfx_resid_total(TGFX_RK_TEX, TGFX_HEAP_GPU);
        const uint64_t keep = ((uint64_t) C3D_RET_BUDGET_KB + C3D_TEXPOOL_RESERVE_KB) << 10;
        const uint64_t floor = (uint64_t) C3D_TEXPOOL_MIN_BUDGET_KB << 10;
        s_texpool_budget = (uint32_t) (room > keep + floor ? room - keep : floor);
    }
#ifdef TUROK_TEXPOOL_STRESS
    { static int s_said;
      if (!s_said++) plat3dsBootLog("[texpool] STRESS build: every evictable image evicted each frame"); }
    s_texpool_touch_on = 1;
    n = tgfx_resid_lru(TGFX_RK_TEX, TGFX_HEAP_GPU, 1u, &c);
    for (k = 0; k < n; k++) c3d_texpool_evict_slot(c[k]);
#else
    tgfx_resid_trim(TGFX_RK_TEX, TGFX_HEAP_GPU, s_texpool_budget, C3D_TEXPOOL_IDLE_AGE,
                    C3D_TEXPOOL_FRAME_MAX, c3d_texpool_evict_slot);
    if ((size_t) linearSpaceFree() < ((size_t) C3D_TEXPOOL_LOW_KB << 10)) {
        n = tgfx_resid_lru(TGFX_RK_TEX, TGFX_HEAP_GPU, C3D_TEXPOOL_IDLE_AGE, &c);
        for (k = 0; k < n && k < C3D_TEXPOOL_FRAME_MAX
                    && (size_t) linearSpaceFree() < ((size_t) C3D_TEXPOOL_HIGH_KB << 10); k++)
            c3d_texpool_evict_slot(c[k]);
    }
#endif
#if TUROK_DEV
    if (g_cfg_debug && (s_texpool_frame % C3D_TEXPOOL_MEMW_EVERY) == 0) c3d_texpool_memw();
#endif
}
/* Frame boundary, after c3d_texpool_frame has advanced the frame. When a mesh was refused a span, release
 * the spans no draw has used for C3D_RET_IDLE_AGE frames, so the budget holds the meshes being drawn and
 * not the ones a previous scene left resident. The spans go through the retire list; the refused mesh
 * takes its span on a later draw, once they are freed. One pass, only after a refusal and at most every
 * C3D_RET_RECLAIM_EVERY frames (a full budget refuses on every frame). */
#define C3D_RET_RECLAIM_EVERY 32u   /* power of two */
static void c3d_span_evict(int slot) { c3d_exp_drop(&s_meshes[slot]); }
static void c3d_ret_reclaim(void) {
    if (!s_ret_want || (s_texpool_frame & (C3D_RET_RECLAIM_EVERY - 1u))) return;
    s_ret_want = 0;
    tgfx_resid_trim(TGFX_RK_SPAN, TGFX_HEAP_GPU, 0u, C3D_RET_IDLE_AGE, INT_MAX, c3d_span_evict);
}

/* CPU-side transform state (unused until the native C3D draw lands; kept so the HAL
 * transform contract is honoured from day one). */
static float s_proj[16];
static float s_mvstack[32][16];
static int   s_mvdepth;
static int   s_inited;

static void mat_identity(float *m) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}
