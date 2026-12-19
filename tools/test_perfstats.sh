#!/bin/sh
# test_perfstats.sh -- build and run tools/test_perfstats.c (host; exit 0 = pass): the frame readout's
# statistics, port/include/turok_perfstats.h. Also holds the header to integer arithmetic: the per-present feed
# runs on the 3DS main thread every frame (CLAUDE.md 9c), so the header may not name a float or double type.
set -eu
cd "$(dirname "$0")/.."
if grep -nE '\b(float|double)\b' port/include/turok_perfstats.h port/include/turok_perf.h; then
	echo "test_perfstats: FAIL (a float/double in the readout's statistics)"; exit 1
fi
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -O1 -Wall -Wextra -Werror -I port/include tools/test_perfstats.c -o "$T/test_perfstats"
"$T/test_perfstats"
