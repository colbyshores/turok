/* test_host.cpp -- the 3DS self-updater end to end on the host: Turok's seam (port/src/updater_3ds_host.cpp) +
 * the pinned library (third_party/3ds-updater/src/updater_3ds.cpp) + the host's real libcurl, against a local
 * HTTPS stand-in for archive.org (server.py), with libctru mocked (mock_3ds.cpp). Driven by
 * tools/test_updater_host.sh; the working directory is a scratch SD ("sdmc:/3ds/turok" under it).
 *
 *   test_host <good port> <untrusted port> <state dir> <payload.cia>
 *
 * Each scenario is a failure the updater must survive without stalling or bricking the game, or a success it
 * must complete; each one also checks that the updater gave its memory back (socInit/socExit and the worker's
 * create/join balance) when it was done. */
#include <3ds.h>
#include "turok_updater.h"
#include "mock_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int g_turok_quit_requested = 0;   /* the engine's quit flag (port/src/input.c), set by turokUpdaterRelaunch */

static int failures = 0;
static int g_port, g_evil;
static const char *g_state;
static long g_payload;
static int g_conns = 4;   /* TUROK_TEST_CONNECTIONS=1/2/4: which download path the scenarios exercise */

#define CHECK(cond, ...) \
	do { if (cond) { printf("  ok   "); printf(__VA_ARGS__); printf("\n"); } \
	     else { printf("  FAIL "); printf(__VA_ARGS__); printf(" (%s:%d)\n", __FILE__, __LINE__); failures++; } } while (0)

static double now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }
static long file_size(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }

static void set_mode(const char *json)
{
	char p[512];
	snprintf(p, sizeof p, "%s/mode.json", g_state);
	FILE *f = fopen(p, "w");
	fputs(json, f);
	fclose(f);
}
static int requests_for(const char *needle)
{
	char p[512], line[512];
	snprintf(p, sizeof p, "%s/requests.log", g_state);
	FILE *f = fopen(p, "r");
	int n = 0;
	if (!f) return 0;
	while (fgets(line, sizeof line, f)) if (strstr(line, needle)) n++;
	fclose(f);
	return n;
}
static char g_line[64];
extern "C" char *turokText(const char *text, int) { return const_cast<char *>(text); }     /* English (turok_language.c) */
static int line_has(const char *what) { g_line[0] = 0; turokUpdaterLine(g_line, sizeof g_line); return strstr(g_line, what) != nullptr; }

static void clear_requests(void)
{
	char p[512];
	snprintf(p, sizeof p, "%s/requests.log", g_state);
	unlink(p);
}

/* updater.cfg pointing the endpoints at a local server (the library's runtime override) */
static void write_cfg(int checked, int port)
{
	FILE *f = fopen("sdmc:/3ds/turok/updater.cfg", "w");
	fprintf(f, "checked=%d\ntimeout_sec=10\n", checked);
	fprintf(f, "connections=%d\n", g_conns);
	fprintf(f, "archive_url=https://127.0.0.1:%d/metadata/turok3ds-port\n", port);
	fprintf(f, "archive_download_url=https://127.0.0.1:%d/download/turok3ds-port/turok.cia\n", port);
	fprintf(f, "github_url=https://127.0.0.1:%d/repos/colbyshores/turok/releases/latest\n", port);
	fprintf(f, "installed_size=0\ninstalled_mtime=0\n");
	fclose(f);
}
static unsigned long long cfg_value(const char *key)
{
	FILE *f = fopen("sdmc:/3ds/turok/updater.cfg", "r");
	char line[600];
	unsigned long long v = 0;
	size_t n = strlen(key);
	if (!f) return 0;
	while (fgets(line, sizeof line, f))
		if (strncmp(line, key, n) == 0 && line[n] == '=') v = strtoull(line + n + 1, nullptr, 10);
	fclose(f);
	return v;
}

/* pump the per-frame hook (10 ms frames) until the state is `want` or `secs` pass */
static int wait_state(int want, double secs, int frontEnd = 1)
{
	double t0 = now();
	while (now() - t0 < secs) {
		turokUpdaterFrame(frontEnd, frontEnd);
		if (turokUpdaterState() == want) return 1;
		sleep_ms(10);
	}
	return 0;
}
static int wait_until(int (*pred)(void), double secs)
{
	double t0 = now();
	while (now() - t0 < secs) {
		turokUpdaterFrame(1, 1);
		if (pred()) return 1;
		sleep_ms(10);
	}
	return 0;
}
static int downloading_some(void) { return turokUpdaterState() == TUROK_UPD_DOWNLOADING && turokUpdaterPercent() >= 1; }
static int installing(void) { return turokUpdaterState() == TUROK_UPD_INSTALLING && g_mock.write_calls >= 1; }

