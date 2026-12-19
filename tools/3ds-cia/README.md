# 3DS CIA packaging tools

`make -f Makefile.3ds cia` (and `release`) builds an installable **`build_3ds/turok.cia`** (HOME-menu app) in
addition to the `.3dsx`. It needs two third-party tools that are **not** in devkitPro and are **not committed**
(binaries, licensing, platform-specific). They go in this directory:

| tool         | what it does                                  | where to get it |
|--------------|-----------------------------------------------|-----------------|
| `makerom`    | ELF + RSF + icon + banner → CIA               | https://github.com/3DSGuy/Project_CTR/releases (`makerom-v0.19.0-ubuntu_x86_64.zip`) |
| `bannertool` | PNG → SMDH icon                               | https://github.com/carstene1ns/3ds-bannertool/releases (`bannertool-1.2.3-linux.tar.gz`) |

On Linux x86_64, from the repo root:

```sh
python3 tools/setup.py --get-cia-tools     # downloads both, checks their SHA-256, installs them here
```

or by hand:

```sh
mkdir -p tools/3ds-cia && cd tools/3ds-cia
curl -sL https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-ubuntu_x86_64.zip -o m.zip && unzip -o m.zip && chmod +x makerom
curl -sL https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3-linux.tar.gz | tar xz --strip-components=1
chmod +x bannertool
```

## Inputs
- `baserom.us.v12.z64` (repo root, user-supplied) — the retail ROM. **Bundled into the RomFS** of the CIA and
  of the release `.3dsx`, so both are self-contained (the game reads `romfs:/baserom.us.v12.z64`). Override the
  source with `CIA_ROM=`. The development `.3dsx` (`make -f Makefile.3ds`) has no RomFS and reads the SD-card ROM.
- `turok.ico` (repo root, optional, user-supplied, git-ignored) — **HOME-menu icon** art. The build picks the
  largest frame of the multi-size `.ico` and downscales it to **48×48** (a plain `.png`/`.jpg` works too:
  `CIA_ICON=`). Without it the build generates a plain placeholder icon.
- The **HOME banner** is the animated banner committed at `banner/turok_banner.bnr` (built by `banner/`).
- `voicepack/voices.pak` — built from the ROM by `tools/release_voicepack.sh` when missing.

The CIA's title gets a **distinct unique-id** (`APP_UNIQUE_ID = 0xf7053`, title ID `000400000F705300`) so it
doesn't collide with other homebrew on the template default `0xff3ff`, and the SMDH is built `visible` (else
HOME hides an installed title).

## Build
```sh
make -f Makefile.3ds            # the .3dsx (and the .elf the CIA needs)
make -f Makefile.3ds cia        # -> build_3ds/turok.cia
make -f Makefile.3ds release    # clean build, TUROK_DEV=0, CIA + self-contained .3dsx (what ships)
```
Spec: [`port/3ds/turok.rsf`](../../port/3ds/turok.rsf) (committed). App metadata / unique-id are Makefile vars
(`APP_TITLE`, `APP_UNIQUE_ID`, etc.) — override on the make command line if needed. ImageMagick (`convert`,
`identify`) does the resize; override `CONVERT=` if it's elsewhere.
