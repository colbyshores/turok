#!/bin/bash
# test_config_finite.sh -- B1/B3 regression: the real config.c loader on both 3DS preprocessor modes.
#   * non-finite / out-of-range numbers never reach a stored value (NaN drawdist/nearclip used to slip
#     through every clamp), valid boundary values and the -1 sentinels still work, overlay order holds;
#   * renderstub is forced off in a play build and honoured in a harness build (B1: via
#     TUROK_HW_INSTRUMENTED, not the raw define);
#   * built with -fsanitize=undefined,float-cast-overflow so an out-of-range conversion aborts;
#   * drawdist snaps to 0.5 steps and clamps to the console's ceiling (Old 3DS 2x, New 3DS 4x, PC 3x).
# The fixtures are 3DS builds, so an unset or rejected drawdist reads the console default (Old 3DS 2, New 3DS 4;
# tools/test_config_console_defaults.sh covers the defaults themselves). A NaN that slipped through to
# turok_drawdist_sanitize would read 1, so the rejection is still visible.
set -u
cd "$(dirname "$0")/.."
W=$(mktemp -d /tmp/cfgfinite.XXXXXX); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/sdmc:/3ds/turok" "$W/inc"
# host stand-in for libctru's <3ds.h> (config.c asks APT whether this is a New 3DS; the fixtures are an Old 3DS
# unless built with -DFAKE_NEW3DS)
cat > "$W/inc/3ds.h" <<'H'
#include <stdbool.h>
#ifdef FAKE_NEW3DS
static inline int APT_CheckNew3DS(bool *o) { *o = true; return 0; }
#else
static inline int APT_CheckNew3DS(bool *o) { *o = false; return 0; }
#endif
H
cat > "$W/drv.c" <<'C'
#include <stdio.h>
int g_turok_walk_mode;
extern int g_cfg_fps, g_cfg_tick, g_cfg_realstep, g_cfg_renderstub;
extern float g_cfg_drawdist, g_cfg_nearclip;
extern void turokConfigLoad(void);
int main(void){ turokConfigLoad();
  printf("fps=%d tick=%d realstep=%d renderstub=%d drawdist=%g nearclip=%g\n",
         g_cfg_fps,g_cfg_tick,g_cfg_realstep,g_cfg_renderstub,g_cfg_drawdist,g_cfg_nearclip); return 0; }
C
fail=0
for mode in play harness new3ds; do
  X=""; [ $mode = harness ] && X="-DTUROK_HW_HARNESS"; [ $mode = new3ds ] && X="-DFAKE_NEW3DS"
  cc -std=gnu11 -O1 -Wall -fsanitize=undefined,float-cast-overflow -fno-sanitize-recover=all \
     -DPLATFORM_PORT -DPLATFORM_3DS $X -Iport/include -I"$W/inc" "$W/drv.c" port/src/config.c -lm -o "$W/$mode" || { echo "build $mode FAILED"; exit 1; }
