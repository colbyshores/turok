/* === 02_ownership.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The resource-ownership contract: which cart block owns each texture and mesh handle, the deferred
 * release at the frame boundary, the per-level residency line and the ownership self-test.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ PD-revision 4: resource ownership ============================
 * The ledger behind turok_gfx.h's owner API: every mesh/texture create records (owner, kind,
 * handle) while an owner is current; evicting that owner's cart-cache entry moves its records to
 * a pending list that tgfx_owner_flush() drains at END of frame. See the header comment for why
 * frees are deferred and why the handles are refcounted (the backends own the refcounts). */
typedef struct { const void *owner; uint32_t handle; uint16_t kind; } TGfxOwnerRef;

static TGfxOwnerRef *s_ownrefs;  static int s_nown, s_capown;
static int s_ndead;               /* tombstoned ledger entries (owner == NULL) below s_nown */
static TGfxOwnerRef *s_pending;  static int s_npending, s_cappending;
static const void   *s_cur_owner;
static int           s_level_pending;   /* a level reset's releases are queued: the boundary is the next flush */

static int own_push(const void *owner, uint32_t handle, int kind)
{
    TGfxOwnerRef **arr = &s_pending;
    int *n = &s_npending, *cap = &s_cappending;
    TGfxOwnerRef *a;
    if (*n == *cap) {
        int nc = *cap ? *cap * 2 : 256;
        a = (TGfxOwnerRef *) realloc(*arr, (size_t) nc * sizeof(**arr));
        if (!a) return 0;
        *arr = a; *cap = nc;
    }
    (*arr)[*n].owner  = owner;
    (*arr)[*n].handle = handle;
    (*arr)[*n].kind   = (uint16_t) kind;
    (*n)++;
    return 1;
}

/* OWNER-O1: open-addressed (linear probe) set of ledger indices keyed on (owner, kind, handle).
 * Stores ledger index + 1 (0 = empty). Entries are only ever added at the tail (sref_push) or the
 * whole ledger is compacted (tgfx_owner_release), which rebuilds the set, so no tombstones. The
 * table doubles whenever the ledger reaches half its size (starts 2048 x uint16 = 4 KB). It used
 * to be fixed at 2048 and ABANDON itself past 1024 entries, after which every adopt was a linear
 * scan of the whole ledger: 2000-5000 entries in a real session, ~0.3 ms per draw late on the
 * 3DS. It now stops only at OIDX_MAX (uint16 index limit), far past any measured ledger. */
#define OIDX_MIN 2048                      /* power of two (R11: mask, not %) */
#define OIDX_MAX 65536
static unsigned short s_oidx_min[OIDX_MIN];
static unsigned short *s_oidx = s_oidx_min;
static unsigned s_oidx_n = OIDX_MIN;
static int s_oidx_ok = 1;
static unsigned oidx_slot(const void *owner, uint32_t handle, int kind)
{
    unsigned x = (unsigned)(size_t) owner >> 3;
    x ^= handle * 0x9E3779B1u;
    x ^= (unsigned) kind * 0x85EBCA6Bu;
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 13;
    return x & (s_oidx_n - 1);
}
static void oidx_ins(int idx)
{
    unsigned h = oidx_slot(s_ownrefs[idx].owner, s_ownrefs[idx].handle, s_ownrefs[idx].kind);
    while (s_oidx[h]) h = (h + 1) & (s_oidx_n - 1);
    s_oidx[h] = (unsigned short)(idx + 1);
}
static void oidx_add(int idx)
{
    if (!s_oidx_ok) return;
    if ((unsigned) idx >= s_oidx_n / 2) {
        unsigned nn = s_oidx_n * 2;
        unsigned short *t = nn <= OIDX_MAX ? (unsigned short *) calloc(nn, sizeof *t) : NULL;
        int i;
        if (!t) { s_oidx_ok = 0; return; }
        if (s_oidx != s_oidx_min) free(s_oidx);
        s_oidx = t; s_oidx_n = nn;
        for (i = 0; i < idx; i++) if (s_ownrefs[i].owner) oidx_ins(i);   /* tombstones are not members */
    }
    oidx_ins(idx);
}
static int oidx_has(const void *owner, uint32_t handle, int kind)
{
    unsigned h = oidx_slot(owner, handle, kind);
    unsigned e;
    while ((e = s_oidx[h]) != 0) {
        const TGfxOwnerRef *r = &s_ownrefs[e - 1];
        if (r->owner == owner && r->handle == handle && r->kind == (uint16_t) kind) return 1;
        h = (h + 1) & (s_oidx_n - 1);
    }
    return 0;
}
/* Remove ledger entry `idx` from the set (it must be present). Linear-probe backward-shift deletion:
 * every later entry of the probe cluster that may no longer be reachable past the hole is moved into
 * it, so the table stays tombstone-free and lookups see exactly the remaining set. Must run while
 * s_ownrefs[idx] still holds its key. */
