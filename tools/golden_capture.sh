#!/usr/bin/env bash
# golden_capture.sh -- one deterministic picture per scene on the PC (headless GL), to compare two builds with.
#
# TUROK_TICK_FPS=0 TUROK_FPS=0: one logic step per rendered frame and no wall clock, so the same binary gives the
# same bytes on every run, and developer builds keep the game's memory pool at one address (tools/build_port.sh), so
# two builds do too. The scenes steer the game through the hooks of src/PR/tengine/qa_dev.c and
# TUROK_FAKEINPUT (port/src/input.c).
#
# Usage:
#   tools/golden_capture.sh                    # build GFX=egl then capture all scenes
#   tools/golden_capture.sh --no-build         # reuse $TUROK_OUT/turok if present
#   tools/golden_capture.sh --bin /path/turok  # use a specific binary (skips build)
#   tools/golden_capture.sh --out DIR          # target dir (default /tmp/turok_golden)
#   tools/golden_capture.sh --only w0,sun      # capture a subset
#   ROM=/path/other.z64 tools/golden_capture.sh
#
# Requires: the retail ROM at ./baserom.us.v12.z64, EGL (a GPU render node, or LIBGL_ALWAYS_SOFTWARE=1
# for Mesa's software renderer; no X server) and ImageMagick `convert` (re-encodes the PNGs smaller).
set -u
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

OUT_DIR="/tmp/turok_golden"
TUROK_OUT="${TUROK_OUT:-/tmp/turok_golden_build}"
BIN=""
DO_BUILD=1
ONLY=""
W=640 H=480

while [ $# -gt 0 ]; do
  case "$1" in
    --no-build) DO_BUILD=0; shift ;;
    --bin) BIN="$2"; shift 2 ;;
    --out) OUT_DIR="$2"; shift 2 ;;
    --only) ONLY="$2"; shift 2 ;;
    --size) W="${2%x*}"; H="${2#*x}"; shift 2 ;;
    -h|--help) sed -n '2,40p' "$0"; exit 0 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
[ -f "$ROM" ] || { echo "golden: ROM not found: $ROM (set ROM=...)" >&2; exit 1; }
# The settings the committed goldens were captured with (drawdist 3 is the one that changes the image).
# Pinned so the result does not depend on whatever turok.cfg sits in the repo root; the game only reads it.
export TUROK_CFG="${TUROK_CFG:-$ROOT/tools/golden.cfg}"
[ -f "$TUROK_CFG" ] || { echo "golden: capture config not found: $TUROK_CFG" >&2; exit 1; }

if [ -z "$BIN" ]; then
  BIN="$TUROK_OUT/turok"
  if [ "$DO_BUILD" = 1 ]; then
    echo "golden: building GFX=egl -> $TUROK_OUT ..."
    GFX=egl TUROK_OUT="$TUROK_OUT" bash tools/build_port.sh release >/tmp/golden_build.log 2>&1 \
      || { echo "golden: BUILD FAILED:"; tail -15 /tmp/golden_build.log; exit 1; }
  fi
fi
[ -x "$BIN" ] || { echo "golden: binary not found/executable: $BIN" >&2; exit 1; }

mkdir -p "$OUT_DIR"
MAN="$OUT_DIR/MANIFEST.md"

# A subset capture keeps the manifest rows of the scenes it does not take.
OLD_ROWS=""
if [ -n "$ONLY" ] && [ -f "$MAN" ]; then
  OLD_ROWS="$(grep -E '^\| [A-Za-z0-9_-]+ \| [A-Za-z0-9_.-]+\.png \|' "$MAN")"
fi

: > "$MAN"

