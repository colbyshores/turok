/* === water_bake.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * The capture water_cubes.pak is baked from (PC, build time).
 * tools/make_water_pack.sh runs the PC renderer: TUROK_FXW_REGIONS=<path> writes the level's water regions (one line
 * per triangle: pool, elevation, three corners) and the region signature, which the bake places its probes with;
 * TUROK_FXW_BAKE=<path> TUROK_FXW_BAKE_FRAME=<n> dumps, at render frame n at the overlay point (the world, sky
 * and particles drawn; no weapon, no HUD), the picture, its depth and the world projection; the tool places the
 * camera with TUROK_FARVIS_PATH, takes one capture per view and resamples them into the cube faces.
 * Host only: nothing of it exists in a 3DS build.
 * Not a header; the include order in the host file is load-bearing. */
#if !defined(PLATFORM_3DS)
void tgfx_fx_bake_dump(const char *path, const float proj[16], const float eye[4]);   /* gl/water_gl.inc */
static struct { const char *path; int frame, regions_done; } s_bake = { NULL, -2, 0 };   /* frame: -2 = not asked yet, -1 = no capture */
static void turok_fx_wbake_stage(void)
{
    if (s_bake.frame == -2) {
        const char *f = turokEnv(TENV_FXW_BAKE_FRAME);
        s_bake.path = turokEnv(TENV_FXW_BAKE);
        s_bake.frame = (s_bake.path && f) ? atoi(f) : -1;
    }
    if (!s_bake.regions_done && turokEnv(TENV_FXW_REGIONS) && turokGfxRenderFrame() >= 30) {
        const char *path = turokEnv(TENV_FXW_REGIONS);
        float *tri = (float *) malloc(FXW_REG_MAX * 9 * sizeof(float)), *elev = (float *) malloc(FXW_REG_MAX * sizeof(float));
        uint16_t *pool = (uint16_t *) malloc(FXW_REG_MAX * sizeof(uint16_t));
        uint32_t sig = 0;
        const int n = (tri && elev && pool) ? turok_fx_game_water(tri, elev, pool, FXW_REG_MAX, &sig) : -1;
        FILE *fp = n >= 0 ? fopen(path, "w") : NULL;
        if (fp) {
            int i;
            fprintf(fp, "level %d sig %u n %d\n", s_water.level, sig, n);
            for (i = 0; i < n; i++)
                fprintf(fp, "%u %.3f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f\n", (unsigned) pool[i], elev[i],
                        tri[i * 9], tri[i * 9 + 1], tri[i * 9 + 2], tri[i * 9 + 3], tri[i * 9 + 4], tri[i * 9 + 5],
                        tri[i * 9 + 6], tri[i * 9 + 7], tri[i * 9 + 8]);
            fclose(fp);
            s_bake.regions_done = 1;
        }
        free(tri); free(elev); free(pool);
    }
    if (s_bake.frame < 0 || turokGfxRenderFrame() != s_bake.frame) return;
    turok_fx_view_now();
    turok_native_stage_op(TGFX_STAGE_WATER_BAKE);
}
static void turok_fx_wbake_apply(void)
{
    const float e[4] = { g_turok_fx.eye[0], g_turok_fx.eye[1], g_turok_fx.eye[2], g_turok_fx.sky_valid ? g_turok_fx.sky_h : 1.0e9f };
    fprintf(stderr, "[fxw-bake] level=%d\n", s_water.level);
    tgfx_fx_bake_dump(s_bake.path, g_turok_fx.proj, e);
}
#endif