static void oidx_del(int idx)
{
    const unsigned mask = s_oidx_n - 1;
    unsigned h = oidx_slot(s_ownrefs[idx].owner, s_ownrefs[idx].handle, s_ownrefs[idx].kind);
    unsigned j, k;
    while (s_oidx[h] != (unsigned short)(idx + 1)) {
        if (s_oidx[h] == 0) return;      /* not indexed: nothing to remove */
        h = (h + 1) & mask;
    }
    s_oidx[h] = 0;
    for (j = (h + 1) & mask; s_oidx[j] != 0; j = (j + 1) & mask) {
        const TGfxOwnerRef *r = &s_ownrefs[s_oidx[j] - 1];
        k = oidx_slot(r->owner, r->handle, r->kind);
        /* the entry at j stays iff its home k lies cyclically in (h, j] */
        if (h <= j ? (h < k && k <= j) : (h < k || k <= j)) continue;
        s_oidx[h] = s_oidx[j];
        s_oidx[j] = 0;
        h = j;
    }
}
static void oidx_rebuild(void)
{
    int i;
    memset(s_oidx, 0, s_oidx_n * sizeof *s_oidx);
    s_oidx_ok = 1;
    for (i = 0; i < s_nown && s_oidx_ok; i++) if (s_ownrefs[i].owner) oidx_add(i);
}

static int sref_push(const void *owner, uint32_t handle, int kind)
{
    TGfxOwnerRef *a;
    if (s_nown == s_capown) {
        int nc = s_capown ? s_capown * 2 : 512;
        a = (TGfxOwnerRef *) realloc(s_ownrefs, (size_t) nc * sizeof(*s_ownrefs));
        if (!a) return 0;
        s_ownrefs = a; s_capown = nc;
    }
    s_ownrefs[s_nown].owner  = owner;
    s_ownrefs[s_nown].handle = handle;
    s_ownrefs[s_nown].kind   = (uint16_t) kind;
    s_nown++;
    oidx_add(s_nown - 1);
    return 1;
}

void tgfx_owner_begin(const void *owner) { s_cur_owner = owner; }
void tgfx_owner_end(void) { s_cur_owner = NULL; }

/* Record `handle` as owned by the current owner, ONCE per (owner, handle, kind). Returns 1 when
 * this is the first time THIS owner holds the handle (the caller then bumps the backend refcount),
 * 0 when it already does (a re-create of the same content: no new reference). */
int tgfx_owner_adopt(int kind, uint32_t handle)
{
    int i;
    if (handle == TGFX_NULL || s_cur_owner == NULL) return 0;
    {
        int found;
        if (s_oidx_ok) {
            found = oidx_has(s_cur_owner, handle, kind);
        } else {
            found = 0;
            for (i = 0; i < s_nown; i++)
                if (s_ownrefs[i].owner == s_cur_owner && s_ownrefs[i].handle == handle &&
                    s_ownrefs[i].kind == (uint16_t) kind) { found = 1; break; }
        }
        if (found) return 0;
    }
    /* On a ledger allocation failure report 1 (leak) rather than 0 (an unbalanced decrement
     * that could destroy an object another owner still references). */
    sref_push(s_cur_owner, handle, kind);
    return 1;
}

