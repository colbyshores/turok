/* hw_harness.c - hook definitions for port/include/turok_hwinstr.h (harness builds only).
 *
 * The tree carries only the markers (HWI_ZONE_BEGIN/END, HWI_COUNT, HWI_MARK), which compile to
 * nothing outside a harness build. This file gives them meaning:
 *   - zones   : a LIFO stack of open regions; each END adds its inclusive wall time to the zone's
 *               accumulator (same semantics as the old per-site tick locals, nesting included).
 *   - counts  : per-frame counters, plus the open cart block's compressed/decompressed sizes.
 *   - marks   : the frame milestones (update, gfx, present, end, tail, frame), the [campos] line,
 *               the cart block classification and the audio-thread phase sample.
 * Output: the all-frame ring (hw_ring.csv.log), the cart-event table (hw_blk.csv.log), [hwtime] on
 * every 61st present plus every frame >= 70 ms, [campos] every 120 game frames. [hwphase] is
 * counted but muted, as in the v3 harness (define TUROK_HW_PHASELOG to print it).
 *
 * Compiled as a game TU (Makefile.3ds rule) so [campos] can read CEngineApp. That rules out <3ds.h>
 * (libultra type clash): ticks come from plat3dsTick() (sys_3ds.c, svcGetSystemTick). Tick->100us
 * uses a multiply+shift, no divide in the per-frame path: K = 2^32 / (SYSCLOCK_ARM11/10^4) = 160193
 * (rel. error 7e-7).
 */
#if defined(PLATFORM_3DS) && defined(TUROK_HW_HARNESS)
#include <stdio.h>
#include <ultra64.h>
#include "tengine.h"
#include "turok_hwinstr.h"

u64 plat3dsTick(void);                       /* sys_3ds.c */
void plat3dsBootLog(const char *msg);        /* sys_3ds.c */
void plat3dsLogv(const char *fmt, ...);      /* sys_3ds.c */
float C3D_GetDrawingTime(void);              /* citro3d */
float C3D_GetProcessingTime(void);           /* citro3d */
extern int g_turok_logic_tick;               /* os_shim.c; one value for the whole frame (see hwPresentTick) */
extern volatile const char *g_turok_phase;   /* os_shim.c */
extern volatile unsigned g_turok_hb;         /* os_shim.c */

#define HW_SYSCLOCK 268111856ULL             /* SYSCLOCK_ARM11 */
#define HW_RING_N   1024                     /* >= 512; power of two (index by mask) */
#define HW_K100     160193ULL
#define HW_K1US     16019311ULL              /* 2^32 / (SYSCLOCK_ARM11/10^6) */
#define HW_DUMP_PATH "sdmc:/3ds/turok/hw_ring.csv.log"
#define HW_REQ_PATH  "sdmc:/3ds/turok/hw_dump.req"
#define HW_BLK_PATH  "sdmc:/3ds/turok/hw_blk.csv.log"

enum {                      /* ring sub-buckets (inclusive, may nest: do not sum blindly) */
    RB_CAP, RB_MAT, RB_VBO, RB_APPLY, RB_DCALL,     /* per-draw, TUROK_HW_FINE only */
    RB_EYEL, RB_EYER, RB_PACE, RB_LTEX, RB_HUD, RB_ENV, RB_AI, RB_ADV,
    RB_BLK,                 /* outermost cart block only, so nesting is not double-counted */
    RB_UNPACK,
    RB_SIMT, RB_SIMC,
    RB_COUNT
};
enum { RC_DRAWS, RC_DYN, RC_VERTS, RC_MATS, RC_BEHIND, RC_STEREO, RC_BLKN, RC_ON16MISS, RC_COUNT };

