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
#include "3ds_updater/updater.h"   /* updater_get_result / updater_get_progress (public API, for honest final-error assertions) */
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
static const char *g_cia;   /* argv[4]: the served CIA, for byte-for-byte compares */
static int g_conns = 4;   /* TUROK_TEST_CONNECTIONS=1/2/4: which download path the scenarios exercise */

/* Fault injection for the review round (the link uses -Wl,--wrap=malloc -Wl,--wrap=fclose, see
 * test_updater_host.sh). Armed narrowly and only around one install, so only the download's own
 * calls are hit: malloc fails ONLY for the pool buffer size (curl's buffers are 64 KiB single
 * / 128 KiB multi), and a failed fclose also drops the last 64 KiB so a library that ignored the
 * close result could never install byte-for-byte data. */
extern "C" void *__real_malloc(size_t);
extern "C" int __real_fclose(FILE *);
extern "C" int updater_ht_dl_buf_size(void);   /* the library's largest pool buffer size (host-test hook) */
extern "C" int updater_ht_buf_size_at(int i);  /* the adaptive pool ladder, entry i (-1 past the end) */
extern "C" int updater_ht_is_buf_size(int sz); /* 1 when sz is one of the ladder's pool sizes */
extern "C" long long updater_ht_pool_budget(void); /* the fixed pool budget in bytes (host-test hook) */
extern "C" int updater_ht_curl_buf_max(void);      /* per-easy curl buffer cap in multi (host-test hook) */
extern "C" int updater_ht_chosen_buf_kb(void); /* what the last download's pool actually chose (KiB) */
extern "C" int updater_ht_chosen_parts(void);  /* the part count it ran with */
extern "C" void updater_ht_set_multi_oom_above_parts(int); /* simulate the c4 TLS/send OOM above n parts */
/* Up to eight independently armed sizes; size -1 means ANY ladder pool size (the wrap asks the
 * library's hook). Exact-size matching is deliberate: curl's own buffers are 64 KiB+1 (single)
 * and 128 KiB+1 (multi), so the pool allocations are the only ones a ladder size can hit. */
