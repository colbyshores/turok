#!/usr/bin/env bash
# grouprej_census.sh BIN — census for the #08 grid-section group reject.
#
# For each warp / TUROK_FAKEINPUT / drawdist, runs BIN with TUROK_GROUPREJ_STATS=1 and prints one row:
#   warp fake dd frames groups rejected rej% tests_avoided tests_run avoid% avoided/frame
# 'groups' counts the grid sections the draw pass visited (rejected + kept + no-bound), 'rejected' the
# ones whose static-instance loop was skipped, 'tests_avoided' the per-instance admission tests that
# did not run because of a reject. 1x = stock cfg (drawdist 1, coupled policy); 2x = the split-policy
# integration configuration (TUROK_FAR_SPLIT=1 + a drawdist-2 cfg), same as the integration gate.
#
#   tools/grouprej_census.sh /tmp/kilo/out_q08/turok
#   WARPS="0 4002" FAKES=7 FRAMES=300 tools/grouprej_census.sh BIN
set -u
BIN="${1:-/tmp/kilo/out_q08/turok}"
[ -x "$BIN" ] || { echo "grouprej_census: binary not executable: $BIN" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
FAKES="${FAKES:-7 12}"
FRAMES="${FRAMES:-600}"
DD1CFG="${DD1CFG:-/tmp/kilo/out_far/dd1.cfg}"
DD2CFG="${DD2CFG:-/tmp/kilo/out_far/dd2.cfg}"

printf '%-6s %-5s %-3s %-7s %-7s %-9s %-6s %-14s %-10s %-7s %-15s %s\n' \
       warp fake dd frames groups rejected rej% tests_avoided tests_run avoid% avoided/frame reject-cause

for w in $WARPS; do
  for f in $FAKES; do
    for dd in 1 2; do
      if [ "$dd" = "2" ]; then CFGENV=(TUROK_FAR_SPLIT=1 TUROK_CFG="$DD2CFG"); else CFGENV=(TUROK_CFG="$DD1CFG"); fi
      out=$(env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
            TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 \
            TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_MAX_FRAMES="$FRAMES" \
            TUROK_GROUPREJ_STATS=1 "${CFGENV[@]}" \
            timeout 300 "$BIN" 2>&1 >/dev/null)
      cen=$(printf '%s\n' "$out" | grep '^grouprej census:' | tail -1)
      last=$(printf '%s\n' "$out" | grep '^\[grouprej\] frame ' | tail -1 | awk '{print $3}')
      [ -n "$cen" ] || { printf '%-6s %-5s %-3s NO CENSUS LINE\n' "$w" "$f" "$dd"; continue; }
      gv() { printf '%s' "$cen" | sed -n "s/.*$1=\([0-9]*\).*/\1/p"; }
      GR_SECT=$(gv sections); GR_NOB=$(gv nobound); GR_KEPT=$(gv kept); GR_REJ=$(gv rejected)
      GR_AVOID=$(gv tests_avoided); GR_RUN=$(gv tests_run); GR_BLD=$(gv builds); GR_HIT=$(gv hits)
      GR_RECT=$(gv rejRect); GR_X=$(gv rejXOnly); GR_YD=$(gv yDegenerate)
      GR_EMPTY=$(gv empty); GR_BG=$(gv bandGrids); GR_BS=$(gv bandStatics)
      GR_BR=$(gv bandRejected); GR_BA=$(gv bandAvoided)
      GR_TOT=$(( ${GR_SECT:-0} + ${GR_NOB:-0} ))
      awk -v w="$w" -v f="$f" -v dd="$dd" -v nf="${last:-0}" -v tot="$GR_TOT" -v nob="${GR_NOB:-0}" \
          -v rej="${GR_REJ:-0}" -v av="${GR_AVOID:-0}" -v run="${GR_RUN:-0}" -v bld="${GR_BLD:-0}" \
          -v hit="${GR_HIT:-0}" -v rect="${GR_RECT:-0}" -v xonly="${GR_X:-0}" -v yd="${GR_YD:-0}" \
          -v empty="${GR_EMPTY:-0}" -v bg="${GR_BG:-0}" -v bs="${GR_BS:-0}" \
          -v br="${GR_BR:-0}" -v ba="${GR_BA:-0}" 'BEGIN {
        rp = tot ? 100.0*rej/tot : 0; ap = (av+run) ? 100.0*av/(av+run) : 0;
        pf = nf ? av/nf : 0;
        bpf = bg ? 100.0*br/bg : 0; bap = nf ? ba/nf : 0;
        printf "%-6s %-5s %-3s %-7s %-7s %-9s %-6.1f %-14s %-10s %-7.1f %-15.2f empty=%d rect=%d x-only=%d ydegen=%d builds=%d band=%dgrids/%dstatics/%drej/%davoided(%.1f%%,%.0f/f)\n",
               w, f, dd, nf+1, tot, rej, rp, av, run, ap, pf, empty, rect, xonly, yd, bld, bg, bs, br, ba, bpf, bap }'
    done
  done
done