static u64 s_hwAcc[RB_COUNT];
static u32 s_hwCnt[RC_COUNT];
static u64 s_hwTail0 = 0;
static u64 s_hwLast = 0, s_hwGfx = 0, s_hwPresent = 0, s_hwEnd = 0, s_hwUpd = 0;
static u64 s_hwStage = 0, s_hwDrawP = 0, s_hwDrawS = 0, s_hwTexR = 0, s_hwTexD = 0, s_hwTexDec = 0;
static u64 s_hwSim = 0, s_hwSimB = 0, s_hwSimT = 0, s_hwSimC = 0, s_hwSimG = 0, s_hwSimR = 0, s_hwSimM = 0;
static unsigned s_hwLtCur = 1;               /* logic-tick flag of the frame now being measured */
static unsigned s_hwN = 0;                   /* presents so far */
static unsigned s_hwN_ev;                    /* present number of the frame in progress (= s_hwN + 1) */

static inline u16 hwU100(u64 dt) { u64 u = (dt * HW_K100) >> 32; return u > 65535ULL ? 65535 : (u16) u; }
static inline u16 hwSat(u64 v) { return v > 65535ULL ? 65535 : (u16) v; }
static inline u32 hwU1(u64 dt) { u64 u = (dt * HW_K1US) >> 32; return u > 0xFFFFFFFFULL ? 0xFFFFFFFFu : (u32) u; }

/* ---- per-block cart events ----
 * One row per CCartCache__BlockReceived (nested events get their own row). Microseconds. type: 0 raw,
 * 1 geometry, 2 animation, 3 texture (from the requester's description string, first notify wins).
 * t_dec = pfnDecompress total (INCLUDES the pure unpack); t_unpack = CMP_DecompressData only;
 * t_recv = pfnBlockReceived total; t_total = whole event. */
#define HW_EV_N      512
#define HW_BLK_DEPTH 8
typedef struct { u32 frame, type, depth, rlen, dlen, t_total, t_unpack, t_dec, t_recv; } HwBlkEv;
static HwBlkEv s_hwEv[HW_EV_N];
static unsigned s_hwEvCount = 0;
static struct { u32 rlen, type, dlen, t_unpack, t_dec, t_recv; int typeSet; } s_hwBs[HW_BLK_DEPTH];
static int s_hwBd = 0;                       /* open events */

