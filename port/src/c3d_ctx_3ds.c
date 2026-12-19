/* c3d_ctx_3ds.c -- addresses inside the vendored citro3d's private context, for the native encoder
 * (port/include/c3d_ctx.h, plan item 37 DIRECT-CMD).
 *
 * Compiled with the LIBRARY's flags, not the game's (Makefile.3ds, the rule beside the library's):
 * C3D_Context holds enum fields and the library uses the toolchain's short enums, so only a
 * translation unit built that way sees the struct as the library lays it out. Nothing here emits a
 * GPU command or changes citro3d state. */
#if defined(__3DS__)

#include "internal.h"       /* lib/citro3d/source: C3D_Context, C3DiF_* */
#include "c3d_ctx.h"

extern C3D_Context __C3D_Context;   /* lib/citro3d/source/base.c */

_Static_assert(C3DCTX_F_ACTIVE == C3DiF_Active && C3DCTX_F_DRAWUSED == C3DiF_DrawUsed &&
               C3DCTX_F_EFFECT == C3DiF_Effect && C3DCTX_F_VIEWPORT == C3DiF_Viewport &&
               C3DCTX_F_SCISSOR == C3DiF_Scissor && C3DCTX_F_TEXSTATUS == C3DiF_TexStatus &&
               C3DCTX_F_FOGLUT == C3DiF_FogLut && C3DCTX_F_TEX0 == C3DiF_Tex(0) &&
               C3DCTX_F_TEXALL == C3DiF_TexAll && C3DCTX_F_TEXENV0 == C3DiF_TexEnv(0) &&
               C3DCTX_F_TEXENVALL == C3DiF_TexEnvAll,
               "c3d_ctx.h flag values follow lib/citro3d/source/internal.h");

const C3dCtx g_c3d_ctx = {
    .flags            = &__C3D_Context.flags,
    .viewport         = __C3D_Context.viewport,
    .scissor          = __C3D_Context.scissor,
    .texConfig        = &__C3D_Context.texConfig,
    .texShadow        = &__C3D_Context.texShadow,
    .tex              = __C3D_Context.tex,
    .texEnv           = __C3D_Context.texEnv,
    .texEnvBuf        = &__C3D_Context.texEnvBuf,
    .fixedAttribDirty = &__C3D_Context.fixedAttribDirty,
    .lightEnv         = (void *const *) &__C3D_Context.lightEnv,
};

/* One value per register C3Di_EffectBind writes, in its order (lib/citro3d/source/effect.c):
 *   [0] GPUREG_DEPTHMAP_ENABLE   [1] GPUREG_FACECULLING_CONFIG   [2..3] GPUREG_DEPTHMAP_SCALE, _OFFSET
 *   [4..7] GPUREG_FRAGOP_ALPHA_TEST, STENCIL_TEST, STENCIL_OP, DEPTH_COLOR_MASK
 *   [8] GPUREG_GAS_DELTAZ_DEPTH   [9] GPUREG_BLEND_COLOR   [10] GPUREG_BLEND_FUNC   [11] GPUREG_LOGIC_OP
 *   [12] GPUREG_COLOR_OPERATION   [13] GPUREG_FRAGOP_SHADOW
 *   [14] GPUREG_EARLYDEPTH_TEST1  [15] GPUREG_EARLYDEPTH_TEST2  [16] GPUREG_EARLYDEPTH_FUNC
 *   [17] GPUREG_EARLYDEPTH_DATA */
void c3d_ctx_effect_params(u32 out[C3DCTX_FX_PARAMS])
{
    const C3D_Effect *e = &__C3D_Context.effect;
    out[0]  = e->zBuffer ? 1 : 0;
    out[1]  = e->cullMode & 0x3;
    out[2]  = e->zScale;
    out[3]  = e->zOffset;
    out[4]  = e->alphaTest;
    out[5]  = e->stencilMode;
    out[6]  = e->stencilOp;
    out[7]  = e->depthTest;
    out[8]  = (u32) GPU_MAKEGASDEPTHFUNC((e->depthTest >> 4) & 7) << 24;
    out[9]  = e->blendClr;
    out[10] = e->alphaBlend;
    out[11] = e->clrLogicOp;
    out[12] = e->fragOpMode;
    out[13] = e->fragOpShadow;
    out[14] = e->earlyDepth ? 1 : 0;
    out[15] = e->earlyDepth ? 1 : 0;
    out[16] = e->earlyDepthFunc;
    out[17] = e->earlyDepthRef;
}

int c3d_ctx_gpu_idle(void)
{
    return gxCmdQueueWait(&__C3D_Context.gxQueue, 0) ? 1 : 0;
}

int c3d_ctx_gx_room(void)
{
    const gxCmdQueue_s *q = &__C3D_Context.gxQueue;
    return (int) q->maxEntries - (int) q->numEntries;
}

/* The frame readout's GPU time (turok_gfx.c): from the frame's submission to citro3d's GX queue completing, the
 * span C3D_GetDrawingTime reports, kept in integer ticks (SYSCLOCK_ARM11 / 16). A callback chained in front of
 * citro3d's own queue callback (its onQueueFinish, which still runs unchanged after it) takes the stamp and
 * computes the span itself, on the GSP event thread, so the answer does not depend on which thread runs
 * first after the completion. The main thread marks the submission around C3D_FrameEnd; the span counts
 * from the call's return, or from its start when the queue finished inside the call (a GPU frame shorter
 * than the call's cache flush, or an emulator that runs the GPU synchronously). Completions of anything
 * else (mid-frame transfers) are ignored: only an armed submission is measured. Installed only while the
 * readout is on. */
static void (*s_gpu_chain)(gxCmdQueue_s *);
static volatile u32 s_gpu_pre, s_gpu_post, s_gpu_span, s_gpu_seq;
static volatile int s_gpu_armed, s_gpu_post_valid;

static void gpu_done_stamp(gxCmdQueue_s *q)
{
    if (s_gpu_armed) {
        const u32 now = (u32) (svcGetSystemTick() >> 4);
        s_gpu_span = (s_gpu_post_valid && (s32) (now - s_gpu_post) >= 0) ? now - s_gpu_post : now - s_gpu_pre;
        s_gpu_seq++;
        s_gpu_armed = 0;
    }
    if (s_gpu_chain) s_gpu_chain(q);
}

void c3d_ctx_gpu_watch(int on)
{
    gxCmdQueue_s *q = &__C3D_Context.gxQueue;
    if (on && q->callback != gpu_done_stamp) {
        s_gpu_chain = q->callback;
        q->callback = gpu_done_stamp;
    } else if (!on && q->callback == gpu_done_stamp) {
        q->callback = s_gpu_chain;
    }
}

void c3d_ctx_gpu_mark(int after)
{
    if (!after) {
        s_gpu_post_valid = 0;
        s_gpu_pre = (u32) (svcGetSystemTick() >> 4);
        s_gpu_armed = 1;
    } else {
        s_gpu_post = (u32) (svcGetSystemTick() >> 4);
        s_gpu_post_valid = 1;
    }
}

int c3d_ctx_gpu_span(u32 *seq, u32 *span)
{
    const u32 n = s_gpu_seq;
    if (n == *seq) return 0;
    *seq = n;
    *span = s_gpu_span;
    return 1;
}

#endif /* __3DS__ */
