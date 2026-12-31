#!/usr/bin/env bash
# Build and flash the logger over USB.
#   scripts/flash.sh /dev/serial/by-id/<board>     build, flash, show the console
#   scripts/flash.sh                               build only, and list the boards
set -euo pipefail
cd "$(dirname "$0")/.."
command -v idf.py >/dev/null || . "${IDF_PATH:-$HOME/esp/esp-idf}/export.sh" >/dev/null
idf.py build
port=${1:-}
if [ -z "$port" ]; then
    echo; echo "Not flashed. Boards:"; ls -d /dev/serial/by-id/* 2>/dev/null || echo "  none"
    exit 0
fi
case $port in
    /dev/serial/by-id/*) ;;
    *) echo "Use a /dev/serial/by-id/ path: ttyACMx and ttyUSBx numbers change" >&2; exit 1 ;;
esac
[ -e "$port" ] || { echo "$port not found" >&2; exit 1; }
idf.py -p "$port" flash monitor
