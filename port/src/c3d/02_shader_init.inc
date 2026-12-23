/* === 02_shader_init.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * The native PICA vertex shader and its uniforms, tgfx_init (and the developer self-tests it runs),
 * the CPU transform stack, and the recorded fog, cycle and depth state the material plan reads.
 * Not a header; the include order in the host file is load-bearing. */
/* ==================== 3DS-1: the native PICA vertex shader ====================
 *
 * One program, four uniform-conditional variants (`ifu texgen_en` / `uv_quant` / `light_en` /
 * `fog_en`) rather than one program per material — see the header block in tgfx_native.v.pica for
 * why: `ifu` is resolved ONCE PER DRAW by the shader unit, so the OFF arms cost a bool test, while
 * four programs would each occupy a shader-cache slot and force a program switch per material
 * change. The PC leg is also a single program (tgfx_gl.c `s_prog`), so this keeps the two arms
 * structurally comparable, which is what makes an A/B meaningful.
 *
 * ★ Init is at tgfx_init(), which the 3DS path reaches lazily AFTER gfx_init() has run
 * gfx_3ds_init()'s C3D_Init() — shaderProgramInit/DVLB_ParseFile need a live C3D context.
 *
 * ★ EVERY location is LOGGED with its raw value and the init bails to "not ready" on any negative
 * one, because a uniform that silently resolves to -1 makes every later C3D_Unif*Set a no-op and
 * the whole native path then reads as "the feature does not work" with no error anywhere. That is
 * PD's §44.384/§44.30 lesson (a probe must be able to fail), and it is cheap here: one boot line.
 *
 * ★ BOOL uniforms resolve to a BOOLEAN-register id in 0x68..0x77 (NOT 0..15) — C3D_BoolUnifSet
 * subtracts 0x68 itself, so the RAW returned id is what it wants. A `< 16` range check rejects
 * every valid value and silently drops every bool write (measured on PD: texgen_en = 104 = b0).
 * The range test below is therefore 0x68..0x77 and the log prints the hex id. */
typedef struct {
    int mvp, uvx, tgv, lights, fogv;              /* float vector register bases */
    int uv_quant, texgen_en, light_en, fog_en;    /* boolean register ids (raw, 0x68..0x77) */
    int shade_white;                              /* always false: force shade.rgb = 1 after lighting */
    int fogwinv;                                  /* always false: the reference's behind-camera reciprocal */
    int eye;                                      /* right-eye replay clip-y delta, else zero */
    int eye3d;                                    /* bool: the draw takes the eye delta (false for 2-D) */
    int light_more;                               /* bool: lights 1..3 are present, so the program runs them */
    int fx, water_en;                             /* the water reflection block and its bool (turok_fx.h) */
    int heat_en;                                  /* under water_en: the heat warp's texcoords (seam 6) */
    int grass_en;                                 /* under water_en, heat_en false: the shell grass (seam 7) */
    int skin_en;                                  /* the position's w is a bone code (turok_skin.h) */
    int wrefl_en;                                 /* under water_en, heat_en and grass_en false: the water's scene reflection (seam 2b) */
    int wbaked_en;                                 /* under wrefl_en: from a baked map, not the mirror image */
    int light_baked;                              /* under light_en: cn is a baked colour (TGFX_MF_LITBAKED) */
} C3dNativeUniforms;

static DVLB_s           *s_nat_dvlb;
static shaderProgram_s   s_nat_prog;
static C3dNativeUniforms s_nat_u;
static void c3d_unif_blocks_init(void);   /* the float blocks in register order (plan item 37 step 2) */
static int               s_nat_ready;
/* 3DS-3: the native vertex fetch layout, one for the whole program (attributes are fixed by the
 * shader, not by the mesh). Owned here and SET/SAVED-AROUND each native draw because AttrInfo is a
 * single global GPU state block shared with the Fast3D route (gfx_citro3d.cpp `setupPipeline`) — a
 * native draw that left its own layout installed would corrupt every Fast3D draw after it.
 *
 * ★ THREE SEPARATE BUFFERS, NOT ONE PACKED ONE. `BufInfo_Add(bi, base, stride, n, perm)` packs n
 * attributes CONSECUTIVELY from `base`, deriving each attribute's size from its AttrInfo format.
 * TGfxVtxN64 is 16 bytes with the positions at +0 (6 B), a 2-byte `flag` pad at +6, uv at +8 (4 B)
 * and cn at +12 (4 B) — so the packed layout would total 14 B of attributes in a 16 B stride and
 * every attribute after the position would be read 2 bytes early. One BufInfo row per attribute, with
 * the base pointer carrying the element offset (citro3d keeps the low 4 bits of the address as the
 * in-stride offset), expresses the padded layout exactly. */
