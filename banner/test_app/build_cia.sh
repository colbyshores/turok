#!/usr/bin/env bash
# Build a hello-world test CIA that carries a banner, for testing on hardware without replacing the
# Turok install (UniqueIds 0xf7055.. are banner test titles; Turok itself is 0xf7053, the probe 0xf7054).
#   banner/test_app/build_cia.sh <banner.bnr> <unique-id-hex> "<HOME name>" <out.cia>
set -euo pipefail
cd "$(dirname "$0")"
BNR=$(realpath "$1"); UID_HEX=$2; NAME=$3; OUT=$(realpath -m "$4")
REPO=$(cd ../.. && pwd)
BT=$REPO/tools/3ds-cia/bannertool
MR=$REPO/tools/3ds-cia/makerom
W=build_cia; mkdir -p $W romfs; touch romfs/.keep
[ -f icon.png ] || convert "$REPO/turok.jpg" -resize 48x48^ -gravity center -extent 48x48 icon.png   # user-supplied art, not tracked
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM nice -n 19 make -j8 >/dev/null
sed "s/^  UniqueId                : .*/  UniqueId                : $UID_HEX/" banner_test.rsf > $W/banner_test.rsf
$BT makesmdh -s "$NAME" -l "Turok animated HOME banner test" -p "TurokPort" -i icon.png \
	-f "visible,allow3d,recordusage,extendedbanner" -o $W/banner_test.smdh >/dev/null
python3 - "$W/banner_test.smdh" <<'PY'
import sys; d = open(sys.argv[1], 'rb').read()
assert d[0x2028] & 0x20, "extendedbanner flag (0x20 at 0x2028) missing"
print("smdh flags byte 0x2028 = 0x%02x (extendedbanner set)" % d[0x2028])
PY
$MR -f cia -o "$OUT" -rsf $W/banner_test.rsf -target t -exefslogo -elf test_app.elf \
	-icon $W/banner_test.smdh -banner "$BNR" -DAPP_ROMFS="$PWD/romfs"
ls -la "$OUT"; sha1sum "$OUT"
