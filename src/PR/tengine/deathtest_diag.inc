/* === deathtest_diag.inc -- part of tengine.c (host only, TUROK_DEATHTEST). ===
 * The death-flow oracle behind tools/deathtest_sweep.sh.
 * TUROK_DEATHTEST=seed[,kind[,trials[,jitter]]] kills the player `trials` times (default 3). Before
 * each kill it waits a seeded number of logic ticks with the player alive and on the ground, sets the
 * life count (0, 1 and 2 in turn from a seeded start) and zeroes his health: on the ground (kind 0),
 * lifted 3*SCALING_FACTOR with an upward velocity as in a jump or a knock-back (kind 1), or either,
 * seeded (kind 2). A trial passes when the player is alive again in MODE_GAME after a level reset: the
 * next life after the resurrect cinematic. With no life left it must be GAME OVER, fully faded in, then the
 * opening (legal) screen on its own level; the test then goes back to its warp for the next trial. Anything
 * else prints [deathtest] NOTITLE and exits 5. A trial that is
 * not back within DT_STUCK_TICKS logic ticks prints a [deathtest] STUCK line with the death state and
 * exits 3; all trials back prints [deathtest] PASS and exits 0.
 * jitter 1 sizes every logic step from a seeded 2 to 6 fields (frame_increment 0.5 to 1.5, 30 to 10 fps),
 * as the 3DS realstep does under load, so the exits run with uneven steps; its own random stream keeps
 * the kill schedule seeded the same.
 * Kind 3 kills him by a fall: he is dropped from a seeded height (1 to 90 units of SCALING_FACTOR) over
 * a seeded fall-death pit of the level (a region carrying REGFLAG_FALLDEATH) and the game's own fall-death
 * check starts the fall cinematic. A level with no such pit prints [deathtest] NOFALL and exits 4.
 * Every trial also counts the death cinematics that START (a camera death mode entered, or its stage
 * clock restarting) and the resurrect cinematics: more than one of either in one death prints
 * [deathtest] TWICE and exits 5, a fall kill whose cinematic is not the fall cinematic prints
 * [deathtest] WRONGCINE and exits 5, a death cinematic that starts with no kill pending prints
 * [deathtest] REFIRE and exits 5, and a player who rises during the fall cinematic (he is put back above
 * the camera and falls past it again: the cinematic is seen twice) prints [deathtest] REPLAY and exits 5.
 * Not a header; included once by tengine.c. */

#include "cartdir.h"

extern int fprintf(void *, const char *, ...);
extern void *stderr;
extern int fflush(void *);
extern int atoi(const char *);
extern char *strchr(const char *, int);
extern void _exit(int);
extern int g_turok_logic_tick;

#define DT_LEGAL_LEVEL 44     /* the cart level of LEGALSCREEN_WARP_ID */
#define DT_STUCK_TICKS 2400   /* 80 s at the 30 Hz step; the slowest death measured takes 608 ticks */

static int dt_on = -1, dt_kind, dt_trials, dt_jitter, dt_trial, dt_dead, dt_wait, dt_lives, dt_air, dt_reset;
static unsigned dt_seed, dt_seed0, dt_jseed, dt_ticks;
static int dt_over, dt_title, dt_home;   /* the last life: GAME OVER seen; 1 = to the opening screen, 2 = seen */
static int dt_cam_mode = -1, dt_cam_stage, dt_deaths, dt_resurrects, dt_first_death = -1;
static float dt_cam_time, dt_fall_y;

static unsigned dt_rand(void)
{
	dt_seed = dt_seed * 1103515245u + 12345u;
	return (dt_seed >> 16) & 0x7fffu;
}

static void dt_init(void)
{
	const char *e = turokEnv(TENV_DEATHTEST), *c;

	dt_on = e ? 1 : 0;
	if (!e)
		return;
	dt_seed0 = (unsigned) atoi(e);
	dt_seed = dt_seed0 * 2654435761u + 777u;
	c = strchr(e, ',');
	dt_kind = c ? atoi(c + 1) : 2;
	c = c ? strchr(c + 1, ',') : 0;
	dt_trials = (c && atoi(c + 1) > 0) ? atoi(c + 1) : 3;
	c = c ? strchr(c + 1, ',') : 0;
	dt_jitter = c ? atoi(c + 1) : 0;
	dt_jseed = dt_seed0 * 2246822519u + 1u;
	dt_wait = 20 + (int) (dt_rand() % 120);
}

