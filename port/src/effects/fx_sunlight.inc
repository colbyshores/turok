/* === fx_sunlight.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * fx_sunlight: how strongly the sun lights the world, baked into render copies when a level loads.
 * Not a header; the include order in the host file is load-bearing. */

typedef struct { float gain, floor; } TurokSunStep;
static const TurokSunStep k_sl_steps[TURFX_SUNLIGHT_MAX] = {
    { 1.60f, 0.80f },   /* 1 low */
    { 2.20f, 0.65f },   /* 2 medium */
    { 3.00f, 0.50f },   /* 3 high: close to a true Lambert sun (a wall edge-on to it gets the ambient floor) */
};

static struct {
    int      fresh;                  /* a census arrived for the level being loaded */
    int      sun, regions;           /* the census: regions that show the sun, all regions */
    int      level, step;            /* latched */
    int      active;
    uint8_t  tab[64][3];             /* the world curve, indexed like light_table_* */
    float    up_cos;                 /* cos(up normal, light): the actors' pivot */
    uint8_t *copy;                   /* the section render copy (grow only) */
    int      copy_cap;
    unsigned sections, verts;        /* for the `debug 1` line */
} s_sunlight = { .level = -1 };

int turok_sunlight_is_sunlit(int sun_regions, int regions)
{
    return regions > 0 && sun_regions * TURFX_SUNLIGHT_SUN_SHARE >= regions;
}

int turok_sunlight_level_sunlit(void) { return turok_sunlight_is_sunlit(s_sunlight.sun, s_sunlight.regions); }

void turok_sunlight_regions(int sun_regions, int regions)
{
    s_sunlight.sun = sun_regions;
    s_sunlight.regions = regions;
    s_sunlight.fresh = 1;
}

/* The game's table entry before its 255 clamp: (amb << 8 + dcol * v) >> 8, v = (int)(i / 63 * 255). */
static float turok_sl_stock(int amb, int dcol, int i)
{
    int v = (int) ((float) i / 63.0f * 255.0f);
    if (v > 255) v = 255;
    return (float) amb + (float) (dcol * v) / 256.0f;
}

static void turok_sl_build(const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3])
{
    const TurokSunStep *st = &k_sl_steps[s_sunlight.step - 1];
    float x = (float) dir[0], y = (float) dir[1], z = (float) dir[2];
    float mag = __builtin_sqrtf(x * x + y * y + z * z);
    int ly, pivot, i, c;

    /* the game's own normalisation to 127 (CScene__SetupRealTimeLight), then the bake's index of (0, 127, 0) */
    ly = mag > 0.0f ? (int) (y * (127.0f / mag)) : 127;
    pivot = (127 * ly + 16384) >> 9;
    if (pivot < 0) pivot = 0;
    if (pivot > 63) pivot = 63;
    s_sunlight.up_cos = (float) ly / 127.0f;
    if (s_sunlight.up_cos < 0.2f) s_sunlight.up_cos = 0.2f;   /* a sun at the horizon would blow the actor directional up */

    for (c = 0; c < 3; c++) {
        float p = turok_sl_stock(amb[c], dcol[c], pivot);
        float lo = (float) amb[c] * st->floor;
        for (i = 0; i < 64; i++) {
            float l = p + (turok_sl_stock(amb[c], dcol[c], i) - p) * st->gain;
            if (l < lo) l = lo;
            if (l > 255.0f) l = 255.0f;
            s_sunlight.tab[i][c] = (uint8_t) (int) l;   /* truncation, as the game's >> 8: the pivot entry is the game's */
        }
    }
}

static void turok_sunlight_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3])
{
    int fresh = s_sunlight.fresh;
    s_sunlight.fresh = 0;
    if (level == s_sunlight.level)
        return;                     /* same level again (respawn, reload): keep its curve */
    s_sunlight.level = level;
    s_sunlight.step = g_cfg_fx_sunlight;
    if (s_sunlight.step < 0) s_sunlight.step = 0;
    if (s_sunlight.step > TURFX_SUNLIGHT_MAX) s_sunlight.step = TURFX_SUNLIGHT_MAX;
    s_sunlight.active = s_sunlight.step > 0 && fresh && turok_sunlight_is_sunlit(s_sunlight.sun, s_sunlight.regions);
    if (s_sunlight.active)
        turok_sl_build(amb, dcol, dir);
#if TUROK_DEV
    {
        if (g_cfg_debug)
            turokLog("[sunlight] level=%d step=%d sun_regions=%d/%d active=%d (previous level: %u sections, "
                     "%u verts re-baked)", level, s_sunlight.step, fresh ? s_sunlight.sun : -1, fresh ? s_sunlight.regions : -1, s_sunlight.active,
                     s_sunlight.sections, s_sunlight.verts);
    }
#endif
    s_sunlight.sections = s_sunlight.verts = 0;
}

void turok_sunlight_actor(uint8_t amb[3], uint8_t ambc[3], uint8_t dcol[3], uint8_t dcolc[3])
{
    const TurokSunStep *st;
    int c;
    if (!s_sunlight.active)
        return;
    st = &k_sl_steps[s_sunlight.step - 1];
    for (c = 0; c < 3; c++) {
        float a = (float) amb[c] * st->floor;
        float d = (float) dcol[c] + ((float) amb[c] - a) / s_sunlight.up_cos;   /* the up normal keeps a + d * cos */
        if (d > 255.0f) d = 255.0f;
        amb[c] = ambc[c] = (uint8_t) (int) a;
        dcol[c] = dcolc[c] = (uint8_t) (int) d;
    }
}

const void *turok_sunlight_section(const void *vtx, int nv, const int dir[3])
{
    const uint8_t *src = (const uint8_t *) vtx;
    int i;
    if (!s_sunlight.active || nv <= 0)
        return NULL;
    if (nv > s_sunlight.copy_cap) {
        uint8_t *p = (uint8_t *) realloc(s_sunlight.copy, (size_t) nv * 16);
        if (!p)
            return NULL;            /* no copy: the section draws with the game's own colours */
        s_sunlight.copy = p;
        s_sunlight.copy_cap = nv;
    }
    memcpy(s_sunlight.copy, src, (size_t) nv * 16);
    /* Vtx: ob[3], flag, tc[2] (12 bytes), then n[3] (signed, the PRELIT normal) and the alpha. The index is the
     * game's own expression; the alpha byte is kept. */
    for (i = 0; i < nv; i++) {
        uint8_t *v = s_sunlight.copy + i * 16;
        int dot = (((signed char) v[12]) * dir[0] + ((signed char) v[13]) * dir[1]
                   + ((signed char) v[14]) * dir[2] + 16384) >> 9;
        dot = dot < 0 ? 0 : (dot > 63 ? 63 : dot);
        v[12] = s_sunlight.tab[dot][0];
        v[13] = s_sunlight.tab[dot][1];
        v[14] = s_sunlight.tab[dot][2];
    }
    s_sunlight.sections++;
    s_sunlight.verts += (unsigned) nv;
    return s_sunlight.copy;
}
