/* mock_3ds.cpp -- the host libctru mock for tools/test_updater_host.sh; see mock/3ds.h and mock_3ds.h.
 *
 * Faithful where the updater's correctness depends on it: AM's install is a staged file that only
 * AM_FinishCiaInstall commits and AM_CancelCIAInstall discards (so "no pending title is left" is observable),
 * socInit records the buffer it is handed, threads are real and joinable. Everything else is a stub. */
#include "3ds.h"
#include "mock_3ds.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

static MockState mock_defaults(void)
{
	MockState m = {};
	m.am_write_fail_at = m.fs_write_fail_at = m.fs_write_partial_at = m.fs_flip_at = m.sd_free_bytes = -1;
	return m;
}
MockState g_mock = mock_defaults();

void mock_reset_counters(void)
{
	g_mock.soc_init = g_mock.soc_exit = g_mock.am_init = g_mock.am_exit = 0;
	g_mock.threads_created = g_mock.threads_joined = 0;
	g_mock.start_install = g_mock.write_calls = g_mock.cancel_install = g_mock.finish_install = 0;
	g_mock.temp_write_calls = 0;
	g_mock.temp_write_max = 0;
	g_mock.chainloader = 0;
}

/* ---- threads / locks ---- */
struct MockThread { pthread_t t; ThreadFunc entry; void *arg; };
static void *trampoline(void *p)
{
	MockThread *mt = (MockThread *)p;
	mt->entry(mt->arg);
	return nullptr;
}
Thread threadCreate(ThreadFunc entry, void *arg, size_t stack_size, int, int, bool)
{
	MockThread *mt = new MockThread;
	mt->entry = entry;
	mt->arg = arg;
	pthread_attr_t at;
	pthread_attr_init(&at);
	/* the library's own stack size, so a frame that does not fit 128 KiB on the host is caught here too */
	pthread_attr_setstacksize(&at, stack_size < 65536 ? 65536 : stack_size);
	if (pthread_create(&mt->t, &at, trampoline, mt) != 0) { delete mt; return nullptr; }
	g_mock.threads_created++;
	return mt;
}
Result threadJoin(Thread t, u64)
{
	if (!t) return -1;
	pthread_join(t->t, nullptr);
	g_mock.threads_joined++;
	return 0;
}
void threadFree(Thread t) { delete t; }
extern "C" int plat3dsIsNew(void) { return g_mock.new3ds; }      /* port/src/sys_3ds.c */
extern "C" unsigned long long svcGetSystemTick(void) { return 0; }

static pthread_mutex_t *s_locks[512];
static const LightLock *s_lock_at[512];
static int s_nlocks;
void LightLock_Init(LightLock *l)
{
	/* libctru's LightLock_Init just stores 0 — no resource is consumed, and re-initializing the same
	 * lock is normal (Updater::init re-runs after every shutdown; the writer lock re-inits per
	 * download). The mock must not leak a slot per init: re-initializing a known lock reuses its slot. */
	for (int i = 0; i < s_nlocks; i++)
		if (s_lock_at[i] == l) { pthread_mutex_init(s_locks[i], nullptr); *l = (LightLock)i; return; }
	if (s_nlocks >= 512) abort();
	s_locks[s_nlocks] = new pthread_mutex_t;
	pthread_mutex_init(s_locks[s_nlocks], nullptr);
	s_lock_at[s_nlocks] = l;
	*l = (LightLock)s_nlocks++;
}
void LightLock_Lock(LightLock *l) { pthread_mutex_lock(s_locks[*l]); }
void LightLock_Unlock(LightLock *l) { pthread_mutex_unlock(s_locks[*l]); }

/* libctru's osGetTime() is ms since the epoch; the updater only measures deltas
 * (updater_3ds.cpp now_ms/ms_since), so a monotonic ms clock is faithful. */
u64 osGetTime(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (u64)ts.tv_sec * 1000ull + (u64)(ts.tv_nsec / 1000000);
}

void svcSleepThread(s64 ns)
{
	struct timespec ts = { (time_t)(ns / 1000000000), (long)(ns % 1000000000) };
	nanosleep(&ts, nullptr);
}
Result svcGetProcessInfo(s64 *out, Handle, u32) { *out = 0x000400000F705300ll; return 0; }
Result svcOutputDebugString(const char *s, s32 n) { (void)s; (void)n; return 0; }

