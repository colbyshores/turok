# Turok animated HOME Menu banner

The 3D banner the HOME Menu plays when Turok is selected: the last shot of the intro's zoom to the logo, held
still, with the logo scaling in as the T-Rex roars. It is built from the engine's own geometry.
`turok_banner.bnr` (CBMD: LZ11 CGFX and CWAV) is the banner the CIA ships, approved on the owner's 3DS.

## Rebuild

```
banner/setup_tools.sh                                      # once: pycgfx @ 6c2e0cd + venv in banner/.tools/
TUROK_OUT=/tmp/turok_bnr GFX=egl tools/build_port.sh release                       # the PC build with the dump hook
TUROK_WIN_W=1200 TUROK_WIN_H=480 banner/tools/dump_scene.sh /tmp/turok_bnr/dump3   # wider than 5:3
TUROK_WIN_W=640  TUROK_WIN_H=480 banner/tools/dump_scene.sh /tmp/turok_bnr/dump2   # 4:3 (projection)
python3 banner/tools/bake_scene.py      # stage 1: the scene, culled to what the banner window sees (cached)
python3 banner/tools/build_atlas.py     #          atlas pages (cached)
python3 banner/tools/make_sky.py        #          sky backdrop
ROAR_CAPTURE=<engine capture of sound 344> python3 banner/tools/make_audio.py - banner/build/audio/banner_trex.wav
banner/.tools/venv/bin/python banner/build_banner.py --audio banner/build/audio/banner_trex.wav    # stage 2
```

`TUROK_BANNER_DUMP` (`port/src/turok_bannerdump.c`, host only) writes every mesh, texture and staged draw of warp
32003: world matrix, material, lights, texgen axes, fog state. Stage 2 places that scene and writes the motion; the
same inputs give the same bytes.

Capture sound 344 (SOUND_TREX_SCREAM) with the PC build: `TUROK_WARP=32003 TUROK_FPS=30 TUROK_MUSIC=0
TUROK_SFX_ONLY=528 TUROK_SFX_FORCE=344 TUROK_AUDIO_WAV=<file> TUROK_MAX_FRAMES=400`.

## Looking at a banner without a 3DS

`python3 banner/tools/cgfx_render.py banner/turok_banner.bnr --frames 0,20,39,60 --out prefix` renders a banner from
its CGFX or BNR bytes through the HOME camera: bones, billboard modes, vertex streams, materials, textures and
curves. `--turn N` shows a turn of the HOME Menu by N degrees. It does not show the real oval mask, stereo, or what
the HOME Menu does with a billboard bone's own rotation.

## What the HOME Menu demands

- A normalized u8 vertex colour stream freezes the menu when the title is selected; float32 runs.
- Every bone stands on the axis the menu turns the model about, as a billboard: an off-axis bone is swept round.
- Material and alpha animation are ignored, so the logo scales in instead of fading in.
- The logo sits inside the menu's oval (`logo_fit`), and its flat layers shift by the same amount on the SCREEN
  (`logo_shift`), or the subtitle plate and the lettering drift apart.
- The limits build_banner.py checks: CGFX under 512 KiB, at most 8 meshes, 8 bones and 4 animated members, 458,752
  bytes of textures.