static void released(const char *when)
{
	CHECK(g_mock.soc_init == g_mock.soc_exit, "%s: socket buffer released (socInit %d / socExit %d)", when,
	      g_mock.soc_init, g_mock.soc_exit);
	CHECK(g_mock.threads_created == g_mock.threads_joined, "%s: worker joined (%d created / %d joined)", when,
	      g_mock.threads_created, g_mock.threads_joined);
	CHECK(file_size("sdmc:/3ds/turok/update_tmp.cia") < 0, "%s: no temp CIA left on the card", when);
	CHECK(file_size(MOCK_PENDING) < 0, "%s: no pending AM install left", when);
}

/* bring the check to UpdateAvailable from the menu */
static int offer(void)
{
	turokUpdaterCheckNow();
	return wait_state(TUROK_UPD_AVAILABLE, 15);
}

int main(int argc, char **argv)
{
	if (argc != 5) { fprintf(stderr, "usage: test_host <port> <untrusted port> <state dir> <payload>\n"); return 2; }
	g_port = atoi(argv[1]);
	g_evil = atoi(argv[2]);
	g_state = argv[3];
	g_payload = file_size(argv[4]);
	if (const char *e = getenv("TUROK_TEST_CONNECTIONS")) { int v = atoi(e); if (v >= 1 && v <= 4) g_conns = v; }
	printf("connections=%d\n", g_conns);
	mkdir("sdmc:", 0777);
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/turok", 0777);

	printf("S1 boot check, archive.org says 2.1.0 (this build): up to date, silent, memory back\n");
	set_mode("{\"version\":\"2.1.0\"}");
	write_cfg(1, g_port);
	for (int i = 0; i < 29; i++) turokUpdaterFrame(1, 1);
	CHECK(g_mock.soc_init == 0, "nothing before the title has been up a second");
	turokUpdaterFrame(1, 1);
	CHECK(turokUpdaterState() == TUROK_UPD_CHECKING, "the boot check starts on the title screen");
	CHECK(line_has("checking for updates"), "\"%s\"", g_line);
	for (int i = 0; i < 300 && !g_mock.soc_init; i++) { turokUpdaterFrame(1, 1); sleep_ms(10); }   /* it starts on a thread of its own */
	CHECK(g_mock.soc_buffer_size == 4u * 1024u * 1024u && g_mock.soc_buffer_aligned,
	      "socInit got the 4 MiB, 0x1000-aligned buffer (%u)", g_mock.soc_buffer_size);
	CHECK(wait_state(TUROK_UPD_UPTODATE, 15), "settles up to date");
	CHECK(turokUpdaterLine(g_line, sizeof g_line) == TUROK_UPD_LINE_NONE, "no update line");
	CHECK(requests_for("turok.cia") == 0, "nothing downloaded");
	released("S1");

	printf("S1b the sockets take a second to start: no frame waits, not even when the player leaves meanwhile\n");
	g_mock.soc_init_delay_ms = 1000;
	for (int leaves = 0; leaves < 2; leaves++) {
		double worst = 0;
		turokUpdaterCheckNow();
		for (int i = 0; i < 150; i++) {
			double t0 = now();
			turokUpdaterFrame(!(leaves && i >= 20), 0);
			double dt = now() - t0;
			if (dt > worst) worst = dt;
			sleep_ms(10);
		}
		CHECK(worst < 0.05, "%s: the longest frame is %.3f s", leaves ? "left during the start" : "stayed", worst);
		if (!leaves) CHECK(wait_state(TUROK_UPD_UPTODATE, 15), "the check went through");
		else for (int i = 0; i < 300 && g_mock.soc_init != g_mock.soc_exit; i++) { turokUpdaterFrame(0, 0); sleep_ms(10); }
		released(leaves ? "S1b left" : "S1b stayed");
	}
	turokUpdaterCheckNow();
	turokUpdaterFrame(0, 0);
	turokUpdaterBeforeLoad();
	released("S1b an Old 3DS loads a level during the start");
	g_mock.soc_init_delay_ms = 0;

	printf("S2 no network (connection refused on both sources): fails quietly\n");
	write_cfg(1, 1);
	turokUpdaterCheckNow();
	CHECK(wait_state(TUROK_UPD_FAILED, 15), "settles failed");
	CHECK(line_has("could not check"), "\"%s\"", g_line);
	released("S2");

	printf("S3 a certificate the bundle does not trust (TLS failure): fails quietly, verification stays on\n");
	write_cfg(1, g_evil);
	clear_requests();
	turokUpdaterCheckNow();
	CHECK(wait_state(TUROK_UPD_FAILED, 15), "settles failed");
	CHECK(requests_for("/metadata/") == 0, "no request completed against the untrusted server");
	released("S3");

	printf("S4 the player leaves the title while the check waits on a slow server\n");
	write_cfg(1, g_port);
	set_mode("{\"version\":\"2.1.0\",\"meta_delay\":8}");
	turokUpdaterCheckNow();
	CHECK(turokUpdaterState() == TUROK_UPD_CHECKING, "checking");
	sleep_ms(300);
	{
		double t0 = now();
		turokUpdaterFrame(0, 0);   /* the title fades out toward a level */
		double dt = now() - t0;
		CHECK(dt < 0.02, "the title's frame does not wait for the network (%.3f s)", dt);
		CHECK(turokUpdaterState() == TUROK_UPD_OFF, "state off at once");
		t0 = now();
		turokUpdaterBeforeLoad();  /* the mock is an Old 3DS: the memory is back before the level loads */
		dt = now() - t0;
		CHECK(dt < 3.0, "released in %.2f s (cancel lands through curl's progress callback)", dt);
	}
	released("S4");
	turokUpdaterCheckNow();
	sleep_ms(300);
	{	/* a New 3DS keeps the memory a moment longer and loads right away; back on the title, the next check waits its turn */
		g_mock.new3ds = true;
		double t0 = now();
		turokUpdaterFrame(0, 0);
		turokUpdaterBeforeLoad();
		double dt = now() - t0;
		CHECK(dt < 0.02, "New 3DS: neither the fade nor the load waits (%.3f s)", dt);
		set_mode("{\"version\":\"2.1.0\"}");
		for (int i = 0; i < 40; i++) turokUpdaterFrame(1, 1);
		CHECK(wait_state(TUROK_UPD_UPTODATE, 15), "back on the title it checks again");
		g_mock.new3ds = false;
	}
	released("S4 New 3DS");

	printf("S5 newer build, but the card is full: refused before any download\n");
	set_mode("{\"version\":\"2.2.0\"}");
	clear_requests();
	CHECK(offer(), "2.2.0 offered");
	CHECK(turokUpdaterLine(g_line, sizeof g_line) == TUROK_UPD_LINE_SCROLLS && strstr(g_line, "2.2.0") && strstr(g_line, "press Y"),
	      "the update line scrolls: \"%s\"", g_line);
	CHECK(strcmp(turokUpdaterRemoteVersion(), "2.2.0") == 0, "remote version 2.2.0");
	g_mock.sd_free_bytes = 10ll * 1024 * 1024;
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_FAILED, 10), "install fails (no space)");
	CHECK(requests_for("turok.cia") == 0, "no download started");
	g_mock.sd_free_bytes = -1;
	released("S5");

	printf("S6 the download ends early (short read)\n");
	set_mode("{\"version\":\"2.2.0\",\"dl\":\"short\"}");
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_FAILED, 20), "install fails");
	CHECK(g_mock.start_install == 0, "AM never started on a partial file");
	released("S6");

	printf("S7 the player cancels a download (B)\n");
	set_mode("{\"version\":\"2.2.0\",\"dl\":\"slow\"}");
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_until(downloading_some, 15), "downloading (%d%%)", turokUpdaterPercent());
	CHECK(turokUpdaterBusy(), "busy: the UPDATES screen holds the player");
	{
		double t0 = now();
		turokUpdaterCancel();
		int ok = wait_state(TUROK_UPD_CANCELLED, 5);
		CHECK(ok, "cancelled in %.2f s", now() - t0);
	}
	CHECK(g_mock.start_install == 0, "AM never started");
	released("S7");

	printf("S8 the game quits (HOME close / power) in the middle of a download\n");
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_until(downloading_some, 15), "downloading");
	{
		double t0 = now();
		turokUpdaterShutdown();
		CHECK(now() - t0 < 3.0, "the quit path joined the worker in %.2f s", now() - t0);
	}
	CHECK(g_mock.start_install == 0, "AM never started");
	released("S8");

	printf("S9 AM refuses a write in the middle of the install\n");
	set_mode("{\"version\":\"2.2.0\"}");
	g_mock.am_write_fail_at = 600000;
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_FAILED, 20), "install fails");
	CHECK(g_mock.cancel_install == 1 && g_mock.finish_install == 0, "AM_CancelCIAInstall, never Finish (%d/%d)",
	      g_mock.cancel_install, g_mock.finish_install);
	CHECK(file_size(MOCK_INSTALLED) < 0, "the installed title is untouched");
	g_mock.am_write_fail_at = -1;
	released("S9");

	printf("S10 the game quits while AM is writing the title (the power-loss analogue the code can act on)\n");
	g_mock.am_write_delay_ms = 300;
	g_mock.cancel_install = 0;
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_until(installing, 20), "installing");
	{
		double t0 = now();
		turokUpdaterShutdown();
		CHECK(now() - t0 < 3.0, "joined in %.2f s", now() - t0);
	}
	CHECK(g_mock.cancel_install == 1 && g_mock.finish_install == 0, "the install was cancelled, not committed");
	CHECK(file_size(MOCK_INSTALLED) < 0, "the installed title is untouched");
	g_mock.am_write_delay_ms = 0;
	released("S10");

	printf("S11 AM says this build is already installed: up to date, recorded, not offered again\n");
	g_mock.am_already_exists = 1;
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_UPTODATE, 20), "reported up to date, not failed");
	CHECK((long)cfg_value("installed_size") == g_payload, "the hosted artifact is recorded (installed_size %llu)",
	      cfg_value("installed_size"));
	g_mock.am_already_exists = 0;
	turokUpdaterCheckNow();
	CHECK(wait_state(TUROK_UPD_UPTODATE, 15), "the next check does not offer it again (no loop into AM's refusal)");
	released("S11");

	printf("S12 the player turns updates off: no network at all, even from the menu\n");
	turokUpdaterSetEnabled(0);
	CHECK(cfg_value("checked") == 0 && !turokUpdaterEnabled(), "updater.cfg checked=0");
	{
		int before = g_mock.soc_init;
		turokUpdaterCheckNow();
		for (int i = 0; i < 20; i++) turokUpdaterFrame(1, 1);
		CHECK(g_mock.soc_init == before, "no socInit");
	}
	turokUpdaterSetEnabled(1);
	CHECK(cfg_value("checked") == 1 && turokUpdaterEnabled(), "back on");
	CHECK(cfg_value("installed_size") == (unsigned long long)g_payload, "the switch kept the other keys");

	printf("S13 the offer outlives the title: Y in a demo ends it, the title finds the build again and installs it\n");
	set_mode("{\"version\":\"2.3.0\",\"mtime\":1797900000,\"dl\":\"slow\"}");
	CHECK(offer(), "offered");
	turokUpdaterFrame(0, TUROK_UPD_AT_NONE);                     /* the title fades into the demo */
	released("S13 demo");
	CHECK(!line_has("update"), "no line while the level loads");
	CHECK(turokUpdaterKeys(KEY_Y) == 0 && !turokUpdaterWanted(), "Y is the game's own there");
	turokUpdaterFrame(0, TUROK_UPD_AT_DEMO);
	CHECK(line_has("update 2.3.0 available - press Y"), "the demo shows \"%s\"", g_line);
	CHECK(turokUpdaterKeys(KEY_A | KEY_START) == KEY_Y && !turokUpdaterWanted(), "only Y is taken from the pad");
	CHECK(turokUpdaterKeys(KEY_Y) == KEY_Y && turokUpdaterWanted(), "Y takes it: the demo ends");
	turokUpdaterFrame(0, TUROK_UPD_AT_NONE);
	CHECK(line_has("starts on the title screen"), "\"%s\"", g_line);
	CHECK(wait_until(downloading_some, 20), "the title downloads it by itself");
	CHECK(line_has("downloading update") && strchr(g_line, '%'), "\"%s\"", g_line);
	CHECK(turokUpdaterKeys(KEY_START) == ~0u, "the title menu gets no keys meanwhile");
	turokUpdaterKeys(KEY_B);
	CHECK(wait_state(TUROK_UPD_CANCELLED, 5) && !turokUpdaterWanted(), "B cancels");
	CHECK(line_has("press Y to update"), "and the invitation is back: \"%s\"", g_line);
	released("S13");

	printf("S14 Y on the title, no network this time: says so, and Y tries again\n");
	write_cfg(1, 1);
	turokUpdaterKeys(KEY_Y);
	CHECK(line_has("connecting"), "\"%s\"", g_line);
	CHECK(wait_state(TUROK_UPD_CHECKING, 5) && wait_state(TUROK_UPD_FAILED, 20), "fails");
	CHECK(line_has("update failed - press Y"), "\"%s\"", g_line);
	released("S14 failed");
	write_cfg(1, g_port);

	printf("S15 newer build published (new bytes): Y downloads and installs it with a running percentage, A restarts\n");
	set_mode("{\"version\":\"2.2.0\",\"mtime\":1797800000}");
	CHECK(offer(), "offered");
	g_mock.am_write_delay_ms = 60;
	clear_requests();
	turokUpdaterKeys(KEY_Y);
	{
		int last = -1, top = 0, back = 0;
		double t0 = now();
		while (now() - t0 < 40 && turokUpdaterState() != TUROK_UPD_READY) {
			turokUpdaterFrame(1, 1);
			if (turokUpdaterState() == TUROK_UPD_INSTALLING) {
				const int p = turokUpdaterPercent();
				if (last < 0) CHECK(p <= 50, "the install count starts over (%d)", p);
				if (p < last) back = 1;
				last = p; if (p > top) top = p;
			}
			sleep_ms(5);
		}
		CHECK(turokUpdaterState() == TUROK_UPD_READY, "installed");
		CHECK(top > 50 && !back, "the install counted up to %d%%", top);
	}
	g_mock.am_write_delay_ms = 0;
	if (g_conns >= 2) {
		CHECK(requests_for("range=bytes=") >= 2, "the download used %d range requests", requests_for("range=bytes="));
		CHECK(g_mock.temp_write_calls >= 2, "the SD writer placed %d buffers", g_mock.temp_write_calls);
	} else {
		CHECK(requests_for("range=bytes=") == 0, "single stream sent no Range");
	}
	CHECK(g_mock.finish_install >= 1, "AM_FinishCiaInstall committed it");
	CHECK(file_size(MOCK_INSTALLED) == g_payload, "the installed title is the served CIA (%ld bytes)", g_payload);
	{
		char cmd[1024];
		snprintf(cmd, sizeof cmd, "cmp -s '%s' '%s'", argv[4], MOCK_INSTALLED);
		CHECK(system(cmd) == 0, "byte for byte");
	}
	CHECK(cfg_value("installed_mtime") == 1797800000ull, "the install is recorded as the new baseline");
	CHECK(turokUpdaterBusy(), "busy until the restart");
	CHECK(line_has("press A to restart"), "\"%s\"", g_line);
	turokUpdaterKeys(KEY_A);
	CHECK(g_mock.chainloader == 1 && g_turok_quit_requested == 1,
	      "restart: chainloader set to this title and the game asked to quit");
	turokUpdaterShutdown();
	released("S15");

	printf("S16 a server that ignores Range: the attempt falls back to the single stream and installs byte-for-byte\n");
	set_mode("{\"version\":\"2.4.0\",\"mtime\":1798000000,\"dl\":\"no_range\"}");
	clear_requests();
	CHECK(offer(), "offered");
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_READY, 40), "installed through the fallback");
	if (g_conns >= 2)
		CHECK(requests_for("range=bytes=") >= 1, "the range attempt was made (%d range requests)", requests_for("range=bytes="));
	CHECK(file_size(MOCK_INSTALLED) == g_payload, "the installed title is the served CIA (%ld bytes)", file_size(MOCK_INSTALLED));
	{
		char cmd[1024];
		snprintf(cmd, sizeof cmd, "cmp -s '%s' '%s'", argv[4], MOCK_INSTALLED);
		CHECK(system(cmd) == 0, "byte for byte");
	}
	turokUpdaterShutdown();
	released("S16");

	printf(failures ? "test_updater_host: FAIL (%d)\n" : "test_updater_host: PASS\n", failures);
	return failures ? 1 : 0;
}
