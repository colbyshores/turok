/* fx_rec_stub.h -- after the effects' files in a tools/test_fx_*.py fixture: the calls the stage makes for a record it is staging, with the
 * mesh, material and matrices the fixture has at hand. */
static TGfxNativeDraw *rec_(TGfxMesh m, const TGfxMaterial *mat, const float *mp)
{
    static TGfxNativeDraw d;
    memset(&d, 0, sizeof d);
    d.mesh = m; d.mat = *mat; d.fx = -1; d.dyn_off = -1;
    memcpy(d.mp, mp, sizeof d.mp);
    return &d;
}
#define turok_fx_grass_collect(m, mat, mp, mv)  turok_fx_grass_collect(rec_(m, mat, mp), mv)
#define turok_fx_light_collect(m, mat, mp, mv)  turok_fx_light_collect(rec_(m, mat, mp), mv)
#define turok_fx_shadow_collect(m, mat, mp, mv) turok_fx_shadow_collect(rec_(m, mat, mp), mv)
