// menu_controls.c: OPTIONS > CONTROLS (the PC's keyboard and mouse) and OPTIONS > GAMEPAD. A row an action, with what it is
// bound to; the bindings live in config.c (turok_binds.h, turok_padbinds.h).

#include "cppu64.h"
#include "tengine.h"
#include "menu.h"
#include "turok_binds.h"
#include "turok_config.h"
#include "turok_gfx.h"
#include "turok_language.h"
#include "turok_padbinds.h"

/////////////////////////////////////////////////////////////////////////////
// Binding: selecting an action's row asks the input code for the next press
/////////////////////////////////////////////////////////////////////////////

typedef struct s_Capture
{
	int	*action ;		/* set here: the action that is bound; the input code sets it back to -1 */
	int	*done ;			/* set by the input code: the player has pressed something */
	int	*cancel ;		/* and it was to leave the binding as it is */
} t_Capture ;

static int	s_Action ;

static void capture_start(const t_Capture *pCapture, int action)
{
	*pCapture->done = 0 ;
	*pCapture->cancel = 0 ;
	*pCapture->action = s_Action = action ;
}

/* TRUE while the menu waits for the press. Then the new binding is stored, in the menu's place for one frame. */
static BOOL capture_waiting(const t_Capture *pCapture, void (*store)(int action))
{
	if (!*pCapture->done)
		return *pCapture->action >= 0 ;

	if (!*pCapture->cancel)
	{
		store(s_Action) ;
		turokConfigSave() ;
	}
	*pCapture->done = 0 ;
	*pCapture->cancel = 0 ;
	return TRUE ;
}

/* A row: a name and what it is set to, in the player's language. */
static const char *bind_line(const char *label, const char *value)
{
	static char	line[48] ;

	sprintf(line, "%-10s ", turokText(label, 1)) ;
	strcat(line, turokText(value, 1)) ;		/* two calls: turokText's result is good until the next one */
	return line ;
}

/////////////////////////////////////////////////////////////////////////////
// Gamepad
/////////////////////////////////////////////////////////////////////////////

static const t_Capture	PadCapture = {&g_padbind_capture_action, &g_padbind_capture_done, &g_padbind_capture_cancel} ;

static const char *pad_label(int row)
{
	return bind_line(turokPadActionLabel(row), g_padbind_capture_action == row ? "press button" : turokPadButtonName(g_cfg_padbind[row])) ;
}

static void pad_step(int row, int dir)
{
	g_padbind_capture_result = PADBTN_NONE ;
	capture_start(&PadCapture, row) ;
}

static void pad_store(int action)
{
	g_cfg_padbind[action] = g_padbind_capture_result ;
	g_cfg_padbind_dirty = 1 ;
}

static BOOL pad_waiting(void)
{
	return capture_waiting(&PadCapture, pad_store) ;
}

static void pad_defaults(int row, int dir)
{
	turokPadSetDefaults() ;
	g_cfg_padbind_dirty = 1 ;
	turokConfigSave() ;
}

#ifdef PLATFORM_3DS
#define PAD_ROW_HEIGHT	(12)
#define PAD_MARGIN		(24)

/* The 3DS aims with strokes on the touch screen and by turning the console too, each with a speed of 1 .. 10. */
static const char *touch_label(int row)
{
	return bind_line("touch aim", g_cfg_touch_aim ? "on" : "off") ;
}

static const char *gyro_label(int row)
{
	return bind_line("gyro aim", g_cfg_gyro_aim ? "on" : "off") ;
}

static const char *speed_line(const char *label, int speed)
{
	char	value[4] ;

	sprintf(value, "%d", speed) ;
	return bind_line(label, value) ;
}

static const char *touch_speed_label(int row)
{
	return speed_line("aim speed", g_cfg_touch_sensitivity) ;
}

static const char *gyro_speed_label(int row)
{
	return speed_line("gyro speed", g_cfg_gyro_sensitivity) ;
}

static void touch_speed_step(int row, int dir)
{
	g_cfg_touch_sensitivity = g_cfg_touch_sensitivity % 10 + 1 ;
}

static void gyro_speed_step(int row, int dir)
{
	g_cfg_gyro_sensitivity = g_cfg_gyro_sensitivity % 10 + 1 ;
}

/* While a button is awaited, two touch buttons on the bottom screen: the left half of it cancels, the right half clears
 * the binding (input_3ds.c). The bottom screen shows the menu's 320 x 240 as they are. */
