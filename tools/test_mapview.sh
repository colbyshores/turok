#!/bin/sh
# test_mapview.sh -- build and run tools/test_mapview.c against port/src/turok_mapview.c (host; exit 0 = pass).
# The bottom-screen map's view, zoom, touch state machine, fade and button hit test (see the .c header).
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -O1 -Wall -Wextra -DMAPV_TEST -I port/include tools/test_mapview.c port/src/turok_mapview.c -lm \
	-o "$T/test_mapview"
"$T/test_mapview"
