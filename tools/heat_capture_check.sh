#!/usr/bin/env bash
# heat_capture_check.sh NEW -- the heat warp's output, bounded against effect-off in fixed poses (PC, EGL).
#
# The class it guards: an effect's output not bounded/validated against the picture without it, in poses other
# than the ones it was tuned on. Found by the graphics-all ablation (warp 3490, frame 620): the heat draws
# rewrote the framebuffer's ALPHA over 95 % of the frame (a SRC_ALPHA blend runs on the alpha pipe too), so the
# RGBA capture composited as a grey, smeared fog with a sheet seam drawn across the sky, while the RGB was a
# 6 % shimmer. Per pose and tier (fx_heat 1/2/3, every other effect off, golden timing TUROK_FPS=0 TICK=0):
#   alpha   the alpha channel equals effect-off's exactly (a distortion overlay never writes alpha)
#   pixels  RGB pixels changed by more than 8 / 255: <= BUDGET_PCT of the frame
#   luma    |luma change| vs off: frame mean <= 3.0, 99.9th percentile <= 80 (a smear or a seam raises both)
#   (a block-matched shift p95/max is reported for the record: a noise-gated blend of displaced and undisplaced
#   picture is not a pure shift, so it is not asserted)
#   visible on the poses that carry a minimum (MIN column): RGB pixels changed by more than 8 >= MIN % at every tier.
#   The second class: an effect that passes every "does no harm" bound while showing nothing (the first torch warp:
#   ~13 patches drawn at 2766, 0.06 % of the frame moved, "no measurable change"). A pose with a minimum can never
#   pass as invisible again.
# Poses: 3490 frame 620 at 960x720 (the ablation pose), 3490 / 7465 (yaw 3.14) / 2766 (pillar torches) / 8032
# frame 130 at 400x240; the low torches: a pedestal torch in front of the wall at 3996 (dev keys qa_pos*) and the
# wall fire niche at 3995; the energy shots: the pulse rifle fired at 2000 seen from the side (dev key qa_weapon +
# TUROK_FAKEINPUT=6 + TUROK_QA_YAW), frame 33, a bolt in flight (no other heat source on screen).
set -u
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
NEW="${1:-}"
[ -x "$NEW" ] || { echo "usage: $0 <egl binary>"; echo "heatcap: FAIL (no binary)"; exit 2; }
OUT="${OUT:-$(mktemp -d /tmp/heatcap.XXXXXX)}"
mkdir -p "$OUT"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"; CARTDATA="$ROOT/src/PR/cartdata.dat"
BUDGET_PCT="${BUDGET_PCT:-8}"; MAX_PX="${MAX_PX:-6}"
shot() {  # shot <tag> <warp> <frame> <w> <h> <tier> [VAR=value ... | dev:key=value ...]
	# the capture cfg: the golden one, every effect off but fx_heat <tier>; dev:key=value lines go to its
	# turok.dev.cfg twin (the capture poses: qa_pos, qa_weapon; config.c)
	local tag=$1 w=$2 f=$3 ww=$4 hh=$5 t=$6 a; shift 6
	local envs=()
	grep -v '^fx_\|^hdtex' docs/gbi-free/golden/capture.cfg > "$OUT/$tag.cfg"
	printf 'hdtex 0\nfx_water 0\nfx_glow 0\nfx_rays 0\nfx_shadows 0\nfx_heat %s\n' "$t" >> "$OUT/$tag.cfg"
	: > "$OUT/$tag.dev.cfg"
	for a in "$@"; do
		case "$a" in dev:*) a=${a#dev:}; printf '%s %s\n' "${a%%=*}" "${a#*=}" >> "$OUT/$tag.dev.cfg" ;; *) envs+=("$a") ;; esac
	done
	env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" TUROK_CFG="$OUT/$tag.cfg" TUROK_FPS=0 TUROK_TICK_FPS=0 \
		TUROK_PAK="$OUT/$tag.pak" TUROK_MAX_FRAMES=$((f + 5)) TUROK_CAPTURE_FRAME="$f" TUROK_CAPTURE_PATH="$OUT/$tag.png" \
		TUROK_WIN_W="$ww" TUROK_WIN_H="$hh" TUROK_WARP="$w" ${envs[@]+"${envs[@]}"} timeout 300 "$NEW" > /dev/null 2>&1
	[ -s "$OUT/$tag.png" ] || echo "missing capture $tag"
}
POSES='
abl3490 3490 620 960 720 -
s1_3490 3490 130 400 240 -
s2_7465 7465 130 400 240 - TUROK_QA_YAW=3.14
s4_2766 2766 130 400 240 -
s5_8032 8032 130 400 240 -
lt3996 3996 130 400 240 0.15 dev:qa_pos=1 dev:qa_pos_x=-3254 dev:qa_pos_z=-6600 dev:qa_pos_yaw=-1.57
lt3995 3995 130 400 240 0.08
ls2000 2000 33 400 240 0.10 dev:qa_weapon=105 TUROK_FAKEINPUT=6 TUROK_QA_YAW=0.45
'
while read -r name warp frame ww hh min extra; do
	[ -n "$name" ] || continue
	for t in 0 1 2 3; do shot "${name}_t$t" "$warp" "$frame" "$ww" "$hh" "$t" $extra; done
