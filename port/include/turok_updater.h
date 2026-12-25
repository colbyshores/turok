/* turok_updater.h -- Turok's seam to the 3DS self-updater (third_party/3ds-updater).
 *
 * Exists only in a 3DS build with THREEDS_UPDATER, which Makefile.3ds defines when devkitPro's 3ds-curl and
 * 3ds-mbedtls are installed and the submodule is checked out. Every caller is inside #ifdef THREEDS_UPDATER, so
 * a build without the updater has no call, no object and no link dependency (the ELF is byte-identical to one
 * that never had it).
 *
 * The library does ALL network, SD and install work on its own worker thread; this seam only reads its
 * published status from the main thread, so a slow or dead network can never stall a frame.
 *
 * MEMORY (the Old 3DS rule, the class ../mdk-sdl paid for with a CIA that ran out of main heap mid-level): while
 * it is up the library holds a 4 MiB socInit buffer (memalign'd from the MAIN heap) and a 128 KiB worker stack,
 * plus what curl/mbedtls allocate during a transfer. The Old 3DS main heap is 10 MiB and a level can leave its
 * largest free block below 3 MiB (run-data memw lines), so the updater is a FRONT-END feature:
 *   - it is brought up only on the title screen (MODE_TITLE), after the title has run for a second, and only
 *     if the player opted in (updater.cfg checked=1), or when the player picks "check for updates";
 *   - it is torn down (worker joined, AM/SOC/curl closed, both blocks freed) the moment a check settles with
 *     nothing to install (up to date / failed / cancelled), and when the title fades out to anything else (a game
 *     start, a load, the attract demo) -- turokUpdaterFrame sees that first. A check still on the network then is
 *     cancelled and joined on a thread of its own, so the game never waits for the network; only an Old 3DS waits
 *     for what is left of it when the level loads (turokUpdaterBeforeLoad);
 *   - while an accepted update downloads, installs or waits for the restart, the player is held in the
 *     OPTIONS > UPDATES screen (B cancels a download), so no level can start under it.
 * Idle it costs nothing but the linked code.
 */
#ifndef TUROK_UPDATER_H
#define TUROK_UPDATER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Mirrors the library's UpdaterStatus (third_party/3ds-updater/include/3ds_updater/updater.h). */
enum {
	TUROK_UPD_OFF = -1,         /* not up: never started, released, or the player opted out */
	TUROK_UPD_IDLE = 0,
	TUROK_UPD_CHECKING,
	TUROK_UPD_UPTODATE,
	TUROK_UPD_AVAILABLE,
	TUROK_UPD_DOWNLOADING,
	TUROK_UPD_INSTALLING,
	TUROK_UPD_READY,            /* installed: restart to run it */
	TUROK_UPD_FAILED,
	TUROK_UPD_CANCELLED
};

/* Once per logic frame, from the engine's frame loop (tengine.c), before the mode switch. frontEnd is 1 while
 * the title screen is up and not fading out to another mode, place where the line may invite. Starts the boot check, gives the memory back, and
 * logs state changes. Cheap when nothing is up. */
void turokUpdaterFrame(int frontEnd, int place);
void turokUpdaterBeforeLoad(void);   /* right before a level loads: an Old 3DS gets the updater's memory back */

/* THE UPDATE LINE, as on ../forsaken, ../mdk-sdl and ../t2k: one line of tiny text at the very bottom of the top screen.
 * While a newer build is known it scrolls along the title menu and the attract demo, and Y takes the update there and
 * then. The library cannot be up under a demo's level (MEMORY above), so the offer is remembered, Y ends the demo, and
 * the title screen finds the build again and installs it. From Y to the restart the line counts the percentage. */
enum { TUROK_UPD_AT_NONE = 0, TUROK_UPD_AT_TITLE, TUROK_UPD_AT_DEMO };          /* place: the title menu, an attract demo */
enum { TUROK_UPD_LINE_NONE = 0, TUROK_UPD_LINE_SCROLLS, TUROK_UPD_LINE_STILL };
int  turokUpdaterLine(char *out, int size);   /* its text now; returns TUROK_UPD_LINE_* */
int  turokUpdaterLineX(int width);            /* the scrolling line's left edge now, HUD x (-40..360 is the screen) */
/* The pad's fresh presses, before the engine sees them (input_3ds.c). Returns the keys the engine must not see: Y while
 * the line invites; everything on the title screen once the update is taken (B cancels, A restarts). */
unsigned turokUpdaterKeys(unsigned down);
int  turokUpdaterWanted(void);                /* Y was pressed: a demo ends, the title does not start one */

/* The state the UI shows. After a release this is the last settled state (so the menu can still say "up to
 * date" or "no connection"); TUROK_UPD_OFF before anything ran. */
int  turokUpdaterState(void);

/* The player's switch: updater.cfg `checked` (the library's own key, seeded 1 on first boot like ../forsaken
 * and ../t2k). Off = no network at all, not even from the menu. */
int  turokUpdaterEnabled(void);
void turokUpdaterSetEnabled(int on);

/* Menu actions (OPTIONS > UPDATES, title screen only). */
void turokUpdaterCheckNow(void);   /* one check pass; brings the library up if it is down */
void turokUpdaterInstall(void);    /* take the offered update (only in TUROK_UPD_AVAILABLE) */
void turokUpdaterCancel(void);     /* stop a running download (never an install in progress) */
int  turokUpdaterRelaunch(void);   /* READY: point APT's chainloader at this title and ask the game to quit;
                                      1 when the quit was requested */

/* 1 from the moment an update is taken until the restart: the UPDATES screen will not let the player leave. */
int  turokUpdaterBusy(void);

/* Download, then install progress, 0-100 (99 until the last byte is in); -1 while the size is unknown. */
int  turokUpdaterPercent(void);

/* Version strings for the menu: this build's RELEASE_VERSION, and the offered one ("" if none). */
const char *turokUpdaterLocalVersion(void);
const char *turokUpdaterRemoteVersion(void);

/* Join the worker and close everything. The quit path (gfx_3ds.c) calls it before exit(): a joinable thread
 * left running faults when svcExitProcess unmaps its stack (the audio thread's documented quit crash). */
void turokUpdaterShutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* TUROK_UPDATER_H */