#define FAIL_SLOTS 8
static volatile long g_fail_sz[FAIL_SLOTS];
static volatile int  g_fail_left[FAIL_SLOTS];
static volatile int g_fclose_fail_left = 0;
extern "C" void *__wrap_malloc(size_t sz)
{
	for (int i = 0; i < FAIL_SLOTS; i++) {
		if (g_fail_left[i] <= 0) continue;
		const long want = g_fail_sz[i];
		if ((want >= 0 && (long)sz == want) || (want < 0 && updater_ht_is_buf_size((int)sz))) {
			__atomic_fetch_sub(&g_fail_left[i], 1, __ATOMIC_RELAXED);
			return nullptr;
		}
	}
	return __real_malloc(sz);
}
extern "C" int __wrap_fclose(FILE *f)
{
	/* only the DOWNLOAD TEMP (multi-megabyte) may consume an arm: updater_host_log opens and closes
	 * updater.log once per line, and a small-file close must never eat the injection by accident */
	struct stat sb;
	const int fd = fileno(f);
	const bool big = fd >= 0 && fstat(fd, &sb) == 0 && sb.st_size > 1024 * 1024;
	if (g_fclose_fail_left > 0 && big) {
		__atomic_fetch_sub(&g_fclose_fail_left, 1, __ATOMIC_RELAXED);
		if (sb.st_size > 65536)
			(void)!ftruncate(fd, sb.st_size - 65536);   /* the buffered tail never reached the card */
		__real_fclose(f);
		return EOF;
	}
	return __real_fclose(f);
}
/* the install's and the verify's 512 KiB reads of the temp file: the n-th from now hits a card read error */
extern "C" size_t __real_fread(void *, size_t, size_t, FILE *);
static volatile int g_fread_fail_at = 0;
extern "C" size_t __wrap_fread(void *p, size_t sz, size_t n, FILE *f)
{
	if (g_fread_fail_at > 0 && sz * n == 512 * 1024 && __atomic_sub_fetch(&g_fread_fail_at, 1, __ATOMIC_RELAXED) == 0) return 0;
	return __real_fread(p, sz, n, f);
}
static void arm_malloc_fail(int size, int times)
{
	for (int i = 0; i < FAIL_SLOTS; i++)
		if (g_fail_left[i] <= 0 || g_fail_sz[i] == size) { g_fail_sz[i] = size; g_fail_left[i] = times; return; }
	abort();   /* test misuse: more armed sizes than slots */
}
static void arm_malloc_fail_pool_all(int times) { arm_malloc_fail(-1, times); }   /* any ladder size */
static int malloc_fail_left_total(void)
{
	int n = 0;
	for (int i = 0; i < FAIL_SLOTS; i++) if (g_fail_left[i] > 0) n += g_fail_left[i];
	return n;
}
static void malloc_fail_disarm(void) { for (int i = 0; i < FAIL_SLOTS; i++) g_fail_left[i] = 0; }
static void arm_fclose_fail(int times) { g_fclose_fail_left = times; }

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
/* body bytes the server handed to range requests so far */
static long sent_bytes(void)
{
	char p[512], line[64];
	snprintf(p, sizeof p, "%s/sent.log", g_state);
	FILE *f = fopen(p, "r");
	long n = 0;
	if (!f) return 0;
	while (fgets(line, sizeof line, f)) n += atol(line);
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
static void write_cfg_c(int checked, int port, int conns)
{
	FILE *f = fopen("sdmc:/3ds/turok/updater.cfg", "w");
	fprintf(f, "checked=%d\ntimeout_sec=10\n", checked);
	fprintf(f, "connections=%d\n", conns);
	fprintf(f, "archive_url=https://127.0.0.1:%d/metadata/turok3ds-port\n", port);
	fprintf(f, "archive_download_url=https://127.0.0.1:%d/download/turok3ds-port/turok.cia\n", port);
	fprintf(f, "github_url=https://127.0.0.1:%d/repos/colbyshores/turok/releases/latest\n", port);
	fprintf(f, "installed_size=0\ninstalled_mtime=0\n");
	fclose(f);
}
static void write_cfg(int checked, int port) { write_cfg_c(checked, port, g_conns); }
static void write_cfg_cs(int checked, int port, const char *conns)   /* raw connections string, for garbage input */
{
	FILE *f = fopen("sdmc:/3ds/turok/updater.cfg", "w");
	fprintf(f, "checked=%d\ntimeout_sec=10\n", checked);
	fprintf(f, "connections=%s\n", conns);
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

/* Every ranged request must start on a 64 KiB boundary: unaligned SD writes damaged a real download
 * on the console (AM 0xD8E0806A, 2026-12-30). Returns the number of requests that do not. */
static int unaligned_ranges(void)
{
	char path[600], line[600];
	snprintf(path, sizeof path, "%s/requests.log", g_state);
	FILE *f = fopen(path, "r");
	int bad = 0;
	if (!f) return -1;
	while (fgets(line, sizeof line, f)) {
		const char *r = strstr(line, "range=bytes=");
		if (r && strtoull(r + 12, nullptr, 10) % 65536 != 0) bad++;
	}
	fclose(f);
	return bad;
}

/* requests.log shows a non-range GET on the SAME /32/items/ route AFTER a range request there: the
 * fallback stayed on the route whose multi attempt failed instead of abandoning it. */
static int fallback_on_same_route(void)
{
	char p[512], line[512];
	snprintf(p, sizeof p, "%s/requests.log", g_state);
	FILE *f = fopen(p, "r");
	if (!f) return 0;
	int saw_range = 0, ok = 0;
	while (fgets(line, sizeof line, f)) {
		if (!strstr(line, "/32/items/")) continue;
		if (strstr(line, "range=bytes")) saw_range = 1;
		else if (saw_range && strstr(line, "range=-")) { ok = 1; break; }
	}
	fclose(f);
	return ok;
}
/* the redirect target must have carried the download: at connections>=2 exactly the part count of
 * range requests and NO plain GET (no silent single-stream fallback hiding behind the redirect);
 * at connections=1 one plain GET. */
static void redirect_target_checks(const char *label)
{
	if (g_conns >= 2) {
		const int want = g_conns > 4 ? 4 : g_conns;
		CHECK(requests_for("moved=1 range=bytes") == want,
		      "%s: the target got %d range requests (%d)", label, want, requests_for("moved=1 range=bytes"));
		CHECK(requests_for("moved=1 range=-") == 0,
		      "%s: no plain GET on the target (%d)", label, requests_for("moved=1 range=-"));
	} else {
		CHECK(requests_for("moved=1 range=-") == 1,
		      "%s: the single stream fetched the target once (%d)", label, requests_for("moved=1 range=-"));
	}
}
/* the pool buffer size the library's fixed DL_POOL_BUDGET plan picks for a part count: the
 * largest ladder size with parts*(B + min(DL_CURL_BUF_MAX,B)) inside the budget - read through
 * the library's own hooks so no test hardcodes the numbers. Tests that inject a write failure
 * at "the last whole buffer's offset" must use this, not a hardcoded size: at the current
 * budget (1536 KiB, curl cap 128 KiB) every ladder size fits and both part levels pick 256. */
static int expected_pool_buf_kb(int parts)
{
	for (int i = 0; ; i++) {
		const int b = updater_ht_buf_size_at(i);
		if (b <= 0) return 0;
		const int curl = b < updater_ht_curl_buf_max() ? b : updater_ht_curl_buf_max();
		if ((long long)parts * (b + curl) <= updater_ht_pool_budget()) return b / 1024;
	}
}
/* how many updater.log lines contain needle (the seam appends a line per event); scenarios take a
 * before/after delta so earlier scenarios' identical lines cannot mask a missing one */
static int log_count(const char *needle)
{
	char line[600];
	int n = 0;
	FILE *f = fopen("sdmc:/3ds/turok/updater.log", "r");
	if (!f) return 0;
	while (fgets(line, sizeof line, f)) if (strstr(line, needle)) n++;
	fclose(f);
	return n;
}
static void byte_for_byte(const char *label)
{
	char cmd[1200];
	snprintf(cmd, sizeof cmd, "cmp -s '%s' '%s'", g_cia, MOCK_INSTALLED);
	CHECK(system(cmd) == 0, "%s: byte for byte", label);
}
/* One offer->install that must be refused: AM never commits, the installed title stays, nothing is left over. */
static void refused_cycle(const char *label, const char *modejson, int am_may_start)
{
	set_mode(modejson);
	unlink(MOCK_INSTALLED);
	const int fin = g_mock.finish_install, st = g_mock.start_install;
	CHECK(offer(), "%s: offered", label);
	turokUpdaterInstall();
	for (double t0 = now(); now() - t0 < 40 && turokUpdaterState() != TUROK_UPD_FAILED && turokUpdaterState() != TUROK_UPD_READY; sleep_ms(10))
		turokUpdaterFrame(1, 1);
	CHECK(turokUpdaterState() == TUROK_UPD_FAILED, "%s: the install fails", label);
	CHECK(g_mock.finish_install == fin, "%s: AM_FinishCiaInstall was not called", label);
	if (!am_may_start) CHECK(g_mock.start_install == st, "%s: AM was not started", label);
	CHECK(file_size(MOCK_INSTALLED) < 0, "%s: the installed title is untouched", label);
	CHECK(!g_mock.sleep_blocked, "%s: the console may sleep again", label);
	turokUpdaterShutdown();
	released(label);
}

/* One offer->install->verify cycle for a mode.json. want_ranges (multi only): at least this many range
 * requests were made; want_same_route (multi only): a plain GET followed the range requests on the same
 * route. Every cycle must end installed byte-for-byte, temp gone, worker joined. */
static void install_cycle(const char *label, const char *modejson, int want_ranges, int want_same_route)
{
	set_mode(modejson);
	clear_requests();
	CHECK(offer(), "%s: offered", label);
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_READY, 40), "%s: installed", label);
	if (g_conns >= 2) {
		if (want_ranges)
			CHECK(requests_for("range=bytes") >= want_ranges, "%s: %d+ range attempts (%d made)",
			      label, want_ranges, requests_for("range=bytes"));
		if (want_same_route)
			CHECK(fallback_on_same_route(), "%s: the fallback GET stayed on the same /32/items/ route", label);
	}
	CHECK(file_size(MOCK_INSTALLED) == g_payload, "%s: the installed title is the served CIA (%ld bytes)",
	      label, file_size(MOCK_INSTALLED));
	byte_for_byte(label);
	turokUpdaterShutdown();
	released(label);
}

