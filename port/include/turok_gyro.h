/* turok_gyro.h -- gyro aiming (turok.cfg gyro_aim): what the console's sensors say, turned into a turn of the view. Plain
 * arithmetic; input_3ds.c feeds it, tools/test_gyro.py checks it.
 *
 * The HID module's axes, the same for both sensors, in the order they lie in its memory: [0] to the left along the D-pad,
 * [1] out of the screen, [2] up along the D-pad; turns by the right-hand rule. (libctru's angularRate names its three fields
 * x, z, y.) Measured on consoles by others: a turn to the right reads negative on [1] and [2]. */
#ifndef TUROK_GYRO_H
#define TUROK_GYRO_H

#define GYRO_STILL   2.5f    /* degrees a second round the rest reading: the console lies still */
#define GYRO_NOISE   1.0f    /* under this it is no turn */
#define GYRO_SETTLE  2.0f    /* seconds over which the rest reading is followed; a New 3DS's is about 1 degree a second */

typedef struct { float rest[3]; } TurokGyro;         /* starts at 0: the sensor's rest is always near it */

static inline float gyro_past_noise(float v) { return v > GYRO_NOISE ? v - GYRO_NOISE : v < -GYRO_NOISE ? v + GYRO_NOISE : 0.0f; }

/* One poll: `rate` in degrees a second, `accel` in any unit, `dt` in seconds. *right and *up: how far the view turns, in degrees.
 * Sideways counts round the upright, however far back the console leans: the accelerometer tells how much of it is the screen's
 * own axis and how much the D-pad's. */
static inline void turokGyroTurn(TurokGyro *g, const float rate[3], const float accel[3], float dt, float *right, float *up)
{
    float v[3], n, u, len;
    int i, still = 1;
    *right = *up = 0.0f;
    if (dt > 0.1f) dt = 0.1f;                    /* a suspend or a long load is no turn */
    for (i = 0; i < 3; i++) { v[i] = rate[i] - g->rest[i]; if (__builtin_fabsf(v[i]) > GYRO_STILL) still = 0; }
    for (i = 0; still && i < 3; i++) g->rest[i] += v[i] * dt * (1.0f / GYRO_SETTLE);
    n = __builtin_fabsf(accel[1]); u = __builtin_fabsf(accel[2]);
    len = n * n + u * u;
    if (len > 0.0f) { len = 1.0f / __builtin_sqrtf(len); n *= len; u *= len; } else n = u = 0.7071f;
    *right = -gyro_past_noise(v[1] * n + v[2] * u) * dt;
    *up    = -gyro_past_noise(v[0]) * dt;
}
#endif
