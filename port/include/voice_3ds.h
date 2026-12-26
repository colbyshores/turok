/*
 * voice_3ds.h - what only the 3DS hardware voice backend (voice_3ds.c) offers, beyond the platform-neutral
 * voice interface (turok_voice.h): statistics for the [audio] report. Kept out of turok_voice.h so that the
 * shared interface carries no platform conditionals.
 */
#ifndef VOICE_3DS_H
#define VOICE_3DS_H

/* Hardware backend statistics over a window (for the [audio] report); turokVoiceTakeWindow() returns them
 * and starts a new window. Audio thread only. */
typedef struct {
    unsigned frames;
    unsigned voicesSum, voicesPeak;         /* synth voices playing a sample */
    unsigned channelsSum, channelsPeak;     /* ndsp channels in use */
    unsigned auxSum, auxPeak;               /* voices the CPU renders (reverb input, software voices) */
    unsigned soft, full;                    /* voices started in software, frames with every channel busy */
    unsigned commitUs, commitMaxUs;         /* ndsp commit (stops, starts, parameter pushes) per window / worst frame */
    unsigned auxRenderUs;                   /* the software effects-bus render, per window */
} TurokVoiceWindow;
void turokVoiceTakeWindow(TurokVoiceWindow *w);

#endif