int tgfx_owner_adopt_as(const void *owner, int kind, uint32_t handle)
{
    const void *saved = s_cur_owner;
    int first;
    s_cur_owner = owner;
    first = tgfx_owner_adopt(kind, handle);
    s_cur_owner = saved;
    return first;
}

/* BURST-FIX: a release TOMBSTONES the owner's entries (owner = NULL) and unlinks each from the set
 * in place, instead of compacting the ledger and rebuilding the whole set on every call. The rebuild
 * was O(ledger) hashing per release - the ledger reaches 4000+ entries in a session - and two paths
 * release every frame: the 3DS frame-hold owner (tgfx_c3d_native_frame_reset), and the HUD's 96-slot
 * texture registry, which recycles a slot (and releases its owner) on every miss. A HUD element
 * whose tint/alpha changes per frame (the weapon-select barrel: the selected icon's pulse and the
 * spin/fade alphas, onscrn.c DrawWeaponSelectItem) misses on every block of every icon, ~15
 * releases per frame for the 1-3 s it is on screen: the Old-3DS "slowdown when enemies die" bursts
 * (HUD 40-90 ms per frame, growing with the ledger over the session).
 * Observable behaviour is unchanged: the live entries keep their relative order (tombstones are
 * skipped), so the pending-release queue is filled in exactly the order the compacting version
 * used, and the set answers adopt() exactly as before. Tombstones are trimmed off the tail at once
 * and compacted away (one rebuild) only when they outnumber the live entries, so the rebuild cost
 * is amortised over at least as many releases as there are live entries. */
/* One boot.log line per level reset (3DS, `debug 1`): the residency peaks of the level being left. */
static void resid_level_log(void)
{
#if defined(PLATFORM_3DS)
    TGfxResStats rs;
    char b[200];
    tgfx_resid_stats(&rs);
    snprintf(b, sizeof b, "[memlvl] n=%u texPkKB=%u meshPkKB=%u spanPkKB=%u liveTex=%d liveMesh=%d ledger=%d",
             rs.levels, (unsigned) (rs.peak[TGFX_RK_TEX][TGFX_HEAP_GPU] >> 10),
             (unsigned) (rs.peak[TGFX_RK_MESH][TGFX_HEAP_GPU] >> 10),
             (unsigned) (rs.peak[TGFX_RK_SPAN][TGFX_HEAP_GPU] >> 10),
             rs.live[TGFX_RK_TEX], rs.live[TGFX_RK_MESH], s_nown - s_ndead);
    plat3dsBootLog(b);
#endif
}

/* Release every owner whose address lies in [lo, hi). */
static void owner_release_span(uintptr_t lo, uintptr_t hi)
{
    int i, kept, n = 0;
    if (lo == 0 || s_nown == 0) return;
    for (i = 0; i < s_nown; i++) {
        const uintptr_t o = (uintptr_t) s_ownrefs[i].owner;
        if (o >= lo && o < hi) {
            own_push(s_ownrefs[i].owner, s_ownrefs[i].handle, s_ownrefs[i].kind);
            if (s_oidx_ok) oidx_del(i);
            s_ownrefs[i].owner = NULL;
            n++;
        }
    }
    if (!n) return;
    s_ndead += n;
    /* tail tombstones are not in the set: dropping them shifts no index */
    while (s_nown > 0 && s_ownrefs[s_nown - 1].owner == NULL) { s_nown--; s_ndead--; }
    if (s_ndead > 64 && s_ndead > s_nown - s_ndead) {
        for (i = 0, kept = 0; i < s_nown; i++)
            if (s_ownrefs[i].owner != NULL) s_ownrefs[kept++] = s_ownrefs[i];
        s_nown = kept;
        s_ndead = 0;
        oidx_rebuild();   /* OWNER-O1: indices shifted by the compaction */
    }
    /* With the set abandoned (OIDX_MAX) adopt() scans the ledger, where a tombstone never matches. */
}
void tgfx_owner_release(const void *owner)
{
    owner_release_span((uintptr_t) owner, (uintptr_t) owner + 1u);
}
/* What an effect makes for itself lives in a slot (a static variable) and is owned by the slot's address, through the same
 * ledger as everything else. Creating content that is alive already returns the live handle: a holder that is not in the
 * ledger and frees by hand would free it under itself, and the next object to get the number would be drawn in its place.
 * So nothing outside this file and the backends calls tgfx_mesh_release or tgfx_tex_release (tools/test_resource_owners.py). */
