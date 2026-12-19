#!/usr/bin/env bash
# fetch_iddqd.sh - find and verify the iDDQD HD texture pack (third-party art, never part of this repo).
#
#   tools/hd/fetch_iddqd.sh                 find the pack, verify it, print where it is
#   tools/hd/fetch_iddqd.sh --print-path    the same, with only the verified path on stdout (for scripts)
#   tools/hd/fetch_iddqd.sh --import FILE   verify FILE and copy it into the cache (~/.cache/turok_hd/iddqd.zip)
#   tools/hd/fetch_iddqd.sh --open          open the pack's ModDB page in your browser, then exit
#
# The pack is the iDDQD Turok texture pack on ModDB:
#   https://www.moddb.com/mods/iddqd-textures/addons/iddqd
# It is NOT downloaded by this script. ModDB's robots.txt disallows automated clients on its download paths
# (/downloads/start/ and /downloads/mirror/) and the site puts a browser check in front of its pages, so a
# scripted download would mean working around both. You download it once in a browser; this script finds it.
#
# Where it looks, in order (the first file that exists is the one checked):
#   $TUROK_HD_SRC                       an explicit path
#   $TUROK_HD_CACHE/iddqd.zip           default ~/.cache/turok_hd/iddqd.zip (where --import puts it)
#   <repo>/iddqd.zip                    the checkout's root (git-ignored)
#   $XDG_DOWNLOAD_DIR/iddqd.zip, ~/Downloads/iddqd.zip
#
# The file must be the release the texture map (tools/hd/hd_map.tsv) was made from: SHA-256 below. A different
# file is refused, because the map pairs the pack's file names with the cart's textures and a re-cut pack would
# put the wrong picture on a wall. TUROK_HD_ALLOW_UNVERIFIED=1 accepts it anyway (at your own risk).
#
# Exit status: 0 found and verified (or accepted), 2 not found, 3 found but the hash does not match.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

# The release the map was built from (ModDB file "iddqd.zip", 396,483,603 bytes, holds iddqd.kpf).
EXPECT_SHA256=dbecc1d65df9927ac1453504ea1449da1cbb00f85109e318f1f26c9227d949fb
EXPECT_SIZE=396483603
PAGE=https://www.moddb.com/mods/iddqd-textures/addons/iddqd
CACHE="${TUROK_HD_CACHE:-$HOME/.cache/turok_hd}"

MODE=find IMPORT=""
while [ $# -gt 0 ]; do
	case "$1" in
	--print-path) MODE=path; shift ;;
	--import) IMPORT=${2:?--import needs a file}; MODE=import; shift 2 ;;
	--open) MODE=open; shift ;;
	-h|--help) sed -n '2,/^set -u/p' "$0" | sed -e '/^set -u/d' -e 's/^# \{0,1\}//'; exit 0 ;;
	*) echo "fetch_iddqd: unknown option $1 (--help)" >&2; exit 64 ;;
	esac
done

say() { echo "[iddqd] $*" >&2; }

sha256_of() {
	if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1
	else shasum -a 256 "$1" | cut -d' ' -f1; fi
}
size_of() { wc -c < "$1" | tr -d ' '; }

# Hashing 396 MB takes a few seconds; remember a verified file by path + size + mtime so a rebuild does not redo it.
stamp_key() { printf '%s|%s|%s' "$1" "$(size_of "$1")" "$(date -r "$1" +%s 2>/dev/null || echo 0)"; }
STAMP="$CACHE/verified.list"

# verify FILE -> 0 good, 3 wrong file
verify() {
	local f=$1 key sz sum
	key=$(stamp_key "$f")
	if [ -f "$STAMP" ] && grep -qxF "$key" "$STAMP" 2>/dev/null; then return 0; fi
	sz=$(size_of "$f")
	if [ "$sz" != "$EXPECT_SIZE" ]; then
		say "$f is $sz bytes, expected $EXPECT_SIZE"
	else
		say "checking SHA-256 of $f ..."
		sum=$(sha256_of "$f")
		if [ "$sum" = "$EXPECT_SHA256" ]; then
			mkdir -p "$CACHE" 2>/dev/null && echo "$key" >> "$STAMP" 2>/dev/null
			return 0
		fi
		say "$f has SHA-256 $sum"
		say "expected            $EXPECT_SHA256"
	fi
	if [ "${TUROK_HD_ALLOW_UNVERIFIED:-0}" = 1 ]; then
		say "TUROK_HD_ALLOW_UNVERIFIED=1: using it anyway (textures may be mis-mapped)"
		return 0
	fi
	say "this is not the iDDQD release the texture map was made from; refusing it"
	say "(get the current file from $PAGE, or set TUROK_HD_ALLOW_UNVERIFIED=1 to try it anyway)"
	return 3
}

