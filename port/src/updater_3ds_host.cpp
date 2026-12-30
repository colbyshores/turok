/* updater_3ds_host.cpp -- Turok's host seam for the 3DS self-updater; see port/include/turok_updater.h.
 *
 * Built only when Makefile.3ds finds 3ds-curl + 3ds-mbedtls and the third_party/3ds-updater submodule (it then
 * defines THREEDS_UPDATER and compiles this file and the library). Three parts, as on ../forsaken
 * (forsaken_core/src/ui/update.cpp) and ../t2k (t2k_3ds/src/platform_3ds/updater_3ds_host.cpp):
 *   1. the library's host hooks (updater_host.h): FPSCR on the worker, the diagnostic log, the version triple;
 *   2. Turok's identity: SD paths, the archive.org item (primary) and the GitHub releases API (fallback);
 *   3. the lifecycle the game drives from the main thread: bring it up on the title screen, poll it, and give
 *      its memory back as soon as it has nothing left to do (the reason is in turok_updater.h).
 * Nothing here runs on the frame path of a level: turokUpdaterFrame returns at once outside the title screen
 * once the updater is down.
 */
#include "turok_updater.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "3ds_updater/updater.h"
#include "input.h"
#include "plat_3ds.h"
#include "turok_dev.h"
#include "turok_log.h"
#include "turok_language.h"   /* the update line, in the player's language */

#ifndef TUROK_RELEASE_MAJOR
#error "Makefile.3ds passes TUROK_RELEASE_MAJOR/MINOR/MICRO/VERSION (from RELEASE_VERSION) to this file only"
#endif

/* ---- 2. identity ---------------------------------------------------------------------------------------- */

#define TUROK_UPD_DIR "sdmc:/3ds/turok"
#define TUROK_UPD_CFG TUROK_UPD_DIR "/updater.cfg"
#define TUROK_UPD_CA  TUROK_UPD_DIR "/updater_ca.pem"
#define TUROK_UPD_LOG TUROK_UPD_DIR "/updater.log"
#define TUROK_UPD_TMP TUROK_UPD_DIR "/update_tmp.cia"
/* The public release item (CLAUDE.md "PUSH TO PRODUCTION"; the deprecated `turok3ds` item is never used). Its
 * top-level metadata.version is the manifest the library compares with RELEASE_VERSION; Makefile.3ds
 * archive-upload sets it after the bytes are up. */
#define TUROK_UPD_ARCHIVE_META "https://archive.org/metadata/turok3ds-port"
#define TUROK_UPD_ARCHIVE_DL   "https://archive.org/download/turok3ds-port/turok.cia"
#define TUROK_UPD_ARTIFACT     "turok.cia"
/* Fallback, consulted only when archive.org is unreachable or lists no turok.cia: the latest GitHub release of
 * the public repository, a tag like v2.2.0 with a .cia asset. The repository has no release yet, so today this
 * answers 404 and the check settles silently (whether to publish there is the owner's call). */
#define TUROK_UPD_GITHUB "https://api.github.com/repos/colbyshores/turok/releases/latest"
#define TUROK_UPD_UA     "User-Agent: Turok-3DS-Updater/1.0 (Nintendo 3DS)"

static const UpdaterHostInfo kHost = {
	TUROK_UPD_DIR,
	TUROK_UPD_CFG,
	TUROK_UPD_CA,
	TUROK_UPD_TMP,
	TUROK_UPD_ARCHIVE_META,
	TUROK_UPD_ARCHIVE_DL,
	TUROK_UPD_ARTIFACT,
	TUROK_UPD_GITHUB,
	TUROK_UPD_UA,
};

/* ---- 1. the library's host hooks ----------------------------------------------------------------------- */

/* FPSCR the worker started with and ran with, for the dev log (written on the worker before any library work,
 * read on the main thread after the worker has published a state change). */
static volatile u32 s_workerFpscrIn, s_workerFpscr;

