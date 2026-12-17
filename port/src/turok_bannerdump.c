/*
 * turok_bannerdump.c -- host-only scene dump for the animated HOME Menu banner (banner/).
 *
 * TUROK_BANNER_DUMP=<dir> writes what the native renderer is asked to draw, in the engine's own
 * numbers, so banner/build_banner.py can rebuild the zoom-to-logo shot (warp 32003) without a
 * second parser of the cart formats:
 *
 *   <dir>/tex_<hash>.bin    once per texture create:  u32 w, u32 h, u32 fmt, then the texels
 *                           exactly as tgfx_tex_create received them (RGBA32 = 4 B/texel,
 *                           IA8/I8 = 1 B/texel, RGBA16/IA16 = 2 B/texel)
 *   <dir>/mesh_<hash>.bin   once per mesh create:     u32 nv, u32 ni, nv x TGfxVtxN64, ni x u16
 *   <dir>/frame_<n>.bin     per render frame:         a stream of records (see tbd_rec_* below)
 *
 * The world matrices are the native modelview stack top (model -> world: Turok folds the view into
 * the projection, camera.c `m_mfProjection = View * Persp * FlipX`), the projection is recorded once
 * per frame, both in the interpreter's flat row-vector layout (v' = v * M).
 *
 * Unset, every entry point returns after one cached test. Never compiled into the 3DS build.
 */
#if defined(PLATFORM_PORT) && !defined(PLATFORM_3DS)

#include "turok_gfx.h"
#include "turok_bannerdump.h"
#include "turok_env.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TBD_REC_DRAW = 2, TBD_REC_DYN = 3 };

static int         s_on = -1;
static const char *s_dir;
static FILE       *s_frame_fp;
static unsigned    s_frame_cur = 0xFFFFFFFFu;

unsigned tgfx_native_frame_no(void);

static int tbd_enabled(void)
{
    if (s_on < 0) {
        s_dir = turokEnv(TENV_BANNER_DUMP);
        s_on = (s_dir && *s_dir) ? 1 : 0;
    }
    return s_on;
}


static FILE *tbd_frame(void)
{
    static int s_cc_done;
    if (!s_cc_done) {   /* the combiner selector table, once: cc.bin = TGFX_CC_COUNT x 16 bytes */
        char path[1024];
        FILE *cf;
        snprintf(path, sizeof path, "%s/cc.bin", s_dir);
        if ((cf = fopen(path, "wb")) != NULL) {
            fwrite(g_turok_cc_selectors, 16, TGFX_CC_COUNT, cf);
            fclose(cf);
        }
        s_cc_done = 1;
    }
    unsigned f = tgfx_native_frame_no();
    if (f != s_frame_cur || !s_frame_fp) {
        char path[1024];
        if (s_frame_fp) fclose(s_frame_fp);
        snprintf(path, sizeof path, "%s/frame_%05u.bin", s_dir, f);
        s_frame_fp = fopen(path, "ab");
        s_frame_cur = f;
    }
    return s_frame_fp;
}