# scene table: name | capture_frame | max_frames | extra env (space-separated K=V, may be empty)
# The frames are late enough for the level to be loaded and the thing under test to be on screen:
#   title     boots the real front end; 1500 is the title menu, after the intros and before the attract demo
#   pause     the menu is not up yet at 90; at 200 it is
#   fx6000    the ribbon of the Campaigner's hand, from frame 170 on
#   pflame    a particle in front of the world; in `particles` they are far away and hidden by it
#   fxto*, fxglare   an object effect on every section (TUROK_FXFORCE); no scripted run reaches one
SCENES="
title|1500|1600|
w0|120|200|TUROK_WARP=0
w0-nohud|120|200|TUROK_WARP=0 TUROK_HUD=0
w2000|120|220|TUROK_WARP=2000
w6000|120|220|TUROK_WARP=6000
w8000|120|220|TUROK_WARP=8000
pause|200|300|TUROK_WARP=0 TUROK_FAKEINPUT=9
map|200|240|TUROK_WARP=0 TUROK_FAKEINPUT=10
sun|60|120|TUROK_WARP=0 TUROK_QA_SUN=1 TUROK_QA_PITCH=1.0
tint|60|120|TUROK_WARP=0 TUROK_QA_TINT=255,0,0,128
fx6000|190|210|TUROK_WARP=6000
particles|200|240|TUROK_WARP=0 TUROK_FAKEINPUT=5
fxtotrans|120|200|TUROK_WARP=0 TUROK_FXFORCE=1
fxtocolor|120|200|TUROK_WARP=0 TUROK_FXFORCE=3
fxglare|120|200|TUROK_WARP=0 TUROK_FXFORCE=7
pflame|64|90|TUROK_WARP=6000
"

# is $1 in the comma list $ONLY?  (empty ONLY = all)
want() { [ -z "$ONLY" ] && return 0; case ",$ONLY," in *",$1,"*) return 0 ;; esac; return 1; }

echo "# GBI-free golden captures" > "$MAN"
echo "" >> "$MAN"
echo "> Deterministic PC headless-GL pictures, to compare two builds with." >> "$MAN"
echo "> Regenerate with \`tools/golden_capture.sh\` (TICK=0/FPS=0 => no real-time interpolation)." >> "$MAN"
echo "" >> "$MAN"
echo "resolution: ${W}x${H}   ROM: $(basename "$ROM")   config: $(basename "$TUROK_CFG")" >> "$MAN"
echo "" >> "$MAN"
echo "| scene | file | capture frame | env | pixel-sha256 |" >> "$MAN"
echo "|---|---|---|---|---|" >> "$MAN"

n=0
printf '%s' "$SCENES" | while IFS='|' read -r name frame maxf env; do
  [ -n "$name" ] || continue
  want "$name" || continue
  raw="$OUT_DIR/.$name.tmp.png"
  echo "golden: [$name] frame=$frame ${env}"
  # shellcheck disable=SC2086
  env -u DISPLAY TUROK_ROM="$ROM" \
      TUROK_WIN_W="$W" TUROK_WIN_H="$H" \
      TUROK_FPS=0 TUROK_TICK_FPS=0 \
      TUROK_MAX_FRAMES="$maxf" TUROK_CAPTURE_FRAME="$frame" TUROK_CAPTURE_PATH="$raw" \
      $env timeout 200 "$BIN" >/dev/null 2>&1
  if [ ! -s "$raw" ]; then echo "golden: [$name] FAILED (no image)" >&2; continue; fi
  sig="$(convert "$raw" -format '%#' info: 2>/dev/null)"
  final="$OUT_DIR/$name.png"
  if command -v convert >/dev/null 2>&1; then
    convert "$raw" -strip -define png:compression-level=9 "$final" 2>/dev/null || mv "$raw" "$final"
    rm -f "$raw"
  else
    mv "$raw" "$final"
  fi
  printf '| %s | %s | %s | `%s` | `%s` |\n' "$name" "$name.png" "$frame" "$env" "$sig" >> "$MAN"
  n=$((n+1))
done

if [ -n "$OLD_ROWS" ]; then
  printf '%s\n' "$OLD_ROWS" | while IFS= read -r row; do
    [ -n "$row" ] || continue
    nm="${row#| }"; nm="${nm%% |*}"
    grep -q "^| $nm |" "$MAN" || printf '%s\n' "$row" >> "$MAN"
  done
fi

echo "golden: wrote captures to $OUT_DIR ($(ls "$OUT_DIR"/*.png 2>/dev/null | wc -l | tr -d ' ') png)"
