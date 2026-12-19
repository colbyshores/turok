#!/bin/sh
# setup.sh - the prerequisite check (tools/setup.py) for a shell that may not have python3 yet.
#   tools/setup.sh [--for pc|3ds|release|all] [--get-cia-tools] [--fix-rom FILE]
# Everything else is in tools/setup.py (--help).
cd "$(dirname "$0")/.." || exit 1
if ! command -v python3 >/dev/null 2>&1; then
	echo "python3 is missing. Install it first:"
	echo "  Debian/Ubuntu/WSL: sudo apt install python3"
	echo "  Fedora:            sudo dnf install python3"
	echo "  Arch:              sudo pacman -S python"
	echo "  macOS:             brew install python"
	exit 1
fi
exec python3 tools/setup.py "$@"