static void slot_mesh_drop(TGfxMesh *slot) { if (*slot != TGFX_NULL) { tgfx_owner_release(slot); *slot = TGFX_NULL; } }
static void slot_tex_drop(TGfxTex *slot)   { if (*slot != TGFX_NULL) { tgfx_owner_release(slot); *slot = TGFX_NULL; } }
static TGfxMesh slot_mesh_create(TGfxMesh *slot, const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t hash)
{
    const void *owner = s_cur_owner;
    slot_mesh_drop(slot);
    s_cur_owner = slot;
    *slot = tgfx_mesh_create(v, nv, idx, ni, hash);
    s_cur_owner = owner;
    return *slot;
}
static TGfxTex slot_tex_create(TGfxTex *slot, int w, int h, const void *rgba, uint64_t hash)
{
    const void *owner = s_cur_owner;
    slot_tex_drop(slot);
    s_cur_owner = slot;
    *slot = tgfx_tex_create(w, h, TGFX_TF_RGBA32, rgba, hash);
    s_cur_owner = owner;
    return *slot;
}

/* The level reset constructs a new cart cache over the old one's entry table without emptying it (the
 * N64 re-initialises its pool), so the previous scene's entries never reach tgfx_owner_release. The cache
 * releases its whole entry table here instead; without it every level visited stays resident for the
 * session. The frees are deferred to the end of the frame like any other owner release.
 * (vault: turok/findings/level-reset-orphans-cart-owned-resources) */
void tgfx_owner_release_span(const void *lo, const void *hi)
{
    if (!s_level_pending) resid_level_log();   /* one line per boundary, however many resets it spans */
    owner_release_span((uintptr_t) lo, (uintptr_t) hi);
    s_level_pending = 1;
}

void tgfx_owner_stats(int *live, int *cap)
{
    if (live) *live = s_nown - s_ndead;
    if (cap) *cap = s_capown;
}

/* Drain the queued releases. Runs at END of frame, after every stereo eye has replayed the
 * staged draws (PD: never free mid-frame, ../perfect_dark/port/fast3d/gfx_pc.cpp:8324). */
static void tgfx_owner_flush(void)
{
    int i;
    if (s_npending == 0) return;
    for (i = 0; i < s_npending; i++) {
        if (s_pending[i].kind == TGFX_RES_TEX) tgfx_tex_release((TGfxTex) s_pending[i].handle);
        else                                   tgfx_mesh_release((TGfxMesh) s_pending[i].handle);
    }
    s_npending = 0;
    if (s_level_pending) { s_level_pending = 0; tgfx_resid_level(); }
}

/* ---- PD-revision 4 self-test (TUROK_SELFTEST=owner) ----
 * The ownership contract, made falsifiable without a capture:
 *   (1) a created resource is owned (adopt), and a SECOND owner of the same content-hash shares
 *       it (live count unchanged) rather than duplicating it;
 *   (2) releasing ONE of two owners must NOT destroy the shared object (refcount), releasing the
 *       second must;
 *   (3) re-adopting the same handle for the SAME owner (the per-frame texture re-select) must not
 *       inflate the refcount - otherwise the object is immortal and the ledger grows forever
 *       (measured: 24 re-adopts/frame at warp 0 before this rule).
 * Needs a live backend (a GL/C3D context), so it is called from turokGfxInit after gfx_init(). */
static int own_fail;
#define OWN_CHECK(cond, fmt, ...) do { if (!(cond)) { fprintf(stderr, "[ownertest] " fmt "\n", __VA_ARGS__); own_fail++; } } while (0)

