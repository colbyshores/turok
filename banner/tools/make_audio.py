"""The banner's sound: 3.0 s, stereo 32 kHz PCM16 (Makefile.3ds / sibling convention; a mono CWAV plays
silent on the HOME Menu), no music.

  * the roar, turoksnd/gamesfx/pcgren1a.aif (owner decision, handoff §3), starting at +0.40 s
    (reference onset 35.888 s, re-measured here by correlation; banner 0 = f_0045 = 35.469 s);
  * SOUND_GENERIC_143 (id 528) at +0.648 s = engine zoom stage 1.0 (introcam.c:631-648, the same
    instant as the shake and the burst; owner decision 2026-12-15, the handoff's +0.83 s used a wrong
    anchor). The sound is the ENGINE'S OWN render of it -- both elements with their delays -- captured
    from the PC port alone:  TUROK_WARP=32003 TUROK_FPS=30 TUROK_MUSIC=0 TUROK_SFX_ONLY=528
    TUROK_AUDIO_WAV=<file>. It is a looping hum that runs ~4 s; it is cut at the banner's end with a
    0.25 s fade, and mixed 9 dB under the roar's RMS: in the reference, with the roar subtracted, what
    remains after the trigger is no louder than the music bed (-24 dB vs the roar's -17 dB).
    python3 make_audio.py <sfx528.wav> <out.wav>
"""
import os, subprocess, sys, wave
import numpy as np

SR = 32000
LENGTH = 3.0
T_ROAR = 0.40
T_BURST = 1.0 - 0.352
BURST_DB_UNDER_ROAR = 9.0
FADE = 0.25
ROAR = '/mnt/nas/Development/turok/turoksnd/gamesfx/pcgren1a.aif'
ROAR_CAPTURE = os.environ.get('ROAR_CAPTURE')   # engine capture of SOUND_TREX_SCREAM (id 344): owner says this is the intro roar


def load(path):
    raw = subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', path, '-ac', '1', '-ar', str(SR), '-f', 's16le', '-'],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, '<i2').astype(np.float64) / 32768.0


def rms(x):
    return float(np.sqrt((x ** 2).mean()))


def main(sfx, out):
    """sfx = the engine's capture of SOUND_GENERIC_143, or '-' for the roar alone (rig S)."""
    if ROAR_CAPTURE:
        cap = load(ROAR_CAPTURE)
        cap = cap[int(np.argmax(np.abs(cap) > 1e-3)):]
        roar = cap[:int((LENGTH - T_ROAR) * SR)].copy()
        f = int(0.3 * SR)
        roar[-f:] *= np.linspace(1, 0, f)
    else:
        roar = load(ROAR)
    if sfx == '-':
        n = int(LENGTH * SR)
        mix = np.zeros(n); r0 = int(T_ROAR * SR); mix[r0:r0 + len(roar)] += roar[:n - r0]
        return write(mix, out, 'roar only at %.2f s' % T_ROAR)
    burst = load(sfx)
    on = int(np.argmax(np.abs(burst) > 1e-3))          # the capture is silent until the trigger
    burst = burst[on:]
    n = int(LENGTH * SR)
    mix = np.zeros(n)
    r0 = int(T_ROAR * SR)
    mix[r0:r0 + len(roar)] += roar[:n - r0]
    b = burst[:n - int(T_BURST * SR)]
    g = rms(roar) / max(rms(b[:len(roar)]), 1e-9) * 10 ** (-BURST_DB_UNDER_ROAR / 20)
    b = b * g
    f = int(FADE * SR)
    b[-f:] *= np.linspace(1, 0, f)
    mix[int(T_BURST * SR):int(T_BURST * SR) + len(b)] += b
    write(mix, out, 'roar at %.2f s, burst (528) at %.3f s, %.1f dB under the roar' % (T_ROAR, T_BURST, BURST_DB_UNDER_ROAR))


def write(mix, out, what):
    mix = mix * (10 ** (-1 / 20) / np.abs(mix).max())    # peak -1 dBFS
    pcm = np.round(np.clip(mix, -1, 1) * 32767).astype('<i2')
    st = np.repeat(pcm[:, None], 2, 1)
    w = wave.open(out, 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes(st.tobytes()); w.close()
    print('%s: %.3f s stereo %d Hz; %s' % (out, len(st) / SR, SR, what))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
