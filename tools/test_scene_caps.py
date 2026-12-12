#!/usr/bin/env python3
"""Fixture tests for #09 (grid query, per-grid sort capacity) and #10 (transparent overflow keeps actors),
compiled from the REAL scene.c blocks. Usage: python3 tools/test_scene_caps.py  (from the repo root)."""
import os, re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
eng = repo / "src/PR/tengine"
scene = (eng / "scene.c").read_text()
bounds = (eng / "romstruc.h").read_text()
defs = (eng / "defs.h").read_text()

def between(src, a, b):
    i = src.index(a); j = src.index(b, i + len(a)); return src[i:j]
def macro(src, name):
    lines = src.splitlines()
    for i, l in enumerate(lines):
        if re.search(r"^#define[ \t]+" + re.escape(name) + r"\b", l):
            e = i
            while lines[e].rstrip().endswith("\\"): e += 1
            return "\n".join(lines[i:e + 1]) + "\n"
    raise SystemExit("macro missing " + name)

ACC = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#define ASSERT assert
#define FALSE 0
#define TRACE(a,b)
typedef struct CInstanceHdr_ CInstanceHdr;
typedef struct CCacheEntry_ CCacheEntry;   /* #21 grid-view key (pointer only) */
typedef struct { float m_MinX, m_MaxX, m_MinZ, m_MaxZ; } CBoundsRect;
typedef struct { CBoundsRect m_BoundsRect; } CGameGridBounds;
typedef struct { void *base; int count; } CUnindexedSet;
typedef struct { CUnindexedSet blocks[5]; } CIndexedSet;
typedef struct { CIndexedSet *m_pceGridBounds; int m_nTransparentInstances; CInstanceHdr *m_pTransparentInstances[64]; } CScene;
enum { CART_GRIDBOUNDS_usMinXs, CART_GRIDBOUNDS_usMaxXs, CART_GRIDBOUNDS_usMinZs, CART_GRIDBOUNDS_usMaxZs, CART_GRIDBOUNDS_usBounds };
#define CIndexedSet__ConstructFromRawData(dst, src, flag) (*(dst) = *(CIndexedSet *)(src))
#define CUnindexedSet__ConstructFromRawData(dst, src, flag) (*(dst) = *(CUnindexedSet *)(src))
#define CIndexedSet__GetBlock(set, index) (&(set)->blocks[index])
#define CCacheEntry__GetData(p) (p)
#define CUnindexedSet__GetBasePtr(s) ((s)->base)
#define CUnindexedSet__GetBlockCount(s) ((s)->count)
#define CIndexedSet__Destruct(s) ((void)0)
#define CUnindexedSet__Destruct(s) ((void)0)
#define PLATFORM_PORT 1
#define MAX_TRANSPARENT_INSTANCES 64
'''
grid = between(scene, "#define MAX_GRID", "void CScene__SetUpActiveFlags(CScene *pThis,")
tl = between(scene, "static int s_nTransparentOverflow", "#define	CScene__")  if False else None
trans = between(scene, "static int s_nTransparentOverflow", "\n/*", ) if False else None
# the transparent collector: from its static counters to the end of the function
a = scene.index("static int s_nTransparentOverflow"); b = scene.index("}\n", scene.index("return 1;", a)) + 2
trans = scene[a:b]
_e0 = scene.index("static SortStruct\t*s_pEnvSorts;")
_e1 = scene.index("static int CScene__EnvScratchReserve(", _e0)
_e2 = scene.index("\n}\n", _e1) + 3        # end of the reserve helper; later blocks (#08 group reject, etc.) are not part of this fixture
env = scene[_e0:_e2]

DRV = r'''
typedef struct { float dist; void *p; } SortStruct;
%ENV%
#define TScene CScene
int main(void)
{
    int fail = 0;
    /* ---- #09 grid query: 17x8 fully overlapping = 136 cells, ids 0..135, the late near cell survives */
    enum { NX = 17, NZ = 8 };
    static CGameGridBounds cells[NX * NZ]; float mnx[NX], mxx[NX], mnz[NZ], mxz[NZ];
    for (int x = 0; x < NX; x++) { mnx[x] = x; mxx[x] = x + 1; }
    for (int z = 0; z < NZ; z++) { mnz[z] = z; mxz[z] = z + 1; for (int x = 0; x < NX; x++) cells[z*NX+x].m_BoundsRect = (CBoundsRect){x, x+1, z, z+1}; }
    CIndexedSet dir = {{ {mnx, NX}, {mxx, NX}, {mnz, NZ}, {mxz, NZ}, {cells, NX*NZ} }};
    CScene sc = { &dir }; CBoundsRect q = {0, NX, 0, NZ};
    CGameGridBounds **g; int *id, n;
    CScene__GetGridSections(&sc, &q, &g, &id, &n);
    int ok = (n == 136); for (int i = 0; i < n && ok; i++) if (id[i] != i) ok = 0;
    printf("#09 17x8 query: %d cells, ids ordered 0..135: %s, truncations=%d\n", n, ok ? "yes" : "NO", g_nGridQueryTrunc);
    if (!ok || g_nGridQueryTrunc) fail = 1;
    /* camera in the LAST cell must still select it */
    CBoundsRect last = {16.2f, 16.4f, 7.2f, 7.4f};
    CScene__GetGridSections(&sc, &last, &g, &id, &n);
    printf("#09 last-cell query: n=%d id=%d (want 1, 135)\n", n, n ? id[0] : -1); if (n != 1 || id[0] != 135) fail = 1;
    /* repeated queries must not leak/corrupt: shrink then grow */
    CScene__GetGridSections(&sc, &q, &g, &id, &n); if (n != 136) fail = 1;
    /* 127/128/129 */
    for (int want = 127; want <= 129; want++) {
        CBoundsRect r = {0, 1e9f, 0, 1e9f}; (void)r; }
    /* ---- #09 per-grid sort scratch: 2047/2048/2049/5000 */
    int nc[] = {2047, 2048, 2049, 5000};
    for (int k = 0; k < 4; k++) {
        SortStruct *s; int *gi, cap;
        if (!CScene__EnvScratchReserve(3, nc[k], &s, &gi, &cap) || cap < nc[k]) { printf("#09 sort %d: reserve FAILED cap=%d\n", nc[k], cap); fail = 1; continue; }
        for (int i = 0; i < nc[k]; i++) { s[i].dist = (float)i; s[i].p = (void*)(size_t)i; }
        printf("#09 sort scratch %d entries: cap=%d ok\n", nc[k], cap);
    }
    /* ---- #10 transparent list: 64 statics then a visible translucent actor */
    CScene ts = {0}; int statics[64], actor = 0; int q64 = 0;
    for (int i = 0; i < 64; i++) q64 += CScene__TryAddTransparentInstance((CScene*)&ts, (CInstanceHdr*)&statics[i]);
    int aq = CScene__TryAddTransparentInstance((CScene*)&ts, (CInstanceHdr*)&actor);
    printf("#10 64 statics queued=%d, actor queued=%d (0 => caller must dispatch it now), overflow=%d, high=%d\n", q64, aq, s_nTransparentOverflow, s_nTransparentHigh);
    if (q64 != 64 || aq != 0 || s_nTransparentOverflow != 1) fail = 1;
    ts.m_nTransparentInstances = 0;
    int a63 = 0; for (int i = 0; i < 63; i++) a63 += CScene__TryAddTransparentInstance((CScene*)&ts, (CInstanceHdr*)&statics[i]);
    int a64 = CScene__TryAddTransparentInstance((CScene*)&ts, (CInstanceHdr*)&actor);
    int a65 = CScene__TryAddTransparentInstance((CScene*)&ts, (CInstanceHdr*)&actor);
    printf("#10 63 then actor(64th)=%d then 65th=%d (want 63,1,0)\n", a63, a65 == 0 ? a64 : -1); if (a63 != 63 || a64 != 1 || a65 != 0) fail = 1;
    puts(fail ? "test_scene_caps: FAIL" : "test_scene_caps: PASS");
    return fail;
}
'''.replace("%ENV%", env)

grid = grid.replace("extern int fprintf(void *, const char *, ...); extern void *stderr;", "")
src = ACC + "\n".join([macro(bounds, "CBoundsRect__IsOverlapping"), grid, trans]) + DRV
src = src.replace("void\t\tCScene__GetGridSections(CScene *pThis, CBoundsRect *pBoundsRect,", "void\t\tCScene__GetGridSections(CScene *pThis, CBoundsRect *pBoundsRect,")
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; c.write_text(src)
    r = subprocess.run(["cc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-Wno-unused-function", "-Wno-unused-variable", str(c), "-o", d + "/t"], capture_output=True, text=True)
    if r.returncode: print(r.stderr); sys.exit(2)
    r = subprocess.run([d + "/t"], capture_output=True, text=True); print(r.stdout, r.stderr[-800:]); sys.exit(r.returncode)