static C3D_AttrInfo      s_nat_ai;
static int               s_nat_ai_ok;

#define C3D_BOOL_LOC_OK(l) ((l) >= 0x68 && (l) < 0x68 + 16)

static void c3d_native_shader_init(void) {
    if (s_nat_ready) return;
    plat3dsBootLog("[tgfx3ds] sh: enter");
    s_nat_dvlb = DVLB_ParseFile((u32 *) tgfx_native_shbin, tgfx_native_shbin_size);
    plat3dsBootLog("[tgfx3ds] sh: DVLB_ParseFile returned");
    if (!s_nat_dvlb) {
        plat3dsBootLog("[tgfx3ds] native vshader: DVLB_ParseFile FAILED");
        return;
    }
    if (R_FAILED(shaderProgramInit(&s_nat_prog))) {
        plat3dsBootLog("[tgfx3ds] native vshader: shaderProgramInit FAILED");
        return;
    }
    plat3dsBootLog("[tgfx3ds] sh: shaderProgramInit ok");
    shaderProgramSetVsh(&s_nat_prog, &s_nat_dvlb->DVLE[0]);
    plat3dsBootLog("[tgfx3ds] sh: shaderProgramSetVsh ok");
    s_nat_u.mvp       = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "mvp");
    s_nat_u.uvx       = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "uvx");
    s_nat_u.tgv       = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "tgv");
    s_nat_u.lights    = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "lights");
    s_nat_u.fogv      = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "fogv");
    s_nat_u.uv_quant  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "uv_quant");
    s_nat_u.texgen_en = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "texgen_en");
    s_nat_u.light_en  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "light_en");
    s_nat_u.fog_en    = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "fog_en");
    s_nat_u.shade_white = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "shade_white");
    s_nat_u.fogwinv   = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "fogwinv");
    s_nat_u.eye       = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "eye");
    s_nat_u.eye3d     = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "eye3d");
    s_nat_u.light_more = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "light_more");
    s_nat_u.fx        = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "fx");
    s_nat_u.water_en  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "water_en");
    s_nat_u.heat_en   = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "heat_en");
    s_nat_u.grass_en  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "grass_en");
    s_nat_u.skin_en   = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "skin_en");
    s_nat_u.wrefl_en  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "wrefl_en");
    s_nat_u.wbaked_en  = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "wbaked_en");
    s_nat_u.light_baked = shaderInstanceGetUniformLocation(s_nat_prog.vertexShader, "light_baked");
    {
        char line[224];
        snprintf(line, sizeof line,
                 "[tgfx3ds] native vshader: shbin=%uB loc mvp=%d uvx=%d tgv=%d lights=%d fogv=%d eye=%d "
                 "bools uv_quant=0x%02x texgen=0x%02x light=0x%02x fog=0x%02x shadew=0x%02x fogwinv=0x%02x "
                 "eye3d=0x%02x more=0x%02x",
                 (unsigned) tgfx_native_shbin_size,
                 s_nat_u.mvp, s_nat_u.uvx, s_nat_u.tgv, s_nat_u.lights, s_nat_u.fogv, s_nat_u.eye,
                 (unsigned) (s_nat_u.uv_quant & 0xff), (unsigned) (s_nat_u.texgen_en & 0xff),
                 (unsigned) (s_nat_u.light_en & 0xff), (unsigned) (s_nat_u.fog_en & 0xff),
                 (unsigned) (s_nat_u.shade_white & 0xff), (unsigned) (s_nat_u.fogwinv & 0xff),
                 (unsigned) (s_nat_u.eye3d & 0xff), (unsigned) (s_nat_u.light_more & 0xff));
        plat3dsBootLog(line);
    }
    if (s_nat_u.mvp < 0 || s_nat_u.uvx < 0 || s_nat_u.tgv < 0 || s_nat_u.lights < 0 || s_nat_u.fogv < 0
        || s_nat_u.eye < 0
        || !C3D_BOOL_LOC_OK(s_nat_u.uv_quant) || !C3D_BOOL_LOC_OK(s_nat_u.texgen_en)
        || !C3D_BOOL_LOC_OK(s_nat_u.light_en) || !C3D_BOOL_LOC_OK(s_nat_u.fog_en)
        || !C3D_BOOL_LOC_OK(s_nat_u.shade_white) || !C3D_BOOL_LOC_OK(s_nat_u.fogwinv)
        || !C3D_BOOL_LOC_OK(s_nat_u.eye3d) || !C3D_BOOL_LOC_OK(s_nat_u.light_more)
        || s_nat_u.fx < 0 || !C3D_BOOL_LOC_OK(s_nat_u.water_en) || !C3D_BOOL_LOC_OK(s_nat_u.heat_en)
        || !C3D_BOOL_LOC_OK(s_nat_u.grass_en)
        || !C3D_BOOL_LOC_OK(s_nat_u.skin_en)
        || !C3D_BOOL_LOC_OK(s_nat_u.wrefl_en) || !C3D_BOOL_LOC_OK(s_nat_u.wbaked_en) || !C3D_BOOL_LOC_OK(s_nat_u.light_baked)) {
        /* A stale/mismatched .pica, or picasso renamed a uniform. Uploading a uniform to a -1
         * location is undefined, so refuse to arm the native path at all — 3DS-3's draw gates on
         * this flag, and until then Fast3D renders the world (spec §7 fail-safe). */
        plat3dsBootLog("[tgfx3ds] native vshader: uniform resolve FAILED - native draw disabled");
        return;
    }
    /* The shader's `fogwinv` and `shade_white` branches are measurement arms that never ship: both bools
     * are false for the program's lifetime (vault: turok/findings/gbi-free-3ds6-behind-camera-fog-rule-refuted
     * and 3ds6-the-shade-lane-is-not-the-ac-owner-and-the-default-arm-stays-byte-identical). */
    C3D_BoolUnifs[GPU_VERTEX_SHADER] &= (u16) ~(BIT(s_nat_u.fogwinv - 0x68)
                                                | BIT(s_nat_u.shade_white - 0x68)
                                                | BIT(s_nat_u.water_en - 0x68)
                                                | BIT(s_nat_u.heat_en - 0x68)
                                                | BIT(s_nat_u.grass_en - 0x68)
                                                | BIT(s_nat_u.skin_en - 0x68)
                                                | BIT(s_nat_u.wrefl_en - 0x68)
                                                | BIT(s_nat_u.wbaked_en - 0x68));
    /* The vertex fetch layout the shader above declares (its ATTRIBUTE FORMATS block):
     *   v0 pos  s16 x3     v1 uv s16 x2     v2 cn  u8 x4
     * PICA does NOT normalise integer attributes (vault
     * `pica200-integer-vertex-attributes-are-not-normalised`), which is why the SHADER — not this
     * block — applies inv255 / inv127; the job here is only to fetch the raw integers. */
    AttrInfo_Init(&s_nat_ai);
    {
        /* ★ Log the RAW return of every loader. citro3d's AttrInfo_AddLoader reports an error as a
         * NEGATIVE value (a probe must be able to fail visibly, not by silence) — the first cut tested
         * `== 0` and so reported a false REJECTED (measured on device, iter 114). */
        int r0 = AttrInfo_AddLoader(&s_nat_ai, 0, GPU_SHORT, 3);
        int r1 = AttrInfo_AddLoader(&s_nat_ai, 1, GPU_SHORT, 2);
        int r2 = AttrInfo_AddLoader(&s_nat_ai, 2, GPU_UNSIGNED_BYTE, 4);
        char line[176];
        s_nat_ai_ok = (r0 >= 0 && r1 >= 0 && r2 >= 0);
        snprintf(line, sizeof line,
                 "[tgfx3ds] native attr layout: AddLoader s16x3=%d s16x2=%d u8x4=%d -> %s",
                 r0, r1, r2, s_nat_ai_ok ? "ok" : "REJECTED");
        plat3dsBootLog(line);
    }
    if (!s_nat_ai_ok) {
        plat3dsBootLog("[tgfx3ds] native attr layout REJECTED by citro3d - native draw disabled");
        return;
    }
    c3d_unif_blocks_init();
    s_nat_ready = 1;
    /* No constant upload ever writes the eye register, so it starts from a defined zero. */
    C3D_FVUnifSet(GPU_VERTEX_SHADER, s_nat_u.eye, 0.0f, 0.0f, 0.0f, 0.0f);
    plat3dsBootLog("[tgfx3ds] native vshader ready (3DS-1); attr layout s16x3/s16x2/u8x4 accepted (3DS-3)");
}

