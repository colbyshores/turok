/* === heat_c3d.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The heat warp on the PICA.
 * Not a header; the include order in the host file is load-bearing. */

/* ============================ the heat warp (turok_fx.h seam 6) ============================
 * A TGFX_MF_HEAT draw samples the scene copy (gfx_citro3d.cpp, unit 0 in projective mode) at its displaced
 * screen position and gates its alpha with the noise texture on unit 1 (texcoord1). The vertex program's fx
 * block for it is built at stage time from the draw's side-table entry and the viewport it is queued with. */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    const void *noise;           /* the noise texture's C3D_Tex */
} C3dFxHeat;
static C3dFxHeat s_fx_hd[TURFX_HEAT_MAX];

/* The scene copy is the 240x400 portrait target copied raw into a 256x512 texture. Its rows are the panel's
 * columns (c3d_top_fb_word): memory row r = landscape x, and a texture's memory row r is t = 1 - r/512 (the
 * native program's 1 - v), so viewport y (= 400 - landscape x) maps to t = (y + 112) / 512; viewport x is
 * the memory column, s = x / 256. The portrait viewport is applyViewport's, from the same logical rect. */
static __attribute__((noinline)) int c3d_fx_heat_stage(void)
{
    const TurokFxHeatDraw *h = g_turok_fx_heat_cur;
    C3dFxHeat *e;
    float us = 1.0f, vs = 1.0f, vx = 0.0f, vy = 0.0f, vw = 240.0f, vh = 400.0f;
    TGfxTex noise;
    if (!h || s_fx_hd_n >= TURFX_HEAT_MAX) return -1;
    noise = turok_fx_heat_noise_tex();
    e = &s_fx_hd[s_fx_hd_n];
    if (noise == TGFX_NULL || !tgfx_c3d_tex_gpu(noise, &e->noise, &us, &vs) || !e->noise) return -1;
    if (s_vp[2] > 0 && s_vp[3] > 0) {
        int lx = s_vp[0], ly = s_vp[1], lw = s_vp[2], lh = s_vp[3], py;
        if (lx + lw > 400) lw = 400 - lx;
        if (ly + lh > 240) lh = 240 - ly;
        py = 400 - (lx + lw);
        if (py < 0) py = 0;
        vx = (float) ly; vy = (float) py; vw = (float) lh; vh = (float) lw;
    }
    memset(e->fx, 0, sizeof e->fx);
    e->fx[0][0] = 0.5f * vw * (1.0f / 256.0f); e->fx[0][3] = (vx + 0.5f * vw) * (1.0f / 256.0f);
    e->fx[1][1] = 0.5f * vh * (1.0f / 512.0f); e->fx[1][3] = (vy + 0.5f * vh + 112.0f) * (1.0f / 512.0f);
    memcpy(e->fx[2], h->wave[0], sizeof e->fx[2]);
    memcpy(e->fx[3], h->wave[1], sizeof e->fx[3]);
    /* screen-up is +s over the portrait width, screen-right is -t over the portrait height */
    e->fx[4][0] = h->disp[0] * vw * (1.0f / 256.0f); e->fx[4][1] = -h->disp[1] * vh * (1.0f / 512.0f);
    e->fx[4][2] = h->disp[2] * vw * (1.0f / 256.0f); e->fx[4][3] = -h->disp[3] * vh * (1.0f / 512.0f);
    memcpy(e->fx[5], h->ramp, sizeof e->fx[5]);
    memcpy(e->fx[6], h->noise, sizeof e->fx[6]);
    c3d_tex_hold(noise);
    return s_fx_hd_n++;
}

/* Replay time, before anything is touched: a heat draw without this eye's copy is not drawn. */
static int c3d_fx_heat_ready(int fxh_i)
{
    return fxh_i < 0 || gfx_citro3d_scene_copy_tex() != NULL;
}

/* Replay time, after the plan is applied: unit 0 = the copy, unit 1 = the noise, the fx block. */
static __attribute__((noinline)) void c3d_fx_heat_apply(int fxh_i)
{
    const C3dFxHeat *e = &s_fx_hd[fxh_i];
    C3D_Tex *copy = (C3D_Tex *) gfx_citro3d_scene_copy_tex();
    if (copy && s_bind0_tex != copy) {
        C3D_TexBind(0, copy);
        s_bind0_tex = copy; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
    }
    if (s_fx_u1 != e->noise) {
        C3D_TexSetWrap((C3D_Tex *) e->noise, GPU_REPEAT, GPU_REPEAT);
        C3D_TexSetFilter((C3D_Tex *) e->noise, GPU_LINEAR, GPU_LINEAR);
        C3D_TexBind(1, (C3D_Tex *) e->noise);
        s_fx_u1 = e->noise;
    }
    s_fx_u1_sky = 1;                 /* unit 1 holds an effect texture: the white one goes back after the run */
    c3d_fx_upload(2, (const float (*)[4]) e->fx);
}
