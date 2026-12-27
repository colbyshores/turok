/*
 * turok_audiodiag.h - the sound-bank registry (which wave is which, by bank and table offset; used by the
 * voice pack on every platform) and the host-only wave dump that feeds the voice pack (TUROK_WAVEDUMP).
 *
 * The wave dump is dormant unless its environment variable is set and is not compiled on the 3DS.
 */
#ifndef TUROK_AUDIODIAG_H
#define TUROK_AUDIODIAG_H

#include <stdint.h>

struct ALWaveTable_s;

/* The two sound banks the game loads. Their ids are part of the voice-pack key (turok_voicepack.h). */
enum {
    TUROK_BANK_SEQ = 0,     /* music instruments (seqctl/seqtbl) */
    TUROK_BANK_SFX = 1,     /* sound effects     (sfxctl/sfxtbl) */
    TUROK_BANK_COUNT
};

/* Everything that identifies a wave independently of where the host loaded it. */
typedef struct {
    int      bank;          /* TUROK_BANK_* */
    uint32_t tblOffset;     /* byte offset of the wave's data inside the bank's sample table */
    uint32_t byteLen;       /* wave length in bytes as stored (9 bytes per 16 VADPCM samples) */
    int      isAdpcm;       /* 1 = VADPCM, 0 = raw big-endian PCM16 */
    uint32_t nsamples;      /* decoded sample count */
    uint32_t loopStart, loopEnd, loopCount;   /* all zero when the wave does not loop */
} TurokWaveInfo;

/* Called by the bank loader once a bank has been relocated (turokBnkfNew). */
void turokAudioBankRegister(int bank, void *bankFile, const uint8_t *tbl);

/* The relocated ALBankFile registered for `bank`, or NULL. */
void *turokAudioBankFile(int bank);

/* Describe a wave of a registered bank; returns 0 when `w` lies in none of them. */
int turokAudioWaveInfo(const struct ALWaveTable_s *w, TurokWaveInfo *out);

/* The synthesizer's event queues (turoksnd/abi/event.c, sndplayer.c): posts, posts dropped because a queue was full,
 * and posts that were not made because they changed nothing. */
extern unsigned long g_alEvtqPosts, g_alEvtqDropped, g_alSndpCoalesced;

/* The software mixer (turok_amixer.c): cycles and calls per opcode since the last take, and one VADPCM frame decoded. */
void turokAudioMixerProfile(int on);
void turokAudioMixerProfileTake(unsigned long long t[16], unsigned n[16]);
int  turokAmixerDecodeVadpcm(int order, int npredictors, const int16_t *book, const uint8_t *frames, int nframes, int16_t *pcm);

/* TUROK_WAVEDUMP=<dir>: write every wave of both banks to <dir> and exit (see turok_wavedump.c). */
void turokWaveDumpIfRequested(void);

#endif