/* Readiness query: 3DS-3's draw must not submit geometry before the program exists. */
int tgfx_c3d_native_shader_ready(void) { return s_nat_ready; }

/* Defined with the 3DS-2 material code below; declared here because tgfx_init calls it. */
void tgfx_c3d_mat_selftest(void);
/* Defined with the 3DS-4 texture code below; declared here for the same reason. */
void tgfx_c3d_tex_selftest(void);
/* Defined with the 3DS-5(a) stereo code below; declared here for the same reason. */
void tgfx_c3d_stereo_selftest(void);
/* Defined with the 3DS-5(c) hardware-oracle code below; declared here for the same reason. */
void tgfx_c3d_hw_selftest(void);

/* ============================ lifecycle ============================ */

void tgfx_init(void) {
    if (s_inited) return;
    s_inited = 1;
    mat_identity(s_proj);
    mat_identity(s_mvstack[0]);
    s_mvdepth = 0;
    /* 3DS-1: parse the native PICA vertex program + resolve every uniform. This is the ONLY
     * 3DS-side consumer of the shader today (the draw lands with 3DS-3); it makes the seam
     * measurable — a shader that failed to assemble, or a renamed uniform, shows up as a boot
     * line here instead of as a silently-unlit frame three phases later. */
    c3d_native_shader_init();
    /* The self-tests are instruments: they run when `debug 1` or the dev key `selftest 1` is set, never on a
     * player's console, and a shipped build does not contain the call. */
#if TUROK_DEV
    if (g_cfg_debug || g_cfg_selftest) {
        /* 3DS-2: measure the TEV budget for every combine the game can produce (no GPU touched). */
        tgfx_c3d_mat_selftest();
        /* 3DS-4: prove the CPU half of the texture upload (tile bijection, pad replicate, channel order)
         * on the device at boot. The GPU half is a frame-locked capture — see the note
         * on tgfx_c3d_tex_selftest. */
        tgfx_c3d_tex_selftest();
        /* 3DS-5(a): the per-eye transform arithmetic (mono == the Fast3D transform, the shear is exactly
         * sz*c.z + sw*c.w, and the two eyes are exact mirrors of it). Pure CPU, so it runs in the emulator
         * even though the emulator can never arm the right eye (slider reads 0 there). */
        tgfx_c3d_stereo_selftest();
        /* 3DS-5(c): the two decisions in this file that REAL SILICON makes differently from the emulator
         * they are developed on — the zero-coverage discard and the write-frequency dedup. Both are
         * properties of the plan/apply path, so both are assertions here rather than beliefs. */
        tgfx_c3d_hw_selftest();
    }
#endif
}


