/* func_order_3ds.c -- the console side of tools/func_order.py: two self-running programs, never in a release.
 *
 * The tool compiles this file with the game's own flags and links it in front of an unchanged build; its hooks
 * are the linker's --wrap (WRAPPED in func_order.py), so the source tree holds none. Both programs are silent, take
 * no settings from the card but overwrite them with the Old 3DS defaults, never save, log to boot.log, stand still
 * at the places of s_place, and end with SLDONE and exit(0).
 *
 *   FO_TRACE  -fsanitize-coverage=trace-pc puts a call at the head of every basic block of the program's own code.
 *             At each place the return addresses of FO_FRAMES frames are kept, main and audio thread apart, and
 *             written deflated to sdmc:/3ds/turok/fotrace_<place>.log. 0xF0000000 + n marks the main thread's
 *             part of the frame: 0 the game and its staging, 1 the replay, 2 the submission, 3 the frame's begin.
 *   else      at each place, FO_LAPS times round: the mean and median of the main thread's time, its parts, the
 *             GPU's time and the frames, one FOBENCH line each. */
#include <stdio.h>          /* libc first: the engine's headers redefine some of its names, <string.h>'s among them */
#include <stdlib.h>
#include <zlib.h>
#include "stdafx.h"

#include "tengine.h"
#include "tmove.h"
#include "scene.h"
#include "cheats.h"
#include "qa_dev.h"
#include "turok_config.h"
#include "turok_log.h"
#include "turok_audiojob.h"

#ifndef FO_TAG
#define FO_TAG "?"
#endif
#define FO_TICKS_MS  268112u                /* svcGetSystemTick in a millisecond */
#define FO_FRAMES    2
#define FO_LAPS      2
#define FO_MAIN_MAX  (1900u * 1024u)        /* addresses */
#define FO_AUDIO_MAX (150u * 1024u)
#define FO_SETTLE_MS 5000u
#define FO_PLACE_MS  15000u
#define FO_END_S     720                    /* the whole program, whatever happens */

extern unsigned long long svcGetSystemTick(void);
extern void     *linearAlloc(size_t);
extern u32       linearSpaceFree(void);
extern void      ndspSetMasterVol(float);
extern int       c3d_ctx_gpu_span(u32 *seq, u32 *span);
extern int       plat3dsIsNew(void);
extern void __real_turokConfigLoad(void), __real_ndspSetOutputMode(int), __real_turokGfxRun(void), __real_turokGfxEndFrame(void),
	__real_turokGfxStartFrame(void), __real_CScene__Construct(CScene *, int), __real_turok_perf_wait_begin(void), __real_turok_perf_wait_end(void),
	__real_turokAudioManagerBuild(TurokAudioJob *);

#ifdef FO_TRACE
static const short s_place[] = { 0, 750, 2000, 2766, 3000, 4002, 5500, 6000, 8491 };
#else   /* 1105 is in no trace: it shows what the order is worth at a place it was not made from */
static const short s_place[] = { 0, 750, 1105, 2000, 2766, 4002, 5500, 8491 };
#endif
#define FO_PLACES ((int) (sizeof s_place / sizeof s_place[0]))

static int s_at;
static int s_level;                         /* -1 the level before it, 0 the place is loading, 1 its player is there, 2 its clock runs */
static unsigned long long s_t0;

static unsigned fo_ms(void) { return (unsigned) ((svcGetSystemTick() - s_t0) / FO_TICKS_MS); }

void __wrap_turokConfigLoad(void)
{
	__real_turokConfigLoad();
	g_cfg_debug = 1; g_cfg_warp = s_place[0]; g_cfg_fakeinput = 0; g_cfg_framecap30 = 0; g_cfg_perf_readout = 1;
	g_cfg_tick = 0; g_cfg_fps = -1; g_cfg_realstep = -1;       /* every frame is a step of the game and a picture */
	g_cfg_drawdist = 2.0f; g_cfg_hdtex = 1; g_cfg_new_models = 1; g_cfg_language = 0;
	g_cfg_fx_water = 3; g_cfg_fx_water_warp = 1; g_cfg_fx_glow = 2; g_cfg_fx_lights = 1; g_cfg_fx_rays = 1;
	g_cfg_fx_shadows = 0; g_cfg_fx_sunlight = 3; g_cfg_fx_heat = 3; g_cfg_fx_grass = 0;
	g_cfg_qa_pos = 0; g_cfg_qa_weapon = 0; g_cfg_capture_frame = -1; g_cfg_diagperf = 0;
}
void __wrap_turokConfigSave(void) { }
void __wrap_ndspSetOutputMode(int mode) { __real_ndspSetOutputMode(mode); ndspSetMasterVol(0.0f); }
const char *__wrap_turok_perf_line(int i) { (void) i; return NULL; }      /* measured, not shown */