/* ---- services ---- */
Result socInit(u32 *buf, u32 size)
{
	g_mock.soc_buffer_size = size;
	g_mock.soc_buffer_aligned = ((uintptr_t)buf & 0xFFF) == 0;
	if (g_mock.soc_init_delay_ms) usleep(g_mock.soc_init_delay_ms * 1000);
	if (g_mock.soc_init_fail) return (Result)0xC8A10000;
	g_mock.soc_init++;
	return 0;
}
Result socExit(void) { g_mock.soc_exit++; return 0; }
Result amInit(void) { g_mock.am_init++; return 0; }
void amExit(void) { g_mock.am_exit++; }
bool aptIsSleepAllowed(void) { return !g_mock.sleep_blocked; }
void aptSetSleepAllowed(bool allowed) { g_mock.sleep_blocked = !allowed; }
void aptSetChainloaderToSelf(void) { g_mock.chainloader++; }

/* ---- FS ---- */
#define INSTALL_HANDLE 0x7A11u
static int s_pending = -1;
/* write-mode fds, so a failed FSFILE_Close can also lose the unflushed tail (see FSFILE_Close) */
static pthread_mutex_t s_wfd_mtx = PTHREAD_MUTEX_INITIALIZER;
static int s_wfd[64]; static int s_nwfd;
static void wfd_add(int fd) { pthread_mutex_lock(&s_wfd_mtx); if (s_nwfd < 64) s_wfd[s_nwfd++] = fd; pthread_mutex_unlock(&s_wfd_mtx); }
static int  wfd_take(int fd)
{
	int found = 0;
	pthread_mutex_lock(&s_wfd_mtx);
	for (int i = 0; i < s_nwfd; i++) if (s_wfd[i] == fd) { s_wfd[i] = s_wfd[--s_nwfd]; found = 1; break; }
	pthread_mutex_unlock(&s_wfd_mtx);
	return found;
}

