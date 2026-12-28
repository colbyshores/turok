#!/bin/bash
# test_config_console_defaults.sh -- the per-console player defaults (config.c cfg_console_defaults) on the real
# config.c loader and saver.
#   * an ABSENT key takes the console's default: New 3DS drawdist 4 + framecap30 1, Old 3DS drawdist 2 +
#     framecap30 1, PC drawdist 1 + framecap30 0 (owner decision 2026-12-18);
#   * a value saved in turok.cfg wins exactly as before, including an explicit `drawdist 1` / `framecap30 0`;
#   * turok.dev.cfg still overlays turok.cfg;
#   * the first-boot save writes the defaults, and loading that file back gives the same values;
#   * the default never exceeds the console's ceiling (turok_drawdist_max), so sanitize leaves it unchanged.
set -u
cd "$(dirname "$0")/.."
W=$(mktemp -d /tmp/cfgdefaults.XXXXXX); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/sdmc:/3ds/turok"
# the console the fixtures run on (port/src/sys_3ds.c on the 3DS): an Old 3DS, a New one with -DFAKE_NEW3DS
cat > "$W/console.c" <<'H'
#ifdef FAKE_NEW3DS
int plat3dsIsNew(void) { return 1; }
#else
int plat3dsIsNew(void) { return 0; }
#endif
#ifdef FAKE_WIDE_UNSUPPORTED
int plat3dsWideSupported(void) { return 0; }   /* an Old 2DS: it cannot drive the 800px top mode (issue #8) */
#else
int plat3dsWideSupported(void) { return 1; }   /* the fixtures run on a console that can drive 800px mode */
#endif
H
cat > "$W/drv.c" <<'C'
#include <stdio.h>
#include <string.h>
int g_turok_walk_mode;
extern int g_cfg_framecap30, g_cfg_hdtex, g_cfg_new_models, g_cfg_fx_water, g_cfg_fx_water_warp, g_cfg_fx_glow,
  g_cfg_fx_lights, g_cfg_fx_rays, g_cfg_fx_shadows, g_cfg_fx_sunlight, g_cfg_fx_heat, g_cfg_fx_grass, g_cfg_antialias;
extern float g_cfg_drawdist;
extern int g_cfg_wide;
extern float turok_drawdist_max(void);
extern void turokConfigLoad(void);
extern void turokConfigSave(void);
int main(int argc, char **argv) {
  turokConfigLoad();
  if (argc > 1 && !strcmp(argv[1], "save")) turokConfigSave();
  if (argc > 1 && !strcmp(argv[1], "wide")) printf("wide=%d\n", g_cfg_wide);
  else if (argc > 1 && !strcmp(argv[1], "look")) printf("hd%d models%d water%d ripple%d glow%d lights%d rays%d shadows%d sun%d heat%d ground%d aa%d\n",
    g_cfg_hdtex, g_cfg_new_models, g_cfg_fx_water, g_cfg_fx_water_warp, g_cfg_fx_glow, g_cfg_fx_lights, g_cfg_fx_rays,
    g_cfg_fx_shadows, g_cfg_fx_sunlight, g_cfg_fx_heat, g_cfg_fx_grass, g_cfg_antialias);
  else printf("drawdist=%g framecap30=%d max=%g\n", g_cfg_drawdist, g_cfg_framecap30, turok_drawdist_max());
  return 0; }
C
fail=0
for mode in o3ds n3ds; do
  X=""; [ $mode = n3ds ] && X="-DFAKE_NEW3DS"
  cc -std=gnu11 -O1 -Wall -fsanitize=undefined,float-cast-overflow -fno-sanitize-recover=all \
     -DPLATFORM_PORT -DPLATFORM_3DS $X -Iport/include "$W/drv.c" "$W/console.c" port/src/config.c -lm -o "$W/$mode" \
     || { echo "build $mode FAILED"; exit 1; }
done
# an Old 2DS: the same Old 3DS build whose plat3dsWideSupported() says no
cc -std=gnu11 -O1 -Wall -fsanitize=undefined,float-cast-overflow -fno-sanitize-recover=all \
   -DPLATFORM_PORT -DPLATFORM_3DS -DFAKE_WIDE_UNSUPPORTED -Iport/include "$W/drv.c" "$W/console.c" port/src/config.c -lm -o "$W/o3dsu" \
   || { echo "build o3dsu FAILED"; exit 1; }
# PC: the same driver without PLATFORM_3DS (no <3ds.h>; the file is $TUROK_CFG)
cc -std=gnu11 -O1 -Wall -fsanitize=undefined,float-cast-overflow -fno-sanitize-recover=all \
   -DPLATFORM_PORT -Iport/include "$W/drv.c" "$W/console.c" port/src/config.c port/src/turok_env.c -lm -o "$W/pc" || { echo "build pc FAILED"; exit 1; }

