/* === water_c3d.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The water on the PICA: the sky in the water's own draw (fx_water 1 and 3), and the overlay draws: the mirror image, the
 * baked map or the wobble.
 * Not a header; the include order in the host file is load-bearing. */

/* One entry per water draw of the frame, named by the draw's record (C3dNatMat.fx_i). */
typedef struct {
    float       fx[C3D_FX_ROWS][4];   /* the vertex program's fx block (see tgfx_native.v.pica); rows 6 to 8 unused */
    uint32_t    wlit;            /* the draw's shade as an ABGR constant (C3D_S_WLIT) */
    const void *sky;             /* the sky's C3D_Tex */
} C3dFxWater;
static C3dFxWater s_fx_wd[TURFX_WATER_MAX];

/* The sky as the water reflects it: the game's texture with a mip chain. On far water the reflected uv runs through many texels a
 * pixel, and without smaller levels each one misses the texture cache. A pack's sky has its chain and is used as it is. */
static struct { C3D_Tex t; uint64_t of; } s_fx_sky[2];   /* this sky's and the last one's (a queued frame may still name it) */
static int s_fx_sky_at;
static int c3d_fx_sky(const void **sky, float *us, float *vs)
{
    const uint64_t of = tgfx_tex_hash(g_turok_fx.sky_tex);
    const C3D_Tex *s;
    int i, l = 0;
    if (!tgfx_c3d_tex_gpu(g_turok_fx.sky_tex, sky, us, vs) || !*sky) return 0;
    s = (const C3D_Tex *) *sky;
    if (s->maxLevel || s->fmt != GPU_RGBA8 || !of) return 1;
    for (i = 0; i < 2; i++) if (s_fx_sky[i].of == of) { *sky = &s_fx_sky[i].t; return 1; }
    while ((s->width >> (l + 1)) >= 8 && (s->height >> (l + 1)) >= 8) l++;
    if (!l) return 1;
    {   const C3D_TexInitParams prm = { s->width, s->height, (u8) l, GPU_RGBA8, GPU_TEX_2D, false };
        i = s_fx_sky_at ^ 1;
        if (s_fx_sky[i].of) C3D_TexDelete(&s_fx_sky[i].t);
        s_fx_sky[i].of = 0;
        if (!C3D_TexInitWithParams(&s_fx_sky[i].t, NULL, prm)) return 1; }
    memcpy(s_fx_sky[i].t.data, s->data, s->size);
    C3D_TexGenerateMipmap(&s_fx_sky[i].t, GPU_TEXFACE_2D);
    C3D_TexFlush(&s_fx_sky[i].t);
    C3D_TexSetFilterMipmap(&s_fx_sky[i].t, GPU_LINEAR);
    s_fx_sky[i].of = of;
    s_fx_sky_at = i;
    *sky = &s_fx_sky[i].t;
    return 1;
}

/* The shade the vertex program would have produced for the first vertex (the section is flat, so every
 * vertex has the same normal), from the draw's frozen light set: ambient + sum max(n.dir/127, 0) * col. */
static uint32_t c3d_fx_water_shade(const C3dLitSet *lit, uint32_t flags, const TGfxVtxN64 *v0)
{
    float c[3];
    int i, k;
    if ((flags & TGFX_MF_LIGHTING) && lit->n > 1) {
        int nr[3];
        for (k = 0; k < 3; k++) {            /* a baked colour lit as a normal is clamped, as in the vertex program */
            nr[k] = (flags & TGFX_MF_LITBAKED) ? v0->cn.rgba[k] : v0->cn.nrm[k];
            if (nr[k] > 127) nr[k] = 127;
        }
        const float n0 = (float) nr[0] * (1.0f / 127.0f);
        const float n1 = (float) nr[1] * (1.0f / 127.0f);
        const float n2 = (float) nr[2] * (1.0f / 127.0f);
        int ndir = lit->n - 1;
        if (ndir > 4) ndir = 4;
        for (k = 0; k < 3; k++) c[k] = lit->amb[k];
        for (i = 0; i < ndir; i++) {
            float d = lit->dir[i][0] * n0 + lit->dir[i][1] * n1 + lit->dir[i][2] * n2;
            if (TURFX_LT(0.0f, d)) for (k = 0; k < 3; k++) c[k] += d * lit->col[i][k];
        }
    } else {
        for (k = 0; k < 3; k++) c[k] = (float) v0->cn.rgba[k];
    }
    {   int32_t q[3];   /* clamped after the conversion, in integers: no vcmp/vmrs, no vcvt */
        for (k = 0; k < 3; k++) {
            q[k] = turok_fx_f2i(c[k]);   /* nearest */
            if (q[k] < 0) q[k] = 0;
            if (q[k] > 255) q[k] = 255;
        }
        return 0xFF000000u | ((uint32_t) q[2] << 16) | ((uint32_t) q[1] << 8) | (uint32_t) q[0];
    }
}

