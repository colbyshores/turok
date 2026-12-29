#!/bin/bash
# test_config_force_slider.sh -- the DEV key force_slider (profiling lever, gfx_3ds_handle_events):
#   * absent => -1 (read the real osGet3DSliderState); 0 => 0 (force DOWN: mono / wide with `wide 1`);
#     1 => 1 (force UP: stereo); out-of-range clamps to [-1,1] (CK_CLAMP); garbage keeps the default;
#   * a release build (TUROK_DEV=0) has no such key: the value stays -1 no matter what the dev file says.
# Same fixture shape as tools/test_config_finite.sh: the real config.c compiled for the host 3DS mode.
set -u
cd "$(dirname "$0")/.."
W=$(mktemp -d /tmp/cfgfs.XXXXXX); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/sdmc:/3ds/turok"
cat > "$W/console.c" <<'H'
int plat3dsIsNew(void) { return 0; }
int plat3dsWideSupported(void) { return 1; }
H
cat > "$W/drv.c" <<'C'
#include <stdio.h>
int g_turok_walk_mode;      /* config.c's walk-mode hook, stubbed like test_config_finite.sh */
extern int g_cfg_force_slider;
extern void turokConfigLoad(void);
int main(void){ turokConfigLoad(); printf("force_slider=%d\n", g_cfg_force_slider); return 0; }
C
fail=0
for mode in dev rel; do
  X=""; [ $mode = rel ] && X="-DTUROK_DEV=0"
  cc -std=gnu11 -O1 -Wall -DPLATFORM_PORT -DPLATFORM_3DS $X -Iport/include \
     "$W/drv.c" "$W/console.c" port/src/config.c -lm -o "$W/$mode" || { echo "build $mode FAILED"; exit 1; }
done
chk() { # mode "cfg text" expected
  local m=$1 cfg=$2 want=$3 got
  printf "$cfg" > "$W/sdmc:/3ds/turok/turok.dev.cfg"
  got=$(cd "$W" && ./$m 2>/dev/null) || { echo "FAIL [$m] '$cfg': driver aborted"; fail=1; return; }
  [ "$got" = "$want" ] && echo "ok   [$m] $(printf "$cfg" | tr '\n' ' ') -> $got" \
    || { echo "FAIL [$m] '$cfg'"; echo "   want: $want"; echo "   got:  $got"; fail=1; }
}
chk dev ''                      "force_slider=-1"
chk dev 'force_slider -1\n'     "force_slider=-1"
chk dev 'force_slider 0\n'      "force_slider=0"
chk dev 'force_slider 1\n'      "force_slider=1"
chk dev 'force_slider 5\n'      "force_slider=1"
chk dev 'force_slider -5\n'     "force_slider=-1"
chk dev 'force_slider abc\n'    "force_slider=-1"
chk dev 'force_slider 1\nforce_slider 0\n' "force_slider=0"
chk rel ''                      "force_slider=-1"
chk rel 'force_slider 1\n'      "force_slider=-1"
[ $fail = 0 ] && echo "test_config_force_slider: PASS" || echo "test_config_force_slider: FAIL"
exit $fail
