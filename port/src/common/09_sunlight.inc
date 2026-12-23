/* === 09_sunlight.inc -- part of tgfx_common.c (SINGLE TRANSLATION UNIT). ===
 * Sun lighting strength (turok.cfg `fx_sunlight`, the EFFECTS submenu; turok_fx.h seam 5).
 *
 * The sun already lights the game, from the level's own light record (CROMLevel: ambient, directional colour,
 * direction; the direction is the sun disc's azimuth in every level):
 *   world   PRELIT sections ship a normal per vertex, and CGeometry__Decompress bakes a half-Lambert
 *           ambient + directional * (N.L + 1) / 2 over it through a 64-entry table (light_table_*).
 *   actors  lit per vertex by the renderer from `thelight` (ambient + directional * max(N.L, 0)).
 * This file makes the sun's share stronger, once per level load, and only in render copies:
 *   world   a copy of a PRELIT section's vertices is coloured from a steeper curve and becomes the section's
 *           mesh. The cached section (read by morphs, the cart cache and every later decompress) keeps the
 *           game's own bake byte for byte.
 *   actors  the colours of the `thelight` record (a render-only record the display walk copies into the
 *           light set) are rescaled where the game writes them.
 * The curve keeps the flat ground exactly as the game bakes it (the pivot is the up normal's entry) and moves
 * every other orientation away from it by `gain`: walls turned from the sun get darker, down to `floor` times
 * the ambient; faces turned to the sun get brighter until the 255 clamp. Actors follow the same rule in the
 * linear model the renderer uses: the up normal keeps its colour, the ambient drops to `floor`.
 *
 * Levels: the step applies only where the game itself shows the sun, i.e. a level whose collision regions carry
 * REGFLAG_SUN (the flag that lets CSun draw the disc) on at least 1 in TURFX_SUNLIGHT_SUN_SHARE regions. Interiors,
 * caves and night levels have none or a handful and keep the stock light (census: run-data/sun_lighting_2026-12-18).
 *
 * Latching: the step is read when a level loads (CScene__LevelInfoReceived) and held until a different level
 * loads, so a respawn or a same-level reload cannot mix two curves in one level; a menu change applies at the
 * next level load. Nothing here runs per frame, writes game state or touches the cart cache. Float math is
 * load-time only (cold); no double. Not a header; the include order in the host file is load-bearing.
 */
#include "turok_fx.h"

typedef struct { float gain, floor; } TurokSunStep;
static const TurokSunStep k_sl_steps[TURFX_SUNLIGHT_MAX] = {
    { 1.60f, 0.80f },   /* 1 low */
    { 2.20f, 0.65f },   /* 2 medium */
    { 3.00f, 0.50f },   /* 3 high: close to a true Lambert sun (a wall edge-on to it gets the ambient floor) */
};

static int     s_sl_fresh;       /* a census arrived for the level being loaded */
static int     s_sl_sun, s_sl_regions;
static int     s_sl_level = -1;          /* the latched level and step */
static int     s_sl_step;
static int     s_sl_active;
static uint8_t s_sl_tab[64][3];          /* the world curve, indexed like light_table_* */
static float   s_sl_up_cos;              /* cos(up normal, light): the actors' pivot */
static uint8_t *s_sl_copy;               /* the section render copy (grow only) */
static int     s_sl_copy_cap;
static unsigned s_sl_sections, s_sl_verts;   /* for the `debug 1` line */

int turok_sunlight_is_sunlit(int sun_regions, int regions)
{
    return regions > 0 && sun_regions * TURFX_SUNLIGHT_SUN_SHARE >= regions;
}

int turok_sunlight_active(void) { return s_sl_active; }
int turok_sunlight_level_sunlit(void) { return turok_sunlight_is_sunlit(s_sl_sun, s_sl_regions); }

void turok_sunlight_regions(int sun_regions, int regions)
{
    s_sl_sun = sun_regions;
    s_sl_regions = regions;
    s_sl_fresh = 1;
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
    const TurokSunStep *st = &k_sl_steps[s_sl_step - 1];
    float x = (float) dir[0], y = (float) dir[1], z = (float) dir[2];
    float mag = __builtin_sqrtf(x * x + y * y + z * z);
    int ly, pivot, i, c;

    /* the game's own normalisation to 127 (CScene__SetupRealTimeLight), then the bake's index of (0, 127, 0) */
    ly = mag > 0.0f ? (int) (y * (127.0f / mag)) : 127;
    pivot = (127 * ly + 16384) >> 9;
    if (pivot < 0) pivot = 0;
    if (pivot > 63) pivot = 63;
    s_sl_up_cos = (float) ly / 127.0f;
    if (s_sl_up_cos < 0.2f) s_sl_up_cos = 0.2f;   /* a sun at the horizon would blow the actor directional up */

    for (c = 0; c < 3; c++) {
        float p = turok_sl_stock(amb[c], dcol[c], pivot);
        float lo = (float) amb[c] * st->floor;
        for (i = 0; i < 64; i++) {
            float l = p + (turok_sl_stock(amb[c], dcol[c], i) - p) * st->gain;
            if (l < lo) l = lo;
            if (l > 255.0f) l = 255.0f;
            s_sl_tab[i][c] = (uint8_t) (int) l;   /* truncation, as the game's >> 8: the pivot entry is the game's */
        }
    }
}

