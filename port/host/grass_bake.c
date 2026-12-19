/* grass_bake.c -- the ground-detail mask bake: host developer builds only (port/include/turok_grassbake.h).
 *
 * One process bakes one cart level (tools/ground/make_ground_pack.sh runs one per level):
 *   1. the game loads the level (TUROK_WARP); after it settles, scene.c's environment pass TOURS it: every grid
 *      section in index order, each until all of its static instances have drawn and nothing new was seen for two
 *      frames (at most TOUR_MAX_FRAMES), every static and simple instance drawn whatever the camera sees; then the
 *      OBJECT PHASE: every level object (animated instance: doors, key floors, platforms...) drawn still in its
 *      placed pose until each one drew (at most OBJ_MAX_FRAMES);
 *   2. the ground detail module reports every decompressed section (its floor triangles), every staged world draw
 *      (water surfaces with their triangles, solids with theirs, other ground) and every grass instance (its runtime
 *      key: the shell mesh's world box), each with the drawing instance's active flags, and the counts the coverage
 *      report needs;
 *   3. at the end it makes each grass instance's mask (64 x 64 over its world square, 128 x 128 over the 900-unit
 *      floors: 0 where a solid's top or other ground lies within the blades' reach, a noisy feather toward ground
 *      that is not grass, the under-water density texel by texel where the visible surface is not flat) and its
 *      VISIBLE water height, pairing the grass only with what some region shows together with it, writes the
 *      level's intermediate (GRB2, below) to $TUROK_GRASS_BAKE and exits.
 * tools/test_ground_bake.py runs this file on a made-up level, one case per class.
 * tools/ground/build_ground_pack.py merges the levels, keeps only the masks that are not all-grass, compresses them
 * and writes grass_masks.pak (format: port/src/common/09_fxgrass.inc, "the baked masks").
 *
 * Deterministic: the tour order is the grid order, the frame pacing is fixed (TUROK_FPS=0), the records are kept in
 * first-seen order and the writer sorts nothing it did not see in that order. Never in a 3DS build (not in port/src,
 * not in Makefile.3ds) and never in a TUROK_DEV=0 build (tools/build_port.sh compiles port/host/ only for dev). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "turok_env.h"
#include "turok_gfx.h"
#include "turok_grassbake.h"

/* The mask's side: 64 texels, 128 over a ground instance wider than MASK_BIG_SIZE (the jungle's 900-unit floors), so
 * a texel stays near 5.6-7.5 units: at 64 a 938-unit instance had 14.7-unit texels, and a slab's mask (its footprint
 * plus the one-texel margin the bilinear sample needs) cut a bald field around it. */
#define MASK_W          64
#define MASK_MAX        128
#define MASK_BIG_SIZE   480.0f
#define TOUR_SETTLE     40        /* environment passes in the level before the tour starts */
#define TOUR_MIN_FRAMES 4
#define TOUR_MAX_FRAMES 40
#define NO_WATER        (-1.0e6f)

/* ------------------------------------------------------------------ small growable arrays */
#define GROW(arr, n, cap) do { if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 64; \
    (arr) = realloc((arr), (size_t) (cap) * sizeof *(arr)); if (!(arr)) { fprintf(stderr, "[grassbake] out of memory\n"); exit(3); } } } while (0)

static int s_on = -1, s_want_level = -1;
static char s_path[512];
/* TUROK_GRASS_BAKE=<file>[@level]: with @level the tour waits for that cart level (a warp may pass through another
 * level first: that one is never written as this one). */
int turok_grassbake_on(void)
{
    if (s_on < 0) {
        const char *e = turokEnv(TENV_GRASS_BAKE), *at;
        s_on = e && *e;
        if (s_on) {
            snprintf(s_path, sizeof s_path, "%s", e);
            at = strrchr(s_path, '@');
            if (at && at[1]) { s_want_level = atoi(at + 1); s_path[at - s_path] = 0; }
        }
    }
    return s_on;
}

/* ------------------------------------------------------------------ the texture identities */
static uintptr_t *s_set_rp;  static int s_nsets;               /* texture set index -> its cart address */
typedef struct { int16_t set; int8_t bmp; uint8_t valid; } TexId;
static TexId *s_tex; static int s_ntex;                          /* indexed by the TGfxTex handle */