/* gfx_3ds owns the C3D frame — those hooks are intentionally inert on 3DS. */
void tgfx_clear_depth_rect(int x0, int y0, int x1, int y1) { (void)x0; (void)y0; (void)x1; (void)y1; }
/* S4 executor — the mid-frame z reset that puts the first-person weapon on top of the world.
 *
 * ★ P5 STEP 4 (iter 306): this is no longer a stub. PICA has no "clear depth only" primitive, so the
 * reference arm realizes Turok's z fill as a full-screen depth-far QUAD recorded into the command stream
 * (`gfx_dp_fill_rectangle`'s `color_image == z_buf` branch → `clear_framebuffer(false,true)` →
 * `gfx_citro3d_clear_framebuffer`), which is the CLAUDE.md §10 weapon-wall-clip mechanism. The HAL cannot
 * reach that from here (record/replay backend, static function), so `gfx_citro3d.cpp` exposes
 * `gfx_citro3d_native_depth_clear()` — one line, the same call — and this executes it.
 *
 * WHY HERE AND NOT AT BUILD TIME: `CEngineApp__ClearZBuffer` runs in the DL-BUILD phase, before
 * `gfx_run` has opened this frame. Recording then would place the quad before the frame exists. The
 * caller (`tengine.c`) therefore STAGES the op (`tgfx_native_stage_depth_clear`) and emits the marker
 * right there; `tgfx_common.c`'s replay calls this at that marker, i.e. from inside `gfx_run` — so the
 * quad is appended to `sCmds` exactly where the fill rect used to sit: after the world's native draws,
 * before the weapon's.
 *
 * The RECT the game passes is deliberately not used, exactly as on GL: the reference clears the WHOLE
 * depth buffer for this op (`gfx_citro3d_clear_framebuffer` records a full-target quad), and matching that
 * — rather than the smaller rect — is what keeps the two arms identical.
 * Inert unless `tgfx_frame_owned()` (i.e. `TUROK_GBI_DL == 0`); a GBI build's fill rect is the clear. */