/* Stage time, before the plan is chosen: can this water draw take the reflection now? The canonical
 * material loses TGFX_MF_WATER when it cannot (no side-table entry, sky not published, sky texture not
 * resident), so the plan and the draw stay the ordinary ones. */
static void c3d_fx_water_admit(TGfxMaterial *m)
{
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f;
    if (!g_turok_fx_water_cur || !g_turok_fx.sky_valid || s_fx_wd_n >= TURFX_WATER_MAX
        || !c3d_fx_sky(&sky, &us, &vs))
        m->key.flags &= ~(uint32_t) TGFX_MF_WATER;
}

/* Stage time, after the plan: fill the draw's entry. Returns its index, -1 when the plan took no
 * reflection (the water flag is then inert for this draw). */
static __attribute__((noinline)) int c3d_fx_water_stage(const C3dMatPlan *p, const C3dLitSet *lit, const TGfxMaterial *m, const void *v, int vf)
{
    const TurokFxFrame *f = &g_turok_fx;
    const TurokFxWaterDraw *w = g_turok_fx_water_cur;
    C3dFxWater *e;
    float us = 1.0f, vs = 1.0f;
    int i;
    if (!p->water || !w || vf != TGFX3DS_VF_MESH || !v) return -1;
    e = &s_fx_wd[s_fx_wd_n];
    if (!c3d_fx_sky(&e->sky, &us, &vs)) return -1;
    for (i = 0; i < 3; i++) memcpy(e->fx[i], w->model[i], sizeof e->fx[i]);
    e->fx[3][0] = f->eye[0]; e->fx[3][1] = f->eye[1]; e->fx[3][2] = f->eye[2]; e->fx[3][3] = f->sky_h;
    turok_fx_sky_affine(us, vs, 1, e->fx[4]);
    e->fx[5][0] = TURFX_WATER_STRENGTH * f->sky_tint[0];
    e->fx[5][1] = TURFX_WATER_STRENGTH * f->sky_tint[1];
    e->fx[5][2] = TURFX_WATER_STRENGTH * f->sky_tint[2];
    e->fx[5][3] = 0.0f;
    memset(e->fx[6], 0, sizeof e->fx[6]);
    e->wlit = c3d_fx_water_shade(lit, m->key.flags, (const TGfxVtxN64 *) v);
    c3d_tex_hold(f->sky_tex);
    return s_fx_wd_n++;
}

/* Replay time, before the plan is applied: the WLIT constant the plan's stage reads. */
static void c3d_fx_water_preapply(int fx_i)
{
    if (fx_i >= 0) s_fx_wlit_abgr = s_fx_wd[fx_i].wlit;
}

/* Replay time, after the plan is applied: unit 1 and the vertex program's fx block. For a draw that is
 * not water this only undoes what the last water draw left (and is two tests otherwise). */
static __attribute__((noinline)) void c3d_fx_water_apply(int fx_i)
{
    if (fx_i >= 0) {
        const C3dFxWater *e = &s_fx_wd[fx_i];
        if (s_fx_u1 != e->sky) {
            C3D_TexSetWrap((C3D_Tex *) e->sky, GPU_REPEAT, GPU_REPEAT);
            C3D_TexSetFilter((C3D_Tex *) e->sky, GPU_LINEAR, GPU_LINEAR);
            C3D_TexBind(1, (C3D_Tex *) e->sky);
            s_fx_u1 = e->sky;
        }
        s_fx_u1_sky = 1;
        c3d_fx_upload(1, (const float (*)[4]) e->fx);
        return;
    }
    if (s_upl_fx_on) c3d_fx_upload(0, NULL);
    /* A unit with a texture bound is sampled by every fragment after it: leave a small one. Never NULL on units 1 and 2: citro3d's
     * C3D_TexBind reads the texture's type there, so a NULL is a data abort on the console (the emulator reads 0 and carries on).
     * White is also what the rest of the frame has on unit 2 (gfx_citro3d.cpp setupPipeline). */
    if (s_fx_u2 || s_fx_u1_sky) {
        C3D_Tex *white = tgfx_c3d_white_tex();
        if (white && s_fx_u2) C3D_TexBind(2, white);
        if (white && s_fx_u1_sky) { C3D_TexBind(1, white); s_fx_u1 = white; }
        s_fx_u2 = s_fx_u1_sky = 0;
    }
}

