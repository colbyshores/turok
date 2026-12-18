/* === deathtest_diag.inc -- part of tengine.c (host only, TUROK_DEATHTEST). ===
 * The death-flow oracle behind tools/deathtest_sweep.sh.
 * TUROK_DEATHTEST=seed[,kind[,trials[,jitter]]] kills the player `trials` times (default 3). Before
 * each kill it waits a seeded number of logic ticks with the player alive and on the ground, sets the
 * life count (0, 1 and 2 in turn from a seeded start) and zeroes his health: on the ground (kind 0),
 * lifted 3*SCALING_FACTOR with an upward velocity as in a jump or a knock-back (kind 1), or either,
 * seeded (kind 2). A trial passes when the player is alive again in MODE_GAME after a level reset: the
 * next life after the resurrect cinematic, or the checkpoint restart after game over. A trial that is
 * not back within DT_STUCK_TICKS logic ticks prints a [deathtest] STUCK line with the death state and
 * exits 3; all trials back prints [deathtest] PASS and exits 0.
 * jitter 1 sizes every logic step from a seeded 2 to 6 fields (frame_increment 0.5 to 1.5, 30 to 10 fps),
 * as the 3DS realstep does under load, so the exits run with uneven steps; its own random stream keeps
 * the kill schedule seeded the same.
 * Not a header; included once by tengine.c. */

extern int fprintf(void *, const char *, ...);
extern void *stderr;
extern int fflush(void *);
extern int atoi(const char *);
extern char *strchr(const char *, int);
extern void _exit(int);
extern int g_turok_logic_tick;

#define DT_STUCK_TICKS 2400   /* 80 s at the 30 Hz step; the slowest death measured takes 608 ticks */

static int dt_on = -1, dt_kind, dt_trials, dt_jitter, dt_trial, dt_dead, dt_wait, dt_lives, dt_air, dt_reset;
static unsigned dt_seed, dt_seed0, dt_jseed, dt_ticks;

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
	if (!dt_dead)
		return;
	if (g_turok_logic_tick)
		dt_ticks++;
	if (pThis->m_Mode == MODE_RESETLEVEL)
		dt_reset = 1;
	p = CEngineApp__GetPlayer(pThis);
	if (dt_reset && pThis->m_Mode == MODE_GAME && p && p->m_AI.m_Health > 0 &&
	    pThis->m_Death == DEATH_NOT_DIEING && !CCamera__InCinemaMode(&pThis->m_Camera) &&
	    !pThis->m_bGameOver && pThis->m_FadeStatus == FADE_NULL && !pThis->m_CinemaFlags)
	{
		dt_report(pThis, "back");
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

	if (dt_on != 1 || dt_dead || !g_turok_logic_tick)
		return;
	p = CEngineApp__GetPlayer(pThis);
	if (!p || p->m_AI.m_Health <= 0 || pThis->m_Death != DEATH_NOT_DIEING ||
	    CCamera__InCinemaMode(&pThis->m_Camera) || pThis->m_bGameOver || pThis->m_FadeStatus != FADE_NULL ||
	    pThis->m_CinemaFlags || pThis->m_Warp != WARP_NOT_WARPING || !CInstanceHdr__IsOnGround(&p->ah.ih))
		return;
	if (--dt_wait > 0)
		return;
	dt_lives = (int) ((dt_seed0 + (unsigned) dt_trial) % 3u);   /* 3 trials cover 0, 1 and 2 lives */
	dt_air = (dt_kind == 2) ? (int) (dt_rand() & 1) : dt_kind;
	CTurokMovement.Lives = dt_lives;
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
