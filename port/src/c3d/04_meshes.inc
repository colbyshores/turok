/* === 04_meshes.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Mesh create, content-hash lookup, in-place update (morph destinations), bounds and the near-plane
 * classifier input.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ meshes ============================ */
TGfxMesh tgfx_mesh_create(const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni, uint64_t content_hash) {
    if (!s_inited) tgfx_init();
    TGfxMesh h = tgfx_mesh_lookup(content_hash);
    if (h != TGFX_NULL) {
        if (tgfx_owner_adopt(TGFX_RES_MESH, (uint32_t) h))
            s_meshes[(int)h - 1].refs++;
        return h;
    }
    {
        /* PD-revision 4: reuse a freed slot so an evict/reload cycle cannot grow this table
         * without bound (the cart cache relocates blocks by design). */
        int id = -1;
        for (int i = 0; i < s_nmesh; i++) if (!s_meshes[i].used) { id = i; break; }
        if (id < 0) {
            if (s_nmesh == s_capmesh) {
                int nc = s_capmesh ? s_capmesh * 2 : 256;
                C3dMesh *nm;
                if (!tgfx_resid_reserve(TGFX_RK_MESH, nc) || !tgfx_resid_reserve(TGFX_RK_SPAN, nc)) {
                    s_reg_fail++; return TGFX_NULL;
                }
                nm = (C3dMesh *)realloc(s_meshes, nc * sizeof(C3dMesh));
                if (!nm) { s_reg_fail++; return TGFX_NULL; }
                s_meshes = nm; s_capmesh = nc;
            }
            id = s_nmesh++;
        }
        {
            C3dMesh *m = &s_meshes[id];
            memset(m, 0, sizeof *m);
            /* Store a linearAlloc (GPU-visible) copy, keyed by content hash. The C3D_BufInfo +
             * retained draw land with S1's 3DS verification. */
            if (nv > 0 && v) {
                m->verts = (TGfxVtxN64 *)linearAlloc((size_t)nv * sizeof(TGfxVtxN64));
                if (m->verts) memcpy(m->verts, v, (size_t)nv * sizeof(TGfxVtxN64));
                m->nv = nv;
            }
            if (ni > 0 && idx) {
                m->idx = (uint16_t *)linearAlloc((size_t)ni * sizeof(uint16_t));
                if (m->idx) memcpy(m->idx, idx, (size_t)ni * sizeof(uint16_t));
                m->ni = ni;
            }
            /* Transactional: a failed vertex or index allocation must not publish a
             * half-built mesh - nv was already recorded above, and the AABB build
             * below reads verts[i] unconditionally, so a NULL verts with nv > 0 was
             * a null dereference and a live-but-incomplete mesh. Roll the slot back
             * and report no mesh; staging then skips the draw as it does for a
             * missing handle, and a later create can retry. */
            if ((nv > 0 && v && !m->verts) || (ni > 0 && idx && !m->idx)) {
                static int s_moomlog;
                if (m->verts) linearFree(m->verts);
                if (m->idx) linearFree(m->idx);
                memset(m, 0, sizeof *m);
                if (s_moomlog++ < 4) plat3dsBootLog("[tgfx3ds] mesh create rolled back (linear alloc failed)");
                return TGFX_NULL;
            }
            /* 3DS-3: the retained BufInfo (see the C3dMesh field note). Built here, once. */
            if (m->verts) {
                int b0, b1, b2;
                BufInfo_Init(&m->bi);
                b0 = BufInfo_Add(&m->bi, (const void *)((const char *)m->verts + 0),
                                 (ptrdiff_t)sizeof(TGfxVtxN64), 1, 0);
                b1 = BufInfo_Add(&m->bi, (const void *)((const char *)m->verts + 8),
                                 (ptrdiff_t)sizeof(TGfxVtxN64), 1, 1);
                b2 = BufInfo_Add(&m->bi, (const void *)((const char *)m->verts + 12),
                                 (ptrdiff_t)sizeof(TGfxVtxN64), 1, 2);
                m->bi_ok = (b0 >= 0 && b1 >= 0 && b2 >= 0);
                if (!m->bi_ok) {
                    char line[128];
                    snprintf(line, sizeof line,
                             "[tgfx3ds] mesh BufInfo REJECTED (pos=%d uv=%d cn=%d)", b0, b1, b2);
                    plat3dsBootLog(line);
                }
            }
            m->hash = content_hash;
            m->used = 1;
            m->refs = 1;
            tgfx_resid_track(TGFX_RK_MESH, id, TGFX_RC_PINNED);   /* the only copy: lives with its owners */
            tgfx_resid_set_bytes(TGFX_RK_MESH, id, TGFX_HEAP_GPU,
                                 (uint32_t) ((size_t) m->nv * sizeof(TGfxVtxN64) + (size_t) m->ni * sizeof(uint16_t)));
            /* PD-revision 3: object-space AABB (bounds the whole vertex array; see tgfx_gl.c). */
            { float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
              for (int i = 0; i < m->nv; i++) {
                  const float p[3] = { (float)m->verts[i].x, (float)m->verts[i].y, (float)m->verts[i].z };
                  for (int k = 0; k < 3; k++) { if (p[k] < mn[k]) mn[k] = p[k]; if (p[k] > mx[k]) mx[k] = p[k]; }
              }
              for (int k = 0; k < 3; k++) { m->mn[k] = mn[k]; m->mx[k] = mx[k]; } }
        }
        /* ★ 3DS-0 DEVICE INSTRUMENT — prove the S1 seam EXECUTES on ARM and measure what its
         * retained table costs the LINEAR heap (where PICA textures live; the tightest FCRAM slice
         * on an Old 3DS, so this number is the budget 3DS-3's draw and 3DS-5's linear-memory rule
         * are judged against). Free unless `debug 1`. With `native s1` on device the world still
         * renders through Fast3D (the native draw is 3DS-1..3), so this table is the ONLY
         * observable of the gate — and it is exactly the table the C3D draw will consume, so
         * "did the seam arm on hardware?" becomes a measurement instead of an assumption. */
        {   extern int g_cfg_debug;
            static unsigned s_creates, s_kb; static int s_logged;
            const unsigned b = (unsigned)((size_t)nv * sizeof(TGfxVtxN64) + (size_t)ni * sizeof(uint16_t));
            s_creates++; s_kb += (b + 1023u) / 1024u;
            if (!s_logged && g_cfg_debug) {
                char line[128];
                s_logged = 1;
                snprintf(line, sizeof line,
                         "[tgfx3ds] seam live: mesh #1 nv=%d ni=%d linear=%uKB total=%uKB",
                         nv, ni, (b + 1023u) / 1024u, s_kb);
                plat3dsBootLog(line);
                (void)s_creates;
            }
        }
        tgfx_owner_adopt(TGFX_RES_MESH, (uint32_t)(id + 1));
        return (TGfxMesh)(id + 1);
    }
}
TGfxMesh tgfx_mesh_lookup(uint64_t content_hash) {
    if (content_hash == 0) return TGFX_NULL;
    for (int i = 0; i < s_nmesh; i++)
        if (s_meshes[i].used && s_meshes[i].hash == content_hash) return (TGfxMesh)(i + 1);
    return TGFX_NULL;
}
/* Morph destination sections (CGeometry__Morph) rewrite the live Vtx array each frame. The retained
 * `verts` copy is exactly what the current draw expands per vertex, so an in-place memcpy is the
 * whole upload; refresh the object-space AABB too. (The retained BufInfo is built once and is not
 * the draw's source today — see the struct comment for the flush a revived BufInfo path would need.) */
