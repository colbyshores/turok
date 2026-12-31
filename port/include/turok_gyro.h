/* turok_gyro.h -- gyro aiming (turok.cfg gyro_aim): what the console's sensors say, turned into a turn of the view. Plain
 * arithmetic; input_3ds.c feeds it, tools/test_gyro.py checks it.
 *
 * The HID module's axes, the same for both sensors, in the order they lie in its memory: [0] to the left along the D-pad,
 * [1] out of the screen, [2] up along the D-pad; turns by the right-hand rule. (libctru's angularRate names its three fields
 * x, z, y.) Measured on consoles by others: a turn to the right reads negative on [1] and [2]. */
#ifndef TUROK_GYRO_H
#define TUROK_GYRO_H

#define GYRO_STILL   2.5f    /* degrees a second round the rest reading: near enough to it to be followed */
#define GYRO_NOISE   1.0f    /* under this it is no turn */
#define GYRO_SETTLE  20.0f   /* seconds over which the rest reading is followed: slow enough to leave slow aiming alone */
#define GYRO_SETTLE_UNLEARNED 2.0f    /* the same before an offset is learned: in the hands this follow is all there is */
/* A steady while teaches a rest offset of any size (gyro_learn): all three axes keep within this many degrees a second, highest
 * to lowest, for this many seconds. */
#define GYRO_LAID_DOWN      1.0f    /* while aiming: steadier than a hand can hold or turn a console */
#define GYRO_LAID_DOWN_SECS 2.0f
#define GYRO_HELD           5.0f    /* while nobody aims (a menu, a cutscene): held in the hands */
#define GYRO_HELD_SECS      1.0f
#define GYRO_AGREE          1.0f    /* two whiles agree when their means are this near on every axis */
#define GYRO_AGREE_FIRST    2       /* held in the hands: whiles running that must agree to learn an offset */
#define GYRO_AGREE_CHANGE   10      /* and to change one already learned */
#define GYRO_OFFSET_MAX     8.0f    /* further off than this is taken for a turn, not for an offset */

/* rest: what the sensor reads lying still, 0 until learned. A New 3DS about 1 degree a second, an Old 3DS 3.7 on its tilt
 * axis (measured 2026-12-30). low .. polls: the steady while so far; secs 0 = none has begun. first: the mean of the first
 * whole one of the running agreement, and agree: how many running have agreed with it, itself included. */
typedef struct { float rest[3], low[3], high[3], sum[3], secs; int polls; float first[3]; int agree, learned; } TurokGyro;

static inline float gyro_past_noise(float v) { return v > GYRO_NOISE ? v - GYRO_NOISE : v < -GYRO_NOISE ? v + GYRO_NOISE : 0.0f; }

/* The mean of a while in which the reading hardly changed is the rest offset. Outside of play a console held in the hands is steady
 * enough, but it may be on its way up or down as the menu closes, and a slow swing is as steady as rest: so several whiles running
 * have to agree, and more of them to change what is learned already. The offset stays the same, a swing ends. In play only a
 * console that has been laid down is steady enough: a hand trembles by more than GYRO_LAID_DOWN however slowly it turns, so slow
 * aiming is never taken for it. */
static inline void gyro_learn(TurokGyro *g, const float rate[3], float dt, int aiming)
{
    const float band = aiming ? GYRO_LAID_DOWN : GYRO_HELD, secs = aiming ? GYRO_LAID_DOWN_SECS : GYRO_HELD_SECS;
    const int   need = aiming ? 1 : g->learned ? GYRO_AGREE_CHANGE : GYRO_AGREE_FIRST;
    int i, steady = 1, offset = 1, same = g->agree > 0;
    if (dt > 0.1f) { g->secs = 0.0f; dt = 0.1f; }    /* a suspend or a long load: nobody saw what the console did */
    for (i = 0; i < 3; i++) {
        if (g->secs <= 0.0f || rate[i] < g->low[i])  g->low[i]  = rate[i];
        if (g->secs <= 0.0f || rate[i] > g->high[i]) g->high[i] = rate[i];
        if (g->high[i] - g->low[i] > band)               steady = 0;
        if (__builtin_fabsf(rate[i]) > GYRO_OFFSET_MAX)  offset = 0;
    }
    if (!offset) { g->secs = 0.0f; return; }
    if (!steady || g->secs <= 0.0f) {                /* the while begins with this reading */
        for (i = 0; i < 3; i++) g->low[i] = g->high[i] = g->sum[i] = rate[i];
        g->polls = 1; g->secs = dt;
        return;
    }
    for (i = 0; i < 3; i++) g->sum[i] += rate[i];
    g->polls++; g->secs += dt;
    if (g->secs >= secs) {
        const float share = 1.0f / (float) g->polls;
        for (i = 0; i < 3; i++) {
            const float mean = g->sum[i] * share;
            if (__builtin_fabsf(mean - g->first[i]) > GYRO_AGREE) same = 0;
        }
        /* every while is held to the first one, so a swing that builds up slowly does not agree */
        if (!same) for (i = 0; i < 3; i++) g->first[i] = g->sum[i] * share;
        g->agree = same ? g->agree + 1 : 1;
        if (g->agree >= need) { for (i = 0; i < 3; i++) g->rest[i] = g->sum[i] * share; g->learned = 1; }
        g->secs = 0.0f;
    }
}

/* One poll: `rate` in degrees a second, `accel` in any unit, `dt` in seconds, `aiming` whether the turn is used. *right and *up: how
 * far the view turns, in degrees. Sideways counts round the upright, however far back the console leans: the accelerometer tells
 * how much of it is the screen's own axis and how much the D-pad's. */
static inline void turokGyroTurn(TurokGyro *g, const float rate[3], const float accel[3], float dt, int aiming, float *right, float *up)
{
    float v[3], n, u, len;
    int i, still = 1;
    *right = *up = 0.0f;
    gyro_learn(g, rate, dt, aiming);
    if (dt > 0.1f) dt = 0.1f;                    /* a suspend or a long load is no turn */
    for (i = 0; i < 3; i++) { v[i] = rate[i] - g->rest[i]; if (__builtin_fabsf(v[i]) > GYRO_STILL) still = 0; }
    for (i = 0; still && i < 3; i++) g->rest[i] += v[i] * dt * (1.0f / (g->learned ? GYRO_SETTLE : GYRO_SETTLE_UNLEARNED));
    n = __builtin_fabsf(accel[1]); u = __builtin_fabsf(accel[2]);
    len = n * n + u * u;
    if (len > 0.0f) { len = 1.0f / __builtin_sqrtf(len); n *= len; u *= len; } else n = u = 0.7071f;
    *right = -gyro_past_noise(v[1] * n + v[2] * u) * dt;
    *up    = -gyro_past_noise(v[0]) * dt;
}
#endif
