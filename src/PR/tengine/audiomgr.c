/******************************************************************************
 * audiomgr.c
 *
 * This code implements the audio manager. This provides a low level
 * interface to the audio library.
 *
 * The port's audio thread (port/src/audio.c, audio_3ds.c) makes the sound:
 * for each frame of it turokAudioManagerBuild builds the command list and
 * turokAudioManagerMix plays it.
 *
 * Copyright 1993, Silicon Graphics, Inc.
 * All Rights Reserved.
 *
 * This is UNPUBLISHED PROPRIETARY SOURCE CODE of Silicon Graphics,
 * Inc.; the contents of this file may not be disclosed to third
 * parties, copied or duplicated in any form, in whole or in part,
 * without the prior written permission of Silicon Graphics, Inc.
 *
 * RESTRICTED RIGHTS LEGEND:
 * Use, duplication or disclosure by the Government is subject to
 * restrictions as set forth in subdivision (c)(1)(ii) of the Rights
 * in Technical Data and Computer Software clause at DFARS
 * 252.227-7013, and/or in similar or successor clauses in the FAR,
 * DOD or NASA FAR Supplement. Unpublished - rights reserved under the
 * Copyright Laws of the United States.
 *****************************************************************************/

#include "stdafx.h"
#include "tengine.h"
#include "audio.h"
#include "turok_voice.h"
#include "turok_audiojob.h"

/****  type define's for structures unique to audiomgr ****/
typedef struct AudioInfo_s
{
    short         *data;          /* Output data pointer */
    short         frameSamples;   /* # of samples synthesized in this frame */
} AudioInfo;

typedef struct
{
    Acmd          *ACMDList[NUM_ACMD_LISTS];
    AudioInfo     *audioInfo[NUM_OUTPUT_BUFFERS];
    ALGlobals     g;
} AMAudioMgr;


/**** audio manager globals ****/
AMAudioMgr      __am;

u32             audFrameCt = 0;
u32             curAcmdList = 0;
u32             minFrameSize;
u32             frameSize;
u32             maxFrameSize;

/**** private routines ****/
static ALDMAproc __amDmaNew(void *state);

/******************************************************************************
 * Audio Manager API
 *****************************************************************************/
void amCreateAudioMgr(ALSynConfig *c, amConfig *amc)
{
    u32     i;
    f32     fsize;

    c->dmaproc    = __amDmaNew;
    c->outputRate = osAiSetFrequency(amc->outputRate);

    /*
     * Calculate the frame sample parameters from the
     * video field rate and the output rate
     */
    fsize = (f32) amc->framesPerField * c->outputRate / (f32) 60;
    frameSize = (s32) fsize;

    if (frameSize < fsize)
        frameSize++;

    if (frameSize & 0xf)
        frameSize = (frameSize & ~0xf) + 0x10;

    minFrameSize = frameSize - 16;
    maxFrameSize = frameSize + EXTRA_SAMPLES + 16;

    alInit(&__am.g, c);

    for(i=0;i<NUM_ACMD_LISTS;i++)
        __am.ACMDList[i] = (Acmd*)alHeapAlloc(c->heap, 1, amc->maxACMDSize * sizeof(Acmd));

    for (i = 0; i < NUM_OUTPUT_BUFFERS; i++) // num output buffers = 3
    {
        __am.audioInfo[i] = (AudioInfo *)alHeapAlloc(c->heap, 1, sizeof(AudioInfo));
        __am.audioInfo[i]->data = alHeapAlloc(c->heap, 1, 4*maxFrameSize);  // allocate output buffer
    }
}

/* One frame of sound in the two halves the N64 made it in.
 *   Build = the CPU's half: alAudioFrame (the players' event queues, the voices, the command list) and
 *           UpdateWorldSound. Only this half touches what the game thread changes, so only this half needs the synth
 *           lock, which the caller holds.
 *   Mix   = the RSP's half: turokAudioMixer (port/src/turok_amixer.c) turns the finished list into samples. It reads
 *           the list, the wavetables and the voices' own state, which only this thread writes: no lock.
 * UpdateWorldSound queues changes for the next alAudioFrame, which the mixer does not read. */
void turokAudioManagerBuild(TurokAudioJob *job)
{
	AudioInfo *info = __am.audioInfo[audFrameCt % NUM_OUTPUT_BUFFERS];
	Acmd      *list = __am.ACMDList[curAcmdList];
	Acmd      *cmdp;
	s32        cmdLen = 0;

	info->frameSamples = frameSize;
	if (info->frameSamples < minFrameSize)
		info->frameSamples = minFrameSize;

	job->out      = info->data;		/* the mixer writes here */
	job->list     = list;
	job->nSamples = info->frameSamples;
	cmdp = alAudioFrame(list, &cmdLen, job->out, job->nSamples);
	job->nCmds = (s32)(cmdp - list);

	curAcmdList ^= 1;	/* the next frame writes the other list: this one is the job's until it is mixed */
	audFrameCt++;
	UpdateWorldSound();
}

void turokAudioManagerMix(const TurokAudioJob *job)
{
	if (turokVoiceActive())
		turokVoiceFrame(job->nSamples);		/* the voices' dry and effects buses, which the list loads */
	if (job->nCmds > 0)
		turokAudioMixer(job->list, job->nCmds);
	audioSetNextBuffer(job->out, job->nSamples << 2);   /* stereo s16: bytes = samples * 4 */
}

void turokAudioManagerFrame(void)
{
	TurokAudioJob job;
	turokAudioManagerBuild(&job);
	turokAudioManagerMix(&job);
}

/* The synthesizer asks this for the samples at `addr`. They are in memory (turokBnkfNew gave the wavetables their
 * addresses there), so the address is the answer. */
static s32 __amDMA(s32 addr, s32 len, void *state)
{
    return addr;
}

/* Called once for each voice that is created: the routine that gets its samples. */
static ALDMAproc __amDmaNew(void *state)
{
    *(void **)state = NULL;
    return __amDMA;
}
