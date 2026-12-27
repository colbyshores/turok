#!/bin/bash
# build_port.sh — reproducible PC host build for the Turok port.
#
# WHY THIS EXISTS: the repo lives on an NFS mount whose timestamps are unreliable, which
# defeats `make` (it skips rebuilds of changed files, linking stale objects — e.g. a cart.h
# ORDERBYTES change silently not taking). This script compiles EVERY TU fresh to a LOCAL
# (non-NFS) object dir and links there, sidestepping the staleness entirely.
#
#   tools/build_port.sh            # build -> $OUT/turok
#   tools/build_port.sh asan       # AddressSanitizer build (note: 32-bit ASan may not init)
#   tools/build_port.sh debug      # -O0 + SIGSEGV/memcpy guard wrapped in
#   tools/build_port.sh fcast      # reports every float->int conversion that overflows (tools/fcast_census.sh)
#   TUROK_MAX_FRAMES=8 $OUT/turok   # run headless, bounded
#
# Debugging note: gdb can't unwind through the hand-written asm memcpy, and 32-bit ASan
# aborts in its own init here. The reliable tool is port-side instrumentation: romPiRead
# logs every DMA (dst/devAddr/nbytes) and bounds-checks vs cartdata; the optional memcpy
# wrapper (--wrap) installs a SIGSEGV handler that prints the fault addr + last copy +
# backtrace. Map addresses with: addr2line -f -e $OUT/turok 0x<addr>.

set -e
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
OUT="${TUROK_OUT:-/tmp/turok_build}"          # LOCAL dir — never on NFS
OBJ="$OUT/obj"
rm -rf "$OBJ"          # clean every build — we compile all TUs fresh anyway (NFS staleness),
mkdir -p "$OBJ"        # and this avoids a stale debug zz_guard.o leaking into a release link.

MODE="${1:-release}"
GFX="${GFX:-sdl2}"         # sdl2 = hidden-window HARDWARE GL via X display (fast, DEFAULT, like Perfect Dark)
                           # egl = headless HARDWARE GL via GBM render node (no X server; fast, reliable)
case "$GFX" in
  egl)    GFX_DEF="-DGFX_USE_EGL";    GFX_SRC="gfx_egl";    GFX_LIB="-l:libEGL.so.1 -l:libGL.so.1 -l:libgbm.so.1" ;;
  sdl2)   GFX_DEF="-DGFX_USE_SDL2 -I/usr/include/SDL2 -I/usr/include/x86_64-linux-gnu -D_REENTRANT";
          GFX_SRC="gfx_sdl2";
          GFX_LIB="-L/usr/lib/i386-linux-gnu -l:libSDL2-2.0.so.0 -l:libGL.so.1" ;;
  *) echo "unknown GFX=$GFX (use sdl2|egl)"; exit 1 ;;
esac
OPT="-O1"; SAN=""; WRAP=""; EXTRA_OBJ=""
case "$MODE" in
  debug) OPT="-O0 -fno-omit-frame-pointer" ;;
  asan)  OPT="-O0 -fno-omit-frame-pointer"; SAN="-fsanitize=address" ;;
  ubsan) OPT="-O1 -fno-omit-frame-pointer"; SAN="-fsanitize=alignment" ;;  # ARM11 alignment pre-flight (recover-mode; lists all sites)
  fcast) OPT="-O1 -fno-omit-frame-pointer"; SAN="-fsanitize=float-cast-overflow -fsanitize-recover=all" ;;  # tools/fcast_census.sh
esac

# VERIFY_CFLAGS: verification builds only (tools/verify_identical.sh sets TUROK_VERIFY_BUILD=1 with it).
# It pins __LINE__/__FILE__ so a cleanup can be proven object-identical; it must never reach a shipped
# binary, so any other build refuses it.
if [ -n "${VERIFY_CFLAGS:-}" ] && [ "${TUROK_VERIFY_BUILD:-}" != 1 ]; then
  echo "build_port.sh: VERIFY_CFLAGS is only accepted from tools/verify_identical.sh" >&2; exit 1
fi
OPT="$OPT ${VERIFY_CFLAGS:-}"

# TUROK_DEV (port/include/turok_dev.h): 1 = developer build (default; the gate tools need it), 0 = what
# ships (turok.dev.cfg and the DEV config keys compiled out).
DEV_D="-DTUROK_DEV=${TUROK_DEV:-1}"

GAME_D="-DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -D_MIPS_SZLONG=32 -DF3DEX_GBI -D_FINALROM -DNDEBUG $DEV_D"
GAME_I="-Isrc/PR/tengine -Ilib/ultralib/include -Ilib/ultralib/include/PR -Iport/include"
PORT_I="-Ilib/ultralib/include -Ilib/ultralib/include/PRinternal -Iport/include"
GU_I="$PORT_I -Ilib/ultralib/include/PR"
WARN="-w -fcommon -fno-builtin -fno-strict-aliasing -fno-stack-protector -fno-pie -Wno-implicit-function-declaration -Wno-int-conversion"
FI="-include port/include/turok_port.h"
CC="gcc -m32 $OPT -g $SAN"

echo "[build] mode=$MODE out=$OUT dev=${TUROK_DEV:-1}"

