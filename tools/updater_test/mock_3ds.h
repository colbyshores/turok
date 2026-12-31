/* mock_3ds.h -- controls and counters of the host libctru mock (mock_3ds.cpp), read by test_host.cpp. */
#pragma once

#include <stdint.h>

struct MockState {
	/* knobs */
	long long am_write_fail_at;    /* fail FSFILE_Write on the install handle at/after this offset (-1: never) */
	int       am_already_exists;   /* the first install write answers AM's "already installed" (0xC8E083FC) */
	int       am_finish_fail;      /* AM_FinishCiaInstall fails */
	int       am_write_delay_ms;   /* each install write sleeps this long (to interrupt an install) */
	int       fs_setsize_fail;     /* FSFILE_SetSize on a normal (temp-file) handle fails */
	int       fs_write_fail_at;    /* FSFILE_Write on a normal handle fails at/after this offset (-1: never) */
	int       fs_write_partial_at; /* FSFILE_Write on a normal handle answers "written < len" at/after this offset (-1: never) */
	int       fs_close_fail;       /* FSFILE_Close on a normal handle fails (the fd still closes) */
	long long fs_flip_at;          /* FSFILE_Write on a normal handle damages the byte at this offset (-1: never) */
	long long sd_free_bytes;       /* statvfs("sdmc:/") reports this much free; <0: statvfs fails (unknown) */
	bool new3ds;
	int       soc_init_delay_ms;   /* socInit takes this long */
	int       soc_init_fail;       /* socInit fails (no WiFi) */
	/* counters (atomic enough: written by one thread at a time, read after a join or a settled state) */
	int soc_init, soc_exit, am_init, am_exit;
	int threads_created, threads_joined;
	int start_install, write_calls, cancel_install, finish_install;
	volatile int temp_write_calls;       /* FSFILE_Write on a normal (temp-file) fd: the SD writer thread.
	                                      * incremented from the writer thread — read it with __atomic_load_n. */
	volatile int temp_write_max;         /* largest single FSFILE_Write size seen on a temp handle:
	                                      * proves which pool buffer size the adaptive ladder chose */
	int chainloader;
	bool sleep_blocked;             /* aptSetSleepAllowed(false) is in force */
	int am_sleep_unblocked;         /* install writes made while the console could sleep */
	unsigned soc_buffer_size;       /* the last socInit buffer: size and alignment */
	int      soc_buffer_aligned;
};
extern MockState g_mock;
void mock_reset_counters(void);

/* files the mock writes in the working directory */
#define MOCK_PENDING   "mock_am_pending.cia"     /* an install in progress (AM's staging) */
#define MOCK_INSTALLED "mock_am_installed.cia"   /* the committed title */