void updater_host_thread_init(void)
{
	/* R1 (CLAUDE.md 9c): FPSCR is per-thread, and this library-owned worker runs float arithmetic inside
	 * libcurl/mbedtls. Flush-to-zero (bit 24) and default-NaN (bit 25) are this port's numerical mode on every
	 * float thread: a subnormal result would otherwise trap to the VFP11's support code. libctru's thread
	 * entry already sets both on the supported path; OR-ing them in here makes it hold whatever libctru did,
	 * and reading it back first records what the thread was given. It is the worker's first statement
	 * (updater_3ds.cpp thread_entry) and is never changed afterwards. */
#ifndef TUROK_UPDATER_HOSTTEST
	u32 fpscr;
	__asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
	const u32 set = fpscr | (1u << 24) | (1u << 25);
	__asm__ volatile("vmsr fpscr, %0" : : "r"(set));
	/* The vmsr above is thread-local and race-free by construction, and svcSetThreadPriority below acts on
	 * the CALLING thread for the same reason. The two diagnostic globals are NOT: since the range downloader
	 * added an SD writer thread, this hook runs on the updater worker, its writer, and the menu's job
	 * thread, so publish them exactly once with a lock-free test-and-set — the first thread to arrive owns
	 * the record (in practice the worker, which creates the writer after it runs this). */
	static volatile int s_fpscr_recorded = 0;
	if (!__atomic_test_and_set(&s_fpscr_recorded, __ATOMIC_ACQ_REL)) {
		s_workerFpscrIn = fpscr;
		s_workerFpscr = set;
	}
	/* The library starts its worker above the main thread (0x28), on the same core, and a TLS handshake is all arithmetic:
	 * the game stood still for it. Below the game and its readers it gets the time they leave. */
	svcSetThreadPriority(CUR_THREAD_HANDLE, 0x38);
#endif	/* the 3DS is always ARM; the gate only lets tools/test_updater_host.sh (-DTUROK_UPDATER_HOSTTEST) build
		 * this file on the host, where there is no VFP FPSCR */
}

void updater_host_log(const char *msg)
{
	/* Runs on the worker (and at init on the main thread). Not boot.log: its writer belongs to the main thread.
	 * A line per event to its own file, opened and closed each time so a crash or a relaunch cannot lose it:
	 * the screen only ever says "failed", and the library's reason (curl's error text, the AM result and the
	 * offset it failed at) is the only way to tell a full card from a refused install. Rare events, never in a
	 * frame of a level. Kept in shipped builds, as on ../forsaken and ../t2k. */
	if (!msg) return;
	size_t n = strlen(msg);
	svcOutputDebugString(msg, (s32)n);
	FILE *f = fopen(TUROK_UPD_LOG, "a");
	if (!f) return;
	fputs(msg, f);
	if (n == 0 || msg[n - 1] != '\n') fputc('\n', f);
	fclose(f);
}

void updater_host_local_version(int out[3])
{
	/* RELEASE_VERSION from Makefile.3ds, the number the archive.org item's metadata.version is compared with.
	 * The CIA's title version moves with it (Makefile.3ds: 2.<n>.0 -> title version 2.0.<n>), so a version the
	 * library offers is one AM accepts over this install. */
	out[0] = TUROK_RELEASE_MAJOR;
	out[1] = TUROK_RELEASE_MINOR;
	out[2] = TUROK_RELEASE_MICRO;
}

/* ---- 3. lifecycle --------------------------------------------------------------------------------------- */

/* Frames the title must have been up before the boot check starts: the title's own loading is over by then, so
 * the 4 MiB the library takes is not competing with it. One second at the 30 Hz logic rate. */
#define TUROK_UPD_TITLE_SETTLE 30

