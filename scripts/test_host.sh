#!/usr/bin/env bash
# Tests of the logic without hardware, on the PC
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
gcc -std=gnu17 -g -O1 -Wall -Wextra -fsanitize=address,undefined tests/host/test_core.c main/core/*.c -lm -o "$out/t"
"$out/t"
gcc -std=gnu17 -Wall tests/host/make_file.c main/core/*.c -lm -o "$out/m"
"$out/m" "$out/d.bin" "$out/d.csv"
echo '{"calibration":{"thrust_zero":1000.25,"thrust_scale":3.654e-4,"pressure_zero":805306,"pressure_scale":4.967e-5},"time_zero":{"ms":123.456,"source":"IGN"}}' > "$out/j"
if command -v node >/dev/null; then node tests/host/test_page.js "$out/d.bin" "$out/d.csv" "$out/j"; else echo "node not found: page not tested"; fi

# The real logic.c, store.c and settings.c with simulated hardware
J=${IDF_PATH:-$HOME/esp/esp-idf}/components/json/cJSON
if [ -f "$J/cJSON.c" ]; then
    F="-std=gnu17 -g -O1 -w -Itests/host/sim/include -I$J -Imain"
    for f in main/logic.c main/store.c main/settings.c tests/host/sim/sim.c main/core/*.c "$J/cJSON.c"; do gcc $F -include stdbool.h -c "$f" -o "$out/$(basename "$f").o"; done
    gcc "$out"/*.o -lm -o "$out/sim"
    r=0
    for n in 1 2 3 4 5 6 7 8 9 10 11 12; do
        d="$out/w$n"; [ $n = 7 ] && d="$out/w6"
        timeout 120 "$out/sim" $n "$d" ${VERBOSE:-} || r=1
        [ $n = 6 ] || rm -rf "$d"
    done
    exit $r
else echo "ESP-IDF not found: simulation skipped"; fi
