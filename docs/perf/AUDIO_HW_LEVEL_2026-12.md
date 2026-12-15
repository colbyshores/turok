# 3DS hardware voices were ~12 dB too quiet (2026-12-15)

**Symptom.** With `audio_voices 1` (ndsp hardware voices) the sound was much quieter than with the software Acmd mixer
(`audio_voices 0`). The pack, the synth's gains and the PC voice model all agreed with the Acmd path on the host.

**Cause.** `voice_3ds.c` enabled libctru's `ndspChnIirMonoSetParamsLowPassFilter(ch, 6000)` on every voice (the tone
filter that stands in for the N64 resampler's roll-off). In libctru 2.7.0 that helper passes `(a0, a1, b0) = (1, 1-e, e)`
to `ndspChnIirMonoSetParamsCustomFilter`; a one-pole low-pass needs `(1, -e, 1-e)`, `e = exp(-2 pi f / 32728)`. The
shipped response has a DC gain of about 0.19 and passes the top of the band. Found by disassembling `ndsp-filter.o`
(the helper and `ndspChnIirMonoSetParamsCustomFilter` in `ndsp-channel.o`), then measured.

**Measurement (Old 3DS appliance, 2026-12-15, scratch probe, not committed).** A looping pack sample (bank 1, offset 0,
loop 1..4338, near full scale) played on one ndsp channel at its native 32728 Hz with the aux0 send at 1.0, front 0 and
the aux return muted. The ndsp frame callback summed the DSP's intermediate aux-send mix (`ndspVars[7][ndspBufferId]`,
s32 [4 channels][160 samples] per bus) over about 245 frames (1.2 s) and compared its RMS with the same samples decoded
on the CPU (`turokVoiceDecode`):

| DSP setup | DSP RMS / CPU RMS |
|---|---|
| PCM16, linear | 0.786 |
| PCM16, polyphase | 0.869 |
| ADPCM, linear | 0.786 |
| ADPCM, polyphase | 0.869 (equal to PCM16: the pack and the DSP decode agree) |
| ADPCM, polyphase, libctru mono LowPass 6 kHz | **0.252** |
| ADPCM, polyphase, mono custom (1, -e, 1-e) | 0.925 of the one-pole reference |
| ADPCM, polyphase, biquad custom (1, -e, 0, 1-e, 0, 0) | 0.925 of the one-pole reference |
| ADPCM, polyphase, libctru biquad LowPass Q 0.7071 | 0.982 of the RBJ reference |

The filtered rows use a CPU-filtered reference. The unfiltered rows sit below 1 on this loud, bright loop because the
DSP's intermediate mix clips at 32768 and the resamplers roll off the top; the two codecs agree exactly.

**Fix.** `voice_3ds.c` sets the filter with the custom call, `(1, -e, 1-e)`, with `e` computed once in
`turokVoiceInit`. Verified for stability on the Old 3DS (90 s harness run, `SOAK_OK`, voice backend active, no drops).
**Not verified by ear**; that is the owner's listening test on the appliance.

**Not caused by this.** mdk-sdl, forsaken and t2k never call the helper, which is why they do not show the problem
(mdk-sdl sets a custom biquad). Perfect Dark's `dspvSetLowpass` does call it (only for voices with `hz > 0`).

**Things this does not settle.**
- The 6 kHz cutoff was chosen by ear against the broken filter. With a real one-pole it matches the N64 kernel on paper
  (-0.5 / -2.7 / -5.5 dB at 2 / 5.5 / 11 kHz); no one has listened to it on hardware.
- The PC "within 0.2 dB" figures in `PERF_O3DS_60FPS_PLAN.md` are host-only; the hardware level was never measured
  before this. Do not delete the software Acmd mixer (that plan's step 5) until the hardware level is confirmed.
- The synth asks for up to ~29 voices but ndsp has 23 channels, so voices are stolen under load (50 steals in one
  5 s window in a busy stretch of warp 4002). Separate issue, unchanged.