static int  s_up;              /* updater_init succeeded and updater_shutdown has not run since */
static int  s_bootCheckDone;   /* the automatic check of this boot has been started (or skipped) */
static int  s_titleFrames;     /* consecutive front-end frames */
static int  s_state = TUROK_UPD_OFF;   /* what the UI shows: live while up, the last settled state after */
static int  s_installAsked;    /* taken, not yet picked up by the worker (its 25 ms poll) */
static int  s_offer;           /* a newer build was found; stays while the library is down (a demo is playing) */
static int  s_want;            /* the player pressed Y: check again if needed, then install, asking nothing more */
static int  s_wantFailed;      /* ... and that did not work out */
static int  s_place;           /* where the update line may invite: TUROK_UPD_AT_* */
static int  s_front;           /* turokUpdaterFrame's frontEnd */
static int  s_enabled = -1;    /* updater.cfg checked; -1 = not read yet */
static int  s_percent = -1;
static char s_remote[24];
static char s_local[] = TUROK_RELEASE_VERSION;

static int lib_state(void) { return (int)(int32_t)updater_status(); }

static int terminal(int st)
{
	return st == TUROK_UPD_UPTODATE || st == TUROK_UPD_FAILED || st == TUROK_UPD_CANCELLED;
}

/* The seeded config, written once so the card always carries a readable updater.cfg naming the endpoints.
 * checked=1, as both siblings seed it: the player is asked only when an update is actually found, and the
 * OPTIONS > UPDATES switch turns the network off for good. An existing file is the player's and is never
 * rewritten here. */
static int seed_config(void)
{
	FILE *f = fopen(TUROK_UPD_CFG, "rb");
	if (f) { fclose(f); return 1; }
	mkdir("sdmc:/3ds", 0777);
	mkdir(TUROK_UPD_DIR, 0777);
	f = fopen(TUROK_UPD_CFG, "wb");
	if (!f) return 0;
	static const char kDefault[] =
		"# Turok 3DS updater settings (seeded on first boot; edit by hand or in OPTIONS > UPDATES)\n"
		"# checked=1 lets the game look for a newer build on the title screen; 0 = never use the network.\n"
		"checked=1\n"
		"timeout_sec=30\n"
		"# connections= parallel range connections for the CIA download (1..4; 1 = single stream).\n"
		"# 4 = the 3dsDL shape: the library's pool budget (1536 KiB) fits 4 x 256 KiB and leaves the\n"
		"# rest of the heap for the TLS sessions; a session that cannot be afforded sheds a part.\n"
		"connections=4\n"
		"# archive.org is primary; GitHub only when it cannot answer.\n"
		"archive_url=" TUROK_UPD_ARCHIVE_META "\n"
		"archive_download_url=" TUROK_UPD_ARCHIVE_DL "\n"
		"github_url=" TUROK_UPD_GITHUB "\n"
		"ca_path=" TUROK_UPD_CA "\n"
		"# identity of the installed artifact (set on install).\n"
		"installed_size=0\n"
		"installed_mtime=0\n";
	const size_t n = sizeof(kDefault) - 1;
	const int ok = fwrite(kDefault, 1, n, f) == n;
	/* a full card fails at the close: a cut file must not stand as the player's settings */
	if (fclose(f) != 0 || !ok) { remove(TUROK_UPD_CFG); return 0; }
	return 1;
}

/* The `checked` key, read the way the library reads it (key=value, last one wins, atoi != 0), so the switch can
 * be shown without bringing the library (and its 4 MiB) up. A missing file means the seed failed: off. */
static int read_checked(void)
{
	FILE *f = fopen(TUROK_UPD_CFG, "r");
	if (!f) return 0;
	char line[600];
	int on = 0;
	while (fgets(line, sizeof line, f))
		if (strncmp(line, "checked=", 8) == 0) on = atoi(line + 8) ? 1 : 0;
	fclose(f);
	return on;
}

/* Rewrite only the `checked` line while the library is down (it is not there to do it, and bringing it up would
 * take the 4 MiB just to flip a flag). Every other line is kept as it is. */