void tgfx_mesh_update_verts(TGfxMesh m, const TGfxVtxN64 *v, int nv) {
    int i = (int)m - 1;
    if (!s_inited || i < 0 || i >= s_nmesh || !s_meshes[i].used) return;
    if (!v || nv <= 0 || nv != s_meshes[i].nv || !s_meshes[i].verts) return;
    memcpy(s_meshes[i].verts, v, (size_t)nv * sizeof(TGfxVtxN64));
    s_meshes[i].noretain = 1;   /* rewritten in place: never resident in the linear heap */
    s_meshes[i].str_gen = 0;    /* ... and this frame's streamed copy is the old shape */
    c3d_exp_drop(&s_meshes[i]); /* source verts changed: cached expansion is stale */
    { float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
      for (int j = 0; j < nv; j++) {
          const float p[3] = { (float)v[j].x, (float)v[j].y, (float)v[j].z };
          for (int k = 0; k < 3; k++) { if (p[k] < mn[k]) mn[k] = p[k]; if (p[k] > mx[k]) mx[k] = p[k]; }
      }
      for (int k = 0; k < 3; k++) { s_meshes[i].mn[k] = mn[k]; s_meshes[i].mx[k] = mx[k]; } }
}
void tgfx_mesh_release(TGfxMesh m) {
    int i = (int)m - 1;
    if (i < 0 || i >= s_nmesh || !s_meshes[i].used) return;
    if (--s_meshes[i].refs > 0) return;
    if (s_meshes[i].verts) linearFree(s_meshes[i].verts);
    if (s_meshes[i].idx) linearFree(s_meshes[i].idx);
    c3d_exp_drop(&s_meshes[i]);
    tgfx_resid_untrack(TGFX_RK_MESH, i);
    s_meshes[i].verts = NULL; s_meshes[i].idx = NULL; s_meshes[i].exp = NULL;
    s_meshes[i].used = 0; s_meshes[i].hash = 0; s_meshes[i].refs = 0;
}

