/*
 * input_3ds.c — Turok 3DS controller source (libctru HID).
 *
 * Reads the 3DS pad each frame and pushes it through the same portable seam the PC backend uses:
 * inputSetState() -> g_button/g_stick in input.c, which the libultra shim (os_shim.c osContGetReadData)
 * reads with inputReadController(). input.c stays platform-agnostic; this file adds the HID poll and the
 * 3DS button map.
 *
 * input3dsScan() runs once per frame from gfx_3ds.c handle_events (the per-frame wapi callback).
 *
 * The default button layout is turokPadSetDefaults (config.c), remappable from the options menu. It
 * drives the engine's default right-handed config: movement on the C-buttons, jump on R_TRIG, fire on
 * Z_TRIG, weapon next/prev on A/B. START is always pause. The Circle Pad is the N64 analog stick.
 */
#ifdef PLATFORM_3DS
#include <3ds.h>
#include <PR/ultratypes.h>
#include "input.h"
#include "turok_padbinds.h"   /* shared gamepad button-remap table + capture seam (defined in config.c) */
#ifdef THREEDS_UPDATER
#include "turok_updater.h"
#endif
#include "turok_mapview.h"     /* turokMapTouchFeed: the bottom-screen map's touch seam */
#include "turok_gyro.h"

/* N64 OSContPad button bits (match gfx_sdl2.cpp / ultra64 CONT_*). */
#define N64_A     0x8000u
#define N64_B     0x4000u
#define N64_Z     0x2000u
#define N64_START 0x1000u
#define N64_DU    0x0800u
#define N64_DD    0x0400u
#define N64_DL    0x0200u
#define N64_DR    0x0100u
#define N64_L     0x0020u
#define N64_R     0x0010u
#define N64_CU    0x0008u
#define N64_CD    0x0004u
#define N64_CL    0x0002u
#define N64_CR    0x0001u

extern void  turokWalkToggle(void);    /* input.c — E-equivalent run/walk toggle (D-left by default) */
extern int   g_ammo_toggle;            /* input.c — ammo type (D-right by default) */
extern int   g_cfg_swap_sticks;        /* config.c — 0 (default): nub = analog move; 1: swapped (New 3DS) */
extern int   g_cfg_invert_look;        /* config.c — 1: up on the look stick looks down */
extern int   g_cfg_touch_aim;          /* config.c — 1: the bottom screen aims */
extern int   g_cfg_touch_sensitivity;  /* config.c — 1..10 */
extern int   g_cfg_gyro_aim, g_cfg_gyro_sensitivity;   /* config.c — 1: turning the console aims; 1..10 */
#define GYRO_RAD_PER_DEG 0.0034907f    /* times the sensitivity: at 5 the view turns as far as the console */
#define TOUCH_RAD_PER_PX 0.0015f       /* times the sensitivity: at 5 a stroke across the whole panel turns 137 degrees */
extern float g_look_yaw, g_look_pitch; /* input.c — look distances since the last logic step (radians) */
extern int   turokTakesAim(void);      /* tengine.c */
extern int   turokMapBelowUp(void);    /* map.c */
extern float g_turok_strafe;           /* input.c — analog strafe level (-1..+1, + = right), read by CTMove */
extern float g_turok_forward;          /* input.c — analog forward level (-1..+1, + = forward), read by CTMove */

/* Map an abstract PADBTN_* to its 3DS HID key mask (ZL/ZR are New-3DS only; never fire on an OG 3DS). */
static u32 pad_btn_key(int pb)
{
    switch (pb) {
        case PADBTN_A:      return KEY_A;
        case PADBTN_B:      return KEY_B;
        case PADBTN_X:      return KEY_X;
        case PADBTN_Y:      return KEY_Y;
        case PADBTN_L:      return KEY_L;
        case PADBTN_R:      return KEY_R;
        case PADBTN_ZL:     return KEY_ZL;
        case PADBTN_ZR:     return KEY_ZR;
        case PADBTN_START:  return KEY_START;
        case PADBTN_SELECT: return KEY_SELECT;
        case PADBTN_DUP:    return KEY_DUP;
        case PADBTN_DDOWN:  return KEY_DDOWN;
        case PADBTN_DLEFT:  return KEY_DLEFT;
        case PADBTN_DRIGHT: return KEY_DRIGHT;
        default:            return 0;
    }
}
/* PADACT_* -> the N64 held bit on 3DS. Weapon cycle is the held A/B bit (the engine's SelectWeaponTimer is
 * tick-gated at the locked-30Hz 3DS rate, so a held bit is safe — unlike PC's uncapped render, which cycles
 * via the g_weapon_cycle edge seam). 0 = WALK and the ammo type, edge (button-DOWN) toggles. */
