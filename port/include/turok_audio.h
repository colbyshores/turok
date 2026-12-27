/* turok_audio.h -- the sound's host side (port/src/audio.c, audio_3ds.c) and what the game hands it: a sink that takes one
 * finished buffer and pushes it with back pressure, a thread that runs the synthesizer (the N64's audio manager), the
 * retail sound banks (turok_audiobank.c) and the software mixer (turok_amixer.c). */
#ifndef TUROK_AUDIO_H
#define TUROK_AUDIO_H

#include <PR/ultratypes.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the sink */
s32  audioInit(void);
s32  audioGetBytesBuffered(void);
s32  audioGetSamplesBuffered(void);
void audioSetNextBuffer(const s16 *buf, u32 len);
void audioEndFrame(void);

/* The thread. Whatever changes the synthesizer's sounds or sequences holds the lock. */
void audioThreadStart(void);
void audioThreadStop(void);
void audioSynthLock(void);
void audioSynthUnlock(void);
int  audioThreadActive(void);
extern int turok_audio_ready;            /* the game's audio.c: the synthesizer exists */
#ifdef PLATFORM_3DS
int  audio3dsNdspReady(void);            /* ndsp is open */
void audioFlushReport(void);             /* main thread, once per frame: write the audio thread's report lines */
#else
void audioThreadSignal(int sig);         /* pthread_kill the audio thread (the crash report and the watchdog) */
void audioLockstepFrame(void);           /* TUROK_AUDIO_LOCKSTEP: synthesize with the frames instead of on the thread */
#endif

void audioClose(void);                  /* flush and close the sink at exit (finishes the WAV dump) */

/* the sound banks: big-endian in the cart, swapped while they are relocated */
u8  *turokAudioLoadBank(const char *path, u32 *outLen);
u8  *turokAudioLoadBankFromROM(const char *rompath, long offset, u32 size, int expectBank);
void turokBnkfNew(void *bankFile, u8 *table);
void turokCSeqHeaderSwap(u8 *ptr);

/* one finished command list into its output buffer */
void turokAudioMixer(void *list, s32 nCmds);

#ifdef __cplusplus
}
#endif

#endif
