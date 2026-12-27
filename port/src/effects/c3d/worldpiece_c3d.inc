/* === worldpiece_c3d.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * A world piece under a flame's light or a shadow, on the PICA.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ the flames' light (turok_fx.h seam 9) ============================
 * The grass's vertex path with the light's rows; the two textures are the material's own (units 0 and 1). */
static struct { float fx[C3D_FX_ROWS][4]; uint8_t bit, sil, reach, over; } s_fx_ld[TURFX_LIGHT_MAX];
static __attribute__((noinline)) int c3d_fx_light_stage(void)
{
    const TurokFxLightDraw *d = g_turok_fx_light_cur;
    if (!d || s_fx_ld_n >= TURFX_LIGHT_MAX) return -1;
    memcpy(s_fx_ld[s_fx_ld_n].fx, d->fx, sizeof d->fx);
    s_fx_ld[s_fx_ld_n].bit = d->bit; s_fx_ld[s_fx_ld_n].sil = d->sil; s_fx_ld[s_fx_ld_n].reach = d->reach; s_fx_ld[s_fx_ld_n].over = d->over;
    return s_fx_ld_n++;
}
static int c3d_fx_light_ready(int fxl_i)
{
    return fxl_i < 0 || !s_fx_ld[fxl_i].sil || gfx_citro3d_sil_tex(s_fx_ld[fxl_i].sil - 1) != NULL;
}
static __attribute__((noinline)) void c3d_fx_light_apply(int fxl_i)
{
    const u32 bit = s_fx_ld[fxl_i].bit;
    if (s_fx_ld[fxl_i].sil) {        /* unit 0 = the outline */
        const void *t = gfx_citro3d_sil_tex(s_fx_ld[fxl_i].sil - 1);
        if (s_bind0_tex != t) {
            C3D_TexBind(0, (C3D_Tex *) t);
            s_bind0_tex = t; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
        }
    }
    if (s_fx_ld[fxl_i].reach) { if (s_fx_sten) c3d_fx_stencil_off(); }      /* the outline image has no stencil */
    else c3d_fx_stencil_on((int) bit, s_fx_ld[fxl_i].over);
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    c3d_fx_upload(3, (const float (*)[4]) s_fx_ld[fxl_i].fx);
}