static void write_checked(int on)
{
	static char buf[4096];
	size_t len = 0;
	int found = 0;
	FILE *f = fopen(TUROK_UPD_CFG, "r");
	if (f) {
		char line[600];
		while (fgets(line, sizeof line, f)) {
			const char *put = line;
			char repl[16];
			if (strncmp(line, "checked=", 8) == 0) {
				snprintf(repl, sizeof repl, "checked=%d\n", on ? 1 : 0);
				put = repl;
				found = 1;
			}
			size_t n = strlen(put);
			if (len + n >= sizeof buf) { fclose(f); return; }   /* not our file any more: leave it */
			memcpy(buf + len, put, n);
			len += n;
		}
		fclose(f);
	}
	if (!found) len += (size_t)snprintf(buf + len, sizeof buf - len, "checked=%d\n", on ? 1 : 0);
	f = fopen(TUROK_UPD_CFG, "w");
	if (!f) return;
	const int ok = fwrite(buf, 1, len, f) == len;
	if (fclose(f) != 0 || !ok) updater_host_log("updater: could not save the update-check switch\n");
}

static void release(const char *why)
{
	if (!s_up) return;
	const int was = lib_state();
	/* Cancel first: the singleton keeps its status across a shutdown, and a stale Checking would make the next
	 * start_check a no-op; the cancel also aborts a transfer through curl's progress callback instead of making
	 * the join wait out a timeout. Never at READY: the install is done, and its snapshot is what the restart
	 * needs. (A name lookup cannot be cancelled -- devkitPro's curl has no threaded resolver -- so a release
	 * during one waits until it returns.) */
	if (was != TUROK_UPD_READY) updater_cancel();
	updater_shutdown();
	s_up = 0;
	s_installAsked = 0;
	if (was == TUROK_UPD_CHECKING) s_bootCheckDone = 0;   /* the player was faster: look again on the next title screen */
	if (was == TUROK_UPD_AVAILABLE) s_state = TUROK_UPD_OFF;   /* an offer needs the library: check again */
	else if (terminal(was) || was == TUROK_UPD_READY) s_state = was;
	else s_state = TUROK_UPD_OFF;
#if TUROK_DEV
	turokLog("updater: released (%s; was state %d)", why ? why : "-", was);
	plat3dsHeapProbe("updater-released");
#else
	(void)why;
#endif
}

/* The library's own start and stop take as long as the system and the network do: the start sets up curl, the sockets and
 * AM (1.2 s on an Old 3DS), the stop joins a worker that may sit in a name lookup or a TLS handshake. Both run here, on a
 * thread of their own, and the game goes on. While one runs the library counts as down (s_up 0) and nothing else calls
 * it; settled() takes the result in. */
static Thread        s_job;
static int           s_jobOpens;     /* 1 = the start, 0 = the stop */
static bool          s_jobUp, s_jobTook;   /* the start: the library is up; its worker took the check */
static volatile bool s_jobDone;

static void job(void *)
{
	updater_host_thread_init();          /* R1 */
	if (!s_jobOpens) updater_shutdown();
	else if ((s_jobUp = updater_init(&kHost))) {
		updater_start_check();
		s_jobTook = lib_state() == TUROK_UPD_CHECKING;
	}
	__sync_synchronize();
	s_jobDone = true;
}

static int start_job(int opens)
{
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	s_jobOpens = opens;
	s_jobUp = s_jobTook = false;
	s_jobDone = false;
	s_job = threadCreate(job, nullptr, 64 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, false);
	return s_job != nullptr;
}

/* No worker takes the check: no WiFi, no main heap for the 4 MiB socket buffer, amInit or threadCreate failed (the
 * library's init still answers true then). */
static void inert(void)
{
	updater_host_log("updater: no worker took the check; updates unavailable this time\n");
	release("inert");
	s_state = TUROK_UPD_FAILED;
	if (s_want) { s_want = 0; s_wantFailed = 1; }
}

static int settled(int wait)
{
	if (!s_job) return 1;
	if (!wait && !s_jobDone) return 0;
	threadJoin(s_job, U64_MAX);
	threadFree(s_job);
	s_job = nullptr;
	if (s_jobOpens) {
		s_up = s_jobUp;
		if (!s_jobTook) inert();
#if TUROK_DEV
		else plat3dsHeapProbe("updater-up");
#endif
	}
	return 1;
}