static void dt_report(CEngineApp *pThis, const char *tag)
{
	CGameObjectInstance *p = CEngineApp__GetPlayer(pThis);

	fprintf(stderr, "[deathtest] %s trial=%d lives_at_kill=%d air=%d ticks=%u mode=%d death=%d gameover=%d "
		"cinema=%d cam=%d cflags=0x%x lives=%d deathstage=%d hp=%d onground=%d y=%.1f\n",
		tag, dt_trial, dt_lives, dt_air, dt_ticks, (int) pThis->m_Mode, pThis->m_Death,
		(int) pThis->m_bGameOver, (int) pThis->m_Camera.m_CinemaMode, (int) pThis->m_Camera.m_Mode,
		(unsigned) pThis->m_CinemaFlags, (int) CTurokMovement.Lives, (int) CTurokMovement.DeathStage,
		p ? (int) p->m_AI.m_Health : -1, p ? (int) CInstanceHdr__IsOnGround(&p->ah.ih) : -1,
		p ? (double) p->ah.ih.m_vPos.y : 0.0);
}

static int dt_is_death_cinema(int mode)
{
	return mode == CAMERA_CINEMA_TUROK_DEATH_MODE || mode == CAMERA_CINEMA_TUROK_FALL_DEATH_MODE ||
	       mode == CAMERA_CINEMA_TUROK_WATER_DEATH_MODE || mode == CAMERA_CINEMA_MANTIS_KILL_TUROK_MODE ||
	       mode == CAMERA_CINEMA_TREX_KILL_TUROK_MODE || mode == CAMERA_CINEMA_CAMPAIGNER_KILL_TUROK_MODE;
}

static void dt_fail(CEngineApp *pThis, const char *tag)
{
	dt_report(pThis, tag);
	fprintf(stderr, "[deathtest] %s deaths=%d resurrects=%d first=%d\n", tag, dt_deaths, dt_resurrects, dt_first_death);
	fflush(stderr);
	_exit(5);
}

/* Every frame: count the cinematics that start. A start is the camera entering a mode, or the same mode's
 * stage going back or its stage clock running backwards (a restart without a mode change). */
static void dt_watch_cinema(CEngineApp *pThis)
{
	CCamera *c = &pThis->m_Camera;
	CGameObjectInstance *pl = CEngineApp__GetPlayer(pThis);
	int start = 0;

	if (c->m_Mode != dt_cam_mode)
		start = 1;
	else if (c->m_Stage < dt_cam_stage || (c->m_Stage == dt_cam_stage && c->m_StageTime < dt_cam_time))
		start = 1;
	/* he may land higher while the cinematic is still black (its first collision step finds the ground of
	 * the spot the camera moved him to); a rise on screen is the fall seen twice */
	if (pl && c->m_Mode == CAMERA_CINEMA_TUROK_FALL_DEATH_MODE && !start && pThis->m_FadeAlpha > 0.004f &&
	    pl->ah.ih.m_vPos.y > dt_fall_y + 1.0f)
	{
		fprintf(stderr, "[deathtest] fall cinematic replays: y %.1f -> %.1f at x=%.1f z=%.1f stagetime=%.1f fade=%.3f\n",
			(double) dt_fall_y, (double) pl->ah.ih.m_vPos.y, (double) pl->ah.ih.m_vPos.x, (double) pl->ah.ih.m_vPos.z,
			(double) c->m_StageTime, (double) pThis->m_FadeAlpha);
		dt_fail(pThis, "REPLAY");
	}
	if (pl)
		dt_fall_y = pl->ah.ih.m_vPos.y;
	dt_cam_mode = c->m_Mode;
	dt_cam_stage = c->m_Stage;
	dt_cam_time = c->m_StageTime;
	if (!start || !c->m_CinemaMode)
		return;
	if (dt_is_death_cinema(c->m_Mode))
	{
		fprintf(stderr, "[deathtest] cine trial=%d mode=%d death=%d ticks=%u\n", dt_trial, (int) c->m_Mode,
			dt_deaths + 1, dt_ticks);
		if (!dt_dead)
			dt_fail(pThis, "REFIRE");
		if (dt_first_death < 0)
			dt_first_death = c->m_Mode;
		if (++dt_deaths > 1)
			dt_fail(pThis, "TWICE");
	}
	else if (c->m_Mode == CAMERA_CINEMA_TUROK_RESURRECT_MODE && dt_dead)
	{
		fprintf(stderr, "[deathtest] cine trial=%d mode=%d resurrect=%d ticks=%u\n", dt_trial, (int) c->m_Mode,
			dt_resurrects + 1, dt_ticks);
		if (++dt_resurrects > 1)
			dt_fail(pThis, "TWICE");
	}
}

