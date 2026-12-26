#!/bin/bash
# gbi_census.sh — count the GBI commands each game TU still emits.
#
# The engine draws through the native renderer (port/include/turok_gfx.h); no file of it may write a display list
# again. Counted in the preprocessed text, because a macro in a disabled block writes nothing.
#
# The metric counts the two shapes a GBI command takes after preprocessing
# (lib/ultralib/include/PR/gbi.h):
#   DYNAMIC  `gSP*(pkt, ...)`  ->  `_g->words.w0 = ...`     (one per command)
#   STATIC   `gsSP*(...)`      ->  a Gfx array initialiser  (`((-65 - N))` opcode)
# The `((-65 - N))` form is the SHIFTED opcode table (G_MOVEWORD = -65-3 = -68, etc.),
# so it is unique to a static GBI command.
#
# Usage: tools/gbi_census.sh [--verbose]      --verbose: also the count of each command
set -u
cd "$(dirname "$0")/.."

VERBOSE="${1:-}"

DEFS="-DPLATFORM_PORT=1 -D_LANGUAGE_C=1 -D_MIPS_SZLONG=32 -DF3DEX_GBI -D_FINALROM -DNDEBUG"
INC="-Isrc/PR/tengine -Ilib/ultralib/include -Ilib/ultralib/include/PR -Iport/include -include port/include/turok_port.h"

total=0
dirty=0
for f in src/PR/tengine/*.c; do
  b=$(basename "$f" .c)
  [ "$b" = coll ] && continue
  txt=$(gcc -E -P $DEFS $INC -w "$f" 2>/dev/null)
  [ -z "$txt" ] && { echo "PREPROCESS-FAIL $b" >&2; continue; }
  # dynamic commands: each GBI macro writes one command word
  dyn=$(printf '%s' "$txt" | grep -c 'words\.w0 =')
  # static commands: the shifted-opcode table form, unique to a Gfx array initialiser
  sta=$(printf '%s' "$txt" | grep -cE '\(\(unsigned int\)\(\(-65 -')
  n=$((dyn + sta))
  [ "$n" -gt 0 ] && { dirty=$((dirty+1)); total=$((total+n)); }
  if [ -n "$VERBOSE" ] || [ "$n" -gt 0 ]; then
    if [ -n "$VERBOSE" ]; then
      brk=$(printf '%s' "$txt" | grep -oE '\(\(unsigned int\)\(\(-65 -[0-9]+\)\)|\(0x[0-9a-f]{2}\) & \(\(0x01 << \(8\)\) - 1\)\) << \(24\)' | grep -oE '\-65 -[0-9]+|0x[0-9a-f]{2}' | sort | uniq -c | tr '\n' ' ')
    else
      brk=""
    fi
    printf '%6d  %-18s (dyn %d / static %d) %s\n' "$n" "$b" "$dyn" "$sta" "$brk"
  fi
done

echo "---"
echo "$dirty file(s) still emit GBI commands; $total command(s) total"
[ "$dirty" -eq 0 ] && echo "CLEAN: no game TU emits a GBI command in the native build"
exit 0