/* ---- the overlay ----
 * The group's draw (TGFX_MF_WREFL). Unit 0, the only one that divides per pixel (the divisor rides texcoord0w) = the mirror image,
 * the group's baked map, or, for the wobble's own draw (WR_WARP), the scene copy; unit 1 = the sky plane. */
typedef struct {
    float       fx[C3D_FX_ROWS][4];
    const void *sky;             /* unit 1 */
    uint8_t     program;         /* c3d_fx_upload's: 4 = the mirror or the sky alone, 5 = the baked map, 6 = the wobble */
    uint8_t     image;           /* 4: unit 0 is the mirror image */
    C3D_Tex     map;             /* 5: unit 0, the map with a projective header */
} C3dFxWrefl;
static C3dFxWrefl s_fx_rd[TURFX_WREFL_MAX];

/* The rows that map the screen onto the scene copy; the mirror image is half its size in a texture half as large, so both share the units.
 * s runs along the panel's 240 lines (over 256), t along its 400 columns (over 512). Returns the panel's column count. */
static float c3d_fx_scene_rows(float fx[C3D_FX_ROWS][4])
{
    float vx = 0.0f, vy = 0.0f, vw = 240.0f, vh = 400.0f;
    if (s_vp[2] > 0 && s_vp[3] > 0) {   /* the heat warp's portrait mapping of the copy */
        int lx = s_vp[0], ly = s_vp[1], lw = s_vp[2], lh = s_vp[3], py;
        if (lx + lw > 400) lw = 400 - lx;
        if (ly + lh > 240) lh = 240 - ly;
        py = 400 - (lx + lw);
        if (py < 0) py = 0;
        vx = (float) ly; vy = (float) py; vw = (float) lh; vh = (float) lw;
    }
    fx[3][0] = 0.5f * vw * (1.0f / 256.0f); fx[3][3] = (vx + 0.5f * vw) * (1.0f / 256.0f);
    fx[4][1] = 0.5f * vh * (1.0f / 512.0f); fx[4][3] = (vy + 0.5f * vh + 112.0f) * (1.0f / 512.0f);
    return vh;
}
/* Shifts are A * (panel columns) / w pixels along both axes, as the GL program's A * (target width) / w. */
static void c3d_fx_wobble_rows(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3])
{
    const float vh = c3d_fx_scene_rows(e->fx);
    e->fx[5][0] = w->wobble * vh * (1.0f / 256.0f);
    e->fx[5][1] = w->wobble * vh * (1.0f / 512.0f);
    /* the waves run in world space: the program's fxq * the group's origin, so they pass from cell to cell */
    e->fx[5][2] = w->phase + org[0] * 0.0071f + org[2] * 0.0043f;
    e->fx[5][3] = -1.7f * w->phase - org[0] * 0.0049f + org[2] * 0.0062f;
    e->fx[6][0] = w->reach[0]; e->fx[6][1] = w->reach[1];
}
static void c3d_fx_mirror_rows(C3dFxWrefl *e, const TurokFxWaterOverlay *w)
{
    const float vh = c3d_fx_scene_rows(e->fx);
    e->fx[2][0] = w->ripple * vh * (1.0f / 256.0f);
    e->fx[2][1] = w->ripple * vh * (1.0f / 512.0f);
    e->fx[2][2] = -112.0f / 512.0f;
}
/* 0 = the map has no image: the plan expects one. */
static int c3d_fx_cube_rows(C3dFxWrefl *e, const TurokFxWaterOverlay *w, const float org[3])
{
    const TurokFxWaterCube *q = &w->of.cube;
    const void *t = NULL;
    float us, vs;
    int i;
    if (!tgfx_c3d_tex_gpu(q->map, &t, &us, &vs) || !t) return 0;
    e->map = *(const C3D_Tex *) t;
    e->map.param = (e->map.param & ~GPU_TEXTURE_MODE(7)) | GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
    C3D_TexSetWrap(&e->map, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    c3d_tex_hold(q->map);
    e->fx[2][0] = 2.0f * w->ripple; e->fx[2][2] = w->strength;
    e->fx[5][3] = q->clear[0];
    e->fx[6][2] = q->lid[0] - org[1] * q->lid[1]; e->fx[6][3] = q->lid[1];
    for (i = 0; i < 4; i++) e->fx[7][i] = q->box[i] - org[(i & 1) * 2];
    for (i = 0; i < 3; i++) e->fx[8][i] = q->cap[i] - org[i];
    e->fx[8][3] = q->clear[1];
    return 1;
}

static __attribute__((noinline)) int c3d_fx_wrefl_stage(const TGfxMaterial *m)
{
    const TurokFxWaterOverlay *w = g_turok_fx_water_over;
    const TurokFxFrame *f = &g_turok_fx;
    C3dFxWrefl *e;
    const void *sky = NULL;
    float us = 1.0f, vs = 1.0f, org[3], aff[4];
    int i;
    if (!w || !w->w || s_fx_rd_n >= TURFX_WREFL_MAX) return -1;
    e = &s_fx_rd[s_fx_rd_n];
    memset(e, 0, sizeof *e);
    if (f->sky_valid) c3d_fx_sky(&sky, &us, &vs);
    if (!sky) {   /* no sky this frame: a small white texture tinted by a zero sky tint */
        sky = tgfx_c3d_white_tex();
        if (!sky) return -1;
    }
    e->sky = sky;
    /* the group's object space: world minus its origin (the rows are a translation) */
    for (i = 0; i < 3; i++) org[i] = w->w->model[i][3];
    e->fx[0][0] = f->eye[0] - org[0]; e->fx[0][1] = f->eye[1] - org[1]; e->fx[0][2] = f->eye[2] - org[2];
    if (m->key.flags & TGFX_MF_WR_WARP) {        /* a draw of its own under the reflection */
        e->program = 6;
        c3d_fx_wobble_rows(e, w, org);
        return s_fx_rd_n++;
    }
    e->fx[0][3] = f->sky_h - org[1];
    turok_fx_sky_affine(us, vs, 1, aff);           /* uv = world.xz * a + b = obj.xz * a + (b + org.xz * a) */
    e->fx[1][0] = aff[0]; e->fx[1][1] = aff[1]; e->fx[1][2] = aff[2] + org[0] * aff[0]; e->fx[1][3] = aff[3] + org[2] * aff[1];
    e->fx[2][3] = w->phase;
    if (w->method == TURFX_OVER_CUBE) {
        e->program = 5;
        if (!c3d_fx_cube_rows(e, w, org)) return -1;
    } else {
        e->program = 4;
        e->image = w->method == TURFX_OVER_MIRROR && w->of.mirror.image;
        c3d_fx_mirror_rows(e, w);
    }
    if (f->sky_valid) c3d_tex_hold(f->sky_tex);
    return s_fx_rd_n++;
}

static int c3d_fx_wrefl_ready(int fxw_i)
{
    return fxw_i < 0 || ((s_fx_rd[fxw_i].program != 6 || gfx_citro3d_scene_copy_tex() != NULL)
                         && (!s_fx_rd[fxw_i].image || gfx_citro3d_mirror_tex() != NULL));
}

static __attribute__((noinline)) void c3d_fx_wrefl_apply(int fxw_i, const C3D_Mtx *tf)
{
    C3dFxWrefl *e = &s_fx_rd[fxw_i];
    if (e->program != 4 || e->image) {
        const void *t = e->program == 5 ? (const void *) &e->map : e->program == 6 ? gfx_citro3d_scene_copy_tex() : gfx_citro3d_mirror_tex();
        if (s_bind0_tex != t) {
            C3D_TexBind(0, (C3D_Tex *) t);
            s_bind0_tex = t; s_bind0_ws = -1; s_bind0_wt = -1; s_bind0_f = -1;
        }
    }
    if (e->program != 6) {           /* the wobble does not read unit 1 */
        if (s_fx_u1 != e->sky) {
            C3D_TexSetWrap((C3D_Tex *) e->sky, GPU_REPEAT, GPU_REPEAT);
            C3D_TexSetFilter((C3D_Tex *) e->sky, GPU_LINEAR, GPU_LINEAR);
            C3D_TexBind(1, (C3D_Tex *) e->sky);
            s_fx_u1 = e->sky;
        }
        s_fx_u1_sky = 1;             /* unit 1 holds an effect texture: the white one goes back after the run */
    }
    if (e->program == 4) { e->fx[7][2] = tf->r[1].z; e->fx[7][3] = tf->r[1].w; }   /* the eye's parallax (gfx_citro3d.cpp buildTransform; 0 = none) */
    c3d_fx_upload(e->program, (const float (*)[4]) e->fx);
}