static int hwHas(const char *s, const char *t)   /* strstr without <string.h> (libultra clash) */
{
    for (; *s; s++) { const char *a = s, *b = t; while (*a && *b && *a == *b) { a++; b++; } if (!*b) return 1; }
    return 0;
}
static int hwSame(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static void hwBlkOpen(void)
{
    if (s_hwBd < HW_BLK_DEPTH) {
        s_hwBs[s_hwBd].rlen = 0; s_hwBs[s_hwBd].type = 0; s_hwBs[s_hwBd].dlen = 0;
        s_hwBs[s_hwBd].t_unpack = s_hwBs[s_hwBd].t_dec = s_hwBs[s_hwBd].t_recv = 0;
        s_hwBs[s_hwBd].typeSet = 0;
    }
    s_hwBd++;
}
static int hwBlkTop(void) { int i = s_hwBd - 1; return (i >= 0 && i < HW_BLK_DEPTH) ? i : -1; }
static void hwBlkDesc(const char *d)
{
    int i = hwBlkTop();
    if (i < 0 || s_hwBs[i].typeSet) return;
    s_hwBs[i].typeSet = 1;
    if (!d) return;
    if (hwHas(d, "exture")) s_hwBs[i].type = 3;
    else if (hwHas(d, "Geometry")) s_hwBs[i].type = 1;
    else if (hwSame(d, "Animation")) s_hwBs[i].type = 2;
}
static void hwBlkClose(u64 dt)
{
    int i = --s_hwBd;
    if (i < 0) { s_hwBd = 0; return; }
    if (i >= HW_BLK_DEPTH) return;
    {   HwBlkEv *e = &s_hwEv[s_hwEvCount & (HW_EV_N - 1)];
        e->frame = s_hwN_ev; e->type = s_hwBs[i].type; e->depth = (u32) i; e->rlen = s_hwBs[i].rlen; e->dlen = s_hwBs[i].dlen;
        e->t_total = hwU1(dt); e->t_unpack = s_hwBs[i].t_unpack; e->t_dec = s_hwBs[i].t_dec; e->t_recv = s_hwBs[i].t_recv;
        s_hwEvCount++;
    }
    if (i == 0) s_hwAcc[RB_BLK] += dt;
    s_hwCnt[RC_BLKN]++;
}
static void plat3dsHwBlkDump(void)
{
    FILE *f = fopen(HW_BLK_PATH, "w");
    unsigned cnt = s_hwEvCount, have = cnt < HW_EV_N ? cnt : HW_EV_N, first = cnt - have, i;
    if (!f) return;
    fprintf(f, "# hw_blk: events=%u of %u; us; type 0 raw 1 geometry 2 animation 3 texture; dec includes unpack\n", have, cnt);
    fprintf(f, "frame,type,depth,rlen,dlen,total_us,unpack_us,dec_us,recv_us\n");
    for (i = 0; i < have; i++) {
        const HwBlkEv *e = &s_hwEv[(first + i) & (HW_EV_N - 1)];
        fprintf(f, "%u,%u,%u,%u,%u,%u,%u,%u,%u\n", (unsigned) e->frame, (unsigned) e->type, (unsigned) e->depth, (unsigned) e->rlen,
                (unsigned) e->dlen, (unsigned) e->t_total, (unsigned) e->t_unpack, (unsigned) e->t_dec, (unsigned) e->t_recv);
    }
    fflush(f); fclose(f);
}

/* ---- the all-frame ring: EVERY frame, packed u16 in 100-us units (finc x100, counters raw) ---- */
enum { R_N, R_TOT, R_GAME, R_REPLAY, R_END, R_TAIL, R_GPU, R_C3D, R_FINC,
       R_STAGE, R_DRAWP, R_DRAWS, R_SIM, R_B0, R_C0 = R_B0 + RB_COUNT, R_LT = R_C0 + RC_COUNT, R_NF };
static u16 s_hwRing[HW_RING_N][R_NF];
static unsigned s_hwRingCount = 0;           /* total frames recorded (index = count & (N-1)) */
static const char *const k_hwRCol[R_B0] = { "n", "tot", "game", "replay", "end", "tail", "gpu", "c3dcpu", "finc",
                                            "stage", "drawp", "drawsect", "sim" };
static const char *const k_hwBName[RB_COUNT] = { "cap", "mat", "vbo", "apply", "dcall", "eyeL", "eyeR", "pace",
                                                 "ltex", "hud", "env", "ai", "adv", "blk", "unpack", "simT", "simC" };
static const char *const k_hwCName[RC_COUNT] = { "ndraws", "ndyn", "nverts", "nmats", "nbehind", "stereo", "nblk", "on16miss" };

/* Dumped at harness exit (plat3dsHarnessDone, sys_3ds.c) and on request (create hw_dump.req; polled
 * every 512 presents, consumed on use). Rows are chronological; the header names the columns. */
void plat3dsHwRingDump(void)
{
    FILE *f = fopen(HW_DUMP_PATH, "w");
    unsigned cnt = s_hwRingCount, have = cnt < HW_RING_N ? cnt : HW_RING_N, first = cnt - have, i, k;
    plat3dsHwBlkDump();                      /* the cart-event table rides along with every ring dump */
    if (!f) return;
    fprintf(f, "# hw_ring: frames=%u of %u recorded; units=100us (finc=x100, counters raw, n=present# mod 65536)\n", have, cnt);
    for (k = 0; k < R_B0; k++) fprintf(f, "%s,", k_hwRCol[k]);
    for (k = 0; k < RB_COUNT; k++) fprintf(f, "%s,", k_hwBName[k]);
    for (k = 0; k < RC_COUNT; k++) fprintf(f, "%s,", k_hwCName[k]);
    fprintf(f, "lt\n");
    for (i = 0; i < have; i++) {
        const u16 *r = s_hwRing[(first + i) & (HW_RING_N - 1)];
        for (k = 0; k < R_NF; k++) fprintf(f, k + 1 < R_NF ? "%u," : "%u\n", (unsigned) r[k]);
    }
    fflush(f); fclose(f);
}

/* Present-pace probe. Chronology per frame: task (turokGfxRun: open + replay) ... SwapBuffer entry
 * [present] -> EndFrame entry [end] -> VideoSwap/StartFrame [tail] -> here [frame]. game = last
 * present -> first gfx task; replay = task -> SwapBuffer entry; end = EndFrame entry -> here.
 * pump = present -> UpdateGAME entry; upd = UpdateGAME entry -> render start. */
static void hwPresentTick(void)
{
    /* g_turok_logic_tick holds the measured frame's own flag until the main loop starts the next
     * frame (SIMGATE single flag, turok_logic_tick_begin_frame), so read it for this row, not one
     * present late. */
    s_hwLtCur = (unsigned) (g_turok_logic_tick != 0);
    u64 now = plat3dsTick();
    u64 hz = HW_SYSCLOCK / 1000ULL;
    unsigned n = ++s_hwN;
    s_hwN_ev = n + 1;                        /* block events in the NEXT frame are tagged with its present number */
    if (s_hwLast != 0 && s_hwGfx >= s_hwLast && s_hwPresent >= s_hwGfx && s_hwEnd >= s_hwPresent) {
        u64 game = s_hwGfx - s_hwLast, replay = s_hwPresent - s_hwGfx, end = now - s_hwEnd;
        unsigned tot = (unsigned)((now - s_hwLast) / hz);
        u64 pump = (s_hwUpd >= s_hwLast) ? s_hwUpd - s_hwLast : 0;
        u64 upd = (s_hwGfx >= s_hwUpd && s_hwUpd >= s_hwLast) ? s_hwGfx - s_hwUpd : 0;
        {   /* record EVERY frame into the ring (stores + mul/shift, no I/O) */
            u16 *r = s_hwRing[s_hwRingCount & (HW_RING_N - 1)];
            u64 tail = (s_hwTail0 >= s_hwEnd && s_hwTail0 != 0) ? now - s_hwTail0 : 0;
            unsigned k;
            r[R_N] = (u16) n; r[R_TOT] = hwU100(now - s_hwLast);
            r[R_GAME] = hwU100(game); r[R_REPLAY] = hwU100(replay); r[R_END] = hwU100(end); r[R_TAIL] = hwU100(tail);
            r[R_GPU] = hwSat((u64)(C3D_GetDrawingTime() * 10.0f));       /* ms -> 100us; once per frame */
            r[R_C3D] = hwSat((u64)(C3D_GetProcessingTime() * 10.0f));
            r[R_FINC] = hwSat((u64)(frame_increment * 100.0f));
            r[R_STAGE] = hwU100(s_hwStage); r[R_DRAWP] = hwU100(s_hwDrawP); r[R_DRAWS] = hwU100(s_hwDrawS);
            r[R_SIM] = hwU100(s_hwSim);
            for (k = 0; k < RB_COUNT; k++) r[R_B0 + k] = hwU100(s_hwAcc[k]);
            for (k = 0; k < RC_COUNT; k++) r[R_C0 + k] = hwSat(s_hwCnt[k]);
            r[R_LT] = (u16) s_hwLtCur;
            s_hwRingCount++;
        }
        if ((n & 511) == 0) {                /* dump-on-request poll (one fopen per 512 presents) */
            FILE *rq = fopen(HW_REQ_PATH, "r");
            if (rq) { fclose(rq); remove(HW_REQ_PATH); plat3dsHwRingDump(); }
        }
#define HWT(col) (unsigned)(s_hwRing[(s_hwRingCount - 1) & (HW_RING_N - 1)][col] / 10), (unsigned)(s_hwRing[(s_hwRingCount - 1) & (HW_RING_N - 1)][col] % 10)
        if (tot >= 70 || (n % 61) == 0) {    /* prime stride so both fps60/tick30 frame classes are sampled */
            char b[1536];
            snprintf(b, sizeof b, "[hwtime] present #%u tot=%ums game=%ums replay=%ums end=%ums stage=%ums drawp=%ums draws=%ums texr=%ums texd=%ums texdec=%ums sim=%ums simB=%ums simT=%ums simC=%ums simG=%ums pump=%ums upd=%ums simR=%ums simM=%ums gpu=%u.%ums c3dcpu=%u.%ums finc=%u tail=%u.%ums pace=%u.%ums ltex=%u.%ums hud=%u.%ums env=%u.%ums ai=%u.%ums adv=%u.%ums blk=%u.%ums nblk=%u unpack=%u.%ums cap=%u.%ums mat=%u.%ums vbo=%u.%ums apply=%u.%ums dcall=%u.%ums eyeL=%u.%ums eyeR=%u.%ums ndraws=%u ndyn=%u nverts=%u nmats=%u nbehind=%u stereo=%u lt=%u on16miss=%u", n, tot,
                     (unsigned)(game / hz), (unsigned)(replay / hz), (unsigned)(end / hz),
                     (unsigned)(s_hwStage / hz), (unsigned)(s_hwDrawP / hz), (unsigned)(s_hwDrawS / hz),
                     (unsigned)(s_hwTexR / hz), (unsigned)(s_hwTexD / hz), (unsigned)(s_hwTexDec / hz),
                     (unsigned)(s_hwSim / hz), (unsigned)(s_hwSimB / hz), (unsigned)(s_hwSimT / hz),
                     (unsigned)(s_hwSimC / hz), (unsigned)(s_hwSimG / hz),
                     (unsigned)(pump / hz), (unsigned)(upd / hz),
                     (unsigned)(s_hwSimR / hz), (unsigned)(s_hwSimM / hz),
                     (unsigned)(C3D_GetDrawingTime() * 10.0f) / 10, (unsigned)(C3D_GetDrawingTime() * 10.0f) % 10,
                     (unsigned)(C3D_GetProcessingTime() * 10.0f) / 10, (unsigned)(C3D_GetProcessingTime() * 10.0f) % 10,
                     (unsigned)(frame_increment * 100.0f),
                     HWT(R_TAIL), HWT(R_B0 + RB_PACE), HWT(R_B0 + RB_LTEX), HWT(R_B0 + RB_HUD), HWT(R_B0 + RB_ENV),
                     HWT(R_B0 + RB_AI), HWT(R_B0 + RB_ADV), HWT(R_B0 + RB_BLK), (unsigned) s_hwCnt[RC_BLKN], HWT(R_B0 + RB_UNPACK),
                     HWT(R_B0 + RB_CAP), HWT(R_B0 + RB_MAT), HWT(R_B0 + RB_VBO), HWT(R_B0 + RB_APPLY),
                     HWT(R_B0 + RB_DCALL), HWT(R_B0 + RB_EYEL), HWT(R_B0 + RB_EYER),
                     (unsigned) s_hwCnt[RC_DRAWS], (unsigned) s_hwCnt[RC_DYN], (unsigned) s_hwCnt[RC_VERTS],
                     (unsigned) s_hwCnt[RC_MATS], (unsigned) s_hwCnt[RC_BEHIND], (unsigned) s_hwCnt[RC_STEREO],
                     (unsigned) s_hwLtCur, (unsigned) s_hwCnt[RC_ON16MISS]);
            plat3dsBootLog(b);
        }
#undef HWT
    }
    s_hwLast = now; s_hwGfx = 0; s_hwPresent = 0; s_hwEnd = 0; s_hwUpd = 0;
    s_hwStage = 0; s_hwDrawP = 0; s_hwDrawS = 0; s_hwTexR = 0; s_hwTexD = 0; s_hwTexDec = 0;
    s_hwSim = 0; s_hwSimB = 0; s_hwSimT = 0; s_hwSimC = 0; s_hwSimG = 0; s_hwSimR = 0; s_hwSimM = 0;
    { unsigned k; for (k = 0; k < RB_COUNT; k++) s_hwAcc[k] = 0; for (k = 0; k < RC_COUNT; k++) s_hwCnt[k] = 0; }
    s_hwTail0 = 0;
}

static void hwCampos(CEngineApp *pThis)
{
    CGameObjectInstance *pl = CEngineApp__GetPlayer(pThis);
    char cb[192];
    if (!pl || (game_frame_number % 120) != 0) return;
    snprintf(cb, sizeof cb, "[campos] f=%d ppos=(%.1f,%.1f,%.1f) cam=(%.1f,%.1f,%.1f) mode=%d rotY=%.3f",
             (int) game_frame_number, pl->ah.ih.m_vPos.x, pl->ah.ih.m_vPos.y, pl->ah.ih.m_vPos.z,
             pThis->m_Camera.m_vPos.x, pThis->m_Camera.m_vPos.y, pThis->m_Camera.m_vPos.z,
             (int) pThis->m_Camera.m_Mode, (double) pl->m_RotY);
    plat3dsBootLog(cb);
}

/* Audio thread, every watchdog tick on which the heartbeat did not move: sample the main-thread
 * phase and report the distribution every 1500 samples. The tick runs a full synth mix per
 * iteration, so samples land far slower than 2 ms on Old 3DS; the report carries its own clock. */
static void hwPhaseSample(void)
{
    static unsigned n_game, n_stage, n_gfx, n_done, n_present, n_other, n_tot;
    static u64 rep0 = 0; static unsigned hb0 = 0;
    const char *ph = g_turok_phase ? (const char *) g_turok_phase : "?";
    if (ph[0] == 'g' && ph[1] == 'a') n_game++;
    else if (ph[0] == 's' && ph[1] == 't') n_stage++;
    else if (ph[0] == 'g' && ph[1] == 'f' && ph[4] == 'r') n_gfx++;
    else if (ph[0] == 'g' && ph[1] == 'f') n_done++;
    else if (ph[0] == 'p') n_present++;
    else n_other++;
    if (++n_tot >= 1500) {
        u64 now = plat3dsTick();
        unsigned hb = g_turok_hb;
#ifdef TUROK_HW_PHASELOG   /* muted by default: a log line from the audio thread */
        u64 dt = rep0 ? now - rep0 : 0;
        plat3dsLogv("[hwphase] ticks=%lu repMs=%llu hb=%u->%u game=%lu stage=%lu gfx=%lu done=%lu present=%lu other=%lu",
                    n_tot, (unsigned long long)(dt / (HW_SYSCLOCK / 1000ULL)), hb0, hb,
                    n_game, n_stage, n_gfx, n_done, n_present, n_other);
#endif
        n_game = n_stage = n_gfx = n_done = n_present = n_other = n_tot = 0;
        rep0 = now; hb0 = hb;
    }
}

/* ---- the turok_hwinstr.h hooks ---- */
#define HW_ZDEPTH 64
static struct { int z; u64 t0; } s_zs[HW_ZDEPTH];
static int s_zd = 0;

static void hwZoneAdd(int z, u64 dt)
{
    switch (z) {
    case HWZ_sim:     s_hwSim += dt; break;
    case HWZ_simB:    s_hwSimB += dt; break;
    case HWZ_simT:    s_hwSimT += dt; s_hwAcc[RB_SIMT] += dt; break;
    case HWZ_simC:    s_hwSimC += dt; s_hwAcc[RB_SIMC] += dt; break;
    case HWZ_simG:    s_hwSimG += dt; break;
    case HWZ_simR:    s_hwSimR += dt; break;
    case HWZ_simM:    s_hwSimM += dt; break;
    case HWZ_stage:   s_hwStage += dt; break;
    case HWZ_capture: s_hwStage += dt;
#ifdef TUROK_HW_FINE
                      s_hwAcc[RB_CAP] += dt;
#endif
                      break;
    case HWZ_drawp:   s_hwDrawP += dt; break;
    case HWZ_draws:   s_hwDrawS += dt; break;
    case HWZ_texr:    s_hwTexR += dt; break;
    case HWZ_texd:    s_hwTexD += dt; break;
    case HWZ_texdec:  s_hwTexDec += dt; break;
    case HWZ_ltex:    s_hwAcc[RB_LTEX] += dt; break;
    case HWZ_hud:     s_hwAcc[RB_HUD] += dt; break;
    case HWZ_env:     s_hwAcc[RB_ENV] += dt; break;
    case HWZ_ai:      s_hwAcc[RB_AI] += dt; break;
    case HWZ_adv:     s_hwAcc[RB_ADV] += dt; break;
    case HWZ_blk:     hwBlkClose(dt); break;
    case HWZ_blkdec:  { int i = hwBlkTop(); if (i >= 0) s_hwBs[i].t_dec += hwU1(dt); } break;
    case HWZ_blkrecv: { int i = hwBlkTop(); if (i >= 0) s_hwBs[i].t_recv += hwU1(dt); } break;
    case HWZ_unpack:  s_hwAcc[RB_UNPACK] += dt;
                      { int i = hwBlkTop(); if (i >= 0) s_hwBs[i].t_unpack += hwU1(dt); } break;
    case HWZ_pace:    s_hwAcc[RB_PACE] += dt; break;
    case HWZ_eyeL:    s_hwAcc[RB_EYEL] += dt; break;
    case HWZ_eyeR:    s_hwAcc[RB_EYER] += dt; break;
    case HWZ_mat:     s_hwAcc[RB_MAT] += dt; break;
    case HWZ_vbo:     s_hwAcc[RB_VBO] += dt; break;
    case HWZ_apply:   s_hwAcc[RB_APPLY] += dt; break;
    case HWZ_dcall:   s_hwAcc[RB_DCALL] += dt; break;
    }
}

void plat3dsHwZoneBegin(int z)
{
    if (z == HWZ_blk) hwBlkOpen();
    if (s_zd < HW_ZDEPTH) { s_zs[s_zd].z = z; s_zs[s_zd].t0 = plat3dsTick(); }
    s_zd++;
}

void plat3dsHwZoneEnd(int z)
{
    u64 now = plat3dsTick();
    int i = --s_zd;
    if (i < 0 || (i < HW_ZDEPTH && s_zs[i].z != z)) {   /* an END without its BEGIN: report once, resync */
        static int s_said;
        if (!s_said) { char b[64]; snprintf(b, sizeof b, "[hwzone] unbalanced zone %d (depth %d)", z, i); plat3dsBootLog(b); s_said = 1; }
        if (i < 0) s_zd = 0;
        return;
    }
    if (i < HW_ZDEPTH) hwZoneAdd(z, now - s_zs[i].t0);
    else if (z == HWZ_blk) hwBlkClose(0);   /* too deep to time; keep the block stack balanced */
}

void plat3dsHwCount(int c, unsigned n)
{
    int i;
    switch (c) {
    case HWC_draws:       s_hwCnt[RC_DRAWS] += n; break;
    case HWC_dyn:         s_hwCnt[RC_DYN] += n; break;
    case HWC_verts:       s_hwCnt[RC_VERTS] += n; break;
    case HWC_mats:        s_hwCnt[RC_MATS] += n; break;
    case HWC_behind:      s_hwCnt[RC_BEHIND] += n; break;
    case HWC_stereo:      s_hwCnt[RC_STEREO] += n; break;
    case HWC_blkrlen:     if ((i = hwBlkTop()) >= 0) s_hwBs[i].rlen = n; break;
    case HWC_unpackbytes: if ((i = hwBlkTop()) >= 0) s_hwBs[i].dlen += n; break;
    case HWC_on16miss:    s_hwCnt[RC_ON16MISS] += n; break;
    }
}

void plat3dsHwMark(int m, const void *p)
{
    switch (m) {
    case HWM_update:  { u64 now = plat3dsTick(); if (s_hwUpd == 0 || s_hwUpd < s_hwLast) s_hwUpd = now; } break;
    case HWM_gfx:     if (s_hwGfx == 0 || s_hwGfx < s_hwLast) s_hwGfx = plat3dsTick(); break;
    case HWM_present: s_hwPresent = plat3dsTick(); break;
    case HWM_end:     s_hwEnd = plat3dsTick(); break;
    case HWM_tail:    s_hwTail0 = plat3dsTick(); break;
    case HWM_frame:   hwPresentTick(); break;
    case HWM_campos:  hwCampos((CEngineApp *) p); break;
    case HWM_blkdesc: hwBlkDesc((const char *) p); break;
    case HWM_audio:   hwPhaseSample(); break;
    }
}
#endif /* PLATFORM_3DS && TUROK_HW_HARNESS */