done <<< "$POSES"
printf '%s\n' "$POSES" | awk 'NF { print $1, $6 }' > "$OUT/poses.txt"
exec python3 -I - "$OUT" "$BUDGET_PCT" "$MAX_PX" <<'PYEOF'
import sys, numpy as np
from PIL import Image
out, budget, maxpx = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
def disp(a, b, scale):
    """block-matched shift of the textured 8x8 blocks that changed (mean |diff| >= 2), search 8 px; returns
    (p95, max) in pixels of the 400-wide panel. The high tier's warm grade can make a block match a far
    neighbour, so the bound is on the 95th percentile; the max is reported."""
    a = a.mean(2); b = b.mean(2); H, W = a.shape; B = 8; R = int(round(8 * scale)); out = []
    for y in range(R, H - B - R, B * 2):
        for x in range(R, W - B - R, B * 2):
            blk = b[y:y+B, x:x+B]
            if blk.std() < 6: continue
            best = (np.abs(blk - a[y:y+B, x:x+B]).mean(), 0, 0)
            if best[0] < 2.0: continue
            for dy in range(-R, R + 1):
                for dx in range(-R, R + 1):
                    sc = np.abs(blk - a[y+dy:y+dy+B, x+dx:x+dx+B]).mean()
                    if sc < best[0] - 0.01: best = (sc, dx, dy)
            out.append((best[1] ** 2 + best[2] ** 2) ** 0.5 / scale)
    if not out: return 0.0, 0.0
    return float(np.percentile(out, 95)), float(max(out))
LUMA_MEAN, LUMA_P999 = 3.0, 80.0   # luma 0..255; tier 3 warm grade lifts the hottest pose mean to ~1.8, a grey wash moves it by tens
bad = 0
poses = [l.split() for l in open("%s/poses.txt" % out) if l.strip()]
for name, mn in poses:
    minpct = None if mn == "-" else float(mn)
    off = np.asarray(Image.open("%s/%s_t0.png" % (out, name)).convert("RGBA")).astype(int)
    scale = off.shape[1] / 400.0
    for t in (1, 2, 3):
        on = np.asarray(Image.open("%s/%s_t%d.png" % (out, name, t)).convert("RGBA")).astype(int)
        alpha = int((on[..., 3] != off[..., 3]).sum())
        pct = float((np.abs(on[..., :3] - off[..., :3]).max(2) > 8).mean() * 100)
        p95, mx = disp(off[..., :3].astype(float), on[..., :3].astype(float), scale)
        lum = np.abs((on[..., :3] - off[..., :3]) @ np.array([0.299, 0.587, 0.114]))
        mean_l, p999 = float(lum.mean()), float(np.percentile(lum, 99.9))
        ok = alpha == 0 and pct <= budget and mean_l <= LUMA_MEAN and p999 <= LUMA_P999
        vis = "" if minpct is None else "  visible >= %g %%: %s" % (minpct, "yes" if pct >= minpct else "NO")
        if minpct is not None and pct < minpct: ok = False
        bad += not ok
        print("%-8s tier %d  alpha px %6d  rgb changed %5.2f %% (<= %g)  luma mean %4.2f (<= %g) p99.9 %5.1f (<= %g)"
              "  [shift p95 %4.1f max %4.1f px]%s  %s" % (name, t, alpha, pct, budget, mean_l, LUMA_MEAN, p999, LUMA_P999,
                                                         p95, mx, vis, "ok" if ok else "FAIL"))
print("heatcap: " + ("FAIL (%d)" % bad if bad else "PASS"))
sys.exit(1 if bad else 0)
PYEOF
