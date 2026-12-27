/* fx_mesh_stub.h -- the meshes an effect makes, kept with their geometry for the tools/test_fx_*.py fixtures (handles from 100 on). */
static struct { TGfxVtxN64 *v; uint16_t *i; int nv, ni; uint64_t hash; } s_kept[1024];
static int s_nkept;
static TGfxMesh mesh_keep(const TGfxVtxN64 *v, int nv, const uint16_t *i, int ni, uint64_t h) {
  const int k = s_nkept++ % 1024;
  free(s_kept[k].v); free(s_kept[k].i);
  s_kept[k].v = malloc(nv * sizeof *v); memcpy(s_kept[k].v, v, nv * sizeof *v);
  s_kept[k].i = malloc(ni * sizeof *i); memcpy(s_kept[k].i, i, ni * sizeof *i);
  s_kept[k].nv = nv; s_kept[k].ni = ni; s_kept[k].hash = h;
  return 100 + k; }
static int mesh_kept(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **i, int *ni) {
  const int k = (int) m - 100;
  if (k < 0 || k >= 1024 || !s_kept[k].v) return 0;
  *v = s_kept[k].v; *nv = s_kept[k].nv; *i = s_kept[k].i; *ni = s_kept[k].ni; return 1; }
static uint64_t mesh_kept_hash(TGfxMesh m) { const int k = (int) m - 100; return k < 0 || k >= 1024 ? 0 : s_kept[k].hash; }