done
chk() { # mode "cfg text" expected
  local m=$1 cfg=$2 want=$3 got
  printf "$cfg" > "$W/sdmc:/3ds/turok/turok.dev.cfg"
  got=$(cd "$W" && ./$m 2>/dev/null) || { echo "FAIL [$m] '$cfg': aborted (sanitizer?)"; fail=1; return; }
  [ "$got" = "$want" ] && echo "ok   [$m] $(printf "$cfg" | tr '\n' ' ')" || { echo "FAIL [$m] '$cfg'"; echo "   want: $want"; echo "   got:  $got"; fail=1; }
}
D="fps=-1 tick=30 realstep=-1"
chk play    ''                                   "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'drawdist nan\nnearclip nan\n'        "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'drawdist inf\nnearclip -inf\n'       "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'fps 1e300\ntick nan\nrealstep inf\n' "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'drawdist 1e300\nnearclip 1e300\n'    "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'drawdist 1e20\nnearclip 1e20\n'    "$D renderstub=0 drawdist=2 nearclip=16"
chk play    'nearclip 0.5\n'                      "$D renderstub=0 drawdist=2 nearclip=0.5"
chk play    'nearclip 16\n'                       "$D renderstub=0 drawdist=2 nearclip=16"
chk play    'nearclip 99\n'                       "$D renderstub=0 drawdist=2 nearclip=16"
chk play    'fps -1\ntick -1\nrealstep -1\nrenderstub 1\ndrawdist 2\n' "fps=-1 tick=-1 realstep=-1 renderstub=0 drawdist=2 nearclip=4"
chk play    'fps 60\ntick 0\nrealstep 0\n'        "fps=60 tick=0 realstep=0 renderstub=0 drawdist=2 nearclip=4"
chk harness 'renderstub 1\n'                      "$D renderstub=1 drawdist=2 nearclip=4"
chk harness 'drawdist nan\nnearclip nan\nrenderstub 1\n' "$D renderstub=1 drawdist=2 nearclip=4"
# Draw distance: 0.5 steps, clamped to the console's ceiling (Old 3DS 2x, New 3DS 4x). A half step rounds up.
chk play    'drawdist 1.5\n'                     "$D renderstub=0 drawdist=1.5 nearclip=4"
chk play    'drawdist 1.2\n'                     "$D renderstub=0 drawdist=1 nearclip=4"
chk play    'drawdist 1.25\n'                    "$D renderstub=0 drawdist=1.5 nearclip=4"
chk play    'drawdist 1.7843\n'                  "$D renderstub=0 drawdist=2 nearclip=4"
chk play    'drawdist 0.3\n'                     "$D renderstub=0 drawdist=1 nearclip=4"
chk play    'drawdist -5\n'                      "$D renderstub=0 drawdist=1 nearclip=4"
chk play    'drawdist 4\n'                       "$D renderstub=0 drawdist=2 nearclip=4"
chk new3ds  'drawdist 4\n'                       "$D renderstub=0 drawdist=4 nearclip=4"
chk new3ds  'drawdist 3.9\n'                     "$D renderstub=0 drawdist=4 nearclip=4"
chk new3ds  'drawdist 2.74\n'                    "$D renderstub=0 drawdist=2.5 nearclip=4"
chk new3ds  'drawdist 1e20\n'                    "$D renderstub=0 drawdist=4 nearclip=4"
chk new3ds  'drawdist nan\n'                     "$D renderstub=0 drawdist=4 nearclip=4"
# `drawdistmax` is retired: the ceiling is the console's, and neither file can raise it.
chk play    'drawdistmax 4\ndrawdist 4\n'        "$D renderstub=0 drawdist=2 nearclip=4"
# audio_voices (3DS): the platform default is the DSP voice backend. A turok.cfg written by any earlier build carries
# `audio_voices 0` (the key used to be saved with its old default), so the player file must NOT pin the software
# mixer; turok.dev.cfg still can (the lever back), and an absent key keeps the default.
cat > "$W/drv2.c" <<'C'
#include <stdio.h>
int g_turok_walk_mode;
extern int g_cfg_audio_voices;
extern void turokConfigLoad(void);
int main(void){ turokConfigLoad(); printf("%d\n", g_cfg_audio_voices); return 0; }
C
for vd in 1 0; do
  cc -std=gnu11 -O1 -DPLATFORM_PORT -DPLATFORM_3DS -DTUROK_VOICE_DEFAULT=$vd -Iport/include -I"$W/inc" "$W/drv2.c" port/src/config.c -lm -o "$W/av$vd" || { echo "build av$vd FAILED"; exit 1; }