manual() {
	cat >&2 <<EOF
[iddqd] The iDDQD HD texture pack was not found. It is optional: without it you get the N64 textures.
[iddqd] It cannot be downloaded by a script (ModDB's robots.txt disallows its download paths for automated
[iddqd] clients and the site shows a browser check). To add it, once:
[iddqd]   1. Open $PAGE
[iddqd]      (or run: tools/hd/fetch_iddqd.sh --open)
[iddqd]   2. Click the "Download now" button. The next page starts the download by itself (if it does not,
[iddqd]      click the mirror link it shows). Your browser saves iddqd.zip (about 396 MB). Do not unzip it.
[iddqd]   3. Either leave it at ~/Downloads/iddqd.zip, or put it in the checkout root as ./iddqd.zip, or run
[iddqd]        tools/hd/fetch_iddqd.sh --import /path/to/iddqd.zip
[iddqd]      to copy it into $CACHE/iddqd.zip, or point TUROK_HD_SRC=/path/to/iddqd.zip at it.
[iddqd]   4. Build again. The build finds it, checks its SHA-256 and makes hd_textures.pak.
EOF
}

case "$MODE" in
open)
	say "opening $PAGE"
	if command -v xdg-open >/dev/null 2>&1; then xdg-open "$PAGE" >/dev/null 2>&1 &
	elif command -v open >/dev/null 2>&1; then open "$PAGE"
	elif command -v wslview >/dev/null 2>&1; then wslview "$PAGE"
	else say "no browser opener found; open the URL above by hand"; fi
	exit 0 ;;
import)
	[ -f "$IMPORT" ] || { say "$IMPORT not found"; exit 2; }
	verify "$IMPORT" || exit 3
	mkdir -p "$CACHE"
	if [ "$(cd "$(dirname "$IMPORT")" && pwd)/$(basename "$IMPORT")" != "$CACHE/iddqd.zip" ]; then
		cp -f "$IMPORT" "$CACHE/iddqd.zip.part" && mv -f "$CACHE/iddqd.zip.part" "$CACHE/iddqd.zip" \
			|| { say "copy to $CACHE failed"; exit 1; }
	fi
	verify "$CACHE/iddqd.zip" || exit 3
	say "imported: $CACHE/iddqd.zip"
	echo "$CACHE/iddqd.zip"
	exit 0 ;;
esac

# An unpacked pack (iddqd.kpf or a directory of textures/) is accepted as given: there is no release hash for it.
if [ -n "${TUROK_HD_SRC:-}" ] && { [ -d "$TUROK_HD_SRC" ] || [ "${TUROK_HD_SRC##*.}" = kpf ]; } && [ -e "$TUROK_HD_SRC" ]; then
	say "TUROK_HD_SRC=$TUROK_HD_SRC is an unpacked pack: used as given, not hash-checked"
	echo "$TUROK_HD_SRC"
	exit 0
fi
DL="${XDG_DOWNLOAD_DIR:-$HOME/Downloads}"
for c in "${TUROK_HD_SRC:-}" "$CACHE/iddqd.zip" "$ROOT/iddqd.zip" "$DL/iddqd.zip" "$HOME/Downloads/iddqd.zip"; do
	[ -n "$c" ] && [ -f "$c" ] || continue
	if verify "$c"; then
		[ "$MODE" = path ] || say "found and verified: $c"
		echo "$c"
		exit 0
	fi
	exit 3
done
if [ -n "${TUROK_HD_SRC:-}" ]; then say "TUROK_HD_SRC=$TUROK_HD_SRC does not exist"; fi
manual
exit 2