int tgfx_owner_selftest(void)
{
    static const uint64_t kTexHash  = 0x0000dead0000beefULL;
    static const uint64_t kMeshHash = 0x0000feed0000cafeULL;
    static const uint16_t idx[3]    = { 0, 1, 2 };
    static TGfxVtxN64 vtx[3];
    static char kOwnerA = 1, kOwnerB = 2;   /* two distinct, stable owner addresses */
    int m0 = 0, t0 = 0, m1 = 0, t1 = 0;

    tgfx_resource_stats(&m0, &t0);

    /* (1) two owners, one object */
    tgfx_owner_begin(&kOwnerA);
    tgfx_tex_create(1, 1, TGFX_TF_RGBA32, vtx, kTexHash);
    tgfx_owner_end();
    tgfx_owner_begin(&kOwnerB);
    tgfx_tex_create(1, 1, TGFX_TF_RGBA32, vtx, kTexHash);
    tgfx_owner_end();
    tgfx_resource_stats(&m1, &t1);
    OWN_CHECK(t1 - t0 == 1, "dedup: 2 creates of one hash -> %d texture(s), want 1", t1 - t0);

    /* (2) one owner gone, the object must survive; the last one takes it down */
    tgfx_owner_release(&kOwnerA);
    tgfx_owner_flush();
    tgfx_resource_stats(&m1, &t1);
    OWN_CHECK(t1 - t0 == 1, "refcount: releasing 1 of 2 owners destroyed it (%d left, want 1)", t1 - t0);
    tgfx_owner_release(&kOwnerB);
    tgfx_owner_flush();
    tgfx_resource_stats(&m1, &t1);
    OWN_CHECK(t1 == t0, "refcount: releasing the last owner left %d texture(s)", t1 - t0);

    /* (3) re-adoption by the SAME owner must not inflate the count */
    tgfx_owner_begin(&kOwnerA);
    tgfx_mesh_create(vtx, 3, idx, 3, kMeshHash);
    tgfx_mesh_create(vtx, 3, idx, 3, kMeshHash);   /* the per-frame re-select */
    tgfx_mesh_create(vtx, 3, idx, 3, kMeshHash);
    tgfx_owner_end();
    tgfx_resource_stats(&m1, &t1);
    OWN_CHECK(m1 - m0 == 1, "re-adopt: 3 creates by one owner -> %d mesh(es), want 1", m1 - m0);
    tgfx_owner_release(&kOwnerA);
    tgfx_owner_flush();
    tgfx_resource_stats(&m1, &t1);
    OWN_CHECK(m1 == m0 && t1 == t0, "re-adopt: after release %d mesh / %d tex left (want 0/0)",
              m1 - m0, t1 - t0);

    /* (4) a span release (the level reset) takes every owner inside the span and no other */
    {   static char kSpan[3];
        tgfx_owner_begin(&kSpan[0]); tgfx_tex_create(1, 1, TGFX_TF_RGBA32, vtx, kTexHash); tgfx_owner_end();
        tgfx_owner_begin(&kSpan[2]); tgfx_mesh_create(vtx, 3, idx, 3, kMeshHash); tgfx_owner_end();
        tgfx_owner_begin(&kOwnerB); tgfx_tex_create(1, 1, TGFX_TF_RGBA32, vtx, kTexHash ^ 1u); tgfx_owner_end();
        tgfx_owner_release_span(&kSpan[0], &kSpan[3]);
        tgfx_owner_flush();
        tgfx_resource_stats(&m1, &t1);
        OWN_CHECK(m1 == m0 && t1 - t0 == 1, "span: after the span release %d mesh / %d tex left (want 0/1)",
                  m1 - m0, t1 - t0);
        tgfx_owner_release(&kOwnerB);
        tgfx_owner_flush();
        tgfx_resource_stats(&m1, &t1);
        OWN_CHECK(t1 == t0, "span: the owner outside the span left %d tex after its release", t1 - t0);
    }

    /* (5) an effect's slot, filled again with what it already holds (its sections were reloaded): alive until it is dropped */
    {   static TGfxMesh a, b;
        const TGfxMesh first = slot_mesh_create(&a, vtx, 3, idx, 3, kMeshHash);
        tgfx_owner_flush();
        slot_mesh_create(&a, vtx, 3, idx, 3, kMeshHash);
        tgfx_owner_flush(); tgfx_owner_flush(); tgfx_owner_flush();
        OWN_CHECK(a == first && tgfx_mesh_hash(a) == kMeshHash, "slot: refilled with the same content, its mesh was freed (handle %d)", (int) a);
        slot_mesh_create(&b, vtx, 3, idx, 3, kMeshHash);
        slot_mesh_drop(&a);
        tgfx_owner_flush();
        OWN_CHECK(a == TGFX_NULL && tgfx_mesh_hash(b) == kMeshHash, "slot: dropping one of two holders freed the mesh (handle %d)", (int) b);
        slot_mesh_drop(&b);
        tgfx_owner_flush();
        tgfx_resource_stats(&m1, &t1);
        OWN_CHECK(m1 == m0, "slot: %d mesh(es) left after the last drop", m1 - m0);
    }

    fprintf(stderr, "[ownertest] 10 checks, %d failure(s) -> %s\n", own_fail, own_fail ? "FAIL" : "PASS");
    return own_fail;
}

