/* mock/3ds.h -- just enough of libctru for third_party/3ds-updater and port/src/updater_3ds_host.cpp to build
 * and run on the host (tools/test_updater_host.sh). Threads are pthreads, the AM install writes a file, the SD is
 * the test's working directory. The controls and counters the scenarios read are in mock_3ds.h. Nothing here
 * ships: only the host test includes it (it is found before libctru because the 3DS build never adds this dir). */
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef s32 Result;
typedef u32 Handle;
#define KEY_A 1u
#define KEY_B 2u
#define KEY_START 8u
#define KEY_Y 2048u
extern "C" unsigned long long svcGetSystemTick(void);
extern "C" u64 osGetTime(void);   /* libctru <3ds/os.h>: ms clock; the mock returns monotonic ms */

#define R_SUCCEEDED(res) ((res) >= 0)
#define R_FAILED(res)    ((res) < 0)
#ifndef U64_MAX
#define U64_MAX UINT64_MAX
#endif

/* threads and locks (libctru: Thread is an opaque pointer, LightLock an s32) */
typedef struct MockThread *Thread;
typedef void (*ThreadFunc)(void *);
Thread threadCreate(ThreadFunc entry, void *arg, size_t stack_size, int prio, int core_id, bool detached);
Result threadJoin(Thread thread, u64 timeout_ns);
#ifndef CUR_THREAD_HANDLE
#define CUR_THREAD_HANDLE 0xFFFF8000u
#endif
static inline Result svcGetThreadPriority(s32 *out, u32) { *out = 0x30; return 0; }
void   threadFree(Thread thread);
typedef s32 LightLock;
void LightLock_Init(LightLock *lock);
void LightLock_Lock(LightLock *lock);
void LightLock_Unlock(LightLock *lock);
void   svcSleepThread(s64 ns);
Result svcGetProcessInfo(s64 *out, Handle process, u32 type);
Result svcOutputDebugString(const char *str, s32 length);

/* services */
Result socInit(u32 *context_addr, u32 context_size);
Result socExit(void);
Result amInit(void);
void   amExit(void);
void   aptSetChainloaderToSelf(void);
bool   aptIsSleepAllowed(void);
void   aptSetSleepAllowed(bool allowed);

/* FS + AM */
typedef enum { MEDIATYPE_NAND = 0, MEDIATYPE_SD = 1, MEDIATYPE_GAME_CARD = 2 } FS_MediaType;
typedef enum { PATH_INVALID = 0, PATH_EMPTY = 1, PATH_BINARY = 2, PATH_ASCII = 3, PATH_UTF16 = 4 } FS_PathType;
typedef struct { FS_PathType type; u32 size; const void *data; } FS_Path;
typedef enum { ARCHIVE_SDMC = 0x9 } FS_ArchiveID;
#define FS_OPEN_READ  (1 << 0)
#define FS_OPEN_WRITE (1 << 1)
#define FS_OPEN_CREATE (1 << 2)

Result FSUSER_OpenFileDirectly(Handle *out, FS_ArchiveID archiveId, FS_Path archivePath, FS_Path filePath,
                               u32 openFlags, u32 attributes);
Result FSFILE_Flush(Handle handle);
Result FSFILE_Close(Handle handle);
Result FSFILE_SetSize(Handle handle, u64 size);
Result FSFILE_Write(Handle handle, u32 *bytesWritten, u64 offset, const void *buffer, u32 size, u32 flags);
Result AM_GetTitleCount(FS_MediaType mediatype, u32 *count);
Result AM_GetTitleList(u32 *titlesRead, FS_MediaType mediatype, u32 titleCount, u64 *titleIds);
Result AM_GetCiaRequiredSpace(u64 *size, FS_MediaType mediaType, Handle fileHandle);
Result AM_QueryAvailableExternalTitleDatabase(bool *available);
Result AM_InitializeExternalTitleDatabase(bool overwrite);
Result AM_StartCiaInstall(FS_MediaType mediatype, Handle *ciaHandle);
Result AM_CancelCIAInstall(Handle ciaHandle);
Result AM_FinishCiaInstall(Handle ciaHandle);