Result FSUSER_OpenFileDirectly(Handle *out, FS_ArchiveID, FS_Path, FS_Path p, u32 flags, u32)
{
	char path[600];
	const u16 *w = (const u16 *)p.data;
	size_t i = 0;
	for (; w[i] && i < sizeof path - 1; i++) path[i] = (char)w[i];
	path[i] = '\0';
	/* the library strips "sdmc:" and hands an SD-rooted path; the test's SD root is "sdmc:" in its cwd */
	char full[700];
	snprintf(full, sizeof full, "sdmc:%s", path);
	int oflag = (flags & FS_OPEN_WRITE) ? ((flags & FS_OPEN_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
	/* fidelity: FS_OPEN_CREATE creates but does NOT truncate — the library relies on FSFILE_SetSize
	 * for the exact size, and a test can pre-create a stale temp to prove that truncation. */
	if (flags & FS_OPEN_CREATE) oflag |= O_CREAT;
	int fd = open(full, oflag, 0644);
	if (fd < 0) fd = open(path, oflag, 0644);   /* a host absolute path */
	if (fd < 0) return (Result)0xC8804478;
	if (flags & FS_OPEN_WRITE) wfd_add(fd);
	*out = (Handle)fd;
	return 0;
}
Result FSFILE_Flush(Handle) { return 0; }

Result FSFILE_Close(Handle h)
{
	if (h != INSTALL_HANDLE && g_mock.fs_close_fail)
	{
		/* a real close failure can lose the unflushed tail: drop the last 64 KiB too, so a library
		 * that ignored the close result could never install byte-for-byte data. */
		wfd_take((int)h);
		struct stat sb;
		if (fstat((int)h, &sb) == 0 && sb.st_size > 65536) (void)!ftruncate((int)h, sb.st_size - 65536);
		close((int)h);
		return (Result)0xC8804464;
	}
	const int r = close((int)h);
	if (h != INSTALL_HANDLE) wfd_take((int)h);
	if (r != 0) return -1;
	return 0;
}
Result FSFILE_SetSize(Handle h, u64 size)
{
	if (h == INSTALL_HANDLE) return (Result)0xC8804464;
	if (g_mock.fs_setsize_fail) return (Result)0xC8804464;
	return ftruncate((int)h, (off_t)size) == 0 ? 0 : (Result)0xC8804464;
}
Result FSFILE_Write(Handle h, u32 *written, u64 offset, const void *buf, u32 size, u32)
{
	*written = 0;
	if (h != INSTALL_HANDLE)   /* a normal file handle: the SD writer thread placing temp-file ranges */
	{
		if (g_mock.fs_write_fail_at >= 0 && (long long)(offset + size) > g_mock.fs_write_fail_at)
			return (Result)0xC8804464;
		if (g_mock.fs_write_partial_at >= 0 && (long long)offset >= g_mock.fs_write_partial_at && size > 1)
		{   /* a short success: R_SUCCEEDED with written < len — the file would get a hole */
			const u32 half = size / 2;
			if (pwrite((int)h, buf, half, (off_t)offset) != (ssize_t)half) return (Result)0xC8804464;
			__atomic_fetch_add(&g_mock.temp_write_calls, 1, __ATOMIC_RELAXED);
			*written = half;
			return 0;
		}
		if (pwrite((int)h, buf, size, (off_t)offset) != (ssize_t)size) return (Result)0xC8804464;
		if (g_mock.fs_flip_at >= (long long)offset && g_mock.fs_flip_at < (long long)(offset + size))
		{	/* the card stores a byte other than the one it was given, and says so to nobody */
			const char bad = (char)(((const char *)buf)[g_mock.fs_flip_at - offset] ^ 1);
			if (pwrite((int)h, &bad, 1, (off_t)g_mock.fs_flip_at) != 1) return (Result)0xC8804464;
		}
		__atomic_fetch_add(&g_mock.temp_write_calls, 1, __ATOMIC_RELAXED);
		if (size > __atomic_load_n(&g_mock.temp_write_max, __ATOMIC_RELAXED))
			__atomic_store_n(&g_mock.temp_write_max, size, __ATOMIC_RELAXED);
		*written = size;
		return 0;
	}
	if (s_pending < 0) return (Result)0xC8804464;
	g_mock.write_calls++;
	if (!g_mock.sleep_blocked) g_mock.am_sleep_unblocked++;
	if (g_mock.am_write_delay_ms) svcSleepThread((s64)g_mock.am_write_delay_ms * 1000000);
	if (g_mock.am_already_exists) return (Result)0xC8E083FC;
	if (g_mock.am_write_fail_at >= 0 && (long long)(offset + size) > g_mock.am_write_fail_at) return (Result)0xC8A08035;
	if (pwrite(s_pending, buf, size, (off_t)offset) != (ssize_t)size) return (Result)0xC8804464;
	*written = size;
	return 0;
}

/* ---- AM ---- */
Result AM_GetTitleCount(FS_MediaType m, u32 *count) { *count = m == MEDIATYPE_SD ? 3 : 0; return 0; }
Result AM_GetTitleList(u32 *read, FS_MediaType m, u32 n, u64 *ids)
{
	static const u64 sd[3] = { 0x0004000000123400ull, 0x000400000F705300ull, 0x0004000000ABCD00ull };
	u32 k = 0;
	if (m == MEDIATYPE_SD)
		for (; k < n && k < 3; k++) ids[k] = sd[k];
	*read = k;
	return 0;
}
Result AM_GetCiaRequiredSpace(u64 *size, FS_MediaType, Handle fh)
{
	struct stat st;
	if (fstat((int)fh, &st) != 0) return -1;
	*size = (u64)st.st_size;
	return 0;
}
Result AM_QueryAvailableExternalTitleDatabase(bool *available) { *available = true; return 0; }
Result AM_InitializeExternalTitleDatabase(bool) { return 0; }
Result AM_StartCiaInstall(FS_MediaType, Handle *h)
{
	g_mock.start_install++;
	s_pending = open(MOCK_PENDING, O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (s_pending < 0) return -1;
	*h = INSTALL_HANDLE;
	return 0;
}
Result AM_CancelCIAInstall(Handle h)
{
	if (h != INSTALL_HANDLE || s_pending < 0) return -1;
	g_mock.cancel_install++;
	close(s_pending);
	s_pending = -1;
	unlink(MOCK_PENDING);            /* nothing of the aborted install survives */
	return 0;
}
Result AM_FinishCiaInstall(Handle h)
{
	if (h != INSTALL_HANDLE || s_pending < 0) return -1;
	g_mock.finish_install++;
	close(s_pending);
	s_pending = -1;
	if (g_mock.am_finish_fail) { unlink(MOCK_PENDING); return (Result)0xC8A08035; }
	return rename(MOCK_PENDING, MOCK_INSTALLED) == 0 ? 0 : -1;   /* the commit */
}

/* ---- statvfs("sdmc:/"): the free space the SD reports (linked with -Wl,--wrap=statvfs) ---- */
extern "C" int __wrap_statvfs(const char *path, struct statvfs *st)
{
	(void)path;
	if (g_mock.sd_free_bytes < 0) { errno = ENOSYS; return -1; }
	memset(st, 0, sizeof *st);
	st->f_frsize = 4096;
	st->f_bsize = 4096;
	st->f_bavail = (fsblkcnt_t)(g_mock.sd_free_bytes / 4096);
	return 0;
}
