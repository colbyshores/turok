#!/bin/bash
# Run Blender for the enemy pipeline with no display at all: never Xvfb, never the desktop.
# usage: tools/hd_enemies/blender.sh script.py [script arguments...]
# Render many frames per call, since start-up and the first frame are the slow part. The EGL_NOT_INITIALIZED line is
# harmless. This Cycles build has no OpenImageDenoiser: a script that uses Cycles sets scene.cycles.use_denoising = False.
# numpy, scipy and pillow for Blender's Python 3.12 are private to this pipeline (never the system Python); a copy to unpack
# is run-data/hd-enemies/pylib312.tar.gz, or:
#   python3 -m pip install --target $PYLIB --python-version 3.12 --only-binary=:all: numpy scipy pillow
set -e
PYLIB="${HD_ENEMIES_PYLIB:-/tmp/hd-enemies-pylib312}"
SCRIPT="${1:?usage: $0 script.py [args...]}"
shift
set -o pipefail
env -u DISPLAY -u WAYLAND_DISPLAY PYTHONPATH="$PYLIB" PYTHONDONTWRITEBYTECODE=1 nice -n 10 \
	blender -b --factory-startup --python-use-system-env -noaudio -t "${BLENDER_THREADS:-6}" \
	--python-exit-code 1 --python "$SCRIPT" -- "$@" 2>&1 | { grep --line-buffered -vE "^Fra:|^Saved:|^ ?Time:|EGL|^$" || true; }