/* PD-revision 4 leak probe (TUROK_NATIVE_RESLOG=1): live handle counts. */
void tgfx_resource_stats(int *mesh_live, int *tex_live) {
    int m = 0, t = 0, i;
    for (i = 0; i < s_nmesh; i++) if (s_meshes[i].used) m++;
    for (i = 0; i < s_ntex; i++)  if (s_textures[i].used) t++;
    if (mesh_live) *mesh_live = m;
    if (tex_live)  *tex_live = t;
}

/* PD-revision 3: classify a mesh against the eye plane (see turok_gfx.h). Lives here because the
 * bounds are per-mesh backend state; the clipper itself is shared (tgfx_common.c). */
int tgfx_mesh_near_state(TGfxMesh m, const float *mp) {
    int i = (int)m - 1, nIn = 0, nOut = 0;
    if (mp == NULL || i < 0 || i >= s_nmesh || !s_meshes[i].used) return TGFX_NEAR_IN;
    for (int c = 0; c < 8; c++) {
        const float p[3] = { (c & 1) ? s_meshes[i].mx[0] : s_meshes[i].mn[0],
                             (c & 2) ? s_meshes[i].mx[1] : s_meshes[i].mn[1],
                             (c & 4) ? s_meshes[i].mx[2] : s_meshes[i].mn[2] };
        const float z = p[0]*mp[2] + p[1]*mp[6] + p[2]*mp[10] + mp[14];
        const float w = p[0]*mp[3] + p[1]*mp[7] + p[2]*mp[11] + mp[15];
        if (z + w * (1.0f + TGFX_NEAR_GB) >= 0.0f) nIn++; else nOut++;
        /* #22: both signs seen => STRADDLE regardless of the remaining corners (same expression and float
         * order per corner; only the unused tail is skipped). */
        if (nIn && nOut) return TGFX_NEAR_STRADDLE;
    }
    if (nOut == 0) return TGFX_NEAR_IN;
    if (nIn == 0)  return TGFX_NEAR_BEHIND;
    return TGFX_NEAR_STRADDLE;
}

int tgfx_mesh_is_dynamic(TGfxMesh m) {
    int i = (int)m - 1;
    return i >= 0 && i < s_nmesh && s_meshes[i].noretain;
}

/* Hands back the mesh's object-space AABB by reference: two pointer stores instead of two 12-byte
 * copies, which is what the frustum cull pays per staged draw (246 calls a frame —
 * docs/perf/PMU_COUNTERS_2026-12.md). Returns the vertex count; 0 = no such mesh / no vertices. */
int tgfx_mesh_bounds(TGfxMesh m, const float **pmn, const float **pmx) {
    int i = (int)m - 1;
    if (i < 0 || i >= s_nmesh || !s_meshes[i].used || s_meshes[i].nv <= 0) return 0;
    *pmn = s_meshes[i].mn;
    *pmx = s_meshes[i].mx;
    return s_meshes[i].nv;
}

/* turok_fx.h seam 2b: the mesh's own vertices and indices, read by the water reflection's tessellation (cold). */
int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **idx, int *ni) {
    int i = (int)m - 1;
    if (i < 0 || i >= s_nmesh || !s_meshes[i].used || !s_meshes[i].verts || !s_meshes[i].idx) return 0;
    *v = s_meshes[i].verts; *nv = s_meshes[i].nv;
    *idx = s_meshes[i].idx; *ni = s_meshes[i].ni;
    return 1;
}
