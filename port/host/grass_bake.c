/* grass_bake.c -- the ground-detail mask bake: host developer builds only (port/include/turok_grassbake.h).
 *
 * One process bakes one cart level (tools/ground/make_ground_pack.sh runs one per level):
 *   1. the game loads the level (TUROK_WARP); after it settles, scene.c's environment pass TOURS it: every grid
 *      section in index order, each until all of its static instances have drawn and nothing new was seen for two
 *      frames (at most TOUR_MAX_FRAMES), every static instance drawn whatever the camera sees;
 *   2. the ground detail module reports every decompressed section (its floor triangles), every staged world draw
 *      (water surfaces, thin objects, other ground) and every grass instance (its runtime key: the shell mesh's world
 *      box), with the counts the coverage report needs;
 *   3. at the end of the tour it makes each grass instance's mask (64 x 64 over its world square: 0 under thin static
 *      objects and other ground lying on the grass, a noisy feather toward ground that is not grass) and its VISIBLE
 *      water height, writes the level's intermediate (GRB2, below) to $TUROK_GRASS_BAKE and exits.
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

#define MASK_W          64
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
int turok_grassbake_touring(void) { return s_on > 0 && s_tour == 1; }
void turok_grassbake_static(int on) { s_static = on; }   /* 1 static instances, 2 simple instances (water/grass only) */

/* ------------------------------------------------------------------ the level's records */
typedef struct { float mn[3], mx[3]; int set, bmp; } Box;
typedef struct {
    float mn[3], mx[3], cy;
    int set, bmp;
    float *tri; int nt;                   /* world floor triangles */
} Inst;
typedef struct { float mn[3], mx[3]; float *tri; int nt; } Ground;   /* other ground: world floor triangles */
static Inst   *s_inst;  static int s_ninst, s_cinst;
static Ground *s_gnd;   static int s_ngnd, s_cgnd;
static Box    *s_wat;   static int s_nwat, s_cwat;
static Box    *s_thin;  static int s_nthin, s_cthin;
static uint64_t *s_seen; static uint8_t *s_seen_kind; static int s_nseen, s_cseen, s_cseenk;   /* grass-set placements */
static int s_level = -1, s_newrec;
static unsigned s_stat[16];
enum { ST_GRIDS, ST_GRIDS_DONE, ST_STATICS, ST_STATICS_DRAWN, ST_GSET, ST_GID, ST_GNOTGRASS, ST_GUNTAGGED,
       ST_REFUSED, ST_FRAMES, ST_WATER, ST_THIN, ST_GROUND, ST_FRAMES_MAX, ST_GRIDS_CAPPED, ST_INST_DUP };

static void clear_level(void)
{
    int i;
    for (i = 0; i < s_ninst; i++) free(s_inst[i].tri);
    for (i = 0; i < s_ngnd; i++) free(s_gnd[i].tri);
    s_ninst = s_ngnd = s_nwat = s_nthin = s_nseen = 0;
    memset(s_stat, 0, sizeof s_stat);
}

