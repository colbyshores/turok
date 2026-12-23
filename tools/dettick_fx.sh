#!/usr/bin/env bash
# dettick_fx.sh BIN [WARP...] -- the graphics effects are render-only: the same program with every effect off and with every
# effect on must keep one game state (tools/dettick_ab.sh's state hash, which includes the cart cache's order of use).
# Pictures differ, as they should. WATER=3: with the baked surroundings (water_cubes.pak beside BIN) instead of the mirror. Exit 0 and "dettick_fx: PASS" when every warp's hash is the same.
set -u
cd "$(dirname "$0")/.."
[ $# -ge 1 ] && [ -x "$1" ] || { sed -n 2,5p "$0"; exit 2; }
BIN=$(readlink -f "$1"); shift
[ $# -gt 0 ] || set -- 0 750 1105 2000 2046 3490
D=$(mktemp -d /tmp/dettick_fx.XXXXXX); trap 'rm -rf "$D"' EXIT
printf 'hdtex 0\ndrawdist 2.0\n' > "$D/off.cfg"
printf 'hdtex 0\ndrawdist 2.0\nfx_water %s\nfx_water_warp 1\nfx_glow 2\nfx_lights 1\nfx_rays 1\nfx_shadows 2\nfx_heat 3\nfx_ground 2\n' "${WATER:-2}" > "$D/on.cfg"
for c in off on; do
  printf '#!/bin/bash\nexport TUROK_FXGUARD=0 TUROK_CFG="%s"\nexec "%s" "$@"\n' "$D/$c.cfg" "$BIN" > "$D/$c"; chmod +x "$D/$c"
done
for w in "$@"; do WARPS="$w" OUT="$D/o$w" tools/dettick_ab.sh "$D/off" "$D/on" > "$D/log.$w" 2>&1 & done
wait
bad=0
for w in "$@"; do grep -q 'hash=SAME' "$D/log.$w" && echo "warp $w: game state identical" || { echo "warp $w: GAME STATE CHANGED"; bad=1; }; done
[ $bad = 0 ] && echo "dettick_fx: PASS" || { echo "dettick_fx: FAIL"; exit 1; }