static int s_done;
/* the next place, or the end, which comes before the next frame begins */
static void fo_next(int last)
{
	if (++s_at >= last) { s_done = 1; return; }
	s_level = -1;
	GetApp()->m_WarpID = s_place[s_at % FO_PLACES];
	CEngineApp__SetupFadeTo(GetApp(), MODE_RESETLEVEL);
}
static void fo_quit(void)
{
	static unsigned long long t0;
	const unsigned long long t = svcGetSystemTick();
	if (!t0) t0 = t;
	if (!s_done && t - t0 > 1000ull * FO_END_S * FO_TICKS_MS) { turokLog("FO %s stopped at place %d after %d s", FO_TAG, s_place[s_at % FO_PLACES], FO_END_S); s_done = 1; }
	if (s_done) { turokLog("SLDONE"); exit(0); }
}
void __wrap_CScene__Construct(CScene *pThis, int nWarpID) { s_level = 0; __real_CScene__Construct(pThis, nWarpID); }
/* once a step of the game, while a player is in the level */
void __wrap_turokQaFrame(CTMove *pMove, CGameObjectInstance *pPlayer)
{
	(void) pMove; (void) pPlayer;
	GetApp()->m_dwCheatFlags |= CHEATFLAG_INVINCIBILITY;
	if (!s_level) s_level = 1;
}
/* Once a frame: 1 while the place's clock runs. It starts with the first frame of the new level that
 * has a player. */
static int fo_clock(void)
{
	if (s_done || s_level <= 0) return 0;
	if (s_level == 1) {
		s_level = 2; s_t0 = svcGetSystemTick();
		turokLog("FO %s place=%d n3ds=%d dd=%d water=%d glow=%d sun=%d heat=%d hd=%d models=%d linfree=%uKB", FO_TAG, s_place[s_at % FO_PLACES], plat3dsIsNew(),
		         (int) g_cfg_drawdist, g_cfg_fx_water, g_cfg_fx_glow, g_cfg_fx_sunlight, g_cfg_fx_heat, g_cfg_hdtex, g_cfg_new_models, (unsigned) linearSpaceFree() >> 10);
	}
	return 1;
}

#ifdef FO_TRACE
static u32 *s_buf[2];                       /* main thread, audio thread */
static volatile u32 s_n[2];
static volatile int s_on;
static void *volatile s_thread[2];

static inline void *fo_thread(void) { void *p; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(p)); return p; }

void __sanitizer_cov_trace_pc(void)
{
	void *t; u32 n;
	if (!s_on) return;
	t = fo_thread();
	if (t == s_thread[0]) { if ((n = s_n[0]) < FO_MAIN_MAX) { s_buf[0][n] = (u32) __builtin_return_address(0); s_n[0] = n + 1; } }
	else if (t == s_thread[1]) { if ((n = s_n[1]) < FO_AUDIO_MAX) { s_buf[1][n] = (u32) __builtin_return_address(0); s_n[1] = n + 1; } }
}
static void fo_part(u32 part)
{
	const u32 n = s_n[0];
	if (s_on && n < FO_MAIN_MAX) { s_buf[0][n] = 0xF0000000u + part; s_n[0] = n + 1; }
}
static int fo_write(void)
{
	static unsigned char out[32768];
	char name[64]; FILE *f; z_stream z; int k, rc = Z_OK;
	snprintf(name, sizeof name, "sdmc:/3ds/turok/fotrace_%d.log", s_place[s_at]);
	if (!(f = fopen(name, "wb"))) return 0;
	/* the head: what the file is, how many addresses, and the address of a known function */
	fprintf(f, "FOTRACE1 place=%d main=%u audio=%u anchor=%08x\n", s_place[s_at], (unsigned) s_n[0], (unsigned) s_n[1], (unsigned) (size_t) __sanitizer_cov_trace_pc);
	__builtin_memset(&z, 0, sizeof z);
	if (deflateInit(&z, 6) != Z_OK) { fclose(f); return 0; }
	for (k = 0; k < 2 && rc >= 0; k++) {
		z.next_in = (unsigned char *) s_buf[k]; z.avail_in = s_n[k] * 4;
		do {
			z.next_out = out; z.avail_out = sizeof out;
			rc = deflate(&z, k ? Z_FINISH : Z_NO_FLUSH);
			fwrite(out, 1, sizeof out - z.avail_out, f);
		} while (rc >= 0 && (z.avail_out == 0 || (k && rc != Z_STREAM_END)));
	}
	deflateEnd(&z);
	return fclose(f) == 0 && rc == Z_STREAM_END;
}
void __wrap_turokAudioManagerBuild(TurokAudioJob *job) { s_thread[1] = fo_thread(); __real_turokAudioManagerBuild(job); }
void __wrap_turokGfxRun(void)      { fo_part(1); __real_turokGfxRun(); fo_part(2); }
void __wrap_turokGfxEndFrame(void) { fo_part(2); __real_turokGfxEndFrame(); fo_part(3); }
void __wrap_turokGfxStartFrame(void)
{
	static int frames;
	fo_quit();
	__real_turokGfxStartFrame();
	if (s_on) {
		if (++frames < FO_FRAMES) { fo_part(0); return; }
		s_on = 0;
		{	const unsigned a = s_n[0], b = s_n[1]; const int ok = fo_write();
			turokLog("FO trace place=%d blocks=%u audio=%u%s%s", s_place[s_at], a, b, a >= FO_MAIN_MAX ? " cut off" : "", ok ? "" : " NOT WRITTEN"); }
		fo_next(FO_PLACES);
	} else if (fo_clock() && fo_ms() >= FO_SETTLE_MS) {
		if (!s_buf[0]) {
			s_buf[0] = (u32 *) linearAlloc((FO_MAIN_MAX + FO_AUDIO_MAX) * 4);
			if (!s_buf[0]) { turokLog("FO trace: no memory, %uKB free", (unsigned) linearSpaceFree() >> 10); s_done = 1; return; }
			s_buf[1] = s_buf[0] + FO_MAIN_MAX;
		}
		s_n[0] = s_n[1] = 0; frames = 0; s_thread[0] = fo_thread();
		s_on = 1; fo_part(0);
	}
}
#else
static struct { u32 n, ngpu; u64 frame, cpu, run, end, gpu; } S;
static u32 s_wait, s_wait_t0, s_run, s_end, s_last, s_cpu[1024];     /* in 16 ticks of the system's clock */
static u32 fo_now(void) { return (u32) (svcGetSystemTick() >> 4); }