static const u16 s_padact_bit3ds[PADACT_MAX] = {
    N64_CU, N64_CD, N64_CL, N64_CR,   /* forward, back, strafe_l, strafe_r */
    N64_Z,  N64_R,  N64_L,  0,        /* fire, jump, map, walk(edge) */
    N64_A,  N64_B,                    /* weap_next, weap_prev (held bits) */
    0                                 /* ammo type (edge) */
};

/* A stick's raw value -> the N64 stick's -80..80, with a dead zone; `full` = where it counts as pushed all the way. */
#define CPAD_LOOK    156               /* the Circle Pad's far end */
#define CPAD_MOVE    135               /* moving: every pad gets there in every direction, so all the way is a run */
#define CSTICK_FULL  90                /* the New 3DS nub is stiff and has a smaller range */
static s8 stick_axis(int v, int full)
{
    int s;
    if (v > -24 && v < 24) return 0;
    s = (v * 80) / full;
    return (s8) (s > 80 ? 80 : s < -80 ? -80 : s);
}

/* Gyro aiming: the console's turn since the last poll goes the way of the mouse and the stylus (input.c), while the game takes
 * aim. The sensors run only while the option is on. */
static void gyro_poll(void)
{
    static TurokGyro s_gyro;
    static float s_per_dps;            /* raw units per degree a second */
    static int   s_on;                 /* -1: this console gave none */
    static u64   s_tick;
    const u64    now = svcGetSystemTick();
    const float  dt = (float) (u32) ((now - s_tick) >> 10) * (1024.0f / (float) SYSCLOCK_ARM11);
    angularRate  r;
    accelVector  a;
    float        right, up;

    s_tick = now;
    if (!g_cfg_gyro_aim) {
        if (s_on > 0) { HIDUSER_DisableGyroscope(); HIDUSER_DisableAccelerometer(); }
        s_on = 0;
        return;
    }
    if (s_on == 0) {
        s_on = -1;
        if (R_FAILED(HIDUSER_EnableGyroscope())) return;
        HIDUSER_EnableAccelerometer();
        if (R_FAILED(HIDUSER_GetGyroscopeRawToDpsCoefficient(&s_per_dps)) || !(s_per_dps > 0.0f)) { HIDUSER_DisableGyroscope(); return; }
        s_on = 1;
        return;                        /* the first reading comes with the next poll */
    }
    if (s_on < 0) return;
    hidGyroRead(&r); hidAccelRead(&a);
    {   const float k = 1.0f / s_per_dps;
        const float rate[3] = { r.x * k, r.z * k, r.y * k }, accel[3] = { a.x, a.y, a.z };
        turokGyroTurn(&s_gyro, rate, accel, dt, &right, &up); }
    if (!turokTakesAim()) return;
    g_look_yaw   += right * (float) g_cfg_gyro_sensitivity * GYRO_RAD_PER_DEG;
    g_look_pitch += up    * (float) g_cfg_gyro_sensitivity * GYRO_RAD_PER_DEG;
}