/* The light state is dirty whenever the modelview changed (the interpreter's `lights_changed`
 * flag, gfx_pc.cpp:1828-1834): the light coefficients are DERIVED from the modelview, so they must
 * be recomputed before the next draw.
 *
 * NAT_OWED + level: a culled section reached its publish while the state was dirty and did not compute
 * (tgfx_native_stage_culled). The value is the one that publish would have produced, i.e. computed from
 * s_nmtx_stack[level], and it is still exact when somebody reads it because the compute's inputs do not
 * change under the mark:
 *   - a modelview LOAD or MUL (with or without PUSH), NUMLIGHT and LOOKAT set NAT_DIRTY, after which
 *     every coefficient a draw reads is recomputed: the owed value was never observable, drop it;
 *   - POP and PUSH change neither the mark nor the matrix at `level`, except PUSH|PROJECTION after a
 *     POP, which overwrites the popped level without dirtying: computed first;
 *   - a light record changes without dirtying (the draw keeps the OLD light's direction): computed first;
 *   - a second culled section keeps the first one's level (the baseline's cache was clean by then);
 *   - the frame end keeps the mark: the stack persists across frames.
 * Coefficients past the light count can differ from an eager publish; nothing reads those. */
enum { NAT_CLEAN = 0, NAT_DIRTY = 1, NAT_OWED = 2 };
static int    s_nat_mtx_dirty = NAT_DIRTY;
static void   turok_native_light_coeffs(void);

/* CAP-ONCE (item 40). s_nat_pub_valid: s_nat_pub_* already hold what turok_native_publish_lights
 * would write and the backend already received those values; cleared by every write of an input
 * of the publish. s_nat_mp_valid: s_nat_mp is modelview * projection of the current stack top;
 * cleared by every write to the matrix stack, its depth or the projection. */
static int    s_nat_pub_valid;
static float  s_nat_mp[16];
static int    s_nat_mp_valid;

/* Work counters of the culled-section exit (host; TUROK_SELFTEST=cullexit reports them). */
#if !defined(PLATFORM_3DS)
static struct {
    unsigned long staged, staged_culled, exits, publishes, coeffs, dirs, tails, tails_applied;
    unsigned long owed, owed_dropped, owed_used, owed_forced;
} s_cx;
#define CX_COUNT(f) (s_cx.f++)
#else
#define CX_COUNT(f) ((void) 0)
#endif
static inline void turok_native_lights_dirty(void)
{
#if !defined(PLATFORM_3DS)
    if (s_nat_mtx_dirty >= NAT_OWED) CX_COUNT(owed_dropped);
#endif
    s_nat_mtx_dirty = NAT_DIRTY;
}
static inline void turok_native_lights_keep(void)   /* before an input of an owed compute changes */
{
    if (s_nat_mtx_dirty >= NAT_OWED) { CX_COUNT(owed_forced); turok_native_light_coeffs(); }
}