P3="$W/sdmc:/3ds/turok/turok.cfg"; D3="$W/sdmc:/3ds/turok/turok.dev.cfg"
PCC="$W/pc_turok.cfg"; PCD="$W/pc_turok.dev.cfg"
chk() { # mode "player cfg" ("-" = no file) "dev cfg" ("-" = no file) expected label
  local m=$1 pc=$2 dc=$3 want=$4 label=$5 pf df got
  if [ $m = pc ]; then pf=$PCC; df=$PCD; else pf=$P3; df=$D3; fi
  rm -f "$pf" "$df"
  [ "$pc" = - ] || printf "$pc" > "$pf"
  [ "$dc" = - ] || printf "$dc" > "$df"
  got=$(cd "$W" && TUROK_CFG="$PCC" ./$m 2>/dev/null) || { echo "FAIL [$m] $label: aborted (sanitizer?)"; fail=1; return; }
  [ "$got" = "$want" ] && echo "ok   [$m] $label" || { echo "FAIL [$m] $label"; echo "   want: $want"; echo "   got:  $got"; fail=1; }
}
O="max=2"; N="max=4"; C="max=4"
# first run: no turok.cfg at all
chk o3ds - - "drawdist=2 framecap30=1 $O" "first run: Old 3DS 2x + 30 fps cap"
chk n3ds - - "drawdist=4 framecap30=1 $N" "first run: New 3DS 4x + 30 fps cap"
chk pc   - - "drawdist=1 framecap30=0 $C" "first run: PC stock 1x, uncapped"
# a turok.cfg that lacks the keys (written by an older build, or edited by hand)
chk o3ds 'music 1\nfog 1\n' - "drawdist=2 framecap30=1 $O" "keys absent from turok.cfg: Old 3DS defaults"
chk n3ds 'music 1\nfog 1\n' - "drawdist=4 framecap30=1 $N" "keys absent from turok.cfg: New 3DS defaults"
chk pc   'music 1\nfog 1\n' - "drawdist=1 framecap30=0 $C" "keys absent from turok.cfg: PC defaults"
# saved values win, both directions
chk o3ds 'drawdist 1.0000\nhdtex 0\nframecap30 0\n' - "drawdist=1 framecap30=0 $O" "Old 3DS: saved 1x + cap off stay"
chk n3ds 'drawdist 1.0000\nhdtex 1\nframecap30 0\n' - "drawdist=1 framecap30=0 $N" "New 3DS: saved 1x + cap off stay"
chk n3ds 'drawdist 4.0000\nframecap30 1\n' - "drawdist=4 framecap30=1 $N" "New 3DS: the owner's card (4x, cap on)"
chk n3ds 'drawdist 2.5000\n'               - "drawdist=2.5 framecap30=1 $N" "New 3DS: saved 2.5x, absent cap defaults on"
chk o3ds 'framecap30 0\n'                  - "drawdist=2 framecap30=0 $O" "Old 3DS: saved cap off, absent drawdist defaults 2x"
chk pc   'drawdist 3.0000\nframecap30 1\n' - "drawdist=3 framecap30=1 $C" "PC: saved 3x + cap on stay"
# a file a release before 2.2.0 wrote on the first boot (no hdtex row; its defaults were 1x, no cap) gets the new defaults
chk o3ds 'music 1\ndrawdist 1.0000\nframecap30 0\n' - "drawdist=2 framecap30=1 $O" "Old 3DS: 2.1.0's untouched file gets 2x + cap"
chk n3ds 'music 1\ndrawdist 1.0000\nframecap30 0\n' - "drawdist=4 framecap30=1 $N" "New 3DS: 2.1.0's untouched file gets 4x + cap"
chk n3ds 'music 1\ndrawdist 1.0000\nframecap30 1\n' - "drawdist=1 framecap30=1 $N" "New 3DS: a 2.1.0 file the player changed stays"
# a card written on a New 3DS at 4x still loads at the Old 3DS ceiling
chk o3ds 'drawdist 4.0000\nframecap30 1\n' - "drawdist=2 framecap30=1 $O" "Old 3DS: a New 3DS card's 4x clamps to 2x"
# a rejected value keeps the console default
chk n3ds 'drawdist nan\nframecap30 nan\n'  - "drawdist=4 framecap30=1 $N" "New 3DS: non-finite values keep the defaults"
# turok.dev.cfg overlays turok.cfg as before
chk n3ds 'drawdist 4.0000\n' 'drawdist 1\nframecap30 0\n' "drawdist=1 framecap30=0 $N" "dev cfg overlays the player cfg"

