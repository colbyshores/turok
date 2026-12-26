#!/usr/bin/env python3
"""Where a shaped shadow ends (romstruc.c CGameRegion__WallOnWay, issue 6): the REAL function compiled against a floor map
of one strip of triangles along x. The class: everything that stands as a wall in a floor map ends the shadow — no floor,
a closed door, a step, and a slope too steep to walk that climbs a man's height (level with the floor at its foot) — and
what does not stand there does not: level floor, a low bank, an open door, however many regions the way crosses.
Exit 0 and "test_fx_shadow_wall: PASS" when clean."""
import subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
rom = (repo / "src/PR/tengine/romstruc.c").read_text(errors="surrogateescape")
a = rom.index("#define WALLONWAY_REGIONS"); b = rom.index("#endif", a)
PROG = r"""
#include <stdio.h>
#include <math.h>
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define SCALING_FACTOR 10.24f
#define TURFX_LT(a, b) ((a) < (b))
#define REGFLAG_DOOR 2
#define REGFLAG_OPENDOOR 4
#define REGFLAG_CLIFF 8
#define PORT_REGION_BAD(r) 0
typedef struct { float x, y, z; } CVector3;
typedef struct { CVector3 m_vCorner; } CROMCorner;
typedef struct CGameRegion_t { int m_wFlags; CROMCorner *m_pCorners[3]; struct CGameRegion_t *m_pNeighbors[3]; } CGameRegion;
static BOOL CGameRegion__IsCliff(CGameRegion *r) { return (r->m_wFlags & REGFLAG_CLIFF) != 0; }
static float CGameRegion__GetGroundHeight(CGameRegion *r, float x, float z)
{
    const CVector3 p = r->m_pCorners[0]->m_vCorner, q = r->m_pCorners[1]->m_vCorner, s = r->m_pCorners[2]->m_vCorner;
    const float ux = q.x - p.x, uy = q.y - p.y, uz = q.z - p.z, vx = s.x - p.x, vy = s.y - p.y, vz = s.z - p.z;
    const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    return p.y - (nx * (x - p.x) + nz * (z - p.z)) / ny;
}
""" + rom[a:b] + r"""
/* A strip 0 <= z <= 100 along +x: square i spans x = 100 i .. 100 i + 100, two triangles. */
#define N 200
static CROMCorner C[2 * N + 2]; static CGameRegion R[2 * N];
static void map(const float *h, int n)          /* h[i] = the floor's height at x = 100 i */
{
    int i, k;
    for (i = 0; i <= n; i++) for (k = 0; k < 2; k++) C[2 * i + k].m_vCorner = (CVector3) { 100.0f * i, h[i], 100.0f * k };
    for (i = 0; i < n; i++) {
        CGameRegion *l = &R[2 * i], *r = &R[2 * i + 1];
        l->m_wFlags = r->m_wFlags = h[i] != h[i + 1] ? REGFLAG_CLIFF : 0;
        /* l: (i,0) (i,1) (i+1,1); r: (i,0) (i+1,1) (i+1,0) */
        l->m_pCorners[0] = &C[2 * i]; l->m_pCorners[1] = &C[2 * i + 1]; l->m_pCorners[2] = &C[2 * i + 3];
        r->m_pCorners[0] = &C[2 * i]; r->m_pCorners[1] = &C[2 * i + 3]; r->m_pCorners[2] = &C[2 * i + 2];
        l->m_pNeighbors[0] = i ? &R[2 * i - 1] : 0; l->m_pNeighbors[1] = 0; l->m_pNeighbors[2] = r;
        r->m_pNeighbors[0] = l; r->m_pNeighbors[1] = i + 1 < n ? &R[2 * i + 2] : 0; r->m_pNeighbors[2] = 0;
    }
}
static int bad;
static void is(const char *what, float reach, float want)     /* want < 0: nothing on the way */
{
    const float dir[2] = { 1, 0 }; float d = -1, n[2];
    const BOOL got = CGameRegion__WallOnWay(&R[1], 60, 50, dir, reach, &d, n);
    const int ok = want < 0 ? !got : got && fabsf(d - want) < 0.1f && n[0] > 0.99f;
    printf("%-60s %s (%.1f)\n", what, ok ? "ok" : "FAIL", got ? d : -1.0f);
    bad |= !ok;
}
int main(void)
{
    static float h[N + 1]; int i;
    map(h, 6); is("level floor: nothing", 400, -1); is("the floor map ends: a wall", 800, 540);
    R[6].m_wFlags |= REGFLAG_DOOR; is("a closed door", 400, 240); R[6].m_wFlags |= REGFLAG_OPENDOOR; is("an open door: nothing", 400, -1);
    for (i = 0; i <= 8; i++) h[i] = i < 4 ? 0 : 200;
    map(h, 8); is("a wall that is a steep slope: at its foot", 600, 240);
    for (i = 0; i <= 8; i++) h[i] = i < 4 ? 0 : (i == 4 ? 40 : (i == 5 ? 80 : 120));
    map(h, 8); is("a slope in several pieces: at the first one's foot", 600, 240);
    is("the way ends on the slope below a man's height: nothing", 300, -1);
    for (i = 0; i <= 8; i++) h[i] = i < 4 ? 0 : 40;
    map(h, 8); is("a low bank: nothing", 600, -1);
    for (i = 0; i <= 8; i++) h[i] = i < 4 ? 0 : -300;
    map(h, 8); is("a drop: nothing", 600, -1);
    for (i = 0; i <= N; i++) h[i] = 0;
    map(h, 50); is("a wall beyond many small regions", 20000, 4940);
    printf("test_fx_shadow_wall: %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
"""
with tempfile.TemporaryDirectory() as d:
    (Path(d) / "t.c").write_text(PROG)
    subprocess.run(["gcc", "-O1", "-w", "-o", d + "/t", d + "/t.c", "-lm"], check=True)
    sys.exit(subprocess.run([d + "/t"]).returncode)