/* The player leaves the title. */
static void leave(void)
{
	if (lib_state() == TUROK_UPD_CHECKING) {
		updater_cancel();
		if (start_job(0)) {
			s_up = 0;
			s_installAsked = 0;
			s_bootCheckDone = 0;   /* the player was faster: look again on the next title screen */
			s_state = TUROK_UPD_OFF;
			return;
		}
	}
	release("the title is closing");
}

/* A level is about to load. The Old 3DS needs the library's 4 MiB back first and waits for what is left of a check (the
 * title's fade has gone by since it was cancelled); the New 3DS has room for both. */
extern "C" void turokUpdaterBeforeLoad(void)
{
	if (!s_job || plat3dsIsNew()) return;
	settled(1);
	if (s_up) leave();                   /* it was still starting */
	settled(1);
}

/* Start one check, on the library that is up or on one that start_job brings up. False when it could not: no seed, the
 * player opted out, or no worker. */
static int start_check(const char *why)
{
	if (s_job && s_jobOpens) return 1;
	if (s_up && (lib_state() == TUROK_UPD_CHECKING || lib_state() == TUROK_UPD_DOWNLOADING ||
	             lib_state() == TUROK_UPD_INSTALLING || lib_state() == TUROK_UPD_READY))
		return 1;
	settled(1);
	if (!seed_config()) {
		updater_host_log("updater: could not seed " TUROK_UPD_CFG "\n");
		s_state = TUROK_UPD_FAILED;
		return 0;
	}
	s_enabled = read_checked();
	if (!s_enabled) return 0;
#if TUROK_DEV
	plat3dsHeapProbe("updater-before");
	turokLog("updater: check starts (%s; archive.org item turok3ds-port, this build %s)", why, s_local);
#else
	(void)why;
#endif
	s_bootCheckDone = 1;
	s_installAsked = 0;
	s_percent = -1;
	s_state = TUROK_UPD_CHECKING;
	if (s_up) {
		updater_start_check();
		if (lib_state() == TUROK_UPD_CHECKING) return 1;
	} else if (start_job(1)) return 1;
	inert();
	return 0;
}

extern "C" void turokUpdaterFrame(int frontEnd, int place)
{
	s_front = frontEnd;
	s_place = place;
	const int down = settled(0);
	if (!frontEnd) {
		s_titleFrames = 0;
		if (s_up) leave();
		return;
	}
	if (s_titleFrames < TUROK_UPD_TITLE_SETTLE) s_titleFrames++;
	if (!s_up && down && s_titleFrames >= TUROK_UPD_TITLE_SETTLE) {
		if (s_want) {   /* taken while the library was down: find the build again, then install it */
			if (!start_check("Y")) { s_want = 0; s_wantFailed = 1; }
		} else if (!s_bootCheckDone) {
			s_bootCheckDone = 1;
			start_check("boot");
		}
	}
	if (!s_up) return;

	const int st = lib_state();
	if (st == TUROK_UPD_AVAILABLE) {
		if (st != s_state) {
			UpdaterResult r;
			memset(&r, 0, sizeof r);
			updater_get_result(&r);
			snprintf(s_remote, sizeof s_remote, "%s", r.version);
			s_offer = 1;
		}
		if (s_want) turokUpdaterInstall();
	}
	if (st == TUROK_UPD_INSTALLING && st != s_state) s_percent = 0;   /* its count starts over, and lags the state */
	if (st == TUROK_UPD_DOWNLOADING || (st == TUROK_UPD_INSTALLING && st == s_state)) {
		u64 done = 0, total = 0;
		updater_get_progress(&done, &total);
		if (total == 0) s_percent = -1;
		else if (done >= total) { if (st == TUROK_UPD_DOWNLOADING || s_percent > 0) s_percent = 99; }   /* 100 only means "installed" */
		else {
			/* No done * 100 / total: a 64-bit divide is a runtime helper on the ARM11 (R11). A CIA is far under
			 * 4 GiB, so both fit 32 bits and the ratio is one hardware float divide. */
			/* @vfp-exempt R2 — the download percent: one float->int per frame, only on the title screen while a download runs (a level returns at the top of this function); the integer ratio would be a runtime divide (R11). measured n/a. Verified 2026-12-18. */
			int p = (int)(100.0f * ((float)(u32)done / (float)(u32)total));
			s_percent = p > 99 ? 99 : p;
		}
	}
	if (st != s_state) {
#if TUROK_DEV
		UpdaterResult r;
		memset(&r, 0, sizeof r);
		updater_get_result(&r);
		turokLog("updater: state %d -> %d (remote %s, error %d %s; worker fpscr %08lx->%08lx)", s_state, st,
		            r.version[0] ? r.version : "-", (int)r.error, r.error_text[0] ? r.error_text : "-",
		            (unsigned long)s_workerFpscrIn, (unsigned long)s_workerFpscr);
#endif
		s_state = st;
	}
	/* Settled with nothing to install: the memory goes back now, not at the next level load. */
	if (terminal(st)) {
		if (st == TUROK_UPD_UPTODATE) s_offer = 0;
		if (s_want && st == TUROK_UPD_FAILED) s_wantFailed = 1;
		s_want = 0;
		release("the check settled");
	}
}