void turok_sunlight_level(int level, const uint8_t amb[3], const uint8_t dcol[3], const signed char dir[3])
{
    int fresh = s_sl_fresh;
    turok_fx_water_level(level);   /* the water reflection's per-level bodies (09_fxwater.inc) */
    turok_fx_light_level();        /* the flames that light the world (09_fxlight.inc) */
    s_sl_fresh = 0;
    turok_fx_grass_level(level);    /* the ground detail's per-level data (09_fxgrass.inc): it has its own same-level test */
    if (level == s_sl_level)
        return;                     /* same level again (respawn, reload): keep its curve */
    s_sl_level = level;
    s_sl_step = g_cfg_fx_sunlight;
    if (s_sl_step < 0) s_sl_step = 0;
    if (s_sl_step > TURFX_SUNLIGHT_MAX) s_sl_step = TURFX_SUNLIGHT_MAX;
    s_sl_active = s_sl_step > 0 && fresh && turok_sunlight_is_sunlit(s_sl_sun, s_sl_regions);
    if (s_sl_active)
        turok_sl_build(amb, dcol, dir);
#if TUROK_DEV
    {
        extern int g_cfg_debug;
        if (g_cfg_debug) {
            char b[160];
            snprintf(b, sizeof b, "[sunlight] level=%d step=%d sun_regions=%d/%d active=%d (previous level: %u sections, "
                     "%u verts re-baked)", level, s_sl_step, fresh ? s_sl_sun : -1, fresh ? s_sl_regions : -1, s_sl_active,
                     s_sl_sections, s_sl_verts);
#if defined(PLATFORM_3DS)
            plat3dsBootLog(b);
#else
            fprintf(stderr, "%s\n", b);
#endif
        }
    }
#endif
    s_sl_sections = s_sl_verts = 0;
}

void turok_sunlight_actor(uint8_t amb[3], uint8_t ambc[3], uint8_t dcol[3], uint8_t dcolc[3])
{
    const TurokSunStep *st;
    int c;
    if (!s_sl_active)
        return;
    st = &k_sl_steps[s_sl_step - 1];
    for (c = 0; c < 3; c++) {
        float a = (float) amb[c] * st->floor;
        float d = (float) dcol[c] + ((float) amb[c] - a) / s_sl_up_cos;   /* the up normal keeps a + d * cos */
        if (d > 255.0f) d = 255.0f;
        amb[c] = ambc[c] = (uint8_t) (int) a;
        dcol[c] = dcolc[c] = (uint8_t) (int) d;
    }
}

const void *turok_sunlight_section(const void *vtx, int nv, const int dir[3])
{
    const uint8_t *src = (const uint8_t *) vtx;
    int i;
    if (!s_sl_active || nv <= 0)
        return NULL;
    if (nv > s_sl_copy_cap) {
        uint8_t *p = (uint8_t *) realloc(s_sl_copy, (size_t) nv * 16);
        if (!p)
            return NULL;            /* no copy: the section draws with the game's own colours */
        s_sl_copy = p;
        s_sl_copy_cap = nv;
    }
    memcpy(s_sl_copy, src, (size_t) nv * 16);
    /* Vtx: ob[3], flag, tc[2] (12 bytes), then n[3] (signed, the PRELIT normal) and the alpha. The index is the
     * game's own expression; the alpha byte is kept. */
    for (i = 0; i < nv; i++) {
        uint8_t *v = s_sl_copy + i * 16;
        int dot = (((signed char) v[12]) * dir[0] + ((signed char) v[13]) * dir[1]
                   + ((signed char) v[14]) * dir[2] + 16384) >> 9;
        dot = dot < 0 ? 0 : (dot > 63 ? 63 : dot);
        v[12] = s_sl_tab[dot][0];
        v[13] = s_sl_tab[dot][1];
        v[14] = s_sl_tab[dot][2];
    }
    s_sl_sections++;
    s_sl_verts += (unsigned) nv;
    return s_sl_copy;
}