# Game TUs.
ng=0
for f in src/PR/tengine/*.c; do
  b=$(basename "$f" .c)
  $CC $GAME_D $GAME_I $FI $WARN -c "$f" -o "$OBJ/$b.o"; ng=$((ng+1))
done
echo "[build] game TUs: $ng"
# The engine takes an actor's variety and a particle's random picture from their addresses, so a build whose variables
# lie elsewhere plays differently. A developer build keeps the memory pool (the actors) and engine_app (the particles)
# at one address: two builds of the same game give the same pictures and states (tools/golden_capture.sh, dettick_ab.sh).
POOL=
if [ "${TUROK_DEV:-1}" != 0 ]; then
  for v in mempool:dynamic_memory_pool tengine:engine_app; do
    o="$OBJ/${v%:*}.o"
    $CC $GAME_D $GAME_I $FI $WARN -fno-common -fdata-sections -c "src/PR/tengine/${v%:*}.c" -o "$o"
    objcopy --rename-section ".bss.${v#*:}=.pool,alloc" "$o"
  done
  POOL="-Wl,--section-start=.pool=0x40000000"
fi

# Port layer (turok_gfx.c needs the fast3d headers too).
for f in port/src/*.c port/src/effects/*.c port/src/effects/gl/*.c; do
  b=$(basename "$f" .c)
  $CC -DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -DF3DEX_GBI -DNDEBUG $DEV_D $GFX_DEF $PORT_I -Iport/fast3d -Iport/fast3d/shaders $WARN -c "$f" -o "$OBJ/port_$b.o"
done
# Host developer tools linked into a dev build only (port/host/: never in a 3DS build or a TUROK_DEV=0 build):
# the ground-detail mask bake (port/include/turok_grassbake.h).
if [ "${TUROK_DEV:-1}" != 0 ]; then
  for f in port/host/*.c; do
    b=$(basename "$f" .c)
    $CC -DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -DF3DEX_GBI -DNDEBUG $DEV_D $GFX_DEF $PORT_I $WARN -c "$f" -o "$OBJ/host_$b.o"
  done
fi
# turok's OWN libaudio (turoksnd/abi) — the real synth + CSP music player (M4 audio). Compiled against
# the GAME's libaudio.h (PR before buildss) so the game + lib share one ABI; buildss only supplies em.h
# (it exists nowhere else). All 105 TUs compile -m32.
TSND_I="-Ituroksnd/abi -Ilib/ultralib/include/PR -Ilib/ultralib/include -Ituroksnd/abi/buildss -Iport/include"
nta=0
for f in turoksnd/abi/*.c; do
  b=$(basename "$f" .c); $CC -DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -D_MIPS_SZLONG=32 -DF3DEX_GBI -DNDEBUG $TSND_I $WARN -c "$f" -o "$OBJ/tsnd_$b.o"; nta=$((nta+1))
done
echo "[build] libaudio TUs: $nta"
# libultra gu (matrix utils).
for f in mtxutil ortho perspective lookat; do
  $CC -DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -DF3DEX_GBI -DNDEBUG $GU_I $WARN -c port/src/gu/$f.c -o "$OBJ/gu_$f.o"
done
# The window and OpenGL layer (C++20).
F3D_D="-DPLATFORM_PORT=1 $GFX_DEF -D_LANGUAGE_C=1 -DF3DEX_GBI -DNDEBUG $DEV_D"
F3D_I="-Ilib/ultralib/include -Iport/fast3d -Iport/fast3d/shaders -Iport/include"
# Native-only: the interpreter (gfx_pc) and combiner compiler (gfx_cc) were
# deleted; port/src/tgfx_frame.c provides the frame lifecycle instead.
F3D_LIST="gfx_opengl $GFX_SRC"
for f in $F3D_LIST; do
  g++ -m32 -std=gnu++20 $OPT -g $SAN $F3D_D $F3D_I -w -fno-pie -c port/fast3d/$f.cpp -o "$OBJ/f3d_$f.o"
done
gcc -m32 $OPT -g $SAN -Iport/fast3d -w -fno-pie -c port/fast3d/glad/glad.c -o "$OBJ/f3d_glad.o"

if [ "$MODE" = debug ] || [ "$MODE" = asan ]; then
  # remembers the last block copy for the crash report (see port/tools/memcpy_guard.c)
  if [ -f port/tools/memcpy_guard.c ]; then
    gcc -m32 -O0 -g -fno-pie -c port/tools/memcpy_guard.c -o "$OBJ/zz_guard.o"  # picked up by the glob
    WRAP="-Wl,--wrap=memcpy,--wrap=memmove,--wrap=bcopy"
  fi
fi

# Link with g++ (the C++ runtime of the window layer).
# The 32-bit libs ship only as versioned .so (no -dev symlinks), so link them by exact name.
GLLIBS="-L/usr/lib/i386-linux-gnu $GFX_LIB"
g++ -m32 $SAN -no-pie -fno-pie -rdynamic $WRAP $POOL "$OBJ"/*.o $GLLIBS -lm -lpthread -o "$OUT/turok"
echo "[build] linked -> $OUT/turok"

# The optional HD texture pack (tools/hd/make_hd_pack.sh), beside the binary where the game looks for it.
# TUROK_HD_SRC=<iddqd.zip>; without it the build has the N64 textures only and says so.
tools/hd/make_hd_pack.sh "${TUROK_HD_SRC:-}" "${TUROK_ROM:-$ROOT/baserom.us.v12.z64}" "$OUT/hd_textures.pak"
# The optional baked N64 pack (tools/hd/make_n64_pack.sh): TUROK_N64PACK=1 builds it from the ROM beside the binary.
# Off by default: the golden captures and the gate binaries are the runtime-decode arm.
if [ "${TUROK_N64PACK:-0}" = 1 ]; then
  tools/hd/make_n64_pack.sh "${TUROK_ROM:-$ROOT/baserom.us.v12.z64}" "$OUT/n64_textures.pak"
else
  rm -f "$OUT/n64_textures.pak"
fi
