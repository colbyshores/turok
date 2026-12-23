/*
 * tgfx_depth3ds.h -- the 3DS native renderer's depth convention, in one place.
 *
 * Every depth map, depth compare and depth clear the Citro3D path issues is spelled with these names
 * (port/src/c3d/05_combiner_plan.inc, port/src/c3d/06_material_apply.inc, port/fast3d/gfx_citro3d.cpp),
 * and tools/test_pica_depth_map.py reads them from here, checks that the sites use them, and models
 * the PICA's arithmetic over every draw distance. Include after <3ds.h> (the compares are GPU_TESTFUNC).
 *
 * The PICA stores `z/w * scale + offset`, where z/w is the native MVP's clip ratio in [-1, 0] (near -1,
 * far 0), and it keeps that value in f24 (16 mantissa bits) before the 24-bit buffer. The map is
 * REVERSED: near stores 1, far stores 0. A map that adds 1 (`z/w + 1`, near 0) rounds every distant
 * fragment onto a 2^-17 grid near 1.0, about 128 buffer steps: with near 4 and the 4x draw distance
 * that is ~0.4 world units at 800 and ~4 at 3000, and surfaces that close z-fight. Reversed, the f24
 * keeps its relative precision near 0, where distant fragments are, and the resolution equals the PC
 * arm's (fp32 into a 24-bit buffer). Nearer fragments store MORE, so the tests are GREATER / GEQUAL.
 * (vault: 30-architecture/patterns/mdk-original-paint-order-and-pica-reversed-depth.md)
 */
#ifndef TGFX_DEPTH3DS_H
#define TGFX_DEPTH3DS_H

#define TGFX3DS_DEPTH_SCALE                (-1.0f)       /* stored = -z/w + offset */
#define TGFX3DS_DEPTH_OFFSET               0.0f
#define TGFX3DS_DEPTH_FAR                  0.0f          /* the far plane's stored value */
#define TGFX3DS_DEPTH_CLEAR_WORD           0u            /* C3D_RenderTargetClear's word for DEPTH_FAR */
#define TGFX3DS_DEPTH_TEST_NEARER          GPU_GREATER   /* the N64's LESS */
#define TGFX3DS_DEPTH_TEST_NEARER_OR_EQUAL GPU_GEQUAL    /* LEQUAL: ZMODE_DEC / INTER and prim-depth draws */

/* The ZMODE_DEC (decal) pull, added to the offset: a coplanar decal stores more than its surface.
 * A constant in stored depth, so its pull grows with distance (0.1 units at 20, 52 at 400, 185 at
 * 800 with near 4). A distance-proportional pull of 1/256 was measured: it loses blob shadows on
 * grazing ground at ~150 units that this constant and the PC arm's slope-scaled polygon offset keep,
 * so the constant stays near the eye. Farther off it drew an enemy's round shadow through the wall before him (owner report
 * 2026-12-23): a decal is never pulled more than DECAL_PULL units, which the constant reaches at ~165 units with near 4
 * (vault: 10-projects/turok/findings/3ds-depth-convention-class-audit.md). */
#define TGFX3DS_DEPTH_DECAL_BIAS           0.0015f
#define TGFX3DS_DEPTH_DECAL_PULL           10.0f

/* The viewmodel band: draws after the mid-frame depth clear (which stores DEPTH_FAR everywhere) map
 * z/w in [-1, 0] to [0.02, 0.01], above the cleared value, ordered among themselves at the f24
 * precision of small values (better than 0.001 units within 20 units of the eye). */
#define TGFX3DS_DEPTH_VIEWMODEL_SCALE      (-0.01f)
#define TGFX3DS_DEPTH_VIEWMODEL_OFFSET     0.01f

/* The sun probe's fragments (gfx_citro3d.cpp, turok_gfx.h S12): they store the far threshold, so the
 * NEARER_OR_EQUAL test passes exactly where nothing nearer than it has been drawn. Far stores 0 here, so
 * the threshold is the far value plus turok_gfx.h's TGFX_SUN_PROBE_FAR_EPS (GL's 1 - eps, reversed). */
#define TGFX3DS_DEPTH_SUN_PROBE            (TGFX3DS_DEPTH_FAR + TGFX_SUN_PROBE_FAR_EPS)

#endif /* TGFX_DEPTH3DS_H */