static int dt_fall_region(CEngineApp *pThis, CGameRegion *r)
{
	CROMRegionSet *rs;

	if (!r || PORT_REGION_BAD(r))
		return 0;
	if (r->m_wFlags & REGFLAG_FALLDEATH)
		return 1;
	rs = CScene__GetRegionAttributes(&pThis->m_Scene, r);
	return rs && (rs->m_dwFlags & REGFLAG_FALLDEATH);
}

static void dt_centroid(CGameRegion *r, float *x, float *z)
{
	*x = (r->m_pCorners[0]->m_vCorner.x + r->m_pCorners[1]->m_vCorner.x + r->m_pCorners[2]->m_vCorner.x) / 3.0f;
	*z = (r->m_pCorners[0]->m_vCorner.z + r->m_pCorners[1]->m_vCorner.z + r->m_pCorners[2]->m_vCorner.z) / 3.0f;
}

/* Kind 3: drop the player over a seeded fall-death pit from a seeded height. Returns 0 when the level
 * has no pit. */
static int dt_fall_place(CEngineApp *pThis, CGameObjectInstance *p)
{
	static const float heights[4] = { 1.0f, 8.0f, 30.0f, 90.0f };
	CIndexedSet is;
	CUnindexedSet us;
	CGameRegion *regs, *r = 0;
	int n, i, cnt = 0, pick;
	float x, z, g;

	if (!p || !pThis->m_Scene.m_pceCollision)
		return 0;
	CIndexedSet__ConstructFromRawData(&is, CCacheEntry__GetData(pThis->m_Scene.m_pceCollision), FALSE);
	CUnindexedSet__ConstructFromRawData(&us, CIndexedSet__GetBlock(&is, CART_COLLISION_usRegions), FALSE);
	regs = (CGameRegion *) CUnindexedSet__GetBasePtr(&us);
	n = CUnindexedSet__GetBlockCount(&us);
	for (i = 0; i < n; i++)
		cnt += dt_fall_region(pThis, &regs[i]);
	if (cnt)
	{
		pick = (int) (dt_rand() % (unsigned) cnt);
		for (i = 0; i < n && !r; i++)
			if (dt_fall_region(pThis, &regs[i]) && pick-- == 0)
				r = &regs[i];
	}
	CUnindexedSet__Destruct(&us);
	CIndexedSet__Destruct(&is);
	if (!r)
		return 0;
	dt_centroid(r, &x, &z);
	g = CGameRegion__GetGroundHeight(r, x, z);
	p->ah.ih.m_vPos.x = x;
	p->ah.ih.m_vPos.z = z;
	p->ah.ih.m_vPos.y = g + heights[dt_rand() & 3] * SCALING_FACTOR;
	p->ah.ih.m_pCurrentRegion = r;
	p->ah.m_vVelocity.x = p->ah.m_vVelocity.y = p->ah.m_vVelocity.z = 0.0f;
	fprintf(stderr, "[deathtest] fall trial=%d pits=%d at=(%.1f,%.1f,%.1f) pitfloor=%.1f\n", dt_trial, cnt,
		(double) x, (double) p->ah.ih.m_vPos.y, (double) z, (double) g);
	return 1;
}

