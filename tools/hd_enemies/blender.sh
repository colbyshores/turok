#!/bin/bash
# Run Blender for the enemy pipeline with no display at all: never Xvfb, never the desktop.
# usage: tools/hd_enemies/blender.sh script.py [script arguments...]
# Render many frames per call, since start-up and the first frame are the slow part. The EGL_NOT_INITIALIZED line is
# harmless. This Cycles build has no OpenImageDenoiser: a script that uses Cycles sets scene.cycles.use_denoising = False.
set -e
SCRIPT="${1:?usage: $0 script.py [args...]}"
shift
exec env -u DISPLAY -u WAYLAND_DISPLAY nice -n 10 blender -b --factory-startup -noaudio -t "${BLENDER_THREADS:-6}" \
	--python-exit-code 1 --python "$SCRIPT" -- "$@"