extern void gfx_citro3d_native_depth_clear(void);   /* gfx_citro3d.cpp — records the depth-far quad */
void tgfx_clear_depth_apply(void) {
    if (!s_inited) tgfx_init();
    if (!tgfx_frame_owned()) return;      /* Fast3D's fill rect is the clear */
    gfx_citro3d_native_depth_clear();
}
/* S12 sun probe executor and result (turok_gfx.h). The record/replay backend owns the frame, so the
 * probe is recorded into its command stream and read back there (gfx_citro3d.cpp). */
extern void gfx_citro3d_native_sun_probe(const float (*ndc)[2], int n);
extern int  gfx_citro3d_sun_probe_take(uint32_t *mask);
void tgfx_sun_probe_apply(const float ndc[][2], int n) {
    if (!s_inited) tgfx_init();
    gfx_citro3d_native_sun_probe(ndc, n);
}
int tgfx_sun_probe_result(uint32_t *mask) { return gfx_citro3d_sun_probe_take(mask); }
/* GBI-free S4: the game-fed backend clip rect. The native draw re-applies it at draw time, same as
 * tgfx_gl.c:2540-2542 — see the `natvp` note in tgfx_draw_mesh_mvp for why (it is the reference
 * implementation of this exact seam, one file over). */
static int s_vp[4];
static int s_sc[4];
void tgfx_set_viewport(int x, int y, int w, int h) { s_vp[0]=x; s_vp[1]=y; s_vp[2]=w; s_vp[3]=h; }
void tgfx_set_scissor(int x, int y, int w, int h) { s_sc[0]=x; s_sc[1]=y; s_sc[2]=w; s_sc[3]=h; }
#include "turok_fx.h"   /* turok_fx_f2i / TURFX_LE: the ARM11 cost helpers */
/* turok_fx.h seam 6: the scene copy, recorded as a replay cmd at its stream position. The extent arrives as
 * NDC x of the world viewport; the transport copies whole 8-pixel tile rows of the portrait target, and a
 * tile row is 8 columns of the panel (c3d_top_fb_word: screen x walks the target's rows). */
extern void gfx_citro3d_native_scene_copy(int row0, int row1);
void tgfx_scene_copy_apply(float x0, float x1) {
    float vx = 0.0f, vw = 400.0f;
    int r0, r1;
    if (s_vp[2] > 0 && s_vp[3] > 0) { vx = (float) s_vp[0]; vw = (float) s_vp[2]; }
    /* tile rows, rounded outward by half a row (the extent already carries a margin): no floorf/ceilf, no vcvt */
    r0 = turok_fx_f2i((vx + (x0 * 0.5f + 0.5f) * vw) * 0.125f - 0.5f);
    r1 = turok_fx_f2i((vx + (x1 * 0.5f + 0.5f) * vw) * 0.125f + 0.5f);
    if (TURFX_LE(x0, -1.0f)) r0 = 0;
    if (TURFX_LE(1.0f, x1)) r1 = 50;
    if (r0 < 0) r0 = 0;
    if (r1 > 50) r1 = 50;
    if (r1 - r0 < 4) { r1 = r0 + 4; if (r1 > 50) { r1 = 50; r0 = 46; } }   /* the transfer engine's 32-row floor */
    gfx_citro3d_native_scene_copy(r0, r1);
}

