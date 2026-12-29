# Turok: Dinosaur Hunter — PC / Nintendo 3DS Port

An unofficial port of *Turok: Dinosaur Hunter* (Nintendo 64, 1997) to PC (Linux) and the Nintendo 3DS.

It is built from the **original Iguana/Acclaim engine source code** (the C source that surfaced in the 2018
leak), not from a decompilation or a ROM hack. The game logic, AI, animation, collision, sound and saves are the
original code. What is new is the platform layer: a **native renderer** (OpenGL on PC, Citro3D/PICA200 on 3DS)
that replaced the N64 display lists, the libultra shims, audio output, input, and the options added for these
platforms.

**No game data is included.** You need your own dump of the US v1.2 cartridge. The HD textures are the
iDDQD pack, which you download yourself to build from source (see [HD textures](#hd-textures-the-iddqd-pack)).

| PC renderer, warp 2000 | PC renderer, warp 6000 (boss arena) |
|---|---|
| ![warp 2000](docs/screenshots/original-2000.png) | ![boss arena](docs/screenshots/original-6000.png) |

(Headless 640x480 captures from the PC build with the original textures and no effects.)

The original look above, 2.4.0 with everything on below, from the same spots:

| Mirror water | New models, ground detail, draw distance |
|---|---|
| ![Water, before and after](docs/screenshots/compare-water.jpg) | ![A soldier, before and after](docs/screenshots/compare-soldier.jpg) |

| Lava and HD textures | Torches |
|---|---|
| ![Lava, before and after](docs/screenshots/compare-lava.jpg) | ![Torches, before and after](docs/screenshots/compare-torches.jpg) |

| Sun shafts | A raptor and a dimetrodon |
|---|---|
| ![Sun shafts, before and after](docs/screenshots/compare-sun.jpg) | ![A raptor and a dimetrodon](docs/screenshots/raptor.jpg) |

(PC build, with the HD textures (the iDDQD pack), the new models and the effects on. The 3DS has the same effects with smaller
textures and simpler models. All of it is optional.)

## Contents

- [Features](#features)
- [Requirements](#requirements)
- [Quick start](#quick-start)
- [PC: build and run](#pc-build-and-run)
- [3DS: build](#3ds-build)
- [Installing on a 3DS](#installing-on-a-3ds)
- [Water reflections](#water-reflections)
- [HD textures (the iDDQD pack)](#hd-textures-the-iddqd-pack)
- [Ground detail mask pack](#ground-detail-mask-pack)
- [Configuration reference](#configuration-reference)
- [Controls](#controls)
- [Architecture](#architecture)
- [Testing](#testing)
- [Troubleshooting](#troubleshooting)
- [Credits and legal](#credits-and-legal)

## Features

**The game**
- The full game, from the legal screen through the campaign, on PC and 3DS, on the original engine code and its 30 Hz logic.
- Distant enemies are awake: they see, hunt and shoot out to the draw distance you choose (the N64 put them to sleep).
- Map, HUD, saves, cheats and the attract demos of the original. PC adds quick save and quick load.

**Graphics** (every row can be turned off; options > display > effects)
- **Draw distance** up to 4x on PC and New 3DS, 2x on Old 3DS.
- **HD textures**: the third-party [iDDQD pack](#hd-textures-the-iddqd-pack), about 500 textures, 512 px on New 3DS and PC, 256 px on
  Old 3DS. A texture without an HD version keeps the original.
- **New models**: Turok, his hands on the weapons, 31 enemies and bosses, the animals and the lizard of the opening logo as one closed
  skin over the joints, animated by the GPU. Built from the cartridge's own models; the original animations drive them.
- **Water** that reflects the sky, baked pictures of its surroundings, or the scene itself through a mirrored camera, with a
  surface that ripples near you. See [Water reflections](#water-reflections).
- **Light**: glow in the shape of each flame, torches and shots that light the ground, walls and pillars around them, shafts of
  sunlight past trees and rocks, stronger sun and shade baked in when a level loads.
- **Shadows** in the shape of the enemy, cast from the sun or the nearest flame.
- **Heat haze** over lava and torches, and **ground detail**: a layer of grass that sways, thins under water and dissolves with distance.
- **2x antialiasing** (3DS), widescreen (Hor+), a near clip plane that no longer shows the inside of walls, fog on or off.
- A **preset** row (off / low / medium / high) sets the effects together; each row says whether the GPU or the CPU pays for it.

**On the 3DS**
- **Stereoscopic 3D** in two styles: deep, as strong as in the Forsaken port, and classic; four strengths. Cutscenes and the title
  keep the shallow style they were framed for.
- **The bottom screen**: health, lives and ammo in one row along the top (or on the top screen, as on the N64), and a
  [touch map](#map-3ds) that a tap opens. Its light is on only while something is shown there.
- **[Touch aiming](#touch-aiming-3ds)** (off by default): drag on the bottom screen to look around.
- **[Gyro aiming](#gyro-aiming-3ds)** (off by default): turn the console to look around.
- **Self-updater**: the title screen looks for a newer release on archive.org. When there is one, a line scrolls along the
  bottom of the title screen and the demos: Y downloads and installs it with a running percentage, B cancels. The same is in
  options > updates. Off switch: `checked=0` in `sdmc:/3ds/turok/updater.cfg` (no network at all).
- An animated HOME menu banner, saves on the SD card, clean HOME menu and sleep handling.

**On both**
- An optional crosshair or a small dot (off by default).
- The text in English, French, Spanish, Italian or German; German brings the robots of the German cartridge.
- Remappable controls (keyboard, mouse, gamepad on PC; every 3DS button), a 30 fps cap, and **frame stats**: fps, the worst frame of
  the last 4 s, CPU and GPU milliseconds, frames over 33.3 ms; `log` also writes them to `perf.log`,
  with the place you stand at (`pos`, `yaw`, `pitch`).

**What is on from the start.** Each 3DS starts with the best look it can carry, with the 30 fps cap: New 3DS everything at its top
level at 4x distance; Old 3DS 2x distance, 256 px textures, baked water, round shadows, no ground detail, the rest at the top.
Busy fights can still drop an Old 3DS below 30 fps: draw distance and the preset are the first things to lower. PC starts plain
(1x, no effects, uncapped). A value you save in `turok.cfg` wins.

## Requirements

| What | For | Notes |
|---|---|---|
| Linux x86_64 (Debian/Ubuntu tested; Windows: WSL2 Ubuntu) | everything | The PC build is 32-bit x86 (`-m32`, the N64's pointer width). macOS cannot build it; see [below](#other-systems). |
| `gcc`/`g++` with 32-bit multilib, i386 SDL2 + OpenGL | PC build | `gcc-multilib g++-multilib libsdl2-dev libsdl2-2.0-0:i386 libgl1:i386 libgl1-mesa-dri:i386` |
| i386 EGL + GBM | headless runs, the voice pack, the gates | `libegl1:i386 libegl-mesa0:i386 libgbm1:i386` |
| devkitPro: devkitARM, libctru, picasso, tex3ds, 3dstools, general-tools | 3DS build, texture packs | `dkp-pacman -S 3ds-dev`. Citro3D is vendored in `lib/citro3d`. |
| devkitPro `3ds-curl` + `3ds-mbedtls`, and the `third_party/3ds-updater` submodule | 3DS self-updater | Without them the `.3dsx` builds with no updater; `make release` refuses. |
| `makerom` + `bannertool` in `tools/3ds-cia/` | CIA | Not part of devkitPro: `python3 tools/setup.py --get-cia-tools` fetches them. |
| ImageMagick (`convert`, `identify`) | CIA | resizes the HOME-menu icon |
| Python 3.8+ with numpy and Pillow | the asset packs, some gates | `python3-numpy python3-pil` |
| Blender 4.0 and `pip` | the new models (optional) | `blender python3-pip`. It runs without a display; the build fetches numpy, scipy, scikit-image and Pillow for Blender's own Python into `~/.cache/turok_models`. |
| `baserom.us.v12.z64` | everything | **Your own** dump of *Turok: Dinosaur Hunter* (USA) v1.2, 8 MB. Not provided. |
| `iddqd.zip` | HD textures (optional) | Downloaded by you from ModDB; see [HD textures](#hd-textures-the-iddqd-pack). |

`tools/setup.sh` checks all of this and prints the exact install command for every missing piece.

## Quick start

On Debian/Ubuntu (or WSL2 Ubuntu):

```sh
# 1. the source, with the updater submodule
git clone --recurse-submodules https://github.com/colbyshores/turok.git turok
cd turok                      # (already cloned? run: git submodule update --init)

# 2. what is missing? (prints the install commands; run it again until it says READY)
tools/setup.sh

#    the usual packages, if you start from nothing:
sudo dpkg --add-architecture i386 && sudo apt update
sudo apt install git python3 python3-numpy python3-pil imagemagick \
     gcc-multilib g++-multilib libsdl2-dev libsdl2-2.0-0:i386 libgl1:i386 libgl1-mesa-dri:i386 \
     libegl1:i386 libegl-mesa0:i386 libgbm1:i386 \
     blender python3-pip                           # these two only for the new models
#    devkitPro's pacman (https://devkitpro.org/wiki/devkitPro_pacman), then the 3DS packages:
wget https://apt.devkitpro.org/install-devkitpro-pacman && chmod +x install-devkitpro-pacman
sudo ./install-devkitpro-pacman
sudo dkp-pacman -S --needed 3ds-dev 3ds-curl 3ds-mbedtls
#    open a new shell (or: source /etc/profile.d/devkit-env.sh) so DEVKITPRO is set
python3 tools/setup.py --get-cia-tools          # makerom + bannertool, only for the CIA

# 3. your ROM, in the checkout root, under exactly this name
cp /path/to/your/turok-usa-v1.2.z64 baserom.us.v12.z64
#    (a .v64 or .n64 dump: python3 tools/setup.py --fix-rom /path/to/dump converts it)

# 4. optional: HD textures. Download iddqd.zip in your browser from
#    https://www.moddb.com/mods/iddqd-textures/addons/iddqd  ("Download now"), leave it in ~/Downloads
#    or put it here as ./iddqd.zip. tools/hd/fetch_iddqd.sh explains the steps.

# 5. everything, from the ROM to the installable CIA, in one command
tools/build.sh all            # = pc + release; or one target: pc | 3ds | release | packs (plain: pc + 3ds)
```

Then play:

- **PC**: `build_pc/turok.sh` (a window opens on the legal screen; Esc pauses).
- **3DS**: install `build_3ds/turok.cia` with FBI ([Installing on a 3DS](#installing-on-a-3ds)). It holds everything. For the
  Homebrew Launcher use `build_3ds/turok.3dsx`, or `tools/build.sh 3ds` and copy the contents of `build_3ds/sdcard/` to the
  root of the SD card.

The first full build takes hours, nearly all of it in the packs below; they are kept, so the next one takes minutes. A pack whose
input is missing is named and left out, and the game runs without it.

`tools/build.sh` runs in stages and says what it did at each one:

| Stage | What | Without it |
|---|---|---|
| 1 prerequisites | `tools/setup.py --for <target>` | stops and prints the fix |
| 2 HD source | `tools/hd/fetch_iddqd.sh` finds and SHA-256-checks `iddqd.zip` | N64 textures only |
| 3 voice pack | `voicepack/voices.pak` from your ROM (`tools/release_voicepack.sh`, a few minutes: it builds a headless host binary to read the sound banks); the 3DS DSP plays sound from it | the 3DS mixes in software (slower on Old 3DS) |
| 4 asset packs, into `build_packs/` | see the next table | see the next table |
| 5 PC | `tools/build_port.sh` into `build_pc/`, with the packs and a link to the ROM beside it | |
| 6 3DS | `3ds`: `make -f Makefile.3ds`, then `build_3ds/sdcard/3ds/turok/` with the `.3dsx`, ROM, voice pack and packs. `release`: `build_3ds/turok.cia` and `build_3ds/turok.3dsx` with all of it inside | |

| Pack | Made by | First build | Without it |
|---|---|---|---|
| `new_models.pak`, `new_models_3ds.pak` | `tools/hd_enemies/make_model_pack.sh`: Blender sculpts 45 bodies and hands from the ROM's own models | about half an hour; kept in `~/.cache/turok_models` | the original models |
| `n64_textures.pak` | `tools/hd/make_n64_pack.sh`: every cartridge texture in the GPU's formats | 1 to 4 minutes | they decode at run time (as in the published release) |
| `hd_textures.pak` | `tools/hd/make_hd_pack.sh`, from `iddqd.zip` | about 25 minutes; kept in `~/.cache/turok_hd` | N64 textures |
| `grass_masks.pak` | `tools/ground/make_ground_pack.sh`: a headless PC build tours every level | about 2 minutes | grass pokes through what lies on it |
| `german.pak` | `tools/german/make_german_pack.sh`, from `robotsde.kpf` (`TUROK_GERMAN_SRC=/path/robotsde.kpf`, a mod for the 2015 remaster with the German cartridge's robots) and your ROM | seconds | German is text only |
| `water_cubes.pak`, `water_cubes_3ds.pak` | `tools/make_water_pack.sh`: the PC renderer bakes every stretch of water | about an hour | the medium water setting reflects only the sky |

Switches: `MODELS=0` (no new models), `N64PACK=0` (no baked N64 textures; `N64PACK=1` puts them into a release too), `HD=0` (no HD pack), `GROUND=0` (no ground detail masks), `WATERPACK=0` (no
water cubes), `WATERPACK_TOP=256` (larger cube faces for high PC resolutions; the 3DS copy stays 64x64),
`TUROK_HD_SRC=/path/iddqd.zip`, `PC_OUT=dir`,
`JOBS=n`. Logs go to `build_logs/`.

**Have an older CIA and only want HD textures?** `tools/build.sh packs` needs only the PC
prerequisites, tex3ds and numpy/Pillow; copy `build_packs/hd_textures.pak` (and, if you like,
`n64_textures.pak`) to `sdmc:/3ds/turok/`. Releases from 2.2.0 on carry the HD textures themselves.

## PC: build and run

```sh
tools/build.sh pc             # -> build_pc/turok, build_pc/turok.sh, packs beside it
build_pc/turok.sh             # play (settings, saves and the crash log land in build_pc/)
```

`build_pc/turok.sh` sets `SDL_VIDEODRIVER=x11` (SDL2's Wayland driver crashes creating the GL window on some
desktops) and starts the game in `build_pc/`, so `turok.cfg`, `turok.pak` (the game's save slots),
`turok_save.bin` (F5 quick save) and `turok_crash.log` live there.

The lower-level build, as the developers use it:

```sh
tools/build_port.sh                         # -> /tmp/turok_build/turok  (TUROK_OUT=dir to change)
GFX=egl TUROK_OUT=/tmp/tb tools/build_port.sh   # headless (EGL/GBM, no X server): captures, gates
tools/build_port.sh debug                   # -O0 + SIGSEGV/memcpy guard (prints a backtrace on a crash)
./play_level.sh                             # rebuild into /tmp/turok_sdl and play level 1 in a window
WARP=menu ./play_level.sh                   # the normal legal/title/attract flow
WARP=2000 ./play_level.sh                   # other levels: 0, 1000, 2000, ..., 8000
```

`tools/build_port.sh` compiles every file fresh on each run, on purpose (see
[Troubleshooting](#troubleshooting)). Add `TUROK_HD_SRC=<iddqd.zip>` and/or `TUROK_N64PACK=1` to make the packs
beside the binary.

Useful environment variables for the PC binary: `TUROK_ROM` (ROM path; default: beside the binary, then the
current directory), `TUROK_CFG` (settings file), `TUROK_WARP=<level>` (start in a level), `TUROK_FPS`
(present cap, 0 = v-sync), `TUROK_TICK_FPS` (logic rate, keep 30), `TUROK_MAX_FRAMES=<n>` (exit after n frames),
`TUROK_CAPTURE_FRAME=<n> TUROK_CAPTURE_PATH=x.png` (save rendered frame n as a PNG and exit; use a `GFX=egl`
build for captures, the windowed build's capture can come out black).

## 3DS: build

```sh
tools/build.sh 3ds            # the .3dsx + an SD-card folder (build_3ds/sdcard/)
tools/build.sh release        # the self-contained CIA + .3dsx
```

Or directly with make (devkitARM on PATH, or `DEVKITPRO` set):

```sh
make -f Makefile.3ds -j"$(nproc)"         # -> build_3ds/turok.3dsx (development build)
make -f Makefile.3ds native-only           # clean build + the check that no N64 display-list code is linked
make -f Makefile.3ds release TUROK_HD_SRC=/path/iddqd.zip   # -> build_3ds/turok.cia + build_3ds/turok.3dsx
```

- **The order of the functions** (`tools/func_order.txt`): the linker lays the functions that run in a frame side by side,
  because an Old 3DS has only 16 KB of instruction cache. The build says how many names of the list it still found. To make
  the list again after larger changes: `tools/func_order.py --work DIR trace`, run that program on a console, then `... list`
  (the head of the script has the details). `FUNC_ORDER=` on the make line links without it.
- The **development `.3dsx`** (`make -f Makefile.3ds`) has no RomFS: it reads the ROM, `voices.pak` and the packs
  from `sdmc:/3ds/turok/`.
- **`release`** force-cleans, builds with `TUROK_DEV=0` (no developer settings), checks the ARM11 alignment gate, and puts the ROM,
  `voices.pak` and the packs into the RomFS of both the CIA and the `.3dsx`. Called directly it makes what the published release
  is and stops if any of the five packs, the voices or the self-updater is missing; `tools/build.sh release` tells it which packs
  your inputs allow (`RELEASE_PACKS="..."`). The models come from `build_packs/new_models_3ds.pak` (`tools/build.sh packs`).
- **Version scheme**: releases are `2.<n>.0` (`RELEASE_VERSION=2.9.0 make -f Makefile.3ds release`; the
  default is in `Makefile.3ds`). The CIA **title version is `2.0.<n>`**, because makerom cannot write the minor
  field; the minor goes in the micro slot (0-15).
- The HOME-menu icon is `turok.ico` from the checkout root if you have one (git-ignored), else a plain generated
  placeholder. The animated HOME banner is committed (`banner/turok_banner.bnr`).
- What you build holds your ROM, data made from it and, with the HD pack, third-party art: keep it for your own console.
- `make archive-upload` and `archive-verify` are the maintainer's publishing steps. They refuse a release that lacks a pack or
  differs from what `release` made.

## Installing on a 3DS

You need a 3DS with custom firmware and the Homebrew Launcher (see <https://3ds.hacks.guide>). Copy files with an
SD card reader or over Wi-Fi with an FTP app such as ftpd.

**CIA (HOME menu).** Copy `build_3ds/turok.cia` to the SD card, open it in **FBI** (SD > the file > Install CIA),
then start **Turok** from the HOME Menu. The CIA carries the ROM, the voices and every pack; nothing else is needed.

**Release `.3dsx` (Homebrew Launcher).** Copy `build_3ds/turok.3dsx` to `sdmc:/3ds/turok/turok.3dsx`. It
carries the same.

**Development `.3dsx`.** Copy the contents of `build_3ds/sdcard/` to the SD root. It holds:

| SD path | What |
|---|---|
| `sdmc:/3ds/turok/turok.3dsx` | the game |
| `sdmc:/3ds/turok/baserom.us.v12.z64` | your ROM (only the development `.3dsx` reads it from here) |
| `sdmc:/3ds/turok/voices.pak` | DSP voice pack (without it the CPU mixes the sound) |
| `sdmc:/3ds/turok/n64_textures.pak` | baked N64 textures (optional) |
| `sdmc:/3ds/turok/new_models.pak` | the new models (optional): `build_packs/new_models_3ds.pak` under this name |
| `sdmc:/3ds/turok/german.pak` | the German version's robots and sounds (optional) |
| `sdmc:/3ds/turok/hd_textures.pak` | HD textures (optional) |
| `sdmc:/3ds/turok/grass_masks.pak` | ground detail masks (optional; used by **ground detail**) |
| `sdmc:/3ds/turok/water_cubes.pak` | baked water reflections (optional; used by **water mirror medium**): `build_packs/water_cubes_3ds.pak` under this name; a pack from an earlier release still works |

The game itself writes, in the same folder:

| SD path | What |
|---|---|
| `turok.cfg` | your settings ([reference](#configuration-reference)); created with the console's defaults on first boot |
| `turok.pak` | the game's save slots (the N64 Controller Pak) |
| `perf.log`, `perf.log.1` | frame stats log, only with `perf_readout 2` |
| `updater.cfg` | the self-updater switch, `checked=1` (on) or `checked=0` (never uses the network) |
| `updater.log`, `update_tmp.cia` | the updater's log and download |

**Pack lookup order on 3DS:** a pack inside the CIA/`.3dsx` RomFS first, then `sdmc:/3ds/turok/`. A pack you put
on the SD card is therefore used by any build that does not carry its own, including the published CIA, and it
survives self-updates.

## Water reflections

options > display > effects:

| Row | Values |
|---|---|
| water mirror | **off**; **low** (the scrolling sky plane); **medium** (the surroundings from baked pictures, over the sky; medium cost); **high** (the surroundings drawn a second time; the most expensive) |
| water ripple | **off**; **on** (the water surface wobbles near you); **glints** (PC only: sun sparkles) |

**water mirror high** is a real mirror: the scenery around the water is drawn a second time, as seen from under the
surface, into a small image that the water shows. Cliffs, trees and rocks stand where they should from every angle;
enemies and effects are not mirrored, and where nothing is drawn the sky shows. One water level is mirrored at a time
(the nearest); other pools in view reflect the sky.

**water mirror medium** costs little more than the sky: cube maps of the surroundings, baked for every stretch of water, are
laid over the sky reflection. A picture baked from one point cannot be right from everywhere, so it fades into the plain
sky reflection where it would bend: near your feet, looking steeply down, close to a wall. It works on every pool in view.
The cubes come from `water_cubes.pak`, which the build makes from **your ROM** with the PC renderer: `tools/build.sh` does
it in stage 4 (or `tools/make_water_pack.sh <rom> <out.pak>` alone). It needs the PC prerequisites, the i386 EGL
libraries, devkitPro's `tex3ds` and Python with numpy and Pillow, and takes about an hour the first time; it is kept until
the ROM changes (`FORCE=1` rebuilds it). Without the pack this setting looks like **water mirror low**. The pack is
derived from your ROM: keep it for yourself, never commit or publish it.

Where it goes: beside the PC binary (`build_pc/water_cubes.pak`, done by `tools/build.sh pc`); on the 3DS in
`sdmc:/3ds/turok/water_cubes.pak` (done by `tools/build.sh 3ds`) or inside a release. The PC picks 64, 128 or 256 faces by
its render height, up to what the pack holds (`WATERPACK_TOP`, default 128: about 45 MB for the whole game); the 3DS
always loads 64, so its pack holds only those (about 11 MB, cut by `tools/water_pack_cap.py`).

## HD textures (the iDDQD pack)

The HD textures come from the **iDDQD** texture pack for Turok, published on ModDB:
<https://www.moddb.com/mods/iddqd-textures/addons/iddqd>. All credit for this art goes to iDDQD.
From 2.2.0 the released CIA and 3dsx carry it, converted for the 3DS and on from the start (options > display). The
repository does not contain it: to build from source you download it yourself and the build converts it.

**Getting it (once, in a browser).** The download cannot be scripted: ModDB's `robots.txt` disallows automated
clients on its download paths (`/downloads/start/`, `/downloads/mirror/`) and the site puts a browser check in
front of its pages, and this project does not work around either.

1. Open <https://www.moddb.com/mods/iddqd-textures/addons/iddqd> (or run `tools/hd/fetch_iddqd.sh --open`).
2. Click **Download now**. The next page starts the download (if it does not, click the mirror link it shows).
   You get `iddqd.zip`, about 396 MB. Do not unzip it.
3. Leave it in `~/Downloads/`, or move it to the checkout root as `./iddqd.zip`, or run
   `tools/hd/fetch_iddqd.sh --import /path/to/iddqd.zip` (copies it to `~/.cache/turok_hd/iddqd.zip`), or set
   `TUROK_HD_SRC=/path/to/iddqd.zip`.
4. Run `tools/build.sh` again. Stage 2 finds the zip and checks it.

The script accepts only the release the texture map (`tools/hd/hd_map.tsv`) was made from:
`iddqd.zip`, 396,483,603 bytes, SHA-256 `dbecc1d65df9927ac1453504ea1449da1cbb00f85109e318f1f26c9227d949fb`.
If ModDB later serves a different file, the script says so and the build continues with N64 textures
(`TUROK_HD_ALLOW_UNVERIFIED=1` tries it anyway; textures may land on the wrong surfaces).

The first conversion encodes about 525 HD textures with `tex3ds -q high` on every core: it took 23 minutes on a
16-core Linux machine that was also busy with other work. The results are cached by content in
`~/.cache/turok_hd` (`TUROK_HD_CACHE` to move it), so later builds only repack them.

## Ground detail mask pack

The ground detail effect (`fx_ground`, options > display > effects) works without any pack. The optional `grass_masks.pak`
refines it: no blades poke through anything lying on the grass (slabs, key floors and other devices, rocks, steps,
basin floors), the grass feathers out toward dirt and stone instead of stopping at a straight triangle edge, and
under water the grass thins at the water you SEE, texel by texel at the rippled surface's own height (the
collision's water height is often a few units lower, sometimes absent). Pickups never clear the grass under them
(they are collected), and arches and overhangs leave the grass under them.

`tools/build.sh` makes it from your ROM (stage 4; `GROUND=0` skips it): a headless host build loads every level of
the cartridge and draws every grid section of it, every static and simple instance, whatever the camera would see,
then every level object (doors, key floors, platforms) still in its placed pose
(`tools/ground/make_ground_pack.sh`, `port/host/grass_bake.c`). It needs the i386 EGL/GBM libraries the headless
runs use; about two minutes, and cached until the ROM or the bake changes. The result is the same file every time
(about 2.7 MB for the retail v1.2 ROM: masks are kept only where they are not plain grass; 128 x 128 over the
900-unit floors, 64 x 64 elsewhere). Without it, or with a
pack baked from another ROM (the pack records the cartridge it came from and the game refuses a mismatch), the
ground detail simply draws without masks.

Every release carries it. For a dev build, copy `build_packs/grass_masks.pak` to
`sdmc:/3ds/turok/`. The coverage and water tables of the last bake are in `build_packs/grass_masks.report/`.

## Configuration reference

Settings live in `turok.cfg` (PC: the current directory, or `TUROK_CFG`; 3DS: `sdmc:/3ds/turok/turok.cfg`), one
`key value` per line. The options menu writes it; you can edit it by hand. Keys a platform does not use are not
written there. A missing key takes the default below.

### Display and performance

| Key | PC default | 3DS default | Values | What it does / what it costs |
|---|---|---|---|---|
| `drawdist` | `1.0000` | Old `2.0000`, New `4.0000` | 1 to max in 0.5 steps; max PC 4, Old 3DS 2, New 3DS 4 | Far clip multiplier. More scenery is drawn: the largest single cost on Old 3DS (dense scenes at 2x can fall below 30 fps). Enemies in that range are awake. |
| `framecap30` | `0` | `1` | 0/1 | Present at most every second refresh (30 fps). Steadier frame pacing; game logic is 30 Hz either way. |
| `antialias` | - | `0` | 0/1 | 2x antialiasing (options > display). The GPU fills twice the samples (5 to 7 ms a frame with the 3D on); no CPU time. |
| `wide` | - | `0` | 0/1 | 800px mode (options > display). With it on, the 3D slider DOWN switches the top screen to the 800px wide single-eye mode and the slider UP returns to stereo; the row is hidden on the Old 2DS, which cannot drive that mode. |
| `perf_readout` | `0` | `0` | 0 off, 1 on, 2 log | Frame stats in the bottom-right corner, or along the very bottom of the bottom screen when the HUD is there (`hud_bottom`); 2 also appends a line every 5 s to `perf.log` (written at pause, warp change or exit; rolls to `perf.log.1` past 256 KB). One extra draw while on. |
| `fog` | `1` | `1` | 0/1 | The stock distance haze. |
| `widescreen` | `1` | `1` | 0/1 | Hor+ widescreen; 0 = the stock 4:3 view. Slightly more geometry in view. |
| `nearclip` | `4.0000` | `4.0000` | 0.5 to 16 | Near clip plane; 16 = the N64 value (you see through walls you hug). |
| `hdtex` | `0` | `1` | 0/1 | Draw the HD pack where it has a texture. Needs `hd_textures.pak`; textures stream in on first use (memory: about 4.6 MB working set at the 256 tier on Old 3DS). |
| `fx_water` | `0` | Old `3`, New `2` | 0 off, 1 low (sky), 2 high (live mirror), 3 medium (baked) | Water reflection ([details](#water-reflections)). GPU; 2 also CPU (the scenery near the water is drawn once more, at half size, once a frame also in 3D). |
| `fx_water_warp` | `0` | `1` | 0 off, 1 on, 2 glints (PC) | The water surface wobbles near you. GPU (one copy of the picture per eye, a finer grid near the camera). |
| `fx_glow` | `0` | `2` | 0 off, 1 halos, 2 wide soft halos | Halos: each glowing sprite's own silhouette enlarged, additive through its alpha mask (animated flames get animated halos; blood never glows, red or green). Tier 2 adds a third, wider, very soft feathered halo layer that blends into nearby lit surfaces. CPU (and some GPU fill). |
| `fx_shadows` | `0` | Old `0`, New `2` | 0 round, 1 stretched from the sun, 2 the enemy's shape | Shadows under enemies. CPU. |
| `fx_lights` | `0` | `1` | 0/1 | Torches and shots light the world around them (needs `fx_glow`). CPU. |
| `fx_rays` | `0` | `1` | 0/1 | Sun rays past trees and rocks. GPU. |
| `new_models` | `0` | `1` | 0/1 | The rounder, skinned models: enemies, Turok, his hands and the animals. Needs `new_models.pak` (inside every release). |
| `model_lod_close`, `model_lod_mid` | `0.0500` | `0.4500`, `0.1500` | share of the view's height | How tall a model must stand on the screen to be drawn with the full or the middle version of its new model; smaller ones use the original. Not in the menu. |
| `model_lod_max` | `32` | `3` | 0 to 32 | How many new models may be drawn at their full version at once. Not in the menu. |
| `language` | `0` | `0` | 0 english, 1 french, 2 spanish, 3 italian, 4 german | The language of the text (options > display). German is also the game as sold in Germany: every human but Turok is a robot, no blood, other cries. Text and blood change at once, robots and sounds from the next level load. The robots are always the original ones, also with `new_models 1`. They need `german.pak`; without it German is text only. |
| `fx_sunlight` | `0` | `3` | 0 stock, 1 low, 2 mid, 3 high | Stronger sun shading in sunlit levels. Applied when a level loads; no per-frame cost. |
| `fx_heat` | `0` | `3` | 0 off, 1 low, 2 medium, 3 high | Heat warp over lava and torches. GPU (one copy of the picture per eye). |
| `fx_ground` | `0` | Old `0`, New `1` | 0/1 | Ground detail: four alpha-tested layers over the grassy ground, swaying in the wind, thinned under the water and faded out with distance. CPU and GPU (fill). Applies fully from the next level load. The old key name `fx_grass` is still read. With the optional `grass_masks.pak` ([below](#ground-detail-mask-pack)) it also stays off objects lying on the grass and follows the visible water. |

The effects **preset** row is not stored: it sets the rows above (low = shadows + heat 1; medium = low + baked water,
heat 2, sunlight 1; high = everything at its top level, water at "water mirror high" with the ripple
on) and shows "custom" when they match no preset.

### Input, sound, 3DS screens

| Key | Platform | Default | What it does |
|---|---|---|---|
| `walk_default` | both | `0` | 1 = start in walk mode instead of run |
| `recenter_look` | both | `1` | 1 = the view eases back to the horizon when you let go of look |
| `music` | both | `1` | music on/off |
| `music_volume`, `sfx_volume` | both | `180`, `255` | the options screen's volumes, 0 to 255 |
| `hud_opacity` | both | `255` | "opacity": how solid the health, lives and ammo are drawn, 0 to 255 |
| `look_sensitivity`, `move_sensitivity` | both | `100` | the two sticks, 0 to 255 |
| `right_handed` | 3DS | `1` | 0 = the left-handed button layout |
| `blood` | both | `1` | 0 off, 1 red, 2 green |
| `difficulty` | both | `1` | the title's skill row: 0 easy, 1 normal, 2 hard. A saved game keeps its own |
| `crosshair` | both | `0` | 1 = a small crosshair in the middle of the view, along which shots fly, 2 = a white dot (options > display). Hidden with the knife and the tomahawk, in cutscenes and menus, and under the PC's map. In the 3DS's 3D it stands out in the world, not at the glass. |
| `mouse_sensitivity` | PC | `6.00` | mouse-look speed |
| `mouse_invert` | PC | `0` | 1 = invert mouse pitch |
| `window_width`, `window_height` | PC | `1600`, `900` | window size (the options menu offers presets and "desktop") |
| `fullscreen` | PC | `0` | 1 = borderless desktop fullscreen (Alt+Enter toggles) |
| `gamepad` | PC | `1` | 0 = ignore a connected controller (for a drifting stick) |
| `audio_voices` | PC | `0` | 1 = the voice-pack playback path on PC (`TUROK_VOICEPACK`); the 3DS always uses the DSP voice pack when present |
| `invert_look` | 3DS | `1` | 1 = push the look stick up to look down |
| `swap_sticks` | 3DS | `0` | 0 = C-stick moves, Circle Pad looks; 1 = swapped. On an Old 3DS it counts with touch aiming on: 1 = the Circle Pad moves |
| `touch_aim` | 3DS | `0` | 1 = [touch aiming](#touch-aiming-3ds) (options > gamepad) |
| `touch_sensitivity` | 3DS | `5` | touch aiming's speed, 1 to 10 ("aim speed" in options > gamepad); at 5 a drag across the whole screen turns about 137 degrees |
| `gyro_aim` | 3DS | `0` | 1 = [gyro aiming](#gyro-aiming-3ds) (options > gamepad) |
| `gyro_sensitivity` | 3DS | `5` | its speed, 1 to 10 ("gyro speed" in options > gamepad); at 5 the view turns as far as the console |
| `stereo_strength` | 3DS | `2.0000` | 3D depth (the menu's low / med / high / max) |
| `stereo_deep` | 3DS | `1` | The 3D style (options > display). 1 = deep, as in the Forsaken port; 0 = classic, the shallow 3D of the first releases. The title, cutscenes and credits are always classic. |
| `hud_bottom` | 3DS | `1` | 1 = health, lives and ammo along the top of the bottom screen, with or without the map; 0 = on the top screen, as on the N64 (options > display) |
| `map_style` | 3DS | `0` | bottom-screen map: 0 = outlines, 1 = outlines over the floors (the map's square button) |
| `map_zoom` | 3DS | `3` | bottom-screen map zoom step, 0 = whole level .. 5 = closest (the map's + / - buttons) |
| `bind_<action>`, `bind_<action>2` | PC | see [Controls](#controls) | keyboard/mouse bindings: `key:<name>`, `mouse1`-`mouse5`, `wheelup`, `wheeldown`, `none` |
| `pad_<action>` | both | see [Controls](#controls) | gamepad / 3DS buttons: `a b x y l r zl zr start select dup ddown dleft dright none` |

Actions: `forward back strafe_left strafe_right fire jump map walk weapon_next weapon_prev`, and on PC also
`pause quicksave quickload`. START (3DS) and Esc (PC) always pause and cannot be rebound.

**Developer settings** (`debug`, `warp`, `fps`, `tick`, profiling switches) live in a separate `turok.dev.cfg`
beside `turok.cfg` and are read only by developer builds (`TUROK_DEV=1`, the default for `tools/build_port.sh`
and `make -f Makefile.3ds`); a `release` build ignores them. `debug 1` on 3DS writes `sdmc:/3ds/turok/boot.log`.
`force_slider` (3DS) holds the 3D slider without touching it for profiling and bring-up: `-1` (default) reads the
real slider, `0` forces it DOWN (mono; with `wide 1` the 800px single-eye target), `1` forces it UP (stereo).

## Controls

### PC: keyboard and mouse (defaults; options > controls remaps them)

| Action | Keys |
|---|---|
| Move | W A S D |
| Look | mouse (arrow keys turn/look without a mouse) |
| Fire | left mouse button, Left Ctrl |
| Jump | right mouse button, Space |
| Next / previous weapon | mouse wheel up / down |
| Ammo type (tek bow, shotguns) | Q |
| Walk/run toggle | E |
| Map | Tab, M |
| Pause / menu | Esc (fixed), Enter |
| Quick save / quick load | F5 / F9 |
| Fullscreen | Alt+Enter |

### PC: gamepad (SDL game controller)

Left stick move, right stick look, D-pad move, right trigger fire, A jump, RB / LB next / previous weapon,
X walk toggle, Y ammo type, Back map, Start pause. Remap in options > gamepad.

### 3DS (defaults; options > gamepad remaps every action except START)

| Action | Old 3DS | New 3DS |
|---|---|---|
| Look (turn, up/down) | Circle Pad | Circle Pad (or the C-stick with `swap_sticks 1`) |
| Move (analog) | | C-stick |
| Forward / back / strafe left / strafe right | X / B / Y / A | X / B / Y / A |
| Fire | R | R |
| Jump | L | L |
| Next / previous weapon | D-pad up / down | D-pad up / down |
| Walk/run toggle | D-pad left | D-pad left |
| Ammo type (tek bow, shotguns) | D-pad right | D-pad right |
| Map | SELECT or a tap on the bottom screen, see [Map](#map-3ds) | SELECT or a tap |
| Look with [touch aiming](#touch-aiming-3ds) on | drag on the bottom screen, or the stick as before | the same |
| Look with [gyro aiming](#gyro-aiming-3ds) on | turn the console, or the stick as before | the same |
| Pause / menu | START (fixed) | START |

In menus: D-pad to move and change sliders, A to choose, B to go back. While rebinding a button, touch the left
half of the bottom screen to cancel or the right half to clear the binding.

### Touch aiming (3DS)

Options > gamepad > "touch aim". **Drag** anywhere on the bottom screen to turn and look up or down. The view follows the
stylus or thumb exactly: it does not jump where you touch down, and it stays where it is when you lift. "invert look" is
for the stick alone. The sticks keep their places; to move with the Circle Pad while the other hand is on the screen, set
"move circle pad" in the options. A push of the look stick up or down and letting go levels the view ("recenter view").

The bottom screen is either the aiming pad or the map. The **map button** in its top right corner opens the map; the map's
**x**, in the same corner, goes back to aiming (SELECT does both). The map keeps its own touches while it is open: drag to
pan, buttons to zoom. Only a tap on the button opens it: a drag never does, wherever it starts or ends.

### Gyro aiming (3DS)

Options > gamepad > "gyro aim". Turning the console left, right, up or down turns the view, as far as the console at the
middle "gyro speed". It adds to the sticks and to touch aiming and rests in menus and cutscenes. The sensor is not perfectly
still: the game learns its resting value while the console lies quiet. If the view ends up tilted, a push of the look stick
up or down levels it.

<!-- MAP-CONTROLS: the bottom-screen touch map (feat/bottom-map-v2). Keep this section and the Map / Walk rows
     above in step with port/src/common/10_mapview.inc and turokPadSetDefaults (config.c). -->
### Map (3DS)

**Tap** the dark bottom screen (with [touch aiming](#touch-aiming-3ds) on, its map button), or press the map button (**SELECT** by default), to fade the map in. A second press of
the button, or the map's **x**, fades it out. Nothing of the map is drawn on the top screen, and it stays up in the
pause menu if it was open. The PC keeps the classic top-screen overlay.

- **Drag** on the map to pan.
- **+** / **-** zoom in and out (`map_zoom`, 0 = whole level .. 5 = closest).
- The **arrow** button, or a **double tap** on the map, recentres on the player and follows again.
- The **square** button switches between outlines and outlines over the floors (`map_style`).
- **x** closes the map.

Walk/run moved from SELECT to **D-pad left** when SELECT became the map button. A `turok.cfg` written by an
earlier build keeps its saved `pad_*` bindings until options > gamepad > defaults. An old `map_bottom` line is
ignored (the pause menu's map classic / map on bottom row is gone; the 3DS map is always on the bottom screen).
<!-- /MAP-CONTROLS -->

## Architecture

```text
Original Turok engine (src/PR/tengine, C, ~137K lines; logic unchanged, platform gates only)
   |  stages native draws in stream order: sections, actors, particles, sky, HUD, map
   v
tgfx HAL (port/include/turok_gfx.h; shared logic port/src/tgfx_common.c + port/src/common/*.inc)
   |  materials, matrices, fog/lights/depth captured per draw; replayed per frame (per eye in stereo)
   +--> PC:  OpenGL backend   port/src/tgfx_gl.c  (+ port/src/gl/*.inc)
   +--> 3DS: Citro3D backend  port/src/tgfx_c3d.c (+ port/src/c3d/*.inc), vendored citro3d in lib/citro3d
```

The original source is compiled for both machines; everything new sits behind it, in `port/` ([map of the folder](port/README.md)).

### The renderer

- **No display lists.** The game used to write N64 display lists; now it stages native draws, each with a material worked out from the
  game's own combiner and render-mode choices, and `turokGfxRun` replays the list. No interpreter is linked
  (`tools/check_no_fast3d.sh` checks it). Full description: [`docs/GBI_FREE_SPEC.md`](docs/GBI_FREE_SPEC.md).
- **Retained meshes and materials.** A level section's mesh is built once, when the game unpacks it, and lives as long as the game
  keeps the section. On the 3DS a material's GPU settings are compiled once from the N64 combiner into the PICA200's six texture
  stages; a changed state is the only thing sent again.
- **All transforms on the GPU**: one PICA200 vertex program does transforms, lights, fog, texture coordinates, skinning, grass, heat and
  water; the PC has the same formulas in GLSL, and tests compare the two.
- **Stereo without drawing twice.** The frame is recorded once. The right eye submits the left eye's finished GPU command list again
  with one changed vertex uniform, so the 3D costs the CPU next to nothing.
- **Reversed depth** on the 3DS: far is 0, near is 1, which keeps the PICA's 24-bit depth exact to the horizon at 4x distance.
- **Culling before the work**: a section outside the view is dropped before its texture is decoded or its material built. Far scenery
  runs on a budget, nearest first.
- **Memory**: textures and meshes have owners and leave with them at a frame boundary, never under the GPU; one lock guards the
  3DS's linear heap, which libctru leaves unguarded.

### The effects

Seams in [`port/include/turok_fx.h`](port/include/turok_fx.h); one file each in `port/src/common/09_*.inc`.

| Effect | How it is done |
|---|---|
| Live mirror water | The static scenery is drawn once more by a camera mirrored at the water, into a small image that both eyes share |
| Baked mirror water | Cube maps made at build time, one per stretch of water, looked up toward a box fitted to the real shore |
| Ground detail | Four alpha-tested shells over the grass, cut into blades by a noise texture, thinned by baked masks and by the water |
| Shaped shadows | Each near enemy is drawn as seen from its light into a small image, which then darkens the pieces of the world behind him, as far as the first wall |
| Flame light | The pieces of the world within reach of the three nearest flames are drawn again with the light's falloff |
| Glow | The flame's own picture, enlarged through its alpha mask, hidden by what stands in front of it |
| Sun shafts | What the frame still shows of the open sky round the sun is smeared away from it over a small image |
| Heat haze, ripples | One copy of the picture per eye, sampled with an offset worked out per vertex: the PICA200 has no pixel shaders |
| Sunlight | A level's lighting is baked again, once, into render-only copies of its vertices |

### Models, textures, sound

- **Models.** Blender welds a creature's separate parts into one closed surface, sculpts and unwraps it and bakes the original
  textures onto it. The GPU blends two bones per vertex, up to 19 bones a draw, so an enemy is one draw per material instead of one
  per part. On the 3DS a body has 700 to 2,400 triangles near, about half at mid range and the original beyond; the PC's have 8,000
  to 20,000. A worker thread reads them.
- **Textures** (`port/src/common/08_hdtex.inc`): per texture, HD pack, else baked N64 pack, else the N64 decode at run time. The packs
  are ETC1 with mipmaps. A reader thread streams them and the original shows until one arrives, so nothing is ever blank.
- **Sound.** The original sequences and sound banks run through the game's own synthesizer. On the 3DS its voices play on 23 channels of
  the sound DSP, converted to the DSP's format in `voices.pak`; the audio thread runs on another processor core and the CPU mixes only the
  reverb. The PC mixes in software.

### Rules the code keeps

- **Effects never change the game.** No effect, pack or option writes game state, draws a random number or touches the cartridge cache.
  A per-tick hash of the game's state, with the feature off and on, proves it (see [Testing](#testing)).
- **Written for the Old 3DS's ARM11**: no `double` in the 3DS build, no float-to-int conversion, float branch or integer division in hot
  loops, no misaligned access; gates read the compiled code for all of it.
- **Game time follows the clock.** Under load the game drops frames instead of slowing down.

The former port, which drew the N64 display lists through Fast3D, is the tag `archive/legacy-port`. The branch
`hw-soak` is the hardware test harness and is never merged into `master`.

## Testing

```sh
tools/check.sh                                  # the cheap gates (needs a 3DS build in build_3ds)
tools/check.sh --full --base-bin /tmp/base/turok # + the host behaviour gates, base binary vs this tree
tools/check.sh --help                           # every gate and what it protects
```

The cheap gates: the comment/getenv/cfg-key budget, the ARM11 misaligned-access contract, no N64 rasteriser in
the 3DS ELF, the ARM11/VFP hot-path rules (no `double`, no float-to-int or float-compare branches, no runtime
integer divide in hot loops), the code conventions, no GBI command emitted by any game file, the hardware-harness
markers, and the `tools/test_*` fixtures.

`--full` adds, comparing a base binary with this tree (both `GFX=egl` host builds):

| Gate | Protects |
|---|---|
| `golden` | every reference scene's PNG is byte-identical (`tools/golden_capture.sh`) |
| `dettick` | the game is deterministic and unchanged: the per-tick state hash stream and frames at levels 0/2000/6000 (`tools/dettick_ab.sh A B`) |
| `selftest` | the renderer's cull/stage self-tests |
| `deathtest` | every death ends in the next life or game over; death cinematics play once |
| `farvis` | nothing in view vanishes at mid distance (the 3DS far-clip split) |
| `heatcap` | the heat warp keeps alpha, changes few pixels, no smear or seam |
| `fcast` | no float-to-int conversion overflows |

`--full` needs a GPU render node or Mesa's software EGL. It takes a while.

`tools/dettick_ab.sh A B` alone answers "did my change alter the game?": exit 0 means the state hash stream and
the captured frames are identical. Run it with `A == B` first to show the mode is deterministic on your machine.

The 3DS build also runs headless in the Mandarine emulator with `tools/ralph_emu_check.sh` (BOOT_OK verdict).

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `make` (PC) skips files you changed, or links old objects | Timestamps on network file systems (NFS) are unreliable. Use `tools/build_port.sh` / `tools/build.sh`, which recompile everything into a local directory every time. For the 3DS, `make -f Makefile.3ds clean` (or `native-only`) before trusting a build. |
| A changed `-D` flag (`TUROK_DEV`, ...) seems ignored on 3DS | 3DS objects are keyed by path, not flags: clean-build after changing a define. |
| `[romdata] FATAL: no retail ROM (baserom.us.v12.z64) ...` | The ROM is missing or misnamed. Put it in the checkout root (PC: or beside the binary, or `TUROK_ROM=`); 3DS development `.3dsx`: `sdmc:/3ds/turok/baserom.us.v12.z64`. `tools/setup.sh` checks it. |
| `cannot find -l:libSDL2-2.0.so.0` / `skipping incompatible` / `-m32` errors | The 32-bit libraries are missing: `tools/setup.sh` prints the exact packages (and `dpkg --add-architecture i386`). |
| The PC window crashes on start (Wayland desktop) | Use `build_pc/turok.sh` or `SDL_VIDEODRIVER=x11`. |
| `[hdpack] NOT BUILT: ...` | Says why: no zip, wrong hash, no tex3ds, no numpy/Pillow. The build continues with N64 textures. |
| `fetch_iddqd.sh` says the hash does not match | Not the release the map was made for. Download it again from ModDB, or `TUROK_HD_ALLOW_UNVERIFIED=1`. |
| The options say "n64 textures raw" | No `n64_textures.pak` was found: the textures decode at run time (works; slower first use). |
| A/B measurements on a console disagree with expectations | A pack left on the SD card (`sdmc:/3ds/turok/hd_textures.pak`, `n64_textures.pak`) is used by every build that does not carry its own. Remove stale packs before comparing builds. |
| `[release] ABORT: the self-updater is not compiled in` | `sudo dkp-pacman -S 3ds-curl 3ds-mbedtls` and `git submodule update --init`. |
| `[release] FAIL: voices.pak did not reach the RomFS` | The voice pack needs the headless PC build (i386 EGL/GBM): see `tools/setup.sh --for release`. |
| `make: tools/3ds-cia/makerom: No such file` | `python3 tools/setup.py --get-cia-tools`. |
| The game crashed on PC | `turok_crash.log` (beside where you started it) has the backtrace; `tools/build_port.sh debug` gives a richer one. |
| Running the Mandarine emulator | Run it on a private X display (Xvfb), not your desktop session; `tools/ralph_emu_check.sh` does this for you. |
| No GPU (WSL, CI) for headless runs | `GFX=egl` falls back to Mesa's surfaceless software renderer (`LIBGL_ALWAYS_SOFTWARE=1` forces it). |

### Other systems

- **Windows**: use WSL2 with Ubuntu and follow the Linux steps. Copy the 3DS files out through `\\wsl$\`.
- **macOS**: the PC build is not possible (no 32-bit x86 toolchain). devkitPro runs on macOS, so
  `make -f Makefile.3ds` (the development `.3dsx`) may work, but the voice pack and `release` need the Linux PC
  build. Untested.
- **Fedora / Arch**: `tools/setup.sh` prints the equivalent package names; the build scripts assume Debian's
  multiarch paths (`/usr/lib/i386-linux-gnu`). Untested.

## Credits and legal

*Turok: Dinosaur Hunter* and its game data are the property of their respective rights holders. This is an
unofficial, non-commercial homebrew port based on the original engine source; it is not affiliated with or
endorsed by Acclaim, Iguana Entertainment, Nintendo, or the current rights holders.

- **Game data**: the ROM is supplied by you, from your own cartridge. This project does not provide one or link to
  one, and the repository contains no game data. The voice pack and the baked texture pack are derived from your
  ROM on your machine; do not share them.
- **HD textures**: the work of **iDDQD**, published on ModDB
  (<https://www.moddb.com/mods/iddqd-textures/addons/iddqd>). The released CIA and 3dsx include them, converted for
  the 3DS; the repository does not. They are not covered by this project's license. Thank you, iDDQD.
- **German version's robots**: the figures and sounds come from the mod **German Version Robots** for the 2015 remaster,
  published on Turok Sanctum (<https://turoksanctum.com/download/german-version-robots/>; no author is named there). The
  remodelled ones are built from it. The released CIA and 3dsx include them, converted; the repository does not. Thank you.
- **Third-party code**: libultra headers (`lib/ultralib`), citro3d (`lib/citro3d`, see its `PROVENANCE.md`),
  glad, and the 3ds-updater submodule, each under its own license.

Port and renderer work © 2026 Colby Shores, licensed under the [MIT License](LICENSE).