extern "C" int turokUpdaterState(void) { return s_state; }

extern "C" int turokUpdaterEnabled(void)
{
	if (s_enabled < 0) s_enabled = seed_config() ? read_checked() : 0;
	return s_enabled;
}

extern "C" void turokUpdaterSetEnabled(int on)
{
	on = on ? 1 : 0;
	settled(1);
	if (!seed_config()) return;
	if (s_up) {
		updater_set_enabled(on);   /* the library holds the cfg in memory and rewrites it: let it */
		if (!on && !turokUpdaterBusy()) release("the player turned updates off");
	} else {
		write_checked(on);
	}
	s_enabled = on;
	if (!on) s_offer = 0;
	if (!on && !s_up) s_state = TUROK_UPD_OFF;
}

extern "C" void turokUpdaterCheckNow(void)
{
	if (turokUpdaterBusy()) return;
	start_check("menu");
}

extern "C" void turokUpdaterInstall(void)
{
	/* Ask the live status, not the cached one: a request the worker refuses would leave the screen locked. */
	if (s_up && !s_installAsked && lib_state() == TUROK_UPD_AVAILABLE) {
		s_installAsked = 1;
		s_percent = -1;
		updater_start_install();
#if TUROK_DEV
		turokLog("updater: install taken (%s over %s)", s_remote, s_local);
#endif
	}
}

extern "C" void turokUpdaterCancel(void)
{
	/* Only a running download. A queued request would be lost (the worker clears cancel when it picks one up),
	 * and once AM is writing the title, stopping it mid-write is what must not happen (the library cancels
	 * through AM_CancelCIAInstall between chunks if it ever has to, never leaving a pending title). */
	if (s_up && lib_state() == TUROK_UPD_DOWNLOADING) updater_cancel();
}

extern "C" int turokUpdaterRelaunch(void)
{
	if (s_state != TUROK_UPD_READY) return 0;
	/* Sets APT's chainloader to this title; the game then quits NORMALLY and the new build starts (3dsDL/FBI's
	 * exit, hardware-verified on ../t2k and ../mdk-sdl). The quit path joins the worker first. */
	updater_relaunch();
	g_turok_quit_requested = 1;
	return 1;
}

extern "C" int turokUpdaterBusy(void)
{
	if (!s_up) return s_state == TUROK_UPD_READY;
	const int st = lib_state();
	if (st == TUROK_UPD_DOWNLOADING || st == TUROK_UPD_INSTALLING || st == TUROK_UPD_READY) return 1;
	return s_installAsked && st == TUROK_UPD_AVAILABLE;   /* taken, not yet picked up */
}