/* S4: the frame clear, as a REAL clear op. `gfx_3ds` owns the C3D frame (C3D_FrameBegin/End +
 * the render target), so this cannot execute at build time; the intent is recorded by
 * CEngineApp__ClearBuffers and this function is the executor the frame owner will call once the
 * native path owns clear+present (tgfx_frame_owned()). It is deliberately NOT a full-screen
 * quad: on PICA a quad inherits the previous draw's alpha test / TEV / cull and silently renders
 * zero fragments in some scenes (vault
 * 30-architecture/patterns/quad-emulated-clear-inherits-the-raster-pipeline.md, PD §44.312).
 * C3D_Clear ignores raster state, which is why it is the right primitive here; per-band colour
 * fills need the scissor, exactly like the GL backend.
 * ★ P5 STEP 5 (iter 308) — the FULL-SCREEN half is now executed: when the native path owns the frame
 * and the recorded intent's band IS the whole screen (no letterbox), the clear colour is handed to
 * the frame owner's own `C3D_RenderTargetClear` via `gfx_citro3d_native_frame_clear_color` — the same
 * C3D_CLEAR_ALL op the backend already issues, with the fog colour instead of black. The scanline
 * band decomposition is still recorded for the FRAMELOG trace and for the letterbox case, which is
 * the one shape that has NO transport: `C3D_FrameBufClear` was MEASURED to be a `GX_MemoryFill` over
 * the framebuffer's backing memory (`framebuffer.o`, `C3D_FrameBufClear`), so it ignores the scissor
 * and cannot clear a band
 * (docs/gbi-free/findings/p5-the-c3d-depth-reset-has-its-executor-and-the-band-clear-cannot-be-a-
 * scissored-clear.md). A letterboxed frame therefore still clears black here — a KNOWN residual, not
 * a silent one: the FGBI arm draws the fog band, so the two arms differ only in cinematics under
 * `TUROK_GBI_DL=0`.
 * ★ P5 STEP 6 (iter 309) — the letterbox residual is CLOSED: the 2-3 bands are now drawn as opaque
 * screen-space quads through the dynamic transport (c3d_stage_frame_clear_bands, below), staged at
 * frame-open so they land before the world. The full-screen case keeps the C3D_RenderTargetClear path. */
static TGfxClearBand s_fcbands[4];
static int           s_fcbandn;
/* 5551 (GPACK_RGBA5551, the game's own packing) -> RGBA8 (what C3D_RenderTargetClear takes), the
 * SAME 5-bit -> 8-bit expansion the GL backend's band loop does (tgfx_gl.c:717-720), so the two
 * backends' fog washes are the same colour to the LSB. */