void __wrap_turok_perf_wait_begin(void) { s_wait_t0 = fo_now(); __real_turok_perf_wait_begin(); }
void __wrap_turok_perf_wait_end(void)   { __real_turok_perf_wait_end(); s_wait += fo_now() - s_wait_t0; }
void __wrap_turokGfxRun(void)      { const u32 t = fo_now(), w = s_wait; __real_turokGfxRun(); s_run += fo_now() - t - (s_wait - w); }
void __wrap_turokGfxEndFrame(void) { const u32 t = fo_now(), w = s_wait; __real_turokGfxEndFrame(); s_end += fo_now() - t - (s_wait - w); }

#define FO_MS(x, n) ((n) ? (double) (x) * 16.0 / FO_TICKS_MS / (n) : 0.0)
static u32 fo_median(void)
{	/* a shell sort, once a place */
	const u32 n = S.n < 1024 ? S.n : 1024; u32 gap, i, j, v;
	for (gap = n / 2; gap; gap /= 2)
		for (i = gap; i < n; i++) { v = s_cpu[i]; for (j = i; j >= gap && s_cpu[j - gap] > v; j -= gap) s_cpu[j] = s_cpu[j - gap]; s_cpu[j] = v; }
	return n ? s_cpu[n / 2] : 0;
}
void __wrap_turokGfxStartFrame(void)
{
	static u32 seq; static int primed; u32 now, span, gpu;
	fo_quit();
	__real_turokGfxStartFrame();
	now = fo_now(); gpu = c3d_ctx_gpu_span(&seq, &span) ? span : 0;
	if (!fo_clock() || fo_ms() < FO_SETTLE_MS) { __builtin_memset(&S, 0, sizeof S); primed = 0; }
	else if (primed) {
		const u32 d = now - s_last, c = d - s_wait;
		if (S.n < 1024) s_cpu[S.n] = c;
		S.n++; S.frame += d; S.cpu += c; S.run += s_run; S.end += s_end;
		if (gpu) { S.gpu += gpu; S.ngpu++; }
	} else primed = 1;
	if (primed && fo_ms() >= FO_PLACE_MS) {
		turokLog("FOBENCH %s lap=%d place=%d frames=%u frame=%.3f cpu=%.3f median=%.3f game=%.3f replay=%.3f submit=%.3f gpu=%.3f linfree=%uKB", FO_TAG, s_at / FO_PLACES, s_place[s_at % FO_PLACES],
		         (unsigned) S.n, FO_MS(S.frame, S.n), FO_MS(S.cpu, S.n), FO_MS(fo_median(), 1), FO_MS(S.cpu - S.run - S.end, S.n), FO_MS(S.run, S.n), FO_MS(S.end, S.n), FO_MS(S.gpu, S.ngpu),
		         (unsigned) linearSpaceFree() >> 10);
		primed = 0;
		fo_next(FO_LAPS * FO_PLACES);
	}
	s_wait = s_run = s_end = 0;
	s_last = fo_now();
}
#endif