# the look: the best each console can carry (owner decision 2026-12-23); PC off
look() { # mode "player cfg" expected label
  local pf=$P3 got; [ $1 = pc ] && pf=$PCC
  rm -f "$P3" "$D3" "$PCC" "$PCD"; [ "$2" = - ] || printf "$2" > "$pf"
  got=$(cd "$W" && TUROK_CFG="$PCC" ./$1 look 2>/dev/null)
  [ "$got" = "$3" ] && echo "ok   [$1] $4" || { echo "FAIL [$1] $4"; echo "   want: $3"; echo "   got:  $got"; fail=1; }
}
LO="hd1 models1 water3 ripple1 glow2 lights1 rays1 shadows0 sun3 heat3 ground0 aa0"
LN="hd1 models1 water2 ripple1 glow2 lights1 rays1 shadows2 sun3 heat3 ground1 aa0"
look o3ds - "$LO" "first run: Old 3DS baked water, round shadows, no ground detail, the rest at the top"
look n3ds - "$LN" "first run: New 3DS everything at the top"
look pc   - "hd0 models0 water0 ripple0 glow0 lights0 rays0 shadows0 sun0 heat0 ground0 aa0" "first run: PC effects off"
look o3ds 'music 1\ndrawdist 1.0000\nframecap30 0\n' "$LO" "a 2.1.0 file gets the new look"
look n3ds 'hdtex 0\nnew_models 0\nfx_water 0\nfx_water_warp 0\nfx_glow 0\nfx_lights 0\nfx_rays 0\nfx_shadows 0\nfx_sunlight 0\nfx_heat 0\nfx_ground 0\nantialias 0\n' \
  "hd0 models0 water0 ripple0 glow0 lights0 rays0 shadows0 sun0 heat0 ground0 aa0" "what the player turned off stays off"

# first-boot save (turok_main.c writes the defaults when turok.cfg is absent): the file carries them and reads back
for m in o3ds n3ds; do
  rm -f "$P3" "$D3"
  first=$(cd "$W" && ./$m save 2>/dev/null)
  dd=$(grep '^drawdist ' "$P3" || true); fc=$(grep '^framecap30 ' "$P3" || true)
  want_dd="drawdist 2.0000"; [ $m = n3ds ] && want_dd="drawdist 4.0000"
  [ "$dd" = "$want_dd" ] && [ "$fc" = "framecap30 1" ] && echo "ok   [$m] first-boot save writes '$dd' + '$fc'" \
    || { echo "FAIL [$m] first-boot save: got '$dd' / '$fc'"; fail=1; }
  again=$(cd "$W" && ./$m 2>/dev/null)
  [ "$again" = "$first" ] && echo "ok   [$m] the saved file reads back the same ($again)" \
    || { echo "FAIL [$m] round trip: first '$first' again '$again'"; fail=1; }
done
# the 800px wide mode (issue #8): a 3DS-only setting, sanitized on hardware that cannot drive it
wchk() { # mode "player cfg" ("-" = no file) expected label
  local m=$1 pc=$2 want=$3 label=$4 pf got
  if [ $m = pc ]; then pf=$PCC; else pf=$P3; fi
  rm -f "$pf" "$D3" "$PCD"; [ "$2" = - ] || printf "$2" > "$pf"
  got=$(cd "$W" && TUROK_CFG="$PCC" ./$m wide 2>/dev/null) || { echo "FAIL [wide] $label: aborted (sanitizer?)"; fail=1; return; }
  [ "$got" = "$want" ] && echo "ok   [wide] $label" || { echo "FAIL [wide] $label"; echo "   want: $want"; echo "   got:  $got"; fail=1; }
}
wchk o3ds  -           "wide=0" "first run: 800px mode off by default (Old 3DS)"
wchk n3ds  -           "wide=0" "first run: 800px mode off by default (New 3DS)"
wchk pc    -           "wide=0" "first run: 800px mode off by default (PC)"
wchk o3ds  'wide 1\n'  "wide=1" "a saved wide 1 stays on a console that can drive it"
wchk o3dsu 'wide 1\n'  "wide=0" "a saved wide 1 is sanitized off on hardware that cannot (Old 2DS)"
wchk pc    'wide 1\n'  "wide=1" "PC reads the key like every CP_3DS row (the value is inert there)"
# the gating is on the SAVE: a PC turok.cfg never carries the 3DS-only row (README: keys a platform does not use are not written)
rm -f "$PCC"; printf 'wide 1\n' > "$PCC"; (cd "$W" && TUROK_CFG="$PCC" ./pc save >/dev/null 2>&1)
got=$(grep '^wide ' "$PCC" || true)
[ -z "$got" ] && echo "ok   [wide] PC never writes the 3DS-only key" \
  || { echo "FAIL [wide] PC save wrote '$got'"; fail=1; }
# the sanitize reaches the SAVE too: an unsupported console re-saves the key as 0, a supported one keeps 1
rm -f "$P3"; printf 'wide 1\n' > "$P3"; (cd "$W" && ./o3dsu save >/dev/null 2>&1)
got=$(grep '^wide ' "$P3" || true)
[ "$got" = "wide 0" ] && echo "ok   [wide] the unsupported console re-saves the key as 0" \
  || { echo "FAIL [wide] re-save on unsupported: got '$got'"; fail=1; }
rm -f "$P3"; printf 'wide 1\n' > "$P3"; (cd "$W" && ./o3ds save >/dev/null 2>&1)
got=$(grep '^wide ' "$P3" || true)
[ "$got" = "wide 1" ] && echo "ok   [wide] a supported console keeps wide 1 in the file" \
  || { echo "FAIL [wide] re-save on supported: got '$got'"; fail=1; }

rm -f "$P3" "$D3" "$PCC" "$PCD"
[ $fail = 0 ] && echo "test_config_console_defaults: PASS" || { echo "test_config_console_defaults: FAIL"; exit 1; }