static int tbd_exists(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

void tbd_tex(uint64_t hash, int w, int h, int fmt, const void *texels)
{
    char path[1024];
    FILE *fp;
    size_t bpp;
    uint32_t hdr[3];
    if (!tbd_enabled() || !texels || w <= 0 || h <= 0) return;
    snprintf(path, sizeof path, "%s/tex_%016llx.bin", s_dir, (unsigned long long) hash);
    if (tbd_exists(path)) return;
    bpp = (fmt == TGFX_TF_RGBA32) ? 4 : (fmt == TGFX_TF_IA8 || fmt == TGFX_TF_I8) ? 1 : 2;
    fp = fopen(path, "wb");
    if (!fp) return;
    hdr[0] = (uint32_t) w; hdr[1] = (uint32_t) h; hdr[2] = (uint32_t) fmt;
    fwrite(hdr, sizeof hdr, 1, fp);
    fwrite(texels, bpp, (size_t) w * (size_t) h, fp);
    fclose(fp);
}

void tbd_mesh(uint64_t hash, const TGfxVtxN64 *v, int nv, const uint16_t *idx, int ni)
{
    char path[1024];
    FILE *fp;
    uint32_t hdr[2];
    if (!tbd_enabled() || !v || nv <= 0) return;
    snprintf(path, sizeof path, "%s/mesh_%016llx.bin", s_dir, (unsigned long long) hash);
    if (tbd_exists(path)) return;
    fp = fopen(path, "wb");
    if (!fp) return;
    hdr[0] = (uint32_t) nv; hdr[1] = (uint32_t) ((ni > 0 && idx) ? ni : 0);
    fwrite(hdr, sizeof hdr, 1, fp);
    fwrite(v, sizeof *v, (size_t) nv, fp);
    if (hdr[1]) fwrite(idx, sizeof *idx, (size_t) ni, fp);
    fclose(fp);
}

/* Common material block of a draw record. */
static void tbd_put_mat(FILE *fp, const TGfxMaterial *mat, const TGfxDrawState *st)
{
    uint64_t th = mat->tex ? tgfx_tex_hash(mat->tex) : 0;
    fwrite(&th, 8, 1, fp);
    fwrite(&mat->key.combine, 2, 1, fp);
    fwrite(&mat->key.render, 2, 1, fp);
    fwrite(&mat->key.flags, 4, 1, fp);
    fwrite(mat->prim, 4, 1, fp);
    fwrite(mat->env, 4, 1, fp);
    fwrite(&mat->tex_scale_s, 4, 1, fp);
    fwrite(&mat->tex_scale_t, 4, 1, fp);
    fwrite(&mat->tex_q_s, 4, 1, fp);
    fwrite(&mat->tex_q_t, 4, 1, fp);
    fwrite(st->fog, 4, 1, fp);
    fwrite(&st->fmul, 2, 1, fp);
    fwrite(&st->foff, 2, 1, fp);
    fwrite(&st->gf, 1, 1, fp);
    fwrite(&st->df, 1, 1, fp);
    fwrite(&st->dt, 1, 1, fp);
    fwrite(&st->du, 1, 1, fp);
    fwrite(&st->cy2, 1, 1, fp);
    fwrite(&st->dc, 1, 1, fp);
    fwrite(&st->zm, 1, 1, fp);
    fwrite(&st->dsp, 1, 1, fp);
}

/* Draw of a static mesh: record order is the stage order, `culled` is the engine's own verdict. */
void tbd_draw(TGfxMesh m, const TGfxMaterial *mat, const TGfxDrawState *st, const float mv[16],
              const float proj[16], int culled, int nlights, const float (*lcoeff)[3],
              const uint8_t (*lcol)[3], int lookat_en, const float (*lookat)[3])
{
    FILE *fp;
    uint32_t tag = TBD_REC_DRAW;
    uint64_t mh;
    uint32_t c = (uint32_t) culled;
    if (!tbd_enabled() || !(fp = tbd_frame())) return;
    mh = tgfx_mesh_hash(m);
    fwrite(&tag, 4, 1, fp);
    fwrite(&mh, 8, 1, fp);
    fwrite(&c, 4, 1, fp);
    fwrite(mv, 4, 16, fp);
    fwrite(proj, 4, 16, fp);
    tbd_put_mat(fp, mat, st);
    {   /* the stage-time light set (object space, ambient last) and the texgen look-at axes */
        float    c[8][3] = {{0}};
        uint8_t  k[8][3] = {{0}};
        float    la[2][3] = {{0}};
        uint32_t n = (uint32_t) (nlights < 0 ? 0 : nlights > 8 ? 8 : nlights), le = (uint32_t) lookat_en;
        if (n) { memcpy(c, lcoeff, n * sizeof c[0]); memcpy(k, lcol, n * sizeof k[0]); }
        if (lookat) memcpy(la, lookat, sizeof la);
        fwrite(&n, 4, 1, fp); fwrite(c, sizeof c, 1, fp); fwrite(k, sizeof k, 1, fp);
        fwrite(&le, 4, 1, fp); fwrite(la, sizeof la, 1, fp);
    }
}

void tbd_dyn(const TGfxVtxDyn *v, int nv, const TGfxMaterial *mat, int prim, const TGfxDrawState *st,
             const float mv[16], const float proj[16])
{
    FILE *fp;
    uint32_t tag = TBD_REC_DYN, n = (uint32_t) nv, p = (uint32_t) prim;
    if (!tbd_enabled() || !(fp = tbd_frame())) return;
    fwrite(&tag, 4, 1, fp);
    fwrite(&n, 4, 1, fp);
    fwrite(&p, 4, 1, fp);
    fwrite(mv, 4, 16, fp);
    fwrite(proj, 4, 16, fp);
    tbd_put_mat(fp, mat, st);
    fwrite(v, sizeof *v, (size_t) nv, fp);
}

#endif /* PLATFORM_PORT && !PLATFORM_3DS */