static void pad_footer(int x, int y, float alpha)
{
	int	a = (int)(255 * alpha) ;

	if (g_padbind_capture_action < 0)
		return ;

	tgfx_stage_screen(TGFX_SCREEN_BOTTOM, TGFX_BOTTOM_PADBIND) ;

	COnScreen__InitBoxDraw() ;
	COnScreen__DrawHilightBox(14, 78, 150, 162, 1, FALSE, 24, 40, 72, 220 * alpha) ;
	COnScreen__DrawHilightBox(170, 78, 306, 162, 1, FALSE, 72, 32, 24, 220 * alpha) ;

	COnScreen__InitFontDraw() ;
	COnScreen__SetFontScale(1.0f, 0.8f) ;
	COnScreen__SetFontColor(230, 230, 200, 120, 110, 80) ;
	COnScreen__DrawText("cancel", 44, 112, a, FALSE, TRUE) ;
	COnScreen__DrawText("clear", 204, 112, a, FALSE, TRUE) ;

	tgfx_stage_screen(TGFX_SCREEN_TOP, TGFX_BOTTOM_PADBIND) ;
}
#else
#define PAD_ROW_HEIGHT	(14)
#define PAD_MARGIN		(48)		/* with room for the line below the rows */

static char	text_pad_hint[] = {"esc cancel  del clear"} ;

static void pad_footer(int x, int y, float alpha)
{
	MenuSetNoteColor() ;
	COnScreen__DrawText(text_pad_hint, x, y+2, (int)(255 * alpha), FALSE, TRUE) ;
}
#endif

static const MenuRow	s_PadRows[] =
{
	[0 ... PADACT_MAX-1] = {.label = pad_label, .step = pad_step},
#ifdef PLATFORM_3DS
	{.label = touch_label, .value = &g_cfg_touch_aim, .values = 2},
	{.label = touch_speed_label, .step = touch_speed_step},
	{.label = gyro_label, .value = &g_cfg_gyro_aim, .values = 2},
	{.label = gyro_speed_label, .step = gyro_speed_step},
#endif
	{.text = "defaults", .step = pad_defaults},
	MENU_BACK
} ;

#define PAD_WIDTH			(232)

static const Menu	s_PadMenu =
{
	MENU_ROWS(s_PadRows), .width = PAD_WIDTH, .row_height = PAD_ROW_HEIGHT, .margin = PAD_MARGIN,
	.waiting = pad_waiting, .footer = pad_footer, .leave = turokConfigSave
} ;

void MenuPad_Open(void)
{
	MenuOpen(&s_PadMenu) ;
}

/////////////////////////////////////////////////////////////////////////////
// Keyboard and mouse
/////////////////////////////////////////////////////////////////////////////
#ifndef PLATFORM_3DS

static const t_Capture	KeyCapture = {&g_bind_capture_action, &g_bind_capture_done, &g_bind_capture_cancel} ;

static const char *key_label(int row)
{
	char	name[24] ;

	if (g_bind_capture_action == row)
		return bind_line(turokBindActionLabel(row), "press a key") ;
	turokBindDisplayName(g_cfg_bind[row][0], name, sizeof name) ;
	return bind_line(turokBindActionLabel(row), name) ;
}

static void key_step(int row, int dir)
{
	capture_start(&KeyCapture, row) ;
}

/* An action has two keys. The menu shows and sets the first; the second stays. */
static void key_store(int action)
{
	strncpy(g_cfg_bind[action][0], g_bind_capture_result, TUROK_BIND_TOKLEN-1) ;
	g_cfg_bind[action][0][TUROK_BIND_TOKLEN-1] = 0 ;
	g_cfg_bind_dirty = 1 ;
}

static BOOL key_waiting(void)
{
	return capture_waiting(&KeyCapture, key_store) ;
}

static void key_defaults(int row, int dir)
{
	turokBindsSetDefaults() ;
	g_cfg_bind_dirty = 1 ;
	turokConfigSave() ;
}

static const MenuRow	s_KeyRows[] =
{
	[0 ... BIND_MAX-1] = {.label = key_label, .step = key_step},
	{.text = "defaults", .step = key_defaults},
	MENU_BACK
} ;

#define CONTROLS_WIDTH		(252)

static const Menu	s_KeyMenu =
{
	MENU_ROWS(s_KeyRows), .width = CONTROLS_WIDTH, .row_height = 13, .margin = 24, .waiting = key_waiting, .leave = turokConfigSave
} ;

void MenuControls_Open(void)
{
	MenuOpen(&s_KeyMenu) ;
}
#endif