/* Every frame of the main loop, in any mode: watch the trial in progress. */
static void turok_deathtest_frame(CEngineApp *pThis)
{
	CGameObjectInstance *p;

	if (dt_on < 0)
		dt_init();
	if (!dt_on)
		return;
	if (dt_jitter && g_turok_logic_tick)   /* CALC_FRAMERATE then returns max(minimum, this count) */
	{
		dt_jseed = dt_jseed * 1103515245u + 12345u;
		n_fields = n_l_fields = n_ll_fields = n_lll_fields = 2u + ((dt_jseed >> 16) % 5u);
	}
	dt_watch_cinema(pThis);
	if (!dt_dead)
		return;
	if (g_turok_logic_tick)
		dt_ticks++;
	if (pThis->m_Mode == MODE_RESETLEVEL)
		dt_reset = 1;
	if (dt_lives == 0)
	{
		if (pThis->m_bGameOver && pThis->m_GameOverAlpha >= 255)
			dt_over = 1;
		if (pThis->m_Mode == MODE_RESETGAME)
			dt_title = 1;
		else if (dt_title == 1 && pThis->m_Mode == MODE_RESETLEVEL && !dt_home)
		{
			dt_home = pThis->m_WarpID + 1;           /* TUROK_WARP skips the opening screen: not here */
			pThis->m_WarpID = LEGALSCREEN_WARP_ID;
		}
		else if (dt_title == 1 && pThis->m_Mode == MODE_LEGALSCREEN)
		{
			fprintf(stderr, "[deathtest] title trial=%d over=%d level=%d ticks=%u\n", dt_trial, dt_over,
				pThis->m_Scene.m_nLevel, dt_ticks);
			if (!dt_over || pThis->m_Scene.m_nLevel != DT_LEGAL_LEVEL)
				dt_fail(pThis, "NOTITLE");
			dt_title = 2;
			pThis->m_WarpID = dt_home - 1;
			CEngineApp__SetupFadeTo(pThis, MODE_RESETLEVEL);
		}
	}
	p = CEngineApp__GetPlayer(pThis);
	if (dt_reset && pThis->m_Mode == MODE_GAME && p && p->m_AI.m_Health > 0 &&
	    pThis->m_Death == DEATH_NOT_DIEING && !CCamera__InCinemaMode(&pThis->m_Camera) &&
	    !pThis->m_bGameOver && pThis->m_FadeStatus == FADE_NULL && !pThis->m_CinemaFlags)
	{
		dt_report(pThis, "back");
		if (dt_lives == 0 && dt_title != 2)
			dt_fail(pThis, "NOTITLE");
		if (dt_air == 3 && dt_first_death != CAMERA_CINEMA_TUROK_FALL_DEATH_MODE)
			dt_fail(pThis, "WRONGCINE");
		dt_dead = 0;
		dt_wait = 20 + (int) (dt_rand() % 120);
		if (++dt_trial >= dt_trials)
		{
			fprintf(stderr, "[deathtest] PASS trials=%d\n", dt_trials);
			fflush(stderr);
			_exit(0);
		}
	}
	else if (dt_ticks > DT_STUCK_TICKS)
	{
		dt_report(pThis, "STUCK");
		fflush(stderr);
		_exit(3);
	}
}

/* UpdateGAME, on a logic tick before the player update: count down and kill. */
static void turok_deathtest_game(CEngineApp *pThis)
{
	CGameObjectInstance *p;

	if (dt_on != 1 || !g_turok_logic_tick)
		return;
	p = CEngineApp__GetPlayer(pThis);
	if (dt_dead)
		return;
	if (!p || p->m_AI.m_Health <= 0 || pThis->m_Death != DEATH_NOT_DIEING ||
	    CCamera__InCinemaMode(&pThis->m_Camera) || pThis->m_bGameOver || pThis->m_FadeStatus != FADE_NULL ||
	    pThis->m_CinemaFlags || pThis->m_Warp != WARP_NOT_WARPING || !CInstanceHdr__IsOnGround(&p->ah.ih))
		return;
	if (--dt_wait > 0)
		return;
	dt_lives = (int) ((dt_seed0 + (unsigned) dt_trial) % 3u);   /* 3 trials cover 0, 1 and 2 lives */
	dt_air = (dt_kind == 2) ? (int) (dt_rand() & 1) : dt_kind;
	CTurokMovement.Lives = dt_lives;
	dt_deaths = dt_resurrects = 0;
	dt_over = dt_title = dt_home = 0;
	dt_first_death = -1;
	if (dt_air == 3)
	{
		if (!dt_fall_place(pThis, p))
		{
			dt_report(pThis, "NOFALL");
			fflush(stderr);
			_exit(4);
		}
		dt_dead = 1;
		dt_reset = 0;
		dt_ticks = 0;
		dt_report(pThis, "kill");
		return;
	}
	if (dt_air)
	{
		p->ah.ih.m_vPos.y += 3.0f * SCALING_FACTOR;
		p->ah.m_vVelocity.y = 2.0f * SCALING_FACTOR;
	}
	p->m_AI.m_Health = 0;
	dt_dead = 1;
	dt_reset = 0;
	dt_ticks = 0;
	dt_report(pThis, "kill");
}
