# Turok animated HOME Menu banner

The 3D banner the HOME Menu plays when Turok is selected: the intro's zoom to the logo (0:35–0:38 of
the reference video), built from the engine's own geometry. The plan and its research are in
`HANDOFF.md`; this file describes what was built.

**Status (2026-12-15): Pass 1 built, waiting for one hardware check.** Two test titles:

| Title (HOME name) | UniqueId | What it is |
|---|---|---|
| Turok Banner A | 0xF7055 | Rig A: the camera push, exact, with the roar and the burst hum |
| Turok Banner S | 0xF7056 | Rig S (owner's alternative): the final shot held still, the logo scales in with the roar |

Neither title is Turok itself (0xF7053), so they never touch the game install.

## How it is built

```
banner/setup_tools.sh                                      # once: pycgfx @ 6c2e0cd + venv in banner/.tools/
TUROK_OUT=/tmp/turok_bnr GFX=egl tools/build_port.sh release              # PC port with the dump hooks
TUROK_WIN_W=1200 TUROK_WIN_H=480 banner/tools/dump_scene.sh /tmp/turok_bnr/dump3   # wider than 5:3
TUROK_WIN_W=640  TUROK_WIN_H=480 banner/tools/dump_scene.sh /tmp/turok_bnr/dump2   # 4:3 (projection)
python3 banner/tools/bake_scene.py      # stage 1: scene, culled to what the banner window sees (cached)
python3 banner/tools/build_atlas.py     #          atlas pages (cached)
python3 banner/tools/make_sky.py        #          sky backdrop
python3 banner/tools/make_audio.py <sfx528.wav> banner/build/audio/banner.wav     # A: roar + burst
python3 banner/tools/make_audio.py - banner/build/audio/banner_roar.wav           # S: roar only
banner/.tools/venv/bin/python banner/build_banner.py --rig A                       # stage 2
banner/.tools/venv/bin/python banner/build_banner.py --rig S --audio banner/build/audio/banner_roar.wav
banner/test_app/build_cia.sh <abs .bnr> 0xf7055 "Turok Banner A" <abs out.cia>
```

The scene comes from the engine itself, not a second parser of the cart formats. `TUROK_BANNER_DUMP`
(`port/src/turok_bannerdump.c`, host only) writes every mesh, texture and staged draw (world matrix,
material, lights, texgen axes, fog state) of warp 32003. A replay of a dumped frame matches the
engine's own capture to 2–4/255 mean difference.

**Rigs and fallbacks are stage-2 flags; none rebuilds the scene:**
- `--rig A` (Z-dolly), `--rig S` (static + logo), `--rig B` (origin-pinned: see below, not shipped);
- `--pitch off`: no X-rotation keys, the handoff's fallback if billboard bones ignore pitch.

## Validation tool (`tools/cgfx_render.py`, `tools/compare.py`)

`cgfx_render.py` renders a banner **from its CGFX or BNR bytes** through the HOME camera. It reads
bones, billboard modes, meshes, vertex streams with their scales, materials (render layer, depth,
alpha test, blend factors, TEV stages), PICA-tiled textures and the CANM curves. `compare.py` sets
that render beside the reference video (un-stretched to 4:3) and the engine scene at the same game
time, and scores the banner's centre 4:3 with NCC (structure) and MAD (includes colour).

Checked against both hardware-approved sibling banners:
- **MDK v3:** frame for frame against its own simulation, mean difference 1.7/255.
- **Forsaken:** its documented final layout (title width, positions) reproduced.

| It can show | It cannot show |
|---|---|
| composition, timing, the curves as written, draw order and depth, texture/uv/vertex-colour decoding, HOME near/far clipping | what the real HOME Menu does with a billboard bone's own rotation (`--billboard keep-y`/`upright` are models) |
| what a HOME turn of N degrees would do (`--turn`) | how far the HOME Menu actually turns the model |
| | the real oval mask (an inscribed ellipse stands in), fragment lighting, stereo, filtering |

An emulator running the real HOME Menu would remove both unknowns. That needs the console's
`boot9.bin` (GodMode9 `M:/boot9.bin`; `/gm9/scripts/dump_boot9.gm9` copies it to `0:/gm9/out/`) to
decrypt the sysNAND backup.

## Findings that change the handoff

1. **Timing anchor.** Engine zoom stage 0 is at 35.117 s (16 unique frames fitted, sd 0.011 s), not
   35.302 s. f_0045 is stage 0.352 s. Stage 1.0 s (shake, burst, sound 528) is 36.117 s, so
   SOUND_GENERIC_143 goes at **+0.648 s**, not +0.83 s. The roar at +0.40 s is confirmed (onset 35.888 s).
2. **The reference is a 4:3 picture stretched to 16:9** (fit 0.75 × 0.5625, no crop).
3. **§7's horizontal pre-warp (kX/kZ 0.761) is a stretch** that contradicts the approved
   "fill the extra width" decision. The build is uniform: the 5:3 shows the game's 4:3 in its middle
   80 % plus real scene each side.
4. **A Z translation on the scene bone breaks the origin rule.** HOME's turn sweeps any off-origin
   bone. An origin-pinned bone can only scale and slide in Y, and then the near plane sits 70–110 game
   units out early in the push, so the ground under the camera is cut (rig B: a floating island).
   Rig A accepts the Z offset (up to −1,200) for the 0.65 s push and returns to the origin for the hold.
5. **The shake is a pure Y translation** (camera.c adds it after the look-at), 30 Hz in the reference,
   with offsets +40, −30, 0, +25, −30 world units. The "logo oversized" beat is the downward samples.
6. **The arrow ends stuck in the logo's globe.** Its three meshes are in the final pose; Pass 1
   leaves them out.
7. **SOUND_GENERIC_143 is a ~4 s looping hum in the engine.** In the reference it is no louder than
   the music bed, so it is mixed 9 dB under the roar.
8. **The reference is brighter** (lifted blacks, about x^0.64). Turok turns the N64 VI gamma off, so
   this is capture levels. The banner keeps the engine's colours.

## Hardware assumptions still open (one check)

- HOME's turn: rig A's scene bone is off the axis during the push.
- Billboard bone pitch: the old probe title on the SD card shows it.
- Vertex colour (`COLOR_0`, u8 × 1/255) and no normals on unlit materials: no sibling shipped either.
- No texture animation, no material animation (none used).

## Shipping banner (hardware-confirmed 2026-12-15)

`turok_banner.bnr` (CBMD, LZ11 CGFX + CWAV) and its uncompressed `turok_banner.cgfx` are the banner approved on the
owner's 3DS: rig S (final jungle pose held still, the logo scales in with the roar), float32 vertex colours, the
T-Rex scream (SOUND_TREX_SCREAM, id 344) as the roar, logo fitted inside the HOME oval.

Rebuild (scene dump + atlas first, see above):

```
ROAR_CAPTURE=<engine capture of sound 344> python3 banner/tools/make_audio.py - banner/build/audio/banner_trex.wav
COLFLOAT=1 banner/.tools/venv/bin/python banner/build_banner.py --rig S --audio banner/build/audio/banner_trex.wav --out banner/build/rigS3
banner/test_app/build_cia.sh <abs bnr> <uid> "<name>" <abs out.cia>
```

Capture sound 344 with the PC port: `TUROK_WARP=32003 TUROK_FPS=30 TUROK_MUSIC=0 TUROK_SFX_ONLY=528 TUROK_SFX_FORCE=344
TUROK_AUDIO_WAV=<file> TUROK_MAX_FRAMES=400` (any one sound can be played through the hook above).

Hardware findings that shaped the build:

- A u8 (normalized) vertex-colour stream froze the HOME Menu on select; dropping the stream, or writing it as float32
  (`COLFLOAT=1`), runs. Never ship a u8 colour stream.
- The logo must sit inside the HOME oval (`logo_fit`), and its flat layers must all shift by the same SCREEN amount
  (`logo_shift`), or the subtitle plate and lettering drift apart.
- The roar is the T-Rex scream, not `pcgren1a.aif` (a grenade sample the handoff matched by mistake).
- `NOVCOL=1` builds a texture-only banner (no colour stream) for bisecting.