void turok_grassbake_texsets(const void *index, const void *rp_base)
{
    const uint8_t *p = (const uint8_t *) index;
    int n, s;
    if (!turok_grassbake_on() || !p) return;
    n = (int) (((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3]);
    if (n <= 0 || n > 32767) return;
    s_set_rp = (uintptr_t *) realloc(s_set_rp, (size_t) n * sizeof *s_set_rp);
    if (!s_set_rp) return;
    for (s = 0; s < n; s++) {
        const uint8_t *o = p + 4 + 4 * s;
        s_set_rp[s] = (uintptr_t) rp_base + (((uint32_t) o[0] << 24) | ((uint32_t) o[1] << 16) | ((uint32_t) o[2] << 8) | o[3]);
    }
    s_nsets = n;
}

static int set_of_rp(const void *rp)
{
    int s;
    for (s = 0; s < s_nsets; s++) if (s_set_rp[s] == (uintptr_t) rp) return s;
    return -1;
}

void turok_grassbake_texture(TGfxTex tex, const void *rpset, int bitmap)
{
    if (!turok_grassbake_on() || tex == TGFX_NULL) return;
    while ((int) tex >= s_ntex) {
        const int n = s_ntex ? s_ntex * 2 : 4096;
        s_tex = (TexId *) realloc(s_tex, (size_t) n * sizeof *s_tex);
        if (!s_tex) exit(3);
        memset(s_tex + s_ntex, 0, (size_t) (n - s_ntex) * sizeof *s_tex);
        s_ntex = n;
    }
    s_tex[tex].set = (int16_t) set_of_rp(rpset);
    s_tex[tex].bmp = (int8_t) bitmap;
    s_tex[tex].valid = 1;
}

/* The identity of a texture handle: 1 and (set, bitmap) when the engine published it, else 0. */
int turok_grassbake_texture_identity(TGfxTex tex, int *set, int *bmp)
{
    if (!turok_grassbake_on() || tex == TGFX_NULL || (int) tex >= s_ntex || !s_tex[tex].valid) return 0;
    *set = s_tex[tex].set; *bmp = s_tex[tex].bmp;
    return 1;
}

/* ------------------------------------------------------------------ the sections' floor triangles */
typedef struct { TGfxMesh ground; uint64_t hash; int texset; int nfloor; float *tri; } Sect;
static Sect *s_sect; static int s_nsect, s_csect;

void turok_grassbake_section(TGfxMesh ground, uint64_t hash, int texset, const TGfxVtxN64 *v, const uint16_t *idx,
                             int ni, int (*is_floor)(const TGfxVtxN64 *, const TGfxVtxN64 *, const TGfxVtxN64 *))
{
    Sect *s = NULL;
    int i, t, nf = 0;
    if (!turok_grassbake_on() || ground == TGFX_NULL || !v || !idx) return;
    for (i = 0; i < s_nsect; i++)
        if (s_sect[i].ground == ground) { s = &s_sect[i]; break; }
    if (s && s->hash == hash) return;
    if (!s) { GROW(s_sect, s_nsect, s_csect); s = &s_sect[s_nsect++]; s->tri = NULL; }
    free(s->tri);
    s->ground = ground; s->hash = hash; s->texset = texset;
    for (t = 0; t + 2 < ni; t += 3) nf += is_floor(&v[idx[t]], &v[idx[t + 1]], &v[idx[t + 2]]);
    s->nfloor = nf;
    s->tri = nf ? (float *) malloc((size_t) nf * 9 * sizeof(float)) : NULL;
    if (nf && !s->tri) exit(3);
    for (t = 0, nf = 0; t + 2 < ni; t += 3) {
        int k;
        if (!is_floor(&v[idx[t]], &v[idx[t + 1]], &v[idx[t + 2]])) continue;
        for (k = 0; k < 3; k++) {
            const TGfxVtxN64 *q = &v[idx[t + k]];
            s->tri[nf * 9 + k * 3] = q->x; s->tri[nf * 9 + k * 3 + 1] = q->y; s->tri[nf * 9 + k * 3 + 2] = q->z;
        }
        nf++;
    }
}

static const Sect *sect_of(TGfxMesh ground)
{
    int i;
    for (i = 0; i < s_nsect; i++)
        if (s_sect[i].ground == ground) return tgfx_mesh_hash(ground) == s_sect[i].hash ? &s_sect[i] : NULL;
    return NULL;
}

/* ------------------------------------------------------------------ the tour */
static int s_tour = 0;          /* 0 settling, 1 touring, 2 done */
static int s_settle, s_grid, s_gframes, s_quiet, s_ngrids, s_static;
static int s_objphase, s_oframes, s_otype, s_odev;   /* the object phase (after the grids): its frames, the device drawn */
int turok_grassbake_touring(void) { return s_on > 0 && s_tour == 1; }
void turok_grassbake_static(int on) { s_static = on; }   /* 1 static, 2 simple, 3 a level object drawn still (devices) */
void turok_grassbake_simple(int type) { s_otype = type; }
static int s_aflags = 0xFF;
void turok_grassbake_active(int flags) { s_aflags = flags & 0xFF; }

/* ------------------------------------------------------------------ the level's records */
typedef struct { float mn[3], mx[3]; int set, bmp, af; } Box;   /* af: the drawing instance's active flags */
typedef struct {
    float mn[3], mx[3], cy;
    int set, bmp;
    float *tri; int nt;                   /* world floor triangles */
    int af;                               /* the instance's active flags */
} Inst;
typedef struct { float mn[3], mx[3]; float *tri; int nt, af; } Ground;   /* other ground: world floor triangles */
/* A solid: an opaque draw that is not grass, ground lying flush or water, with ALL its world triangles: a static
 * instance (src 1), a simple instance (2) or a level object drawn still in its placed pose (3: a device). Grass under
 * any of its triangles within the blades' reach is masked (see write_level). */
typedef struct { float mn[3], mx[3]; int set, bmp, src, type, render, nt, texels, af; uint64_t key; float *tri; } Solid;
/* A level object (animated instance) the object phase drew or tried: the census and the solids' source. */
typedef struct { float pos[3]; int idx, type, dev, drawn, nsolid, nother; } Obj;
static Inst   *s_inst;  static int s_ninst, s_cinst;
static Ground *s_gnd;   static int s_ngnd, s_cgnd;
static Box    *s_wat;   static int s_nwat, s_cwat;
static float  *s_wtri;  static int *s_wtri_of, s_nwtri, s_cwtri;   /* water w's triangles: s_wtri_of[2w] first, [2w+1] count */
static Solid  *s_sol;   static int s_nsol, s_csol;
static Obj    *s_obj;   static int s_nobj, s_cobj, s_ocur = -1;
static uint64_t *s_seen; static uint8_t *s_seen_kind; static int s_nseen, s_cseen, s_cseenk;   /* grass-set placements */
static int s_level = -1, s_newrec;
static unsigned s_stat[16];
enum { ST_GRIDS, ST_GRIDS_DONE, ST_STATICS, ST_STATICS_DRAWN, ST_GSET, ST_GID, ST_GNOTGRASS, ST_GUNTAGGED,
       ST_REFUSED, ST_FRAMES, ST_WATER, ST_SOLID, ST_GROUND, ST_FRAMES_MAX, ST_GRIDS_CAPPED, ST_OBJ_FRAMES };

static void clear_level(void)
{
    int i;
    for (i = 0; i < s_ninst; i++) free(s_inst[i].tri);
    for (i = 0; i < s_ngnd; i++) free(s_gnd[i].tri);
    for (i = 0; i < s_nsol; i++) free(s_sol[i].tri);
    s_ninst = s_ngnd = s_nwat = s_nsol = s_nseen = s_nobj = s_nwtri = 0;
    s_ocur = -1;
    memset(s_stat, 0, sizeof s_stat);
}

void turok_grassbake_level(int level)
{
    if (!turok_grassbake_on() || level == s_level) return;
    if (s_tour == 1) fprintf(stderr, "[grassbake] level %d -> %d during the tour: the tour starts again\n", s_level, level);
    s_level = level;
    clear_level();
    s_tour = 0; s_settle = 0; s_objphase = 0;   /* a warp that passes through another level first: tour the one it ends in */
}

void turok_grassbake_refused(void) { if (turok_grassbake_on()) s_stat[ST_REFUSED]++; }

static void world_tris(const Sect *s, const float *M, float **out)
{
    int i, k;
    *out = (float *) malloc((size_t) s->nfloor * 9 * sizeof(float));
    if (!*out) exit(3);
    for (i = 0; i < s->nfloor * 3; i++)
        for (k = 0; k < 3; k++)
            (*out)[i * 3 + k] = M[k * 4] * s->tri[i * 3] + M[k * 4 + 1] * s->tri[i * 3 + 1] + M[k * 4 + 2] * s->tri[i * 3 + 2] + M[k * 4 + 3];
}

static void box_of(const float *tri, int nt, float mn[3], float mx[3])
{
    int i, k;
    for (k = 0; k < 3; k++) { mn[k] = 1.0e9f; mx[k] = -1.0e9f; }
    for (i = 0; i < nt * 3; i++)
        for (k = 0; k < 3; k++) { if (tri[i * 3 + k] < mn[k]) mn[k] = tri[i * 3 + k]; if (tri[i * 3 + k] > mx[k]) mx[k] = tri[i * 3 + k]; }
}

static int same_box(const float a0[3], const float a1[3], const float b0[3], const float b1[3])
{
    int k;
    for (k = 0; k < 3; k++) if (fabsf(a0[k] - b0[k]) > 0.5f || fabsf(a1[k] - b1[k]) > 0.5f) return 0;
    return 1;
}

static void add_box(Box **arr, int *n, int *cap, const float mn[3], const float mx[3], int set, int bmp)
{
    int i;
    for (i = 0; i < *n; i++) if (same_box((*arr)[i].mn, (*arr)[i].mx, mn, mx)) return;
    GROW(*arr, *n, *cap);
    memcpy((*arr)[*n].mn, mn, 12); memcpy((*arr)[*n].mx, mx, 12);
    (*arr)[*n].set = set; (*arr)[*n].bmp = bmp; (*arr)[*n].af = s_aflags;
    (*n)++;
    s_newrec++;
}

static uint64_t placement_key(TGfxMesh m, const float *M)
{
    uint64_t h = tgfx_mesh_hash(m) * 0x9E3779B97F4A7C15ULL;
    uint32_t b;
    int i;
    for (i = 0; i < 12; i++) { memcpy(&b, &M[i], 4); h = (h ^ b) * 0x100000001B3ULL; }
    return h;
}

/* Opaque render modes (TGfxRender): OPA_DECAL, OPA_INTER_AA/RA, OPA_SURF_AA/RA. A translucent draw is not solid, and
 * neither is an alpha-tested cutout (TEX_EDGE: the census found ferns, leaves and vines; grass growing through their
 * holes is what the player sees there anyway). */
static int render_solid(int rm)
{
    return rm == TGFX_RM_FOG_SHADE_A_OPA_DECAL || rm == TGFX_RM_FOG_SHADE_A_OPA_INTER_AA
        || rm == TGFX_RM_FOG_SHADE_A_OPA_INTER_RA || rm == TGFX_RM_FOG_SHADE_A_OPA_SURF_AA
        || rm == TGFX_RM_FOG_SHADE_A_OPA_SURF_RA;
}
/* Level objects that are solid and stay where the level puts them: the devices (doors, gates, statues, walls, key
 * floors, pressure plates, platforms and lifts at rest, crystals, locks), but not a portal or a laser (light, not
 * matter) or the fade-in/fade-out device (it vanishes). Actors and pickups move or go: never masked (a bald patch
 * would stay behind them). AI_OBJECT_* numbers (romstruc.h). */
static int object_solid(int type, int dev)
{
    if (!dev) return 0;
    return type != 317 /* PORTAL */ && type != 308 /* LASER */ && type != 327 /* FADEINFADEOUT */;
}
#define SOLID_STEEP_COS2 0.067f   /* cos^2 75 degrees: within 2.7 units of its foot at the blades' reach */
/* A simple instance that leaves (a pickup, AI_OBJECT_PICKUP_START..END = 400..457 in aistruc.h, is collected, a warp
 * or a morph changes): no solid, or a bald patch would stay where it was. */
static int simple_goes(int type) { return (type >= 400 && type <= 457) || type == 600 || type == 800; }
extern int tgfx_mesh_geometry(TGfxMesh m, const TGfxVtxN64 **v, int *nv, const uint16_t **idx, int *ni);
/* A water-surface draw: its box (the water list) and its world triangles. The ripple sheets are not flat: the pond
 * at 1101 has vertices from 72.7 to 79.0 on a 61-unit grid, so the box's middle is up to 3 units off the surface the
 * player sees; the waterline is cut at the triangles' own height (water_at). */
/* (s_wtri, s_wtri_of: declared with the level's records) */
static void add_water(TGfxMesh m, const float *M, const float a[3], const float b[3], int set, int bmp)
{
    const TGfxVtxN64 *v;
    const uint16_t *ix;
    const int n0 = s_nwat;
    int nv, ni, t, k, i;
    add_box(&s_wat, &s_nwat, &s_cwat, a, b, set, bmp);
    if (s_nwat == n0) return;   /* seen before */
    s_wtri_of = (int *) realloc(s_wtri_of, (size_t) s_cwat * sizeof(int) * 2);   /* first, count */
    if (!s_wtri_of) exit(3);
    s_wtri_of[n0 * 2] = s_nwtri; s_wtri_of[n0 * 2 + 1] = 0;
    if (!tgfx_mesh_geometry(m, &v, &nv, &ix, &ni)) return;
    for (t = 0; t + 2 < ni; t += 3) {
        if (s_nwtri == s_cwtri) {
            s_cwtri = s_cwtri ? s_cwtri * 2 : 1024;
            s_wtri = (float *) realloc(s_wtri, (size_t) s_cwtri * 9 * sizeof(float));
            if (!s_wtri) exit(3);
        }
        for (k = 0; k < 3; k++) {
            const TGfxVtxN64 *q = &v[ix[t + k] < nv ? ix[t + k] : 0];
            for (i = 0; i < 3; i++)
                s_wtri[s_nwtri * 9 + k * 3 + i] = M[i * 4] * q->x + M[i * 4 + 1] * q->y + M[i * 4 + 2] * q->z + M[i * 4 + 3];
        }
        s_nwtri++;
        s_wtri_of[n0 * 2 + 1]++;
    }
}
static void add_solid(TGfxMesh m, const TGfxMaterial *mat, const float *M, const float a[3], const float b[3], int set, int bmp)
{
    const TGfxVtxN64 *v;
    const uint16_t *ix;
    const uint64_t key = placement_key(m, M);
    int nv, ni, i, k, t;
    Solid *o;
    for (i = 0; i < s_nsol; i++) if (s_sol[i].key == key) return;   /* drawn again (a later frame of the same grid) */
    if (!tgfx_mesh_geometry(m, &v, &nv, &ix, &ni) || ni < 3) return;
    GROW(s_sol, s_nsol, s_csol);
    o = &s_sol[s_nsol++];
    memcpy(o->mn, a, 12); memcpy(o->mx, b, 12);
    o->set = set; o->bmp = bmp; o->src = s_static; o->type = s_static >= 2 ? s_otype : 0; o->render = mat->key.render;
    o->key = key; o->texels = 0; o->af = s_aflags;
    o->tri = (float *) malloc((size_t) (ni / 3) * 9 * sizeof(float));
    if (!o->tri) exit(3);
    for (t = 0, o->nt = 0; t + 2 < ni; t += 3) {
        float *w = &o->tri[o->nt * 9], e1[3], e2[3], n[3];
        for (k = 0; k < 3; k++) {
            const TGfxVtxN64 *q = &v[ix[t + k] < nv ? ix[t + k] : 0];
            for (i = 0; i < 3; i++) w[k * 3 + i] = M[i * 4] * q->x + M[i * 4 + 1] * q->y + M[i * 4 + 2] * q->z + M[i * 4 + 3];
        }
        /* a face steeper than SOLID_STEEP covers too little ground to stand on grass (a wall rising beside the grass
         * hides the roots and lets the blades lean against it): it would only cut a bald strip along every wall at
         * the mask's dilation */
        for (i = 0; i < 3; i++) { e1[i] = w[3 + i] - w[i]; e2[i] = w[6 + i] - w[i]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        if (n[1] * n[1] < SOLID_STEEP_COS2 * (n[0] * n[0] + n[1] * n[1] + n[2] * n[2])) continue;
        o->nt++;
    }
    if (!o->nt) { free(o->tri); s_nsol--; return; }
    s_newrec++;
}

void turok_grassbake_draw(TGfxMesh m, const TGfxMaterial *mat, const float *M, int kind)
{
    const float *omn, *omx;
    float a[3], b[3];
    int i, j, set = -1, bmp = -1;
    if (!turok_grassbake_on() || !turok_grassbake_touring() || !s_static || !mat || !tgfx_mesh_bounds(m, &omn, &omx)) return;
    turok_grassbake_texture_identity(mat->tex, &set, &bmp);
    for (i = 0; i < 3; i++) {
        a[i] = b[i] = M[i * 4 + 3];
        for (j = 0; j < 3; j++) {
            const float p = M[i * 4 + j] * omn[j], q = M[i * 4 + j] * omx[j];
            a[i] += p < q ? p : q; b[i] += p < q ? q : p;
        }
    }
    if (kind) {   /* a grass set's mesh: count the placement once, by its kind */
        const uint64_t key = placement_key(m, M);
        for (i = 0; i < s_nseen && s_seen[i] != key; i++) {}
        if (i == s_nseen) {
            GROW(s_seen, s_nseen, s_cseen);
            if (s_cseenk < s_cseen) { s_seen_kind = (uint8_t *) realloc(s_seen_kind, (size_t) s_cseen); s_cseenk = s_cseen; if (!s_seen_kind) exit(3); }
            s_seen[s_nseen] = key; s_seen_kind[s_nseen] = (uint8_t) kind; s_nseen++;
            s_newrec++;
        } else if (s_seen_kind[i] == 3 && kind != 3) {
            s_seen_kind[i] = (uint8_t) kind;   /* its texture arrived since: the final word is the tagged one */
        }
    }
    if (s_static == 3) {   /* a level object drawn still: a solid if it is a solid device and the draw is opaque */
        const int solid = object_solid(s_otype, s_odev) && render_solid(mat->key.render) && !(mat->key.flags & TGFX_MF_WATER);
        if (s_ocur >= 0) { if (solid) s_obj[s_ocur].nsolid++; else s_obj[s_ocur].nother++; }
        if (solid) add_solid(m, mat, M, a, b, set, bmp);
        return;
    }
    if (mat->key.flags & TGFX_MF_WATER) { add_water(m, M, a, b, set, bmp); return; }
    if (kind == 1 || kind == 3) return;   /* grass ground itself, or unknown */
    /* every opaque static or simple draw that is not grass: a solid (its triangles near the grass mask the blades;
     * ground lying flush is left to the ground rule below) */
    if (s_static == 2 && simple_goes(s_otype)) {   /* the census keeps where the pickups stand (index -1: a simple instance) */
        int k;
        for (k = 0; k < s_nobj; k++)
            if (s_obj[k].idx == -1 && s_obj[k].type == s_otype && fabsf(s_obj[k].pos[0] - 0.5f * (a[0] + b[0])) < 0.5f
                && fabsf(s_obj[k].pos[2] - 0.5f * (a[2] + b[2])) < 0.5f) break;
        if (k == s_nobj) {
            GROW(s_obj, s_nobj, s_cobj);
            memset(&s_obj[s_nobj], 0, sizeof s_obj[s_nobj]);
            s_obj[s_nobj].idx = -1; s_obj[s_nobj].type = s_otype; s_obj[s_nobj].drawn = 1;
            s_obj[s_nobj].pos[0] = 0.5f * (a[0] + b[0]); s_obj[s_nobj].pos[1] = a[1]; s_obj[s_nobj].pos[2] = 0.5f * (a[2] + b[2]);
            s_nobj++;
        }
    }
    if (render_solid(mat->key.render) && !(s_static == 2 && simple_goes(s_otype))) add_solid(m, mat, M, a, b, set, bmp);
    if (s_static == 2) return;   /* a simple instance (it can be knocked over): never ground */
    {   /* other ground: a section with floor triangles, drawn with a texture that is not a grass identity */
        const Sect *s = sect_of(m);
        if (s && s->nfloor) {
            for (i = 0; i < s_ngnd && !same_box(s_gnd[i].mn, s_gnd[i].mx, a, b); i++) {}
            if (i == s_ngnd) {
                Ground *g;
                GROW(s_gnd, s_ngnd, s_cgnd);
                g = &s_gnd[s_ngnd++];
                memcpy(g->mn, a, 12); memcpy(g->mx, b, 12);
                world_tris(s, M, &g->tri); g->nt = s->nfloor; g->af = s_aflags;
                s_newrec++;
            }
        }
    }
}

void turok_grassbake_instance(const float wmn[3], const float wmx[3], float collision_y, TGfxMesh ground,
                              const float *M, int set, int bitmap)
{
    const Sect *s;
    Inst *in;
    int i;
    if (!turok_grassbake_on() || !turok_grassbake_touring() || !s_static) return;
    for (i = 0; i < s_ninst; i++)
        if (same_box(s_inst[i].mn, s_inst[i].mx, wmn, wmx)) return;
    s = sect_of(ground);
    if (!s || !s->nfloor) return;
    GROW(s_inst, s_ninst, s_cinst);
    in = &s_inst[s_ninst++];
    memcpy(in->mn, wmn, 12); memcpy(in->mx, wmx, 12);
    in->af = s_aflags;
    in->cy = collision_y; in->set = set; in->bmp = bitmap;
    world_tris(s, M, &in->tri); in->nt = s->nfloor;
    s_newrec++;
}

static void write_level(void);

int turok_grassbake_tour_grid(int ngrids, int level)
{
    if (!turok_grassbake_on()) return -1;
    if (level != s_level) turok_grassbake_level(level);
    if (s_want_level >= 0 && level != s_want_level) return -1;   /* not the level asked for (yet) */
    if (s_tour == 0) {
        if (++s_settle < TOUR_SETTLE) return -1;
        s_tour = 1; s_grid = 0; s_gframes = 0; s_quiet = 0; s_ngrids = ngrids;
        s_stat[ST_GRIDS] = (unsigned) ngrids;
        fprintf(stderr, "[grassbake] level %d: touring %d grid sections\n", level, ngrids);
    }
    if (s_tour == 2) return -1;
    if (s_grid >= ngrids) {   /* the grids are done: the level's objects, then the file */
        if (!s_objphase) { s_objphase = 1; s_oframes = 0; fprintf(stderr, "[grassbake] level %d: the objects\n", level); }
        return TUROK_GRASSBAKE_OBJECTS;
    }
    s_newrec = 0;
    return s_grid;
}

/* The object phase: scene.c offers every level object (animated instance but the player) each frame, drawn still in
 * its placed pose (romstruc.c CGameObjectInstance__DrawStill: game state untouched, the cart cache only peeked, a
 * model not at hand comes from the far store one block a frame), until each one drew or OBJ_MAX_FRAMES passed. */
#define OBJ_MAX_FRAMES 1200
static Obj *obj_of(int idx)
{
    int i;
    for (i = 0; i < s_nobj; i++) if (s_obj[i].idx == idx) return &s_obj[i];
    GROW(s_obj, s_nobj, s_cobj);
    memset(&s_obj[s_nobj], 0, sizeof s_obj[s_nobj]);
    s_obj[s_nobj].idx = idx;
    return &s_obj[s_nobj++];
}
int turok_grassbake_object(int idx, int type, int device, const float pos[3])
{
    Obj *o;
    if (!turok_grassbake_touring() || !s_objphase) return 0;
    o = obj_of(idx);
    o->type = type; o->dev = device; memcpy(o->pos, pos, sizeof o->pos);
    if (o->drawn) return 0;
    s_ocur = (int) (o - s_obj); s_otype = type; s_odev = device;
    s_static = 3;
    return 1;
}
void turok_grassbake_object_drawn(int idx, int drawn)
{
    s_static = 0;
    s_ocur = -1;
    if (drawn) obj_of(idx)->drawn = 1;
}
void turok_grassbake_objects_report(void)
{
    int i, left = 0;
    if (!turok_grassbake_touring() || !s_objphase) return;
    s_oframes++;
    for (i = 0; i < s_nobj; i++) left += !s_obj[i].drawn;
    if (left && s_oframes < OBJ_MAX_FRAMES) return;
    if (left) fprintf(stderr, "[grassbake] level %d: %d of %d objects never drew in %d frames\n", s_level, left, s_nobj, s_oframes);
    s_stat[ST_OBJ_FRAMES] = (unsigned) s_oframes;
    s_tour = 2;
    write_level();
    fflush(stderr);
    exit(0);
}

void turok_grassbake_tour_report(int grid, int nstatic, int ndrawn)
{
    if (!turok_grassbake_touring() || grid != s_grid) return;
    s_gframes++;
    s_stat[ST_FRAMES]++;
    s_quiet = s_newrec ? 0 : s_quiet + 1;
    if ((s_gframes >= TOUR_MIN_FRAMES && ndrawn == nstatic && s_quiet >= 2) || s_gframes >= TOUR_MAX_FRAMES) {
        s_stat[ST_STATICS] += (unsigned) nstatic;
        s_stat[ST_STATICS_DRAWN] += (unsigned) ndrawn;
        if (ndrawn == nstatic) s_stat[ST_GRIDS_DONE]++;
        else fprintf(stderr, "[grassbake] level %d grid %d: %d of %d static instances drew\n", s_level, grid, ndrawn, nstatic);
        if (s_gframes >= TOUR_MAX_FRAMES) s_stat[ST_GRIDS_CAPPED]++;
        if ((unsigned) s_gframes > s_stat[ST_FRAMES_MAX]) s_stat[ST_FRAMES_MAX] = (unsigned) s_gframes;
        s_grid++; s_gframes = 0; s_quiet = 0;
    }
}

/* ------------------------------------------------------------------ the masks */
/* A uniform bucket grid over the level's floor triangles (grass and other ground), for the per-texel lookups. */
#define BK_CELL 64.0f
typedef struct { int32_t cx, cz; int32_t tri; uint8_t grass; } BkRef;   /* tri: index into the flat list below */
static float *s_ft; static int s_nft, s_cft;     /* flat floor triangles: 9 floats each */
static uint8_t *s_ft_grass; static int *s_ft_inst;
static BkRef *s_bk; static int s_nbk, s_cbk;
static int bk_cmp(const void *a, const void *b)
{
    const BkRef *x = (const BkRef *) a, *y = (const BkRef *) b;
    if (x->cx != y->cx) return x->cx < y->cx ? -1 : 1;
    if (x->cz != y->cz) return x->cz < y->cz ? -1 : 1;
    return x->tri < y->tri ? -1 : (x->tri > y->tri);
}
static uint8_t *s_ft_af;
static void ft_add(const float *t, int grass, int inst, int af)
{
    int k, x0, x1, z0, z1, x, z;
    float mnx = t[0], mxx = t[0], mnz = t[2], mxz = t[2];
    if (s_nft == s_cft) {
        s_cft = s_cft ? s_cft * 2 : 4096;
        s_ft = (float *) realloc(s_ft, (size_t) s_cft * 9 * sizeof(float));
        s_ft_grass = (uint8_t *) realloc(s_ft_grass, (size_t) s_cft);
        s_ft_inst = (int *) realloc(s_ft_inst, (size_t) s_cft * sizeof(int));
        s_ft_af = (uint8_t *) realloc(s_ft_af, (size_t) s_cft);
        if (!s_ft || !s_ft_grass || !s_ft_inst || !s_ft_af) exit(3);
    }
    memcpy(&s_ft[s_nft * 9], t, 9 * sizeof(float));
    s_ft_grass[s_nft] = (uint8_t) grass; s_ft_inst[s_nft] = inst; s_ft_af[s_nft] = (uint8_t) af;
    for (k = 1; k < 3; k++) {
        if (t[k * 3] < mnx) mnx = t[k * 3]; if (t[k * 3] > mxx) mxx = t[k * 3];
        if (t[k * 3 + 2] < mnz) mnz = t[k * 3 + 2]; if (t[k * 3 + 2] > mxz) mxz = t[k * 3 + 2];
    }
    x0 = (int) floorf(mnx / BK_CELL); x1 = (int) floorf(mxx / BK_CELL);
    z0 = (int) floorf(mnz / BK_CELL); z1 = (int) floorf(mxz / BK_CELL);
    for (z = z0; z <= z1; z++)
        for (x = x0; x <= x1; x++) {
            GROW(s_bk, s_nbk, s_cbk);
            s_bk[s_nbk].cx = x; s_bk[s_nbk].cz = z; s_bk[s_nbk].tri = s_nft; s_bk[s_nbk].grass = (uint8_t) grass;
            s_nbk++;
        }
    s_nft++;
}
/* The height of triangle t at (x, z), if it covers it. */
static int tri_at(const float *A, float x, float z, float *h)
{
    const float *B = A + 3, *C = A + 6;
    const float d = (B[0] - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (B[2] - A[2]);
    float u, v;
    if (fabsf(d) < 1e-6f) return 0;
    u = ((x - A[0]) * (C[2] - A[2]) - (C[0] - A[0]) * (z - A[2])) / d;
    v = ((B[0] - A[0]) * (z - A[2]) - (x - A[0]) * (B[2] - A[2])) / d;
    if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) return 0;
    *h = A[1] + u * (B[1] - A[1]) + v * (C[1] - A[1]);
    return 1;
}
/* The bucket's range in s_bk (sorted). */
static int bk_find(int cx, int cz, int *end)
{
    int lo = 0, hi = s_nbk;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (s_bk[mid].cx < cx || (s_bk[mid].cx == cx && s_bk[mid].cz < cz)) lo = mid + 1; else hi = mid;
    }
    *end = lo;
    while (*end < s_nbk && s_bk[*end].cx == cx && s_bk[*end].cz == cz) (*end)++;
    return lo;
}
static uint32_t mhash(uint32_t x, uint32_t y) { uint32_t h = x * 374761393u + y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }

/* Flat translucent world sections the water classifier accepts that are NOT water, by texture set (the full-game
 * census of the water draws and their textures: run-data/ground_detail_2026-12-19/REPORT.md, "Water"): 88 a spider
 * web (warp 2044's level and its neighbour), 603 a dark rock texture, 15 a white gradient card. The water sets are 32
 * and 53 (the animated ripple) and 1 (the small raised basins of liquid); 632 (a flowing cyan band, levels 1 and 21)
 * meets no grass and is left as the classifier says. */
static const int s_not_water_sets[] = { 88, 603, 15 };
static int is_not_water(int set)
{
    int i;
    for (i = 0; i < (int) (sizeof s_not_water_sets / sizeof s_not_water_sets[0]); i++) if (s_not_water_sets[i] == set) return 1;
    return 0;
}

/* Two instances are ever drawn together only if some region set's active flags meet both (scene.c CScene__IsActive:
 * the player's region set's flags AND the instance's). The tour draws every instance whatever the flags, so without
 * this the bake could pair grass with water, a solid or ground from a layer the game never shows with it (a ripple
 * sheet or a slab of another storey). covis(a, b): some region shows flags a and b together. No collision: everything
 * is together. */
static uint8_t s_region_seen[256], s_covis_ok;
static uint64_t s_covis_memo[256][4], s_covis_done[256][4];
static int covis(int a, int b)
{
    int v;
    uint64_t bit = 1ull << (b & 63);
    if (!s_covis_ok || a == b) return 1;
    if (s_covis_done[a][b >> 6] & bit) return (s_covis_memo[a][b >> 6] & bit) != 0;
    s_covis_done[a][b >> 6] |= bit;
    for (v = 0; v < 256; v++)
        if (s_region_seen[v] && (v & a) && (v & b)) { s_covis_memo[a][b >> 6] |= bit; return 1; }
    return 0;
}

static int tri_at(const float *A, float x, float z, float *h);
/* The visible water surface over (x, z): the highest water-surface triangle covering it between lo and hi that some
 * region shows with active flags af (not a set that is no water). 1 and its height, else 0. */
static int water_at(float x, float z, float lo, float hi, int af, float *wh)
{
    int w, t, found = 0;
    float h;
    for (w = 0; w < s_nwat; w++) {
        const Box *b = &s_wat[w];
        if (is_not_water(b->set) || !covis(af, b->af) || b->mx[1] < lo || b->mn[1] > hi
            || x < b->mn[0] || x > b->mx[0] || z < b->mn[2] || z > b->mx[2]) continue;
        for (t = 0; t < s_wtri_of[w * 2 + 1]; t++)
            if (tri_at(&s_wtri[(s_wtri_of[w * 2] + t) * 9], x, z, &h) && h >= lo && h <= hi && (!found || h > *wh)) { *wh = h; found = 1; }
    }
    return found;
}
/* (x, z) inside a water draw at height wy (within `margin` of its box) that some region shows with active flags af */
static int in_water(float x, float z, float wy, float margin, int af)
{
    int w;
    for (w = 0; w < s_nwat; w++) {
        const Box *b = &s_wat[w];
        if (is_not_water(b->set) || fabsf(0.5f * (b->mn[1] + b->mx[1]) - wy) > 2.0f || !covis(af, b->af)) continue;
        if (x >= b->mn[0] - margin && x <= b->mx[0] + margin && z >= b->mn[2] - margin && z <= b->mx[2] + margin) return 1;
    }
    return 0;
}

/* GRB2, little endian:
 *   "GRB2" u32 version 2, i32 level, u32 ninst, u32 nwater, u32 nsolid, u32 nobj, u32 stats[16]
 *   ninst x { f32 mn[3], mx[3], collision_y, visible_y, x0, z0, size; i32 water_set, water_bmp, set, bmp;
 *             u32 flags (1 = the mask has a texel under 255 on the instance's own grass, 2 = no water plane: the
 *             visible water does not cover every blade below it, so the mask carries it); u32 own grass texels,
 *             texels masked by a solid, thinned by a ground border, thinned by the water, the mask's side W (64 or
 *             128: MASK_BIG_SIZE), the active flags; u8 mask[W * W] }
 *   nwater x { f32 mn[3], mx[3]; i32 set, bmp, active flags }
 *   nsolid x { f32 mn[3], mx[3]; i32 set, bmp, src (1 static, 2 simple, 3 object), object type, render mode,
 *              triangles, grass texels it masked, active flags }
 *   nobj   x { f32 pos[3]; i32 index, type, device, drawn, solid draws, other draws } */
static void wr32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void wrf(FILE *f, float v) { fwrite(&v, 4, 1, f); }

/* The blades' reach above their floor: the top shell's lift (8 on high) and its full sway (2). A solid surface lower
 * than this over the grass would have blades standing out of it. */
#define GRASS_REACH 10.0f
#define WATER_SPAN  8.0f    /* the surface of the chosen water body: within this of its draw's middle height */
/* A triangle (world, 9 floats) meets the square [cx +- r] x [cz +- r] at a height in [lo, hi]: the triangle clipped to
 * the square (xz), its height range (linear over the triangle: the clipped polygon's vertices bound it). */
static int tri_square_band(const float *T, float cx, float cz, float r, float lo, float hi, float *px, float *pz)
{
    float a[10][3], b[10][3];
    int n = 3, k, ax, m, i;
    float ymn = 1.0e9f, ymx = -1.0e9f;
    for (k = 0; k < 3; k++) { a[k][0] = T[k * 3]; a[k][1] = T[k * 3 + 1]; a[k][2] = T[k * 3 + 2]; }
    for (ax = 0; ax < 4 && n; ax++) {
        const int c = ax < 2 ? 0 : 2;
        const float lim = (ax & 1) ? (c ? cz : cx) + r : (c ? cz : cx) - r, sg = (ax & 1) ? -1.0f : 1.0f;
        for (i = 0, m = 0; i < n; i++) {
            const float *p = a[i], *q = a[(i + 1) % n];
            const float dp = (p[c] - lim) * sg, dq = (q[c] - lim) * sg;
            if (dp >= 0.0f) { memcpy(b[m++], p, 12); }
            if ((dp >= 0.0f) != (dq >= 0.0f)) {
                const float t = dp / (dp - dq);
                for (k = 0; k < 3; k++) b[m][k] = p[k] + (q[k] - p[k]) * t;
                m++;
            }
        }
        n = m;
        memcpy(a, b, sizeof a);
    }
    if (!n) return 0;
    *px = *pz = 0.0f;
    for (k = 0; k < n; k++) {
        if (a[k][1] < ymn) ymn = a[k][1];
        if (a[k][1] > ymx) ymx = a[k][1];
        *px += a[k][0] / (float) n; *pz += a[k][2] / (float) n;   /* a probe point of the face inside the square */
    }
    return ymx >= lo && ymn <= hi;
}
/* Face t of solid o is its TOP over (x, z): no other face of the same solid covers that point higher up. Only a top
 * can have blades standing out of it (a slab's tread, a rock's shoulder); under a face with more of the solid above
 * it (an arch, an overhang, a rock's underside) the blades run into the solid and the depth test cuts them where
 * they touch it, as grass grows against a rock. By position, not winding: the device models wind their faces the
 * other way from the ground sections. */
static int solid_top(const Solid *o, int t, float x, float z)
{
    float h, hu;
    int u;
    if (!tri_at(&o->tri[t * 9], x, z, &h)) return 1;   /* the probe is the clipped face's centroid: on the face */
    for (u = 0; u < o->nt; u++)
        if (u != t && tri_at(&o->tri[u * 9], x, z, &hu) && hu > h + 0.5f) return 0;
    return 1;
}
/* Every texel of this instance's blades (free or under other ground) that a solid's top meets within the blades'
 * reach above the floor, in the square of half-width one texel around its centre: the mask is sampled bilinearly, so a point inside the solid's
 * footprint must find all four texels around it at 0 (a solid's edge then thins the grass for up to two texels
 * outside it: the limit of the 64 x 64 grid, 5.6 units a texel on a 360-unit instance). Flush ground (within 0.5 of
 * the floor) is the ground rule's, not this one's. */
static void solid_texels(int iaf, const float imn[3], const float imx[3], int W, float x0, float z0, float cell,
                         const uint8_t *blade, const float *hgt, uint8_t *sol)
{
    const float r = cell;
    int o, t, x, z;
    memset(sol, 0, W * W);
    for (o = 0; o < s_nsol; o++) {
        Solid *so = &s_sol[o];
        if (!covis(iaf, so->af)) continue;
        if (so->mx[0] < x0 - r || so->mn[0] > x0 + W * cell + r || so->mx[2] < z0 - r || so->mn[2] > z0 + W * cell + r
            || so->mx[1] < imn[1] + 0.5f || so->mn[1] > imx[1] + GRASS_REACH) continue;
        for (t = 0; t < so->nt; t++) {
            const float *T = &so->tri[t * 9];
            float mnx = T[0], mxx = T[0], mny = T[1], mxy = T[1], mnz = T[2], mxz = T[2];
            int k, xa, xb, za, zb;
            for (k = 1; k < 3; k++) {
                if (T[k * 3] < mnx) mnx = T[k * 3]; if (T[k * 3] > mxx) mxx = T[k * 3];
                if (T[k * 3 + 1] < mny) mny = T[k * 3 + 1]; if (T[k * 3 + 1] > mxy) mxy = T[k * 3 + 1];
                if (T[k * 3 + 2] < mnz) mnz = T[k * 3 + 2]; if (T[k * 3 + 2] > mxz) mxz = T[k * 3 + 2];
            }
            if (mxy < imn[1] + 0.5f || mny > imx[1] + GRASS_REACH) continue;
            xa = (int) floorf((mnx - r - x0) / cell); xb = (int) floorf((mxx + r - x0) / cell);
            za = (int) floorf((mnz - r - z0) / cell); zb = (int) floorf((mxz + r - z0) / cell);
            if (xa < 0) xa = 0; if (za < 0) za = 0; if (xb > W - 1) xb = W - 1; if (zb > W - 1) zb = W - 1;
            for (z = za; z <= zb; z++)
                for (x = xa; x <= xb; x++) {
                    const int ix = z * W + x;
                    if (!blade[ix] || sol[ix]) continue;
                    float qx, qz;
                    if (tri_square_band(T, x0 + (x + 0.5f) * cell, z0 + (z + 0.5f) * cell, r, hgt[ix] + 0.5f, hgt[ix] + GRASS_REACH, &qx, &qz)
                        && solid_top(so, t, qx, qz)) {
                        sol[ix] = 1;
                        so->texels++;
                    }
                }
        }
    }
}

static void write_level(void)
{
    static uint8_t cls[MASK_MAX * MASK_MAX], mask[MASK_MAX * MASK_MAX], sol[MASK_MAX * MASK_MAX], blade[MASK_MAX * MASK_MAX];
    static float hgt[MASK_MAX * MASK_MAX], wsurf[MASK_MAX * MASK_MAX];
    FILE *f;
    int i, x, z, nnon = 0, nsolinst = 0;
    s_stat[ST_SOLID] = (unsigned) s_nsol; s_stat[ST_WATER] = (unsigned) s_nwat; s_stat[ST_GROUND] = (unsigned) s_ngnd;
    for (i = 0; i < s_nseen; i++) {
        s_stat[ST_GSET]++;
        s_stat[s_seen_kind[i] == 1 ? ST_GID : s_seen_kind[i] == 2 ? ST_GNOTGRASS : ST_GUNTAGGED]++;
    }
    /* which active flags the level's regions carry (co-visibility, covis) */
    memset(s_region_seen, 0, sizeof s_region_seen); memset(s_covis_done, 0, sizeof s_covis_done); memset(s_covis_memo, 0, sizeof s_covis_memo);
    s_covis_ok = turok_fx_game_region_active_flags(s_region_seen) > 0;
    /* the level's floor triangles in buckets */
    s_nft = s_nbk = 0;
    for (i = 0; i < s_ninst; i++) { int t; for (t = 0; t < s_inst[i].nt; t++) ft_add(&s_inst[i].tri[t * 9], 1, i, s_inst[i].af); }
    for (i = 0; i < s_ngnd; i++) { int t; for (t = 0; t < s_gnd[i].nt; t++) ft_add(&s_gnd[i].tri[t * 9], 0, -1, s_gnd[i].af); }
    qsort(s_bk, (size_t) s_nbk, sizeof *s_bk, bk_cmp);
    f = fopen(s_path, "wb");
    if (!f) { fprintf(stderr, "[grassbake] cannot write %s\n", s_path); exit(4); }
    fwrite("GRB2", 1, 4, f); wr32(f, 2); wr32(f, (uint32_t) s_level);
    wr32(f, (uint32_t) s_ninst); wr32(f, (uint32_t) s_nwat); wr32(f, (uint32_t) s_nsol); wr32(f, (uint32_t) s_nobj);
    for (i = 0; i < 16; i++) wr32(f, s_stat[i]);
    for (i = 0; i < s_ninst; i++) {
        const Inst *in = &s_inst[i];
        const float cx = 0.5f * (in->mn[0] + in->mx[0]), cz = 0.5f * (in->mn[2] + in->mx[2]);
        const float size = (in->mx[0] - in->mn[0] > in->mx[2] - in->mn[2] ? in->mx[0] - in->mn[0] : in->mx[2] - in->mn[2]) + 16.0f;
        const int W = size > MASK_BIG_SIZE ? MASK_MAX : MASK_W;
        const float cell = size / W, x0 = cx - 0.5f * size, z0 = cz - 0.5f * size;
        float wy = NO_WATER;
        int w, wset = -1, wbmp = -1, nontrivial = 0, noplane = 0;
        unsigned nown = 0, nsol = 0, nborder = 0, nwat = 0;
        /* the visible water over the instance: the highest water-surface draw meeting its box, at most 60 above */
        for (w = 0; w < s_nwat; w++) {
            const Box *b = &s_wat[w];
            const float y = 0.5f * (b->mn[1] + b->mx[1]);
            if (is_not_water(b->set) || !covis(in->af, b->af)) continue;
            if (b->mx[0] < in->mn[0] || b->mn[0] > in->mx[0] || b->mx[2] < in->mn[2] || b->mn[2] > in->mx[2]) continue;
            if (y < in->mn[1] - 60.0f || y > in->mx[1] + 60.0f) continue;
            if (y > wy) { wy = y; wset = b->set; wbmp = b->bmp; }
        }
        /* per texel: 1 = this instance's grass (hgt = its floor), 3 = another grass instance's floor, 0 = other ground
         * at about the grass's height (a material border, or ground lying on the grass: no blades), 2 = nothing (no
         * blades there anyway: the edge is not thinned) */
        for (z = 0; z < W; z++)
            for (x = 0; x < W; x++) {
                const float px = x0 + (x + 0.5f) * cell, pz = z0 + (z + 0.5f) * cell;
                int e, b0 = bk_find((int) floorf(px / BK_CELL), (int) floorf(pz / BK_CELL), &e), k, own = 0, other = 0, grass = 0;
                float h = 0.0f, ho, ref;
                for (k = b0; k < e && !own; k++)
                    if (s_ft_inst[s_bk[k].tri] == i && tri_at(&s_ft[s_bk[k].tri * 9], px, pz, &ho)) { own = 1; h = ho; }
                ref = own ? h : 0.5f * (in->mn[1] + in->mx[1]);
                for (k = b0; k < e; k++) {
                    const int t = s_bk[k].tri;
                    if (s_ft_inst[t] == i || !covis(in->af, s_ft_af[t]) || !tri_at(&s_ft[t * 9], px, pz, &ho)) continue;
                    if (s_ft_grass[t]) { if (fabsf(ho - ref) < 24.0f) grass = 1; continue; }
                    /* other ground: beside the grass at about its height, or lying on it within the blades' reach */
                    if (own ? (ho > h - 0.5f && ho < h + 9.0f) : fabsf(ho - ref) < 24.0f) other = 1;
                }
                cls[z * W + x] = (uint8_t) (other ? 0 : own ? 1 : grass ? 3 : 2);
                blade[z * W + x] = (uint8_t) own;   /* this instance has blades here (free, or under other ground) */
                hgt[z * W + x] = h;
            }
        /* The water plane is safe only if no blade of this instance outside the water's own extent lies under it (a
         * small raised basin of liquid above lower grass would otherwise thin the whole instance). Unsafe: no plane;
         * the texels inside the water get the under-water density in the mask instead (the ramp's own curve). Nor is
         * it right where the surface is not flat: a plane at the draw's middle height cuts the waterline up to 3 units
         * off the waves the player sees (the ripple sheets), so there too the mask carries the water, from the
         * triangles' own height over each texel (wsurf). */
        noplane = 0;
        if (wy > NO_WATER * 0.5f) {
            int unsafe = 0;
            float smn = 1.0e9f, smx = -1.0e9f;
            for (z = 0; z < W; z++)
                for (x = 0; x < W; x++) {
                    const int ix = z * W + x;
                    const float px = x0 + (x + 0.5f) * cell, pz = z0 + (z + 0.5f) * cell;
                    float ws;
                    wsurf[ix] = NO_WATER;
                    if (!blade[ix]) continue;
                    if (water_at(px, pz, wy - WATER_SPAN, wy + WATER_SPAN, in->af, &ws)) {
                        wsurf[ix] = ws;
                        if (hgt[ix] < ws + GRASS_REACH) { if (ws < smn) smn = ws; if (ws > smx) smx = ws; }
                    }
                    if (cls[ix] == 1 && hgt[ix] < wy && !in_water(px, pz, wy, cell, in->af)) unsafe++;
                }
            noplane = unsafe > 0 || smx - smn > 1.0f;
        }
        solid_texels(in->af, in->mn, in->mx, W, x0, z0, cell, blade, hgt, sol);
        for (z = 0; z < W; z++)
            for (x = 0; x < W; x++) {
                const int ix = z * W + x;
                const float wxp = x0 + (x + 0.5f) * cell, wzp = z0 + (z + 0.5f) * cell;
                float d = 4.0f, m;
                int dx, dz;
                nown += blade[ix];
                if (cls[ix] != 1) {
                    mask[ix] = cls[ix] ? 255 : 0;
                    if (blade[ix] && !cls[ix]) { nsol++; nontrivial = 1; }   /* its grass under other ground */
                    continue;
                }
                /* the distance (texels) to ground that is not grass: a feathered, noisy border */
                for (dz = -4; dz <= 4; dz++)
                    for (dx = -4; dx <= 4; dx++) {
                        const int xx = x + dx, zz = z + dz;
                        float r;
                        if (xx < 0 || zz < 0 || xx >= W || zz >= W || cls[zz * W + xx]) continue;
                        r = sqrtf((float) (dx * dx + dz * dz));
                        if (r < d) d = r;
                    }
                if (d >= 4.0f) m = 1.0f;   /* no border in reach: full (the noise feathers borders only) */
                else {
                    m = (d - 1.0f) / 2.5f + 0.45f * ((float) (mhash((uint32_t) (wxp * 0.5f) & 1023u, (uint32_t) (wzp * 0.5f) & 1023u) & 255u) / 255.0f - 0.5f);
                    m = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
                    nborder += m < 1.0f;
                }
                /* poke-through: a solid's surface within the blades' reach over this texel (solid_texels) */
                if (sol[ix]) { m = 0.0f; nsol++; }
                if (noplane && wsurf[ix] > NO_WATER * 0.5f && hgt[ix] < wsurf[ix]) {
                    /* under the water, texel by texel: the ramp's curve, 0.62 (1 - q)^1.5 at q = depth / 28 */
                    const float q = (wsurf[ix] - hgt[ix]) / 28.0f;
                    const float u = q >= 1.0f ? 0.0f : 0.62f * (1.0f - q) * sqrtf(1.0f - q);
                    if (u < m) { m = u; nwat++; }
                }
                mask[ix] = (uint8_t) (m * 255.0f + 0.5f);
                if (mask[ix] < 255) nontrivial = 1;
            }
        for (z = 0; z < W; z++)
            for (x = 0; x < W; x++) {
                int dx, dz, near = 0;
                /* Only where this instance has no blades within a texel: a texel of its own grass under other ground
                 * (a basin's floor, a slab that is a ground section) keeps its 0. Testing the free grass (cls 1) here
                 * instead put 255 back under everything that lies on the grass wider than two texels: only a one-texel
                 * rim stayed masked and the blades stood through the middle (the full-game pack until 2026-12-19). */
                if (blade[z * W + x]) continue;
                for (dz = -1; dz <= 1 && !near; dz++)
                    for (dx = -1; dx <= 1; dx++) {
                        const int xx = x + dx, zz = z + dz;
                        if (xx >= 0 && zz >= 0 && xx < W && zz < W && blade[zz * W + xx]) { near = 1; break; }
                    }
                if (!near) mask[z * W + x] = 255;   /* no blade samples it: the value does not matter */
            }
        nnon += nontrivial;
        nsolinst += nsol > 0;
        wrf(f, in->mn[0]); wrf(f, in->mn[1]); wrf(f, in->mn[2]); wrf(f, in->mx[0]); wrf(f, in->mx[1]); wrf(f, in->mx[2]);
        wrf(f, in->cy); wrf(f, wy); wrf(f, x0); wrf(f, z0); wrf(f, size);
        wr32(f, (uint32_t) wset); wr32(f, (uint32_t) wbmp); wr32(f, (uint32_t) in->set); wr32(f, (uint32_t) in->bmp);
        wr32(f, (uint32_t) (nontrivial | (noplane << 1)));
        wr32(f, nown); wr32(f, nsol); wr32(f, nborder); wr32(f, nwat); wr32(f, (uint32_t) W); wr32(f, (uint32_t) in->af);
        fwrite(mask, 1, (size_t) W * W, f);
    }
    for (i = 0; i < s_nwat; i++) {
        int k;
        for (k = 0; k < 3; k++) wrf(f, s_wat[i].mn[k]);
        for (k = 0; k < 3; k++) wrf(f, s_wat[i].mx[k]);
        wr32(f, (uint32_t) s_wat[i].set); wr32(f, (uint32_t) s_wat[i].bmp); wr32(f, (uint32_t) s_wat[i].af);
    }
    for (i = 0; i < s_nsol; i++) {
        const Solid *o = &s_sol[i];
        int k;
        for (k = 0; k < 3; k++) wrf(f, o->mn[k]);
        for (k = 0; k < 3; k++) wrf(f, o->mx[k]);
        wr32(f, (uint32_t) o->set); wr32(f, (uint32_t) o->bmp); wr32(f, (uint32_t) o->src); wr32(f, (uint32_t) o->type);
        wr32(f, (uint32_t) o->render); wr32(f, (uint32_t) o->nt); wr32(f, (uint32_t) o->texels); wr32(f, (uint32_t) o->af);
    }
    for (i = 0; i < s_nobj; i++) {
        const Obj *o = &s_obj[i];
        int k;
        for (k = 0; k < 3; k++) wrf(f, o->pos[k]);
        wr32(f, (uint32_t) o->idx); wr32(f, (uint32_t) o->type); wr32(f, (uint32_t) o->dev); wr32(f, (uint32_t) o->drawn);
        wr32(f, (uint32_t) o->nsolid); wr32(f, (uint32_t) o->nother);
    }
    if (fclose(f) != 0) { fprintf(stderr, "[grassbake] write failed: %s\n", s_path); exit(4); }
    fprintf(stderr, "[grassbake] level %d: grids %u (%u complete, %u at the frame cap), statics %u/%u drew, grass-set placements %u: "
            "%u grass, %u other bitmap, %u untagged; instances %d (%d with a mask, %d with solids on them), water draws %d, "
            "solids %d, objects %d, other ground %d, refused meshes %u, frames %u + %u objects -> %s\n",
            s_level, s_stat[ST_GRIDS], s_stat[ST_GRIDS_DONE], s_stat[ST_GRIDS_CAPPED], s_stat[ST_STATICS_DRAWN],
            s_stat[ST_STATICS], s_stat[ST_GSET], s_stat[ST_GID], s_stat[ST_GNOTGRASS], s_stat[ST_GUNTAGGED],
            s_ninst, nnon, nsolinst, s_nwat, s_nsol, s_nobj, s_ngnd, s_stat[ST_REFUSED], s_stat[ST_FRAMES],
            s_stat[ST_OBJ_FRAMES], s_path);
}