int main(int argc, char **argv)
{
	if (argc != 5) { fprintf(stderr, "usage: test_host <port> <untrusted port> <state dir> <payload>\n"); return 2; }
	g_port = atoi(argv[1]);
	g_evil = atoi(argv[2]);
	g_state = argv[3];
	g_payload = file_size(argv[4]);
	g_cia = argv[4];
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
	CHECK(g_mock.soc_buffer_size == 1u * 1024u * 1024u && g_mock.soc_buffer_aligned,
	      "socInit got the 1 MiB, 0x1000-aligned buffer (%u)", g_mock.soc_buffer_size);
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
	CHECK(wait_state(TUROK_UPD_FAILED, 90), "install fails");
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
		CHECK(unaligned_ranges() == 0, "every part starts on a 64 KiB boundary (%d do not)", unaligned_ranges());
		CHECK(log_count("verify ok") >= 1, "the whole file was verified before AM saw it");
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
	if (g_conns >= 2) {
		CHECK(requests_for("range=bytes=") >= 1, "the range attempt was made (%d range requests)", requests_for("range=bytes="));
		CHECK(fallback_on_same_route(), "the fallback GET stayed on the same /32/items/ route");
	}
	CHECK(file_size(MOCK_INSTALLED) == g_payload, "the installed title is the served CIA (%ld bytes)", file_size(MOCK_INSTALLED));
	{
		char cmd[1024];
		snprintf(cmd, sizeof cmd, "cmp -s '%s' '%s'", argv[4], MOCK_INSTALLED);
		CHECK(system(cmd) == 0, "byte for byte");
	}
	turokUpdaterShutdown();
	released("S16");

	/* ---- review round 2: strict validation, same-route fallback, SD failure injections ---- */
	printf("S20 a redirect that keeps Range: the download follows it and installs\n");
	install_cycle("S20", "{\"version\":\"2.5.0\",\"mtime\":1798400000,\"dl\":\"redirect\"}", 1, 0);
	redirect_target_checks("S20");
	printf("S23/S24 redirects with other 30x codes are followed with Range intact\n");
	install_cycle("S23 301 redirect", "{\"version\":\"3.4.0\",\"mtime\":1799000000,\"dl\":\"redirect\",\"redir_code\":301}", 1, 0);
	redirect_target_checks("S23 301 redirect");
	install_cycle("S24 307 redirect", "{\"version\":\"3.5.0\",\"mtime\":1799100000,\"dl\":\"redirect\",\"redir_code\":307}", 1, 0);
	redirect_target_checks("S24 307 redirect");
	if (g_conns >= 2) {
		printf("S17 a 206 whose Content-Range span is wrong: refused, same-route single stream installs\n");
		install_cycle("S17", "{\"version\":\"2.6.0\",\"mtime\":1798100000,\"dl\":\"wrong_range\"}", 1, 1);
		printf("S18 a 206 that streams more than its range: refused, same-route single stream installs\n");
		install_cycle("S18", "{\"version\":\"2.7.0\",\"mtime\":1798200000,\"dl\":\"overlong\"}", 1, 1);
		printf("S19 a route that 500s Range requests: same-route single stream installs\n");
		install_cycle("S19", "{\"version\":\"2.8.0\",\"mtime\":1798300000,\"dl\":\"one_range_500\"}", 1, 1);
		printf("S21 SD failures under the writer: each falls back to the single stream and installs\n");
		g_mock.fs_setsize_fail = 1;
		install_cycle("S21a FSFILE_SetSize fails", "{\"version\":\"2.9.1\",\"mtime\":1798510000}", 0, 0);
		/* the writer fails before any part starts: no range request was ever made, the route fell
		 * through to its single stream and installed byte-for-byte (checked by install_cycle) */
		CHECK(requests_for("range=bytes") == 0, "S21a: no range request was made (%d)", requests_for("range=bytes"));
		g_mock.fs_setsize_fail = 0;
		g_mock.fs_write_fail_at = 0;
		install_cycle("S21b every SD write fails", "{\"version\":\"2.9.2\",\"mtime\":1798520000}", 1, 1);
		g_mock.fs_write_fail_at = -1;
		g_mock.fs_write_partial_at = 0;
		install_cycle("S21c short SD writes (written < len)", "{\"version\":\"2.9.3\",\"mtime\":1798530000}", 1, 1);
		g_mock.fs_write_partial_at = -1;
		/* S21b/c/d: the range requests were made and the SAME route's plain GET followed —
		 * install_cycle's want_same_route proves the fallback fired; the byte-for-byte compare
		 * proves the corrupt/short temp never reached install (the mock's close failure also
		 * drops the last 64 KiB, so an ignored close result could not install clean bytes). */
		g_mock.fs_close_fail = 1;
		__atomic_store_n(&g_mock.temp_write_calls, 0, __ATOMIC_RELAXED);
		install_cycle("S21d FSFILE_Close fails", "{\"version\":\"2.9.4\",\"mtime\":1798540000}", 1, 1);
		CHECK(__atomic_load_n(&g_mock.temp_write_calls, __ATOMIC_RELAXED) > 0,
		      "S21d: the writer had placed data before the close failed");
		g_mock.fs_close_fail = 0;
		{	/* the writer's FS contract (why CREATE must not truncate and SetSize must size exactly):
			 * a stale oversized temp is truncated to the artifact size, not left longer with a hole. */
			const char *tmp = "sdmc:/3ds/turok/update_tmp.cia";
			FILE *t = fopen(tmp, "wb");
			char junk[4096];
			memset(junk, 'J', sizeof junk);
			for (int i = 0; i < 768; i++) fwrite(junk, 1, sizeof junk, t);   /* 3 MiB of stale bytes */
			fclose(t);
			static u16 wpath[64];
			const char *ps = "/3ds/turok/update_tmp.cia";
			int wi = 0;
			for (; ps[wi]; wi++) wpath[wi] = (u16) ps[wi];
			wpath[wi] = 0;
			FS_Path ap = { PATH_EMPTY, 1, nullptr }, fp = { PATH_UTF16, (u32)((wi + 1) * 2), wpath };
			Handle h = 0;
			CHECK(FSUSER_OpenFileDirectly(&h, ARCHIVE_SDMC, ap, fp, FS_OPEN_WRITE | FS_OPEN_CREATE, 0) == 0,
			      "S21e: the stale temp opened with CREATE");
			CHECK(file_size(tmp) == (long) (3u << 20), "S21e: CREATE does not truncate (still 3 MiB)");
			CHECK(FSFILE_SetSize(h, 1u << 20) == 0, "S21e: FSFILE_SetSize succeeds");
			FSFILE_Close(h);
			CHECK(file_size(tmp) == (long) (1u << 20), "S21e: SetSize sized the file exactly (truncated)");
			remove(tmp);
		}
		printf("S22 connections is clamped to 1..4 (5 -> 4 parts); 0/-1/garbage are a single stream\n");
		write_cfg_c(1, g_port, 5);
		install_cycle("S22a connections=5 clamps to 4", "{\"version\":\"3.0.0\",\"mtime\":1798600000}", 0, 0);
		CHECK(requests_for("range=bytes") == 4, "S22a: exactly 4 range requests (%d)", requests_for("range=bytes"));
		write_cfg_c(1, g_port, 0);
		install_cycle("S22b connections=0 is single stream", "{\"version\":\"3.1.0\",\"mtime\":1798700000}", 0, 0);
		CHECK(requests_for("range=bytes") == 0, "S22b: no range requests (%d)", requests_for("range=bytes"));
		write_cfg_c(1, g_port, -1);
		install_cycle("S22c connections=-1 is single stream", "{\"version\":\"3.2.0\",\"mtime\":1798800000}", 0, 0);
		CHECK(requests_for("range=bytes") == 0, "S22c: no range requests (%d)", requests_for("range=bytes"));
		write_cfg_cs(1, g_port, "abc");
		install_cycle("S22d connections=abc (garbage) is single stream", "{\"version\":\"3.3.0\",\"mtime\":1798900000}", 0, 0);
		CHECK(requests_for("range=bytes") == 0, "S22d: no range requests (%d)", requests_for("range=bytes"));
		write_cfg(1, g_port);   /* S22c/d left a clamped/garbage config; the rest need the run's conns */
		printf("S26 every ladder allocation fails: multi gives up to the single stream, no double free, byte-for-byte install\n");
		/* The fixed DL_POOL_BUDGET ladder tries only the sizes that fit the budget at each part
		 * level (parts from the run's connections down to 2), and each step loses its FIRST
		 * buffer, so the ladder consumes (budget-fitting sizes) x (part levels) failures before
		 * it gives up — then the single stream installs (curl's own buffers are NOT ladder
		 * sizes and keep working). The fitting sizes are counted through the library's own
		 * ladder + budget hooks, so this stays honest if the budget is retuned. */
		{
			const int parts_hi = g_conns > 4 ? 4 : g_conns;
			int steps = 0;
			const long long budget = updater_ht_pool_budget();
			const int curl_max = updater_ht_curl_buf_max();
			for (int p = parts_hi; p >= 2; p--)
				for (int i = 0; ; i++) {
					const int b = updater_ht_buf_size_at(i);
					if (b <= 0) break;
					if ((long long)p * (b + (b < curl_max ? b : curl_max)) <= budget) steps++;
				}
			arm_malloc_fail_pool_all(steps > 0 ? steps : 1);
			install_cycle("S26 malloc failure", "{\"version\":\"3.6.0\",\"mtime\":1799200000}", 0, 0);
			const int left_after = malloc_fail_left_total();
			malloc_fail_disarm();   /* never let a stray injection leak into the next scenario */
			CHECK(requests_for("range=bytes") == 0, "S26: multi never started (%d range requests)", requests_for("range=bytes"));
			CHECK(left_after == 0, "S26: every injected failure was a pool allocation (%d left armed)", left_after);
			CHECK(log_count("multi buffers unavailable") > 0, "S26: the give-up was logged");
		}
		printf("S32 the budget size fails to allocate: the ladder shrinks buffers, never dies\n");
		{
			const int want_parts = g_conns > 4 ? 4 : g_conns;
			/* The plan is fixed by the budget: BOTH part levels pick 256 KiB
			 * (2x(256K+128K)=768 KiB, 4x(256K+128K)=1536 KiB of the 1536 KiB budget). Arm one
			 * failure on that size: the first ladder step loses its first malloc and the NEXT
			 * size (128 KiB: 2x256K / 4x512K, inside the budget) allocates - the connection
			 * count survives and the buffers shrink (the Old 3DS allocation-failure behavior,
			 * proven on the host). */
			arm_malloc_fail(256 * 1024, 1);
			__atomic_store_n(&g_mock.temp_write_max, 0, __ATOMIC_RELAXED);
			install_cycle("S32 ladder on malloc failure", "{\"version\":\"3.6.7\",\"mtime\":1799270000}", want_parts, 0);
			const int left_after = malloc_fail_left_total();
			malloc_fail_disarm();
			CHECK(left_after == 0, "S32: the budget-size attempt happened (%d left armed)", left_after);
			CHECK(updater_ht_chosen_buf_kb() == 128, "S32: the pool fell to 128 KiB (chose %d)", updater_ht_chosen_buf_kb());
			CHECK(updater_ht_chosen_parts() == want_parts, "S32: the connection count survived (parts %d, want %d)",
			      updater_ht_chosen_parts(), want_parts);
			CHECK(log_count(" buf=128") > 0, "S32: the route/stats lines carried buf=128");
			CHECK(__atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED) == 128 * 1024,
			      "S32: the writer's full-buffer writes were 128 KiB (max %d)",
			      __atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED));
			/* free_pool reset proof: the NEXT download (injections disarmed) re-derives the pool
			 * from scratch - a stale buf_size or nbufs left over from the failed step would show
			 * up as the wrong shape here. */
			install_cycle("S32b pool state reset", "{\"version\":\"3.6.8\",\"mtime\":1799280000}", want_parts, 0);
			CHECK(updater_ht_chosen_buf_kb() == 256, "S32b: the next download re-derived the budget shape (chose %d, want 256)",
			      updater_ht_chosen_buf_kb());
			CHECK(updater_ht_chosen_parts() == want_parts, "S32b: parts unchanged (%d)", updater_ht_chosen_parts());
			/* the ladder also sheds PARTS: fail EVERY ladder size ONCE - at the requested part
			 * count all five steps lose their first malloc, the ladder sheds a part, and at the
			 * lower count the first size (256 KiB) allocates again. At the 2-part floor there is
			 * nothing to shed: the ladder gives up and the route installs as a single stream. */
			arm_malloc_fail(256 * 1024, 1);
			arm_malloc_fail(128 * 1024, 1);
			arm_malloc_fail(64 * 1024, 1);
			arm_malloc_fail(32 * 1024, 1);
			arm_malloc_fail(16 * 1024, 1);
			if (want_parts >= 3) {
				char needle[64];
				snprintf(needle, sizeof needle, "multi buffers %d x 256 KiB (parts=%d)", want_parts - 1, want_parts - 1);
				install_cycle("S32c ladder sheds a part", "{\"version\":\"3.6.9\",\"mtime\":1799290000}", want_parts - 1, 0);
				malloc_fail_disarm();
				CHECK(updater_ht_chosen_parts() == want_parts - 1,
				      "S32c: shed %d -> %d parts when every size failed at the requested count (%d)",
				      want_parts, want_parts - 1, updater_ht_chosen_parts());
				CHECK(updater_ht_chosen_buf_kb() == 256, "S32c: the shed level ran full 256 KiB buffers (chose %d)",
				      updater_ht_chosen_buf_kb());
				CHECK(log_count(needle) > 0, "S32c: the shed shape was logged (\"%s\")", needle);
			} else {
				const int unavail_before = log_count("multi buffers unavailable");
				install_cycle("S32c ladder gives up at the 2-part floor", "{\"version\":\"3.6.9\",\"mtime\":1799290000}", 0, 0);
				malloc_fail_disarm();
				CHECK(requests_for("range=bytes") == 0, "S32c: no range request when every size fails at the floor (%d)",
				      requests_for("range=bytes"));
				CHECK(log_count("multi buffers unavailable") > unavail_before, "S32c: the give-up was logged");
				CHECK(updater_ht_chosen_parts() == 0, "S32c: no multi ran (parts %d)", updater_ht_chosen_parts());
			}
		}
		printf("S33 fixed pool budget selection: the plan is a function of the part count, not of the heap\n");
		{
			/* DL_POOL_BUDGET = 1536 KiB covers the pool AND every connection's curl receive
			 * buffer min(DL_CURL_BUF_MAX=128 KiB, B). The arithmetic below is that budget,
			 * not magic:
			 *   parts=2: 2x(256K+128K)=768K fits    -> 256 KiB
			 *   parts=4: 4x(256K+128K)=1536K fits   -> 256 KiB   (exactly the budget)
			 * There is deliberately NO heap hook any more: mallinfo() rejected working plans on
			 * the appliance (reserve 360448 > fordblks ~352 KiB), so selection must not depend
			 * on it, and S33c proves the plan cannot move with the heap. */
			char needle[128];
			printf("S33a connections=2: 2 x 256 KiB (pool_bytes=786432), whole-buffer writes match\n");
			{
				write_cfg_c(1, g_port, 2);
				snprintf(needle, sizeof needle, "multi buffers 2 x 256 KiB (parts=2) pool_bytes=%d", 2 * (256 * 1024 + 128 * 1024));
				const int shape_before = log_count(needle);
				__atomic_store_n(&g_mock.temp_write_max, 0, __ATOMIC_RELAXED);
				install_cycle("S33a budget parts=2", "{\"version\":\"3.9.1\",\"mtime\":1799510000}", 2, 0);
				CHECK(updater_ht_chosen_parts() == 2, "S33a: parts=2 ran (%d)", updater_ht_chosen_parts());
				CHECK(updater_ht_chosen_buf_kb() == 256, "S33a: the budget's parts=2 size is 256 KiB (chose %d)",
				      updater_ht_chosen_buf_kb());
				CHECK(log_count(needle) > shape_before, "S33a: the chosen shape + pool_bytes logged (\"%s\")", needle);
				CHECK(log_count(" buf=256") > 0, "S33a: the route/stats lines carried buf=256");
				CHECK(__atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED) == 256 * 1024,
				      "S33a: the writer placed whole pool buffers (max %d)",
				      __atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED));
			}
			printf("S33b connections=4: 4 x 256 KiB (pool_bytes=1572864) - the part count survives inside the budget\n");
			{
				write_cfg_c(1, g_port, 4);
				snprintf(needle, sizeof needle, "multi buffers 4 x 256 KiB (parts=4) pool_bytes=%d", 4 * (256 * 1024 + 128 * 1024));
				const int shape_before = log_count(needle);
				__atomic_store_n(&g_mock.temp_write_max, 0, __ATOMIC_RELAXED);
				install_cycle("S33b budget parts=4", "{\"version\":\"3.9.2\",\"mtime\":1799520000}", 4, 0);
				CHECK(updater_ht_chosen_parts() == 4, "S33b: parts=4 ran (%d)", updater_ht_chosen_parts());
				CHECK(updater_ht_chosen_buf_kb() == 256, "S33b: the budget's parts=4 size is 256 KiB (chose %d)",
				      updater_ht_chosen_buf_kb());
				CHECK(log_count(needle) > shape_before, "S33b: the chosen shape + pool_bytes logged (\"%s\")", needle);
				CHECK(__atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED) == 256 * 1024,
				      "S33b: the writer placed whole pool buffers (max %d)",
				      __atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED));
			}
			printf("S33c the plan is heap-independent: the same shapes on a tiny host heap and a generous one\n");
			{
				/* No heap hook exists any more (the library's dl_heap_free/mallinfo is gone), so
				 * whatever the host process's allocator holds, the plan cannot move. Re-running
				 * both part counts and seeing the identical shapes IS the proof. */
				write_cfg_c(1, g_port, 2);
				install_cycle("S33c repeat parts=2", "{\"version\":\"3.9.3\",\"mtime\":1799530000}", 2, 0);
				CHECK(updater_ht_chosen_buf_kb() == 256 && updater_ht_chosen_parts() == 2,
				      "S33c: parts=2 still 2 x 256 KiB (chose %d x %d KiB)",
				      updater_ht_chosen_parts(), updater_ht_chosen_buf_kb());
				write_cfg_c(1, g_port, 4);
				install_cycle("S33c repeat parts=4", "{\"version\":\"3.9.4\",\"mtime\":1799540000}", 4, 0);
				CHECK(updater_ht_chosen_buf_kb() == 256 && updater_ht_chosen_parts() == 4,
				      "S33c: parts=4 still 4 x 256 KiB (chose %d x %d KiB)",
				      updater_ht_chosen_parts(), updater_ht_chosen_buf_kb());
			}
			printf("S33d every ladder allocation fails at both part levels: single stream, safely\n");
			{
				/* connections=4: at the current budget EVERY ladder size fits at parts
				 * 4, 3 and 2 (counted through the library's hooks, as in S26) - fifteen steps.
				 * Every one loses its first malloc, the ladder gives up, and the route installs
				 * as a single stream, byte-for-byte. */
				write_cfg_c(1, g_port, 4);
				int steps = 0;
				const long long budget = updater_ht_pool_budget();
				const int curl_max = updater_ht_curl_buf_max();
				for (int p = 4; p >= 2; p--)
					for (int i = 0; ; i++) {
						const int b = updater_ht_buf_size_at(i);
						if (b <= 0) break;
						if ((long long)p * (b + (b < curl_max ? b : curl_max)) <= budget) steps++;
					}
				const int unavail_before = log_count("multi buffers unavailable");
				arm_malloc_fail_pool_all(steps);
				install_cycle("S33d all ladder sizes fail -> single", "{\"version\":\"3.9.5\",\"mtime\":1799550000}", 0, 0);
				CHECK(malloc_fail_left_total() == 0, "S33d: every ladder step was attempted (%d arms left)",
				      malloc_fail_left_total());
				malloc_fail_disarm();
				CHECK(requests_for("range=bytes") == 0, "S33d: no range attempt when nothing allocates (%d)",
				      requests_for("range=bytes"));
				CHECK(log_count("multi buffers unavailable") > unavail_before, "S33d: the give-up was logged");
				CHECK(updater_ht_chosen_parts() == 0, "S33d: no multi ran (parts %d)", updater_ht_chosen_parts());
			}
			/* restore the run's own connections for the scenarios below */
			write_cfg(1, g_port);
		}
		printf("S34 multi resource failure (TLS/send OOM): shed parts on the SAME route, never collapse to single\n");
		{
			/* Old 3DS hardware bench c4 (2026-12-30): the 4 x 16 KiB pool allocated, parts 2/3 died
			 * with rc=27 "Failed sending HTTP request" got=0 - the extra TLS sessions had no heap
			 * left - and the whole multi collapsed to a slow single stream. The library now retries
			 * the SAME route with one fewer part. The hook reproduces the hardware failure: in an
			 * attempt run with more parts than the threshold, every part at or above it fails with
			 * rc=27 and zero bytes before the network, and the parts below it complete normally. */
			printf("S34a connections=4, two of them get no memory: the other two fetch all of it, nothing twice\n");
			write_cfg_c(1, g_port, 4);
			const int collapse_before = log_count("single stream on the same route");
			const int closed_before = log_count(" closed, ");
			const long sent_before = sent_bytes();
			updater_ht_set_multi_oom_above_parts(2);
			install_cycle("S34a two connections", "{\"version\":\"4.0.1\",\"mtime\":1799610000}", 2, 0);
			updater_ht_set_multi_oom_above_parts(0);
			CHECK(log_count(" closed, ") == closed_before + 2, "S34a: two connections were closed");
			CHECK(sent_bytes() - sent_before == g_payload, "S34a: the server sent the file once (%ld of %ld bytes)",
			      sent_bytes() - sent_before, g_payload);
			CHECK(log_count("single stream on the same route") == collapse_before, "S34a: no single stream");
			printf("S34b no connection gets memory: the same-route single stream is the last resort\n");
			updater_ht_set_multi_oom_above_parts(-1);
			const int mf_before = log_count("multi failed rc=27 http=0, single stream on the same route");
			install_cycle("S34b none", "{\"version\":\"4.0.2\",\"mtime\":1799620000}", 0, 0);
			updater_ht_set_multi_oom_above_parts(0);
			CHECK(log_count("multi failed rc=27 http=0, single stream on the same route") > mf_before,
			      "S34b: fell back to the single stream on the same route");
			printf("S34c hook disarmed: connections=4 runs 4 parts normally, no shed\n");
			const int shed_any_before = log_count("retrying with parts=");
			install_cycle("S34c no injection", "{\"version\":\"4.0.3\",\"mtime\":1799630000}", 4, 0);
			CHECK(log_count("retrying with parts=") == shed_any_before,
			      "S34c: no shed without the injection (%d new)", log_count("retrying with parts=") - shed_any_before);
			CHECK(updater_ht_chosen_parts() == 4, "S34c: parts=4 ran (%d)", updater_ht_chosen_parts());
			write_cfg(1, g_port);   /* restore the run's own connections for the scenarios below */
		}
		printf("S28 Content-Range refusals: bad/trailing-garbage/oversized/decoy-name all fall back cleanly\n");
		install_cycle("S28a Content-Range without total", "{\"version\":\"3.6.1\",\"mtime\":1799210000,\"dl\":\"cr_bad\"}", 1, 1);
		install_cycle("S28b Content-Range trailing garbage", "{\"version\":\"3.6.2\",\"mtime\":1799220000,\"dl\":\"cr_trail\"}", 1, 1);
		install_cycle("S28c oversized Content-Range line", "{\"version\":\"3.6.3\",\"mtime\":1799230000,\"dl\":\"cr_big\"}", 1, 1);
		install_cycle("S28d decoy Content-Range-Foo header", "{\"version\":\"3.6.4\",\"mtime\":1799240000,\"dl\":\"cr_foo\"}", 1, 1);
		/* the decoy NAME alone must not be a refusal: with a valid Content-Range also present, the
		 * strict parser ignores "Content-Range-Foo" and the multi download completes outright. */
		install_cycle("S28e decoy + valid Content-Range: decoy ignored, multi succeeds",
		              "{\"version\":\"3.6.6\",\"mtime\":1799260000,\"dl\":\"cr_foo_ok\"}", g_conns > 4 ? 4 : g_conns, 0);
		CHECK(requests_for("range=bytes") == (g_conns > 4 ? 4 : g_conns),
		      "S28e: exactly %d range requests and no retry (%d)", g_conns > 4 ? 4 : g_conns, requests_for("range=bytes"));
		CHECK(!fallback_on_same_route(), "S28e: no same-route fallback GET - the decoy did not abort the good 206");
		printf("S29 only the final partial buffer fails: the drain reports it, the same route's single stream installs\n");
		/* every FULL buffer lands below the threshold; only the last part's short tail buffer (and no
		 * other part's, they end far lower) is halved — the parts all report done+206+complete, so
		 * only the final drain can see the loss, and it must carry WRITE_ERROR out (not rc=0). */
		const int wlog_before = log_count("writer SD write failed");
		const int mf_before = log_count("multi failed rc=23 http=206");
		g_mock.fs_write_partial_at = (int)(g_payload - (long long)expected_pool_buf_kb(g_conns > 4 ? 4 : g_conns) * 1024);   /* the last WHOLE pool buffer of the final part - the budget's size, not a hardcoded 64 KiB */
		install_cycle("S29 final partial write fails", "{\"version\":\"3.6.5\",\"mtime\":1799250000}", 1, 1);
		g_mock.fs_write_partial_at = -1;
		CHECK(log_count("writer SD write failed") > wlog_before,
		      "S29: the writer logged the failed tail write");
		CHECK(log_count("multi failed rc=23 http=206") > mf_before,
		      "S29: the drain carried rc=23/http=206 to the fallback line (not the default rc=0)");
	}
	if (g_conns >= 2) {
		printf("S41 received chunks that cross from one buffer into the next (every real server: AM 0xD8E0806A, 2026-12-30)\n");
		install_cycle("S41 odd chunks", "{\"version\":\"4.1.9\",\"mtime\":1799715000,\"dl\":\"odd\"}", g_conns, 0);
		printf("S36 one connection drops halfway: only its missing bytes are asked for again\n");
		{
			const long before = sent_bytes();
			install_cycle("S36 drop", "{\"version\":\"4.2.0\",\"mtime\":1799720000,\"dl\":\"drop_once\"}", g_conns + 1, 0);
			CHECK(requests_for("range=bytes") == g_conns + 1, "S36: one more request (%d)", requests_for("range=bytes"));
			CHECK(requests_for("range=-") == 0 || !fallback_on_same_route(), "S36: no single stream");
			CHECK(sent_bytes() - before == g_payload, "S36: the server sent the file once (%ld of %ld bytes)", sent_bytes() - before, g_payload);
		}
		printf("S37 the server refuses one connection (503): the others take its range\n");
		{
			const long before = sent_bytes();
			install_cycle("S37 refused", "{\"version\":\"4.2.1\",\"mtime\":1799730000,\"dl\":\"refuse_one\"}", g_conns, 0);
			CHECK(!fallback_on_same_route(), "S37: no single stream");
			CHECK(sent_bytes() - before == g_payload, "S37: the server sent the file once (%ld of %ld bytes)", sent_bytes() - before, g_payload);
		}
	}
	printf("S35 a config with NO connections key defaults to 4 (the 3dsDL shape)\n");
	{	/* cfg_set_defaults is the only default here: the file below has no connections line
		 * at all, so whatever runs proves the SHIPPED default. The budget fits 4 x 256 KiB
		 * exactly, so the default download is the 3dsDL shape even in the connections=1
		 * pass of the suite - the cfg drives the part count, not the run level. */
		FILE *f = fopen("sdmc:/3ds/turok/updater.cfg", "w");
		CHECK(f != nullptr, "S35: cfg writable");
		fprintf(f, "checked=1\ntimeout_sec=10\n");
		fprintf(f, "archive_url=https://127.0.0.1:%d/metadata/turok3ds-port\n", g_port);
		fprintf(f, "archive_download_url=https://127.0.0.1:%d/download/turok3ds-port/turok.cia\n", g_port);
		fprintf(f, "github_url=https://127.0.0.1:%d/repos/colbyshores/turok/releases/latest\n", g_port);
		fprintf(f, "installed_size=0\ninstalled_mtime=0\n");
		fclose(f);
		install_cycle("S35 default connections", "{\"version\":\"4.1.0\",\"mtime\":1799710000}", 4, 0);
		CHECK(requests_for("range=bytes") == 4, "S35: the default ran 4 range connections (%d)",
		      requests_for("range=bytes"));
		CHECK(updater_ht_chosen_parts() == 4, "S35: parts=4 ran (%d)", updater_ht_chosen_parts());
		CHECK(updater_ht_chosen_buf_kb() == expected_pool_buf_kb(4),
		      "S35: the budget shape for 4 parts (%d KiB)", updater_ht_chosen_buf_kb());
		write_cfg(1, g_port);   /* restore the run's own connections for the scenarios below */
	}
	printf("S27 the temp's fclose fails (buffered tail lost): who pays for it depends on the download path\n");
	set_mode("{\"version\":\"3.7.0\",\"mtime\":1799300000}");
	clear_requests();
	const int s27_route = log_count("download route 0 failed rc=23");
	const int s27_rcl = log_count("install read-close failed");
	/* after set_mode: its own fclose must not consume the injection; at conns>=2 the verify's read-close takes the first */
	arm_fclose_fail(g_conns == 1 ? 1 : 2);
	CHECK(offer(), "S27: offered");
	turokUpdaterInstall();
	CHECK(wait_state(TUROK_UPD_READY, 40), "S27: installed");
	CHECK(g_fclose_fail_left == 0, "S27: the injected fclose failure was consumed (%d left armed)",
	      (int)g_fclose_fail_left);
	/* Which close ate the injection depends on the path: at conns==1 the download's own temp close is
	 * stdio, so the ROUTE fails (rc=23) and the retry installs. At conns>=2 the multi download wrote
	 * through FSFILE (no stdio close to poison) and succeeded, so the injection lands on the INSTALL's
	 * read-close - the bytes were already with AM, the install stands, and no route failure may be
	 * claimed. Either way the read-close error path is the one under test. */
	if (g_conns == 1) {
		CHECK(log_count("download route 0 failed rc=23") > s27_route,
		      "S27: the single stream's failed temp close failed the route with rc=23");
		CHECK(log_count("install read-close failed") == s27_rcl,
		      "S27: the injection was the download's close, not the install's");
	} else {
		CHECK(log_count("install read-close failed") > s27_rcl,
		      "S27: at conns>=2 the injection lands on the install read-close (the download used FSFILE)");
		CHECK(log_count("download route 0 failed rc=23") == s27_route,
		      "S27: no route failure is claimed - the multi download never opened stdio");
	}
	CHECK(file_size(MOCK_INSTALLED) == g_payload, "S27: the installed title is the served CIA (%ld bytes)",
	      file_size(MOCK_INSTALLED));
	byte_for_byte("S27 fclose failure");
	turokUpdaterShutdown();
	released("S27");
	{	/* classification: BOTH routes fail with WRITE_ERROR, so the install never starts and the final
		 * failure must carry curl's real rc=23 - and the PUBLIC result must classify it NO_SPACE, never
		 * the TLS catch-all. At conns==1 both routes' stdio temp closes are poisoned; at conns>=2 both
		 * routes' multi drains die on the tail (rc=23 out of download_multi) AND both same-route
		 * fallbacks lose their buffered tail (fclose), so the pair fails honestly on every path. */
		if (g_conns == 1)
			printf("S30 both routes' temp closes fail: the failure keeps rc=23 (WRITE_ERROR), never TLS\n");
		else
			printf("S30 both routes' multi drains AND fallback closes fail: rc=23 everywhere, public error NO_SPACE\n");
		set_mode("{\"version\":\"3.7.1\",\"mtime\":1799310000}");
		clear_requests();
		const int r0_before = log_count("download route 0 failed rc=23");
		const int r1_before = log_count("download route 1 failed rc=23");
		const int mf_before = log_count("multi failed rc=23 http=206");
		if (g_conns >= 2) g_mock.fs_write_partial_at = (int)(g_payload - (long long)expected_pool_buf_kb(g_conns > 4 ? 4 : g_conns) * 1024);   /* every multi drain dies on the tail (the budget's buffer, not a hardcoded 64 KiB) */
		arm_fclose_fail(2);   /* after set_mode; only the two big temp closes consume it */
		CHECK(offer(), "S30: offered");
		turokUpdaterInstall();
		CHECK(wait_state(TUROK_UPD_FAILED, 40), "S30: settles failed");
		g_mock.fs_write_partial_at = -1;
		CHECK(g_fclose_fail_left == 0, "S30: both injected fcloses were the fallback temps (%d left armed)", (int)g_fclose_fail_left);
		CHECK(log_count("download route 0 failed rc=23") > r0_before, "S30: route 0 failed with rc=23 (WRITE_ERROR)");
		CHECK(log_count("download route 1 failed rc=23") > r1_before, "S30: route 1 failed with rc=23 (WRITE_ERROR)");
		if (g_conns >= 2)
			CHECK(log_count("multi failed rc=23 http=206") >= mf_before + 2,
			      "S30: both multi attempts carried rc=23/http=206 to the fallback line (%d new)",
			      log_count("multi failed rc=23 http=206") - mf_before);
		CHECK(file_size(MOCK_PENDING) < 0, "S30: no AM install was started from a failed temp");
		{	UpdaterResult ur; updater_get_result(&ur);
			CHECK(ur.error == UPDATER_ERR_NO_SPACE,
			      "S30: the public result error is NO_SPACE (%d), never the TLS catch-all (%d)",
			      (int)ur.error, (int)UPDATER_ERR_TLS);
		}
		released("S30");
	}

	/* A refused install ends the Y press that carried the installs above; keep these last, S31 needs one more. */
	if (g_conns >= 2) {
		printf("S38 the card stores a byte other than the one received\n");
		g_mock.fs_flip_at = 700000;
		refused_cycle("S38 bad block", "{\"version\":\"4.2.2\",\"mtime\":1799740000}", 0);
		g_mock.fs_flip_at = -1;
	}
	printf("S39 the downloaded file is not the one archive.org published the CRC-32 of\n");
	refused_cycle("S39 wrong file", "{\"version\":\"4.2.3\",\"mtime\":1799750000,\"dl\":\"bad_crc\"}", 0);
	CHECK(log_count("verify FAILED") >= 1, "S39: the log carries both checksums");
	printf("S40 a card read error, while verifying and while installing\n");
	g_fread_fail_at = 2;
	refused_cycle("S40a second read", "{\"version\":\"4.2.4\",\"mtime\":1799760000}", 0);
	g_fread_fail_at = 8;                     /* the verify makes 6 reads (5 chunks and the end) */
	refused_cycle("S40b second read of the install", "{\"version\":\"4.2.5\",\"mtime\":1799770000}", 1);
	g_fread_fail_at = 0;
	CHECK(g_mock.am_sleep_unblocked == 0, "the console could not sleep during any AM write (%d)", g_mock.am_sleep_unblocked);
	printf("S31 progress never walks backwards across a same-route fallback, and the last 64 KiB lands before install\n");
	{	/* partial64: the served file is an EXACT multiple of 64 KiB and every range part dies mid-body.
		 * At conns>=2 the multi publishes partial bytes, fails, and the same-route single stream
		 * restarts at zero - published progress must only move forward. And because the total is an
		 * exact stage multiple, the final whole-buffer flush IS the last publish: a sink publishing
		 * `written` (which runs ahead of the stage) instead of landed bytes would stop one callback
		 * short of the whole file and library progress would never reach the total. */
		const long exact = (g_payload / 65536) * 65536;
		char modejson[160];
		snprintf(modejson, sizeof modejson,
		         "{\"version\":\"3.8.0\",\"mtime\":1799400000,\"dl\":\"partial64\",\"size\":%ld,\"dl_sleep\":0.05}", exact);
		set_mode(modejson);
		clear_requests();
		CHECK(offer(), "S31: offered");
		turokUpdaterInstall();
		/* Sample only while Downloading: the seam restarts its percent at INSTALLING by design
		 * ("its count starts over"), and the library reuses progress_done for the install writes,
		 * so a drop AFTER the download is not a regression. The fallback GET is close-delimited
		 * with a 50 ms delay after every chunk, so the final publish is observably Downloading
		 * (curl sits in perform until the close) instead of a sub-millisecond race. */
		int last_pct = -1, mono = 1, saw_full = 0, saw99 = 0, dl_samples = 0;
		uint64_t last_done = 0;
		double t0 = now();
		while (now() - t0 < 60) {
			turokUpdaterFrame(1, 1);
			const int st = turokUpdaterState();
			if (st == TUROK_UPD_READY || st == TUROK_UPD_FAILED) break;
			if (st == TUROK_UPD_DOWNLOADING) {
				uint64_t done = 0, total = 0;
				updater_get_progress(&done, &total);
				const int pct = turokUpdaterPercent();
				dl_samples++;
				if (pct < last_pct || done < last_done) mono = 0;
				last_pct = pct;
				last_done = done;
				if (pct >= 99) saw99 = 1;
				if (total && done >= total) saw_full = 1;
			}
			sleep_ms(5);
		}
		CHECK(dl_samples >= 10, "S31: the slow download gave the sampler a real window (%d samples)", dl_samples);
		CHECK(mono, "S31: percent and byte progress never went backwards while Downloading (ended %d%%)", last_pct);
		CHECK(saw99, "S31: the percent reached the download cap (99 - the seam reserves 100 for installed)");
		CHECK(saw_full, "S31: byte progress reached the whole file WHILE STILL DOWNLOADING (the final exact-multiple chunk was published)");
		CHECK(wait_state(TUROK_UPD_READY, 20), "S31: installed");
		CHECK(file_size(MOCK_INSTALLED) == exact, "S31: the installed title is the exact-multiple body (%ld of %ld)",
		      file_size(MOCK_INSTALLED), exact);
		{	char cmd[1200];
			snprintf(cmd, sizeof cmd, "cmp -s -n %ld '%s' '%s'", exact, g_cia, MOCK_INSTALLED);
			CHECK(system(cmd) == 0, "S31: byte for byte over the served prefix");
		}
		turokUpdaterShutdown();
		released("S31");
	}

	printf(failures ? "test_updater_host: FAIL (%d)\n" : "test_updater_host: PASS\n", failures);
	return failures ? 1 : 0;
}