done
avchk() { # binary "player cfg" "dev cfg" expected label
  printf "$2" > "$W/sdmc:/3ds/turok/turok.cfg"; printf "$3" > "$W/sdmc:/3ds/turok/turok.dev.cfg"
  got=$(cd "$W" && ./$1 2>/dev/null)
  [ "$got" = "$4" ] && echo "ok   [audio_voices] $5" || { echo "FAIL [audio_voices] $5: want $4 got $got"; fail=1; }
}
avchk av1 ''                   ''                  1 "3DS default 1, nothing set"
avchk av1 'audio_voices 0\n'  ''                  1 "3DS default 1: an old card's 'audio_voices 0' does not pin the software mixer"
avchk av1 'audio_voices 0\n'  'audio_voices 0\n' 0 "3DS: turok.dev.cfg audio_voices 0 selects the software mixer"
avchk av1 ''                   'audio_voices 0\n' 0 "3DS: dev cfg alone selects the software mixer"
avchk av0 'audio_voices 1\n'  ''                  0 "a 3DS build whose default is 0 is not switched on by the player cfg either"
# framecap30 is a player key (saved in turok.cfg; the 3DS default is on); the dev `fps` stays unset (-1) unless given.
cat > "$W/drv3.c" <<'C'
#include <stdio.h>
int g_turok_walk_mode;
extern int g_cfg_framecap30, g_cfg_fps;
extern void turokConfigLoad(void);
int main(void){ turokConfigLoad(); printf("%d %d\n", g_cfg_framecap30, g_cfg_fps); return 0; }
C
cc -std=gnu11 -O1 -DPLATFORM_PORT -DPLATFORM_3DS -Iport/include -I"$W/inc" "$W/drv3.c" port/src/config.c -lm -o "$W/fc" || { echo "build fc FAILED"; exit 1; }
fcchk() { # "player cfg" "dev cfg" expected label
  printf "$1" > "$W/sdmc:/3ds/turok/turok.cfg"; printf "$2" > "$W/sdmc:/3ds/turok/turok.dev.cfg"
  got=$(cd "$W" && ./fc 2>/dev/null)
  [ "$got" = "$3" ] && echo "ok   [framecap30] $4" || { echo "FAIL [framecap30] $4: want '$3' got '$got'"; fail=1; }
}
fcchk ''                ''          "1 -1" "3DS default on, dev fps unset"
fcchk 'framecap30 0\n'  ''          "0 -1" "player turok.cfg turns it off"
fcchk 'framecap30 1\n'  ''          "1 -1" "player turok.cfg turns it on"
fcchk 'framecap30 0\n' 'framecap30 nan\n' "0 -1" "a non-finite value is rejected (the saved 0 stays)"
fcchk 'framecap30 1\n'  'fps 60\n'  "1 60" "dev fps is read alongside (os_shim gives it precedence)"
# fx_water: the stored 2 is the mirror (release 2.2.0's "water reflects scene"), 3 the baked surroundings; the menu steps by
# cost (08_fx.inc turok_fx_water_next). Load a file, take N menu steps, save, load again: the setting must be kept.
cat > "$W/drv4.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include "turok_fx.h"
int g_turok_walk_mode;
extern void turokConfigLoad(void), turokConfigSave(void);
C
printf 'static int turok_fx_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }\n' >> "$W/drv4.c"
sed -n '/^int turok_fx_water_next(void)/,/^}/p' port/src/common/08_fx.inc >> "$W/drv4.c"
cat >> "$W/drv4.c" <<'C'
int main(int argc, char **argv){ static const char *n[] = { "off", "sky", "mirror", "baked" }; int i, v;
  turokConfigLoad(); for (i = atoi(argv[1]); i > 0; i--) g_cfg_fx_water = turok_fx_water_next();
  v = g_cfg_fx_water; turokConfigSave(); g_cfg_fx_water = 0; turokConfigLoad();
  printf("%s%s\n", n[v], g_cfg_fx_water == v ? "" : " (not kept)"); return 0; }
C
cc -std=gnu11 -O1 -DPLATFORM_PORT -DPLATFORM_3DS -Iport/include -I"$W/inc" "$W/drv4.c" port/src/config.c -lm -o "$W/fw" || { echo "build fw FAILED"; exit 1; }
rm -f "$W/sdmc:/3ds/turok/turok.dev.cfg"
fwchk() { # "player cfg" steps expected label
  printf "$1" > "$W/sdmc:/3ds/turok/turok.cfg"
  got=$(cd "$W" && ./fw $2 2>/dev/null)
  [ "$got" = "$3" ] && echo "ok   [fx_water] $4" || { echo "FAIL [fx_water] $4: want '$3' got '$got'"; fail=1; }
}
fwchk 'fx_water 2\n' 0 mirror "a saved 2 is the mirror, and is saved again as it"
fwchk 'fx_water 3\n' 0 baked  "a saved 3 is the baked surroundings"
fwchk 'fx_water 0\n' 1 sky    "the menu: off -> sky"
fwchk 'fx_water 0\n' 2 baked  "the menu: sky -> baked"
fwchk 'fx_water 0\n' 3 mirror "the menu: baked -> mirror"
fwchk 'fx_water 0\n' 4 off    "the menu: mirror -> off"
rm -f "$W/sdmc:/3ds/turok/turok.cfg" "$W/sdmc:/3ds/turok/turok.dev.cfg"
[ $fail = 0 ] && echo "test_config_finite: PASS" || { echo "test_config_finite: FAIL"; exit 1; }