static uint32_t c3d_fill5551_to_rgba8(uint32_t f)
{
    uint32_t r5 = (f >> 11) & 0x1f, g5 = (f >> 6) & 0x1f, b5 = (f >> 1) & 0x1f;
    uint32_t r8 = (r5 * 255u + 15u) / 31u, g8 = (g5 * 255u + 15u) / 31u, b8 = (b5 * 255u + 15u) / 31u;
    return (r8 << 24) | (g8 << 16) | (b8 << 8) | 0xffu;
}
extern void gfx_citro3d_native_frame_clear_color(uint32_t rgba8);   /* gfx_citro3d.cpp — the door */
static void c3d_stage_frame_clear_bands(void);   /* defined with the 2-D transport below */
void tgfx_frame_clear_apply(int target_w, int target_h)
{
    TGfxFrameClear c;
    if (!s_inited) tgfx_init();
    s_fcbandn = 0;
    if (!tgfx_frame_clear_read(&c)) return;
    s_fcbandn = tgfx_frame_clear_bands(&c, s_fcbands, 4);
    (void)target_w; (void)target_h;
    if (!tgfx_frame_owned()) return;   /* gfx_3ds / Fast3D own the frame today */
    /* The full-screen case: one band, and it is the fog-colour band. Hand its colour to the frame
     * owner's own clear (`end_frame`'s C3D_RenderTargetClear) — a REAL clear, not a quad, so it
     * cannot inherit a previous draw's TEV/alpha-test/cull (vault
     * 30-architecture/patterns/quad-emulated-clear-inherits-the-raster-pipeline.md). The depth half
     * rides the same C3D_CLEAR_ALL, exactly as the reference arm's clear does. */
    if (s_fcbandn == 1 && s_fcbands[0].x0 == 0 && s_fcbands[0].y0 == 0 &&
        s_fcbands[0].x1 >= TGFX_SCREEN_WD && s_fcbands[0].y1 >= TGFX_SCREEN_HT) {
        gfx_citro3d_native_frame_clear_color(c3d_fill5551_to_rgba8(s_fcbands[0].fill5551));
    } else if (s_fcbandn > 0) {
        /* Letterbox (2-3 bands): `C3D_FrameBufClear` is a backing-memory fill and cannot clear a band,
         * so the bands are drawn as opaque screen-space quads through the dynamic transport (see
         * c3d_stage_frame_clear_bands). The frame owner still clears the whole target black, then the
         * quads paint each band over it in stream order (staged here, at frame-open, before the world). */
        c3d_stage_frame_clear_bands();
    }
}

/* ============================ transforms ============================ */
void tgfx_set_projection(const float m[16]) { memcpy(s_proj, m, sizeof s_proj); }
void tgfx_load_matrix(const float m[16]) { memcpy(s_mvstack[s_mvdepth], m, sizeof s_mvstack[0]); }

/* ============================ lighting / fog ============================ */
/* ==================== FOG (cross-cutting box): recorded + planned as a TEV stage ============
 *
 * Turok fogs per fragment from the RAW G_MOVEMEM values; the PC arm reproduces that in the fragment
 * shader from the same two numbers (tgfx_gl.c, from the PC-leg S4/S10 work). On PICA the equivalent
 * is an APPENDED TEV INTERPOLATE stage: out = lerp(PREVIOUS, fogColour, factor) — the mechanism the
 * Fast3D route here already uses for every fogged draw (the perVertexFog/perDrawFog split archived
 * at vault `10-projects/turok/claude-project-memory.md`, driven by the f24 FogLut banding failure
 * documented in the vault note
 * `10-projects/turok/findings/3ds-distance-fog-investigation-foglut-banding.md`). Two things
 * this backend must therefore know, and did not record before now:
 *
 *   o the COLOUR + fm/fo  (tgfx_set_fog)            -> the stage's constant register + the factor,
 *   o WHICH CHANNEL carries the factor              -> the weight operand of that stage.
 *
 * The factor has exactly one per-vertex channel on the PICA (GPU_PRIMARY_COLOR = the shade) and all
 * three texture units are spoken for on this game (unit 2 is the combiner literal source), so the
 * rule is the Fast3D route's, measured there, not a new decision:
 *   - the material's output ALPHA does not depend on the shade  -> weight = PRIMARY.a (per-vertex),
 *   - it does (foliage/decal `texel.a*shade.a`)                 -> weight = CONSTANT.a (per-DRAW),
 *     with the draw's factor in the fog constant's alpha and the combiner's own alpha left intact.
 * `s_fog_*` is recorded state, `c3d_plan_build(..., fog_mode)` is the decision, and the selftest
 * below prints what both modes cost in stages — that is the number the 6-stage ceiling is judged
 * against, and it is measured rather than assumed.
 */
static int     s_fog_valid;                 /* tgfx_set_fog has been called for this draw */
static uint8_t s_fog_rgba[4];               /* the G_FOG colour */
static int     s_fog_mul, s_fog_off;        /* RAW G_MOVEMEM fm/fo (int16, may be negative) */
static int     s_fog_geom;                  /* the draw's live G_FOG geometry bit */