void turok_grassbake_level(int level)
{
    if (!turok_grassbake_on() || level == s_level) return;
    if (s_tour == 1) fprintf(stderr, "[grassbake] level %d -> %d during the tour: the tour starts again\n", s_level, level);
    s_level = level;
    clear_level();
    s_tour = 0; s_settle = 0;   /* a warp that passes through another level first: tour the one it ends in */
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
    (*arr)[*n].set = set; (*arr)[*n].bmp = bmp;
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
    if (mat->key.flags & TGFX_MF_WATER) { add_box(&s_wat, &s_nwat, &s_cwat, a, b, set, bmp); return; }
    if (kind == 1 || kind == 3 || s_static == 2) return;   /* grass ground itself, unknown, or a simple instance (moves) */
    {   /* other ground: a section with floor triangles, drawn with a texture that is not a grass identity */
        const Sect *s = sect_of(m);
        if (s && s->nfloor) {
            for (i = 0; i < s_ngnd && !same_box(s_gnd[i].mn, s_gnd[i].mx, a, b); i++) {}
            if (i == s_ngnd) {
                Ground *g;
                GROW(s_gnd, s_ngnd, s_cgnd);
                g = &s_gnd[s_ngnd++];
                memcpy(g->mn, a, 12); memcpy(g->mx, b, 12);
                world_tris(s, M, &g->tri); g->nt = s->nfloor;
                s_newrec++;
            }
        }
    }
    /* a thin static object that can lie on the grass (a slab, a plate, a log): flat, smallish */
    if (b[1] - a[1] < 10.0f && b[0] - a[0] < 150.0f && b[2] - a[2] < 150.0f && b[0] - a[0] > 3.0f && b[2] - a[2] > 3.0f)
        add_box(&s_thin, &s_nthin, &s_cthin, a, b, set, bmp);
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
    if (s_grid >= ngrids) {
        s_tour = 2;
        write_level();
        fflush(stderr);
        exit(0);
    }
    s_newrec = 0;
    return s_grid;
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
static void ft_add(const float *t, int grass, int inst)
{
    int k, x0, x1, z0, z1, x, z;
    float mnx = t[0], mxx = t[0], mnz = t[2], mxz = t[2];
    if (s_nft == s_cft) {
        s_cft = s_cft ? s_cft * 2 : 4096;
        s_ft = (float *) realloc(s_ft, (size_t) s_cft * 9 * sizeof(float));
        s_ft_grass = (uint8_t *) realloc(s_ft_grass, (size_t) s_cft);
        s_ft_inst = (int *) realloc(s_ft_inst, (size_t) s_cft * sizeof(int));
        if (!s_ft || !s_ft_grass || !s_ft_inst) exit(3);
    }
    memcpy(&s_ft[s_nft * 9], t, 9 * sizeof(float));
    s_ft_grass[s_nft] = (uint8_t) grass; s_ft_inst[s_nft] = inst;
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

/* (x, z) inside a water draw at height wy (within `margin` of its box): the water's own extent */
static int in_water(float x, float z, float wy, float margin)
{
    int w;
    for (w = 0; w < s_nwat; w++) {
        const Box *b = &s_wat[w];
        if (is_not_water(b->set) || fabsf(0.5f * (b->mn[1] + b->mx[1]) - wy) > 2.0f) continue;
        if (x >= b->mn[0] - margin && x <= b->mx[0] + margin && z >= b->mn[2] - margin && z <= b->mx[2] + margin) return 1;
    }
    return 0;
}

/* GRB2, little endian:
 *   "GRB2" u32 version 1, i32 level, u32 ninst, u32 nwater, u32 nthin, u32 stats[16]
 *   ninst x { f32 mn[3], mx[3], collision_y, visible_y, x0, z0, size; i32 water_set, water_bmp, set, bmp;
 *             u32 flags (1 = the mask has a texel under 255 on the instance's own grass, 2 = no water plane: the
 *             visible water does not cover every blade below it, so the mask carries it); u8 mask[64 * 64] }
 *   nwater x { f32 mn[3], mx[3]; i32 set, bmp }
 *   nthin  x { f32 mn[3], mx[3]; i32 set, bmp } */
static void wr32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void wrf(FILE *f, float v) { fwrite(&v, 4, 1, f); }

static void write_level(void)
{
    static uint8_t cls[MASK_W * MASK_W], mask[MASK_W * MASK_W];
    static float hgt[MASK_W * MASK_W];
    FILE *f;
    int i, x, z, nnon = 0;
    s_stat[ST_THIN] = (unsigned) s_nthin; s_stat[ST_WATER] = (unsigned) s_nwat; s_stat[ST_GROUND] = (unsigned) s_ngnd;
    for (i = 0; i < s_nseen; i++) {
        s_stat[ST_GSET]++;
        s_stat[s_seen_kind[i] == 1 ? ST_GID : s_seen_kind[i] == 2 ? ST_GNOTGRASS : ST_GUNTAGGED]++;
    }
    /* the level's floor triangles in buckets */
    s_nft = s_nbk = 0;
    for (i = 0; i < s_ninst; i++) { int t; for (t = 0; t < s_inst[i].nt; t++) ft_add(&s_inst[i].tri[t * 9], 1, i); }
    for (i = 0; i < s_ngnd; i++) { int t; for (t = 0; t < s_gnd[i].nt; t++) ft_add(&s_gnd[i].tri[t * 9], 0, -1); }
    qsort(s_bk, (size_t) s_nbk, sizeof *s_bk, bk_cmp);
    f = fopen(s_path, "wb");
    if (!f) { fprintf(stderr, "[grassbake] cannot write %s\n", s_path); exit(4); }
    fwrite("GRB2", 1, 4, f); wr32(f, 1); wr32(f, (uint32_t) s_level);
    wr32(f, (uint32_t) s_ninst); wr32(f, (uint32_t) s_nwat); wr32(f, (uint32_t) s_nthin);
    for (i = 0; i < 16; i++) wr32(f, s_stat[i]);
    for (i = 0; i < s_ninst; i++) {
        const Inst *in = &s_inst[i];
        const float cx = 0.5f * (in->mn[0] + in->mx[0]), cz = 0.5f * (in->mn[2] + in->mx[2]);
        const float size = (in->mx[0] - in->mn[0] > in->mx[2] - in->mn[2] ? in->mx[0] - in->mn[0] : in->mx[2] - in->mn[2]) + 16.0f;
        const float cell = size / MASK_W, x0 = cx - 0.5f * size, z0 = cz - 0.5f * size;
        float wy = NO_WATER;
        int w, wset = -1, wbmp = -1, nontrivial = 0, noplane = 0;
        /* the visible water over the instance: the highest water-surface draw meeting its box, at most 60 above */
        for (w = 0; w < s_nwat; w++) {
            const Box *b = &s_wat[w];
            const float y = 0.5f * (b->mn[1] + b->mx[1]);
            if (is_not_water(b->set)) continue;
            if (b->mx[0] < in->mn[0] || b->mn[0] > in->mx[0] || b->mx[2] < in->mn[2] || b->mn[2] > in->mx[2]) continue;
            if (y < in->mn[1] - 60.0f || y > in->mx[1] + 60.0f) continue;
            if (y > wy) { wy = y; wset = b->set; wbmp = b->bmp; }
        }
        /* per texel: 1 = this instance's grass (hgt = its floor), 3 = another grass instance's floor, 0 = other ground
         * at about the grass's height (a material border, or ground lying on the grass: no blades), 2 = nothing (no
         * blades there anyway: the edge is not thinned) */
        for (z = 0; z < MASK_W; z++)
            for (x = 0; x < MASK_W; x++) {
                const float px = x0 + (x + 0.5f) * cell, pz = z0 + (z + 0.5f) * cell;
                int e, b0 = bk_find((int) floorf(px / BK_CELL), (int) floorf(pz / BK_CELL), &e), k, own = 0, other = 0, grass = 0;
                float h = 0.0f, ho, ref;
                for (k = b0; k < e && !own; k++)
                    if (s_ft_inst[s_bk[k].tri] == i && tri_at(&s_ft[s_bk[k].tri * 9], px, pz, &ho)) { own = 1; h = ho; }
                ref = own ? h : 0.5f * (in->mn[1] + in->mx[1]);
                for (k = b0; k < e; k++) {
                    const int t = s_bk[k].tri;
                    if (s_ft_inst[t] == i || !tri_at(&s_ft[t * 9], px, pz, &ho)) continue;
                    if (s_ft_grass[t]) { if (fabsf(ho - ref) < 24.0f) grass = 1; continue; }
                    /* other ground: beside the grass at about its height, or lying on it within the blades' reach */
                    if (own ? (ho > h - 0.5f && ho < h + 9.0f) : fabsf(ho - ref) < 24.0f) other = 1;
                }
                cls[z * MASK_W + x] = (uint8_t) (other ? 0 : own ? 1 : grass ? 3 : 2);
                hgt[z * MASK_W + x] = h;
            }
        /* The water plane is safe only if no blade of this instance outside the water's own extent lies under it (a
         * small raised basin of liquid above lower grass would otherwise thin the whole instance). Unsafe: no plane;
         * the texels inside the water get the under-water density in the mask instead (the ramp's own curve). */
        noplane = 0;
        if (wy > NO_WATER * 0.5f) {
            int unsafe = 0;
            for (z = 0; z < MASK_W; z++)
                for (x = 0; x < MASK_W; x++) {
                    const float px = x0 + (x + 0.5f) * cell, pz = z0 + (z + 0.5f) * cell;
                    if (cls[z * MASK_W + x] != 1 || !(hgt[z * MASK_W + x] < wy)) continue;
                    if (!in_water(px, pz, wy, cell)) unsafe++;
                }
            noplane = unsafe > 0;
        }
        for (z = 0; z < MASK_W; z++)
            for (x = 0; x < MASK_W; x++) {
                const int ix = z * MASK_W + x;
                const float wxp = x0 + (x + 0.5f) * cell, wzp = z0 + (z + 0.5f) * cell;
                float d = 4.0f, m;
                int dx, dz, o;
                if (cls[ix] != 1) { mask[ix] = cls[ix] ? 255 : 0; continue; }
                /* the distance (texels) to ground that is not grass: a feathered, noisy border */
                for (dz = -4; dz <= 4; dz++)
                    for (dx = -4; dx <= 4; dx++) {
                        const int xx = x + dx, zz = z + dz;
                        float r;
                        if (xx < 0 || zz < 0 || xx >= MASK_W || zz >= MASK_W || cls[zz * MASK_W + xx]) continue;
                        r = sqrtf((float) (dx * dx + dz * dz));
                        if (r < d) d = r;
                    }
                if (d >= 4.0f) m = 1.0f;   /* no border in reach: full (the noise feathers borders only) */
                else {
                    m = (d - 1.0f) / 2.5f + 0.45f * ((float) (mhash((uint32_t) (wxp * 0.5f) & 1023u, (uint32_t) (wzp * 0.5f) & 1023u) & 255u) / 255.0f - 0.5f);
                    m = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
                }
                /* poke-through: under a thin static object whose top is above the floor and whose bottom is in shell reach */
                for (o = 0; o < s_nthin; o++) {
                    const Box *b = &s_thin[o];
                    if (wxp < b->mn[0] - 1.5f || wxp > b->mx[0] + 1.5f || wzp < b->mn[2] - 1.5f || wzp > b->mx[2] + 1.5f) continue;
                    if (b->mx[1] > hgt[ix] + 0.5f && b->mn[1] < hgt[ix] + 9.0f) { m = 0.0f; break; }
                }
                if (noplane && hgt[ix] < wy && in_water(wxp, wzp, wy, 0.0f)) {
                    /* under the water, texel by texel: the ramp's curve, 0.62 (1 - q)^1.5 at q = depth / 28 */
                    const float q = (wy - hgt[ix]) / 28.0f;
                    const float u = q >= 1.0f ? 0.0f : 0.62f * (1.0f - q) * sqrtf(1.0f - q);
                    if (u < m) m = u;
                }
                mask[ix] = (uint8_t) (m * 255.0f + 0.5f);
                if (mask[ix] < 255) nontrivial = 1;
            }
        for (z = 0; z < MASK_W; z++)
            for (x = 0; x < MASK_W; x++) {
                int dx, dz, near = 0;
                if (cls[z * MASK_W + x] == 1) continue;
                for (dz = -1; dz <= 1 && !near; dz++)
                    for (dx = -1; dx <= 1; dx++) {
                        const int xx = x + dx, zz = z + dz;
                        if (xx >= 0 && zz >= 0 && xx < MASK_W && zz < MASK_W && cls[zz * MASK_W + xx] == 1) { near = 1; break; }
                    }
                if (!near) mask[z * MASK_W + x] = 255;   /* no blade samples it: the value does not matter */
            }
        nnon += nontrivial;
        wrf(f, in->mn[0]); wrf(f, in->mn[1]); wrf(f, in->mn[2]); wrf(f, in->mx[0]); wrf(f, in->mx[1]); wrf(f, in->mx[2]);
        wrf(f, in->cy); wrf(f, wy); wrf(f, x0); wrf(f, z0); wrf(f, size);
        wr32(f, (uint32_t) wset); wr32(f, (uint32_t) wbmp); wr32(f, (uint32_t) in->set); wr32(f, (uint32_t) in->bmp);
        wr32(f, (uint32_t) (nontrivial | (noplane << 1)));
        fwrite(mask, 1, sizeof mask, f);
    }
    for (i = 0; i < s_nwat; i++) {
        int k;
        for (k = 0; k < 3; k++) wrf(f, s_wat[i].mn[k]);
        for (k = 0; k < 3; k++) wrf(f, s_wat[i].mx[k]);
        wr32(f, (uint32_t) s_wat[i].set); wr32(f, (uint32_t) s_wat[i].bmp);
    }
    for (i = 0; i < s_nthin; i++) {
        int k;
        for (k = 0; k < 3; k++) wrf(f, s_thin[i].mn[k]);
        for (k = 0; k < 3; k++) wrf(f, s_thin[i].mx[k]);
        wr32(f, (uint32_t) s_thin[i].set); wr32(f, (uint32_t) s_thin[i].bmp);
    }
    if (fclose(f) != 0) { fprintf(stderr, "[grassbake] write failed: %s\n", s_path); exit(4); }
    fprintf(stderr, "[grassbake] level %d: grids %u (%u complete, %u at the frame cap), statics %u/%u drew, grass-set placements %u: "
            "%u grass, %u other bitmap, %u untagged; instances %d (%d with a mask), water draws %d, thin objects %d, "
            "other ground %d, refused meshes %u, frames %u -> %s\n",
            s_level, s_stat[ST_GRIDS], s_stat[ST_GRIDS_DONE], s_stat[ST_GRIDS_CAPPED], s_stat[ST_STATICS_DRAWN],
            s_stat[ST_STATICS], s_stat[ST_GSET], s_stat[ST_GID], s_stat[ST_GNOTGRASS], s_stat[ST_GUNTAGGED],
            s_ninst, nnon, s_nwat, s_nthin, s_ngnd, s_stat[ST_REFUSED], s_stat[ST_FRAMES], s_path);
}
