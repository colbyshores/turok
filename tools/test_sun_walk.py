#!/usr/bin/env python3
"""Fixture test for the native sun occlusion walk (sun.c Sun__RayClear and its occluder list), compiled from
the REAL sun.c block and the REAL region plane/containment functions of romstruc.c, run over synthetic region
meshes. Usage: python3 tools/test_sun_walk.py  (from the repo root)."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
eng = repo / "src/PR/tengine"
sun = (eng / "sun.c").read_text()
rom = (eng / "romstruc.c").read_text()

def between(src, a, b):
    i = src.index(a); j = src.index(b, i + len(a)); return src[i:j]
def function(src, head):
    i = src.index(head); j = src.index("\n}\n", i) + 3; return src[i:j]

walk = between(sun, "#define SUN_WALK_MAX_EDGES", "/* Fraction of the sun's RDP footprint")
planes = "\n".join(function(rom, h) for h in (
    "CVector3 CGameRegion__GetCeilingNormal(CGameRegion *pThis)",
    "float CGameRegion__GetCeilingHeight(CGameRegion *pThis, float X, float Z)",
    "CVector3 CGameRegion__GetGroundNormal(CGameRegion *pThis)",
    "float CGameRegion__GetGroundHeight(CGameRegion *pThis, float X, float Z)",
    "BOOL CGameRegion__InRegion(CGameRegion *pThis, float X, float Z)"))

ACC = r'''
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PLATFORM_PORT 1
#define TRUE 1
#define FALSE 0
typedef int BOOL;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef struct { float x, y, z; } CVector3;
typedef struct { CVector3 m_vCorner; float m_Ceiling; } CROMCorner;
typedef struct CGameRegion_t { WORD m_nRegionSet, m_wFlags; CROMCorner *m_pCorners[3]; struct CGameRegion_t *m_pNeighbors[3]; } CGameRegion;
typedef struct CROMBounds_t { CVector3 m_vMin, m_vMax; } CROMBounds;
typedef struct { struct { struct { CGameRegion *m_pCurrentRegion; } ih; } ah; } CGameObjectInstance;
#define REGFLAG_CEILING (1 << 6)
#define STATIC_INSTANCE_TRANSPARENCY (1 << 2)
#define SCALING_FACTOR 1.0f
#define PORT_REGION_BAD(r) (0)
#define turok_rd_f32(p) (*(const float *)(p))
#define turok_memcpy_unaligned(d, s, n) memcpy((d), (s), (n))
static CGameObjectInstance g_player;
typedef struct { int m_WarpID; CVector3 m_vEye; } CEngineApp;
static CEngineApp g_app;
#define GetApp() (&g_app)
#define CEngineApp__GetPlayer(app) (&g_player)
#define CEngineApp__GetEyePos(app) ((app)->m_vEye)
#define CREDITS_WARP_ID 32400
static struct { BOOL InSun; } CTurokMovement;
static struct { CVector3 m_vDir; } sun;
typedef struct { int dummy; } CViewVolume;
static CViewVolume view_volume;
static BOOL g_sun_in_frustum;
static CVector3 g_sun_tested;
static BOOL CViewVolume__IsOverlappingNoFarClip(CViewVolume *v, int n, CVector3 *p) { (void) v; (void) n; g_sun_tested = *p; return g_sun_in_frustum; }
static void CVector3__Add(CVector3 *d, const CVector3 *a, const CVector3 *b) { d->x = a->x + b->x; d->y = a->y + b->y; d->z = a->z + b->z; }
static void CVector3__Subtract(CVector3 *d, const CVector3 *a, const CVector3 *b) { d->x = a->x - b->x; d->y = a->y - b->y; d->z = a->z - b->z; }
static void CVector3__Cross(CVector3 *d, const CVector3 *a, const CVector3 *b)
{ CVector3 r; r.x = a->y*b->z - a->z*b->y; r.y = a->z*b->x - a->x*b->z; r.z = a->x*b->y - a->y*b->x; *d = r; }
static float CVector3__Magnitude(const CVector3 *v) { return sqrtf(v->x*v->x + v->y*v->y + v->z*v->z); }
static void CVector3__MultScaler(CVector3 *d, const CVector3 *v, float s) { d->x = v->x*s; d->y = v->y*s; d->z = v->z*s; }
static void CVector3__Normalize(CVector3 *v) { float m = CVector3__Magnitude(v); if (m > 0.0f) CVector3__MultScaler(v, v, 1.0f / m); }
'''

DRV = r'''
static int fail;
/* A grid of g_N x g_N square cells of side g_S, two triangles each, linked through shared edges. */
#define NMAX 64
static int g_N = 24;
static float g_S = 100.0f, g_r0 = 1500.0f, g_r1 = 1600.0f;
static CROMCorner g_corner[(NMAX + 1) * (NMAX + 1)];
static CGameRegion g_rgn[NMAX * NMAX * 2];
static int g_live[NMAX * NMAX];

static CROMCorner *corner(int i, int k) { return &g_corner[k * (g_N + 1) + i]; }
static void tri(CGameRegion *r, CROMCorner *a, CROMCorner *b, CROMCorner *c)
{
    r->m_pCorners[0] = a; r->m_pCorners[1] = b; r->m_pCorners[2] = c;
    /* order the corners so that the centroid is inside (the winding CGameRegion__InRegion expects) */
    if (!CGameRegion__InRegion(r, (a->m_vCorner.x + b->m_vCorner.x + c->m_vCorner.x) / 3.0f, (a->m_vCorner.z + b->m_vCorner.z + c->m_vCorner.z) / 3.0f))
        { r->m_pCorners[1] = c; r->m_pCorners[2] = b; }
}
static void build(float (*height)(float x, float z), float ceiling)
{
    int i, k, a, e, f, di, dk;
    memset(g_rgn, 0, sizeof g_rgn);
    for (k = 0; k <= g_N; k++) for (i = 0; i <= g_N; i++) {
        CROMCorner *c = corner(i, k); c->m_vCorner.x = i * g_S; c->m_vCorner.z = k * g_S;
        c->m_vCorner.y = height(i * g_S, k * g_S); c->m_Ceiling = ceiling; }
    for (k = 0; k < g_N; k++) for (i = 0; i < g_N; i++) {
        CGameRegion *r = &g_rgn[(k * g_N + i) * 2];
        tri(r, corner(i, k), corner(i + 1, k), corner(i + 1, k + 1));
        tri(r + 1, corner(i, k), corner(i + 1, k + 1), corner(i, k + 1)); }
    /* neighbours: the live region of this or an adjacent cell across the same two corners */
    for (a = 0; a < g_N * g_N * 2; a++) for (e = 0; e < 3; e++) {
        CROMCorner *p = g_rgn[a].m_pCorners[e], *q = g_rgn[a].m_pCorners[e == 2 ? 0 : e + 1];
        int ci = (a / 2) % g_N, ck = (a / 2) / g_N;
        if (!g_live[a / 2]) continue;
        for (dk = -1; dk <= 1; dk++) for (di = -1; di <= 1; di++) {
            int ni = ci + di, nk = ck + dk, t;
            if (ni < 0 || nk < 0 || ni >= g_N || nk >= g_N || !g_live[nk * g_N + ni]) continue;
            for (t = 0; t < 2; t++) {
                CGameRegion *b = &g_rgn[(nk * g_N + ni) * 2 + t];
                if (b == &g_rgn[a]) continue;
                for (f = 0; f < 3; f++)
                    if (b->m_pCorners[f] == q && b->m_pCorners[f == 2 ? 0 : f + 1] == p) g_rgn[a].m_pNeighbors[e] = b; } } }
}
static float flat(float x, float z) { (void) x; (void) z; return 0.0f; }
static float ridge(float x, float z) { (void) x; return (z >= g_r0 && z <= g_r1) ? 1200.0f : 0.0f; }

static CGameRegion *region_at(float x, float z)
{
    int a;
    for (a = 0; a < g_N * g_N * 2; a++) if (g_live[a / 2] && CGameRegion__InRegion(&g_rgn[a], x, z)) return &g_rgn[a];
    return NULL;
}
static void live_all(void) { int i; for (i = 0; i < NMAX * NMAX; i++) g_live[i] = 1; }
static void hole(int i0, int k0, int i1, int k1) { int i, k; for (k = k0; k <= k1; k++) for (i = i0; i <= i1; i++) g_live[k * g_N + i] = 0; }
static void box(float x0, float z0, float x1, float z1, float top, DWORD flags)
{ CROMBounds b; b.m_vMin.x = x0; b.m_vMin.y = 0.0f; b.m_vMin.z = z0; b.m_vMax.x = x1; b.m_vMax.y = top; b.m_vMax.z = z1; CSun__NoteOccluder(&b, flags); }

/* The sun's elevation in the game: m_vDir = normalize(-0.667424, 2*0.476731, -0.572078), about 47 deg. */
static int clear_toward(float ex, float ez, float tx, float tz, float maxDist)
{
    CVector3 from, to; float hx = tx - ex, hz = tz - ez, h = sqrtf(hx*hx + hz*hz), up = 1.0721f;
    from.x = ex; from.z = ez; from.y = CGameRegion__GetGroundHeight(region_at(ex, ez), ex, ez) + 55.0f;
    to.x = ex + hx / h * 20000.0f; to.z = ez + hz / h * 20000.0f; to.y = from.y + up * 20000.0f;
    g_player.ah.ih.m_pCurrentRegion = region_at(ex, ez);
    return Sun__RayClear(&from, &to, maxDist);
}

static void expect(const char *what, int got, int want)
{ printf("%-66s %s (want %s)\n", what, got ? "clear" : "blocked", want ? "clear" : "blocked"); if (got != want) fail = 1; }

/* CSun__ResetOccluders arms the recording only in a frame whose sun can be on screen (CSun__ReadZDepth's test) */
static void gate_tests(void)
{
    int ok;
    sun.m_vDir.x = 0.0f; sun.m_vDir.y = 1.0f; sun.m_vDir.z = 0.0f; g_app.m_vEye.x = 5; g_app.m_vEye.y = 6; g_app.m_vEye.z = 7;
    CTurokMovement.InSun = FALSE; g_app.m_WarpID = 0; g_sun_in_frustum = TRUE; CSun__ResetOccluders();
    ok = !g_bSunWantsOccluders;
    CTurokMovement.InSun = TRUE; g_sun_in_frustum = FALSE; CSun__ResetOccluders(); ok = ok && !g_bSunWantsOccluders;
    g_sun_in_frustum = TRUE; CSun__ResetOccluders(); ok = ok && g_bSunWantsOccluders && g_sun_tested.y == 6.0f + 1000.0f && g_sun_tested.x == 5.0f;
    CTurokMovement.InSun = FALSE; g_app.m_WarpID = CREDITS_WARP_ID; CSun__ResetOccluders(); ok = ok && g_bSunWantsOccluders;
    printf("%-66s %s\n", "recording armed only when InSun (or credits) and the sun is in the frustum", ok ? "yes" : "NO");
    if (!ok) fail = 1;
    CTurokMovement.InSun = TRUE; g_app.m_WarpID = 0; g_sun_in_frustum = TRUE;
}

int main(void)
{
    gate_tests();
    /* trunk: a 2x2-cell hole in the walkable graph at x,z 1100..1300 */
    live_all(); hole(11, 11, 12, 12); build(flat, 5000.0f);
    CSun__ResetOccluders(); box(1100, 1100, 1300, 1300, 3000, 0);
    expect("trunk 2 cells away, drawn box above the ray: hidden", clear_toward(850, 850, 1200, 1200, 8000), 0);
    expect("same, eye under open sky looking away from the trunk", clear_toward(850, 850, 500, 500, 8000), 1);
    CSun__ResetOccluders();
    expect("same trunk, nothing drawn there (wall with no geometry): fails open", clear_toward(850, 850, 1200, 1200, 8000), 1);
    box(1100, 1100, 1300, 1300, 200, 0);
    expect("drawn box lower than the ray at the wall: clear", clear_toward(850, 850, 1200, 1200, 8000), 1);
    CSun__ResetOccluders(); box(1100, 1100, 1300, 1300, 3000, STATIC_INSTANCE_TRANSPARENCY);
    expect("only a translucent instance there: clear", clear_toward(850, 850, 1200, 1200, 8000), 1);
    CSun__ResetOccluders(); box(1100, 1100, 1300, 1300, 30000, 0);
    expect("wall 1000+ units up the ray (beyond SUN_WALL_MAX_RISE): clear", clear_toward(250, 250, 1200, 1200, 8000), 1);
    expect("wall beyond the far clip: clear", clear_toward(850, 850, 1200, 1200, 200), 1);
    expect("map edge wall with no drawn box over it: clear", clear_toward(150, 1200, -500, 1200, 8000), 1);
    {   /* the occluder list keeps SUN_OCCLUDERS_MAX entries and ignores the rest */
        int i; CSun__ResetOccluders();
        for (i = 0; i < SUN_OCCLUDERS_MAX; i++) box(-9000, -9000, -8900, -8900, 10, 0);
        box(1100, 1100, 1300, 1300, 3000, 0);
        expect("box past a full occluder list is not tested: clear", clear_toward(850, 850, 1200, 1200, 8000), 1);
    }

    /* ground: a 1200-high ridge band at z 1500..1600 across the whole map */
    live_all(); build(ridge, 5000.0f); CSun__ResetOccluders();
    expect("ridge ahead, ray below its top: hidden", clear_toward(1200, 1300, 1200, 2400, 8000), 0);
    expect("ridge far enough that the ray clears it: clear", clear_toward(1200, 200, 1200, 2400, 8000), 1);
    expect("ridge behind the eye: clear", clear_toward(1200, 1300, 1200, 100, 8000), 1);

    /* ceiling: the cells over z 900..1100 are a REGFLAG_CEILING overhang 150 above the ground */
    live_all(); build(flat, 150.0f);
    { int a; for (a = 0; a < g_N * g_N * 2; a++) { CGameRegion *r = &g_rgn[a]; int k = (a / 2) / g_N;
        if (k >= 9 && k <= 10) r->m_wFlags |= REGFLAG_CEILING; } }
    expect("ray rises through an overhang (above a ceiling region's ceiling)", clear_toward(1200, 800, 1200, 2000, 8000), 0);
    { int a; for (a = 0; a < g_N * g_N * 2; a++) g_rgn[a].m_wFlags &= ~REGFLAG_CEILING; }
    expect("same ceiling values without REGFLAG_CEILING: clear", clear_toward(1200, 800, 1200, 2000, 8000), 1);

    /* clamp: a plane never leaves its corners' range */
    printf("Sun__Clamp3: inside %.1f, above %.1f, below %.1f\n", Sun__Clamp3(5, 0, 10, 3), Sun__Clamp3(9000, 0, 10, 3), Sun__Clamp3(-7, 0, 10, 3));
    if (Sun__Clamp3(5, 0, 10, 3) != 5.0f || Sun__Clamp3(9000, 0, 10, 3) != 10.0f || Sun__Clamp3(-7, 0, 10, 3) != 0.0f) fail = 1;

    /* budget: 2-unit cells, a ridge at z 120..124; this ray crosses 2 edges per cell row (a row edge and a
     * diagonal), so the ridge is about 20 crossings from z 100 and about 120 (> SUN_WALK_MAX_EDGES) from z 1 */
    g_N = 64; g_S = 2.0f; g_r0 = 120.0f; g_r1 = 124.0f; live_all(); build(ridge, 5000.0f); CSun__ResetOccluders();
    {   CVector3 from, to; int got;
        from.x = 41; from.z = 101; from.y = 55; to.x = 41 + 100; to.z = 101 + 1000; to.y = 55 + 100;
        g_player.ah.ih.m_pCurrentRegion = region_at(from.x, from.z); got = Sun__RayClear(&from, &to, 8000);
        expect("nearly level ray, ridge 10 cell rows away (inside the edge budget): hidden", got, 0);
        from.x = 41; from.z = 1; to.x = 41 + 100; to.z = 1 + 1000;
        g_player.ah.ih.m_pCurrentRegion = region_at(from.x, from.z); got = Sun__RayClear(&from, &to, 8000);
        expect("same ray, ridge 60 cell rows away (past SUN_WALK_MAX_EDGES): fails open", got, 1); }

    puts(fail ? "test_sun_walk: FAIL" : "test_sun_walk: PASS");
    return fail;
}
'''

src = ACC + planes + "\n" + walk + DRV
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(src)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-Wno-unused-function",
                        "-Wno-unused-variable", str(c), "-o", d + "/t", "-lm"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, r.stderr[-800:]); sys.exit(r.returncode)