void tgfx_set_fog(const uint8_t rgba[4], int16_t fm, int16_t fo)
{
    if (rgba) memcpy(s_fog_rgba, rgba, 4);
    s_fog_mul = fm; s_fog_off = fo;
    s_fog_valid = 1;
}
/* The draw's live G_FOG bit (see turok_gfx.h): the fog gate of c3d_mat_wants_fog. */
void tgfx_set_geom_fog(int on) { s_fog_geom = on ? 1 : 0; }
/* The blend-derived fog bit (see turok_gfx.h). The 3DS gate does not use it (c3d_mat_wants_fog). */
void tgfx_set_draw_fog(int on) { (void) on; }

/* ★ 3DS-3d — THE OTHER THREE PER-DRAW UNIFORM SOURCES. The PICA vertex shader (tgfx_native.v.pica)
 * computes lighting, the reflect-map axes and the fog factor itself; until this seam the C3D backend had
 * nowhere to put their inputs, so a native world draw ran with zeros (unlit, unfogged, texgen off). These
 * record exactly what the interpreter publishes and the GL arm consumes (tgfx_gl.c:869-930), in the SAME
 * units the PICA program's `lights[9]`/`tgv[2]` registers document:
 *   * light coeffs are stored RAW (the shader dots them against n/127, i.e. dot(n,coeff)/127, matching
 *     tgfx_gl.c's `dp3(nrm, u_lcoeff) / 127.0`);
 *   * colours + ambient stay 0..255 (the PICA program's `lights` block is documented in 0..255 units and
 *     the GL arm divides by 255 only because its shader works in 0..1);
 *   * the lookat axes are the interpreter's live transformed axes, already normalized by
 *     `calculate_normal_dir` (gfx_pc.cpp). */
static int   s_light_n;
static float s_lit_coeff[8][3];
static float s_lit_col[8][3];
static float s_lit_amb[3];
static float s_lookat[2][3];
static int   s_lookat_valid;

/* The factor, in the reference's own units: clamp(z/w * fm + fo, 0, 255) / 255. Same expression the
 * Fast3D path's per-vertex fog uses, kept here (not in the shader) so the per-DRAW path and the
 * selftest score the SAME function the per-vertex path bakes into the shade. */
static float c3d_fog_factor(float zw)
{
    float f = (float) s_fog_mul * zw + (float) s_fog_off;
    if (f < 0.0f) f = 0.0f;
    if (f > 255.0f) f = 255.0f;
    return f * (1.0f / 255.0f);
}
/* 3DS-2: the interpreter's live cycle-type decision (rgba.cycle_type == 2) is an INPUT to the TEV
 * plan — a 1-cycle combiner must not emit its (dead) cycle-1 row as a real TEV stage. Recorded, not
 * a no-op, so the plan built at tgfx_bind_material reflects the same cycle count Fast3D uses. */
static int s_cycle_2cyc;
void tgfx_set_cycle_2cyc(int on) { s_cycle_2cyc = on ? 1 : 0; }
/* The interpreter's live per-draw DEPTH state (see turok_gfx.h). Same reasoning as tgfx_set_geom_fog:
 * the native C3D draw must program depth from the interpreter's decision, not from the render-mode id. */
/* 3DS-2: recorded (not ignored) — these are the ONLY source of depth test/write/compare for the
 * native path (TGFX_MF_DEPTH_TEST/WRITE have no setter, see turok_gfx.h). The TEV plan carries them
 * through to C3D_DepthTest/C3D_DepthMap so the draw programs depth from the interpreter's decision
 * rather than from the render-mode id. `zmode`/`src_prim` select the polygon offset (DEC); the native
 * path has no depth-bias stage yet, so only the sign of the compare is consumed today. */
static int s_dp_test = 1, s_dp_write = 1, s_dp_cmp = 1;   /* default GEQUAL, as the Fast3D path seeds */
static int s_dp_srcprim = 0;
static TGfxZMode s_dp_zmode = TGFX_ZMODE_OPA;
void tgfx_set_depth_state(int test, int update, int compare, int src_prim, TGfxZMode zmode)
{
    s_dp_test = test ? 1 : 0;
    s_dp_write = update ? 1 : 0;
    s_dp_cmp = compare;
    s_dp_srcprim = src_prim ? 1 : 0;
    s_dp_zmode = zmode;
}