extern "C" int turokUpdaterWanted(void) { return s_want; }

extern "C" unsigned turokUpdaterKeys(unsigned down)
{
	if (s_want) {
		const int st = s_up ? lib_state() : TUROK_UPD_OFF;
		if (down & KEY_B) {
			if (st == TUROK_UPD_DOWNLOADING) turokUpdaterCancel();
			else if (st == TUROK_UPD_OFF || st == TUROK_UPD_CHECKING) s_want = 0;   /* back to the invitation */
		}
		if ((down & KEY_A) && s_state == TUROK_UPD_READY) turokUpdaterRelaunch();
		return s_front ? ~0u : (unsigned)KEY_Y;   /* on the title the menus get nothing: no level starts under it */
	}
	if (!s_offer || !s_place || turokUpdaterBusy()) return 0;
	if (down & KEY_Y) { s_want = 1; s_wantFailed = 0; }
	return KEY_Y;
}

extern "C" int turokUpdaterLine(char *out, int size)
{
	if (s_want) {
		if (!s_front)
			snprintf(out, size, "%s", turokText("the update starts on the title screen", 0));
		else if (s_state == TUROK_UPD_READY)
			snprintf(out, size, "%s", turokText("update installed - press A to restart", 0));
		else if (s_state == TUROK_UPD_INSTALLING)
			snprintf(out, size, turokText("installing %d%% - do not turn off the power", 0), s_percent < 0 ? 0 : s_percent);
		else if (s_state == TUROK_UPD_DOWNLOADING)
			snprintf(out, size, turokText("downloading update %d%% - B cancels", 0), s_percent < 0 ? 0 : s_percent);
		else
			snprintf(out, size, "%s", turokText("connecting - B cancels", 0));
		return TUROK_UPD_LINE_STILL;
	}
	if (!s_place || turokUpdaterBusy()) return TUROK_UPD_LINE_NONE;
	if (!s_offer) {   /* the check is never silent, or a dead network looks like a missing feature */
		if (s_place != TUROK_UPD_AT_TITLE) return TUROK_UPD_LINE_NONE;
		if (s_state == TUROK_UPD_CHECKING) snprintf(out, size, "%s", turokText("checking for updates...", 0));
		else if (s_state == TUROK_UPD_FAILED) snprintf(out, size, "%s", turokText("could not check for updates", 0));
		else return TUROK_UPD_LINE_NONE;
		return TUROK_UPD_LINE_STILL;
	}
	if (s_wantFailed) snprintf(out, size, "%s", turokText("update failed - press Y to try again", 0));
	else snprintf(out, size, turokText("update %s available - press Y to update", 0), s_remote);
	return TUROK_UPD_LINE_SCROLLS;
}

/* 1/64 pixel per ~0.98 ms tick (a shift of the system tick, no divide): 62 px/s. */
extern "C" int turokUpdaterLineX(int width)
{
	static u32 s_last;
	static int s_pos;
	const u32 t = (u32)(svcGetSystemTick() >> 18);
	const u32 dt = t - s_last;
	s_last = t;
	if (dt > 1000) s_pos = 0;      /* it was not on screen: a new pass from the right edge */
	else s_pos += (int)dt * 4;
	if ((s_pos >> 6) >= 400 + width) s_pos = 0;
	return 360 - (s_pos >> 6);
}

extern "C" int turokUpdaterPercent(void) { return s_percent; }
extern "C" const char *turokUpdaterLocalVersion(void) { return s_local; }
extern "C" const char *turokUpdaterRemoteVersion(void) { return s_remote; }

extern "C" void turokUpdaterShutdown(void)
{
	settled(1);
	if (!s_up) return;
	const int was = lib_state();
	if (was != TUROK_UPD_READY) updater_cancel();
	updater_shutdown();
	s_up = 0;
	s_installAsked = 0;
	if (was != TUROK_UPD_READY) s_state = TUROK_UPD_OFF;
}