void input3dsScan(void)
{
    u32 kHeld, kDown;
    circlePosition cp, cs = {0};        /* cs zero-init = fail-safe: if the New-3DS C-stick (irrst) read
                                           fails to populate it, the seams see 0, not stack garbage. */
    u16 btn = 0;
    s8  sx = 0, sy = 0;
    static int s_new3ds = -1;           /* -1 = not yet probed; 0 = OG 3DS (no nub); 1 = New 3DS */

    hidScanInput();
    kHeld = hidKeysHeld();
    kDown = hidKeysDown();
    hidCircleRead(&cp);
#ifdef THREEDS_UPDATER
    if (g_padbind_capture_action < 0) {      /* the update line's keys (not while a button is being bound) */
        const u32 took = turokUpdaterKeys(kDown);
        kDown &= ~took;
        kHeld &= ~took;
    }
#endif

    /* The New 3DS has the C-stick nub; the Old 3DS does not. Probed once. The nub move stick and the swap
     * need two sticks, so an Old 3DS keeps the Circle Pad on its classic move+turn scheme. */
    if (s_new3ds < 0) { bool n = false; APT_CheckNew3DS(&n); s_new3ds = n ? 1 : 0; }

    /* C-stick (the nub). irrst is a libctru service separate from hid and needs its own init, done once.
     * (vault: 30-architecture/patterns/3ds-cstick-requires-irrstinit) */
    if (s_new3ds) {
        static int s_irrst = 0; if (!s_irrst) { irrstInit(); s_irrst = 1; }
        irrstScanInput();
        hidCstickRead(&cs);             /* macro -> irrstCstickRead */
    } else { cs.dx = cs.dy = 0; }

    /* The bottom-screen map's touch controls (map.c, common/10_mapview.inc): one sample a frame, in play and in the
     * pause menu; the map reads it only while it is shown. The pad-rebind capture below owns the touch screen
     * while it is armed. The clock is the system tick >> 18 (about 0.98 ms): a shift, not a divide. */
    {
        touchPosition tp = { 0, 0 };
        const int down = (kHeld & KEY_TOUCH) && g_padbind_capture_action < 0;
        int forMap = down;
        if (down) hidTouchRead(&tp);
        if (g_cfg_touch_aim) {          /* the mouse's seam (input.c): distances, gathered until the next logic step */
            int dx, dy;
            const float s = (float) g_cfg_touch_sensitivity * TOUCH_RAD_PER_PX;
            forMap = turokAimTouch(down, tp.px, tp.py, turokMapBelowUp(), turokTakesAim(), &dx, &dy);
            g_look_yaw   += (float) dx * s;
            g_look_pitch -= (float) dy * s;   /* the view follows the stylus; "invert look" is the stick's */
        }
        turokMapTouchFeed(forMap, tp.px, tp.py, (uint32_t) (svcGetSystemTick() >> 18));
    }

    gyro_poll();

    /* Turok's N64 analog stick is the look stick (stick_x = turn, stick_y = look up/down). The two roles:
     *   look stick:          X -> stick_x (turn), Y -> stick_y (look up/down), as the N64 stick.
     *   move stick (analog): X -> g_turok_strafe, Y -> g_turok_forward, injected into CTMove. Never the
     *                        analog stick, or "move up" would look up.
     * Default (swap_sticks 0): Circle Pad = look, C-stick nub = move; swap_sticks 1 swaps them.
     * Old 3DS (no nub): the Circle Pad is the look stick; movement is the face-button C-buttons. With touch aiming the
     * stylus can do the looking, so there swap_sticks 1 makes the Circle Pad move. */
    {
        s8 lkx, lky, mvx, mvy;
        if (g_cfg_swap_sticks && (s_new3ds || g_cfg_touch_aim)) {      /* nub (none on an Old 3DS: 0) = LOOK, pad = MOVE */
            lkx = stick_axis(cs.dx, CSTICK_FULL); lky = stick_axis(cs.dy, CSTICK_FULL);
            mvx = stick_axis(cp.dx, CPAD_MOVE);   mvy = stick_axis(cp.dy, CPAD_MOVE);
        } else {                                                       /* pad = LOOK, nub = MOVE */
            lkx = stick_axis(cp.dx, CPAD_LOOK);   lky = stick_axis(cp.dy, CPAD_LOOK);
            mvx = stick_axis(cs.dx, CSTICK_FULL); mvy = stick_axis(cs.dy, CSTICK_FULL);
        }

        sx = lkx;                                     /* LOOK X -> stick_x = TURN  (untouched) */
        sy = g_cfg_invert_look ? (s8)(-lky) : lky;    /* LOOK Y -> stick_y; invert ON (default) = push up looks DOWN */
        g_turok_strafe  = (float)mvx / 80.0f;         /* MOVE X -> analog STRAFE (-1..+1, + = right) */
        g_turok_forward = (float)mvy / 80.0f;         /* MOVE Y -> analog FWD/BACK (-1..+1, + = forward) */
    }

    /* ── Pause / options menu: the D-pad navigates (the menu reads U/D/L/R_JPAD for navigation and L/R_JPAD
     * for sliders), A accepts (N64 A_BUTTON, the menu's UseMenu), B cancels one level, START passes
     * through. The in-game movement, weapon and look buttons are suppressed while a menu is up so they
     * cannot leak into it, and the analog seams are zeroed so the player does not drift while paused. */
    {   extern int turokMenuActive(void);
        extern int g_turok_menu_cancel;
        if (turokMenuActive()) {
            /* Pad rebind capture (armed by the options gamepad submenu). The two meta-actions live on the
             * bottom touchscreen (drawn by options_pad_draw_bottom, lit by gfx_3ds.c only while capturing),
             * so every physical button, B and SELECT included, stays bindable:
             *   touch left half (px < 160)   = cancel (a stray touch never deletes a binding)
             *   touch right half (px >= 160) = clear  (the binding becomes none, freeing that button)
             * Any real button press becomes the new binding; START is reserved for pause. Navigation and
             * movement are suppressed while armed, so the press only rebinds. */
            if (g_padbind_capture_action >= 0) {
                if (kDown & KEY_TOUCH) {                 /* bottom-screen touch buttons */
                    touchPosition tp; hidTouchRead(&tp);
                    if (tp.px < 160) {                   /* LEFT = cancel */
                        g_padbind_capture_cancel = 1; g_padbind_capture_done = 1; g_padbind_capture_action = -1;
                    } else {                             /* RIGHT = clear (set none) */
                        g_padbind_capture_result = PADBTN_NONE; g_padbind_capture_done = 1; g_padbind_capture_action = -1;
                    }
                } else {
                    int a;
                    for (a = PADBTN_A; a < PADBTN_MAX; a++) {
                        u32 km;
                        if (a == PADBTN_START) continue;   /* START reserved (always pause) — not bindable */
                        km = pad_btn_key(a);
                        if (km && (kDown & km)) { g_padbind_capture_result = a; g_padbind_capture_done = 1; g_padbind_capture_action = -1; break; }
                    }
                }
                g_turok_menu_cancel = 0;
                g_turok_strafe = 0.0f; g_turok_forward = 0.0f;
                inputSetState(0, 0, 0);
                return;
            }
            u16 mb = 0;
            if (kHeld & KEY_DUP)    mb |= N64_DU;      /* menu up    */
            if (kHeld & KEY_DDOWN)  mb |= N64_DD;      /* menu down  */
            if (kHeld & KEY_DLEFT)  mb |= N64_DL;      /* menu left / slider - */
            if (kHeld & KEY_DRIGHT) mb |= N64_DR;      /* menu right / slider + */
            if (kHeld & KEY_A)      mb |= N64_A;       /* accept (menu accept is single-press) */
            if (kHeld & KEY_START)  mb |= N64_START;   /* start also accepts / toggles pause */
            g_turok_menu_cancel = (kDown & KEY_B) ? 1 : 0;   /* B = cancel / back one level */
            g_turok_strafe = 0.0f;  g_turok_forward = 0.0f;  /* no player movement while paused */
            inputSetState(mb, 0, 0);
            return;
        }
        g_turok_menu_cancel = 0;
    }

    /* ── In-play buttons, remappable from the options gamepad submenu (g_cfg_padbind) ──────────────────
     * Each PADACT_* is bound to an abstract PADBTN_* (a KEY_ mask through pad_btn_key). Held actions assert
     * an N64 bit; weapon cycle uses the held A/B bit (the engine tick-gates it at the locked 30 Hz, which is
     * safe on 3DS); WALK toggles on the button-down edge. Default scheme (turokPadSetDefaults): face diamond
     * X/B/Y/A = forward/back/strafe left/strafe right, R = fire, L = jump, D-up/down = weapon next/prev,
     * SELECT = the map, D-left = walk, D-right = ammo type. The N64 D-pad is never asserted, because it is the engine's run/walk
     * toggle; movement is the C-buttons. START stays wired to pause below, so a bad rebind cannot lock out
     * the menu. */
    {   int a;
        for (a = 0; a < PADACT_MAX; a++) {
            u32 km = pad_btn_key(g_cfg_padbind[a]);
            if (!km) continue;
            if (s_padact_bit3ds[a]) { if (kHeld & km) btn |= s_padact_bit3ds[a]; }              /* held N64 bit */
            else if ((kDown & km) && a == PADACT_WALK) turokWalkToggle();   /* edge toggle  */
            else if ((kDown & km) && a == PADACT_AMMO) g_ammo_toggle = 1;
        }
    }
    if (kHeld & KEY_START) btn |= N64_START;   /* pause — fixed, never remappable */

    inputSetState(btn, sx, sy);
}
#endif /* PLATFORM_3DS */
