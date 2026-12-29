#!/bin/bash
# Regenerates the schematic, runs the electrical check and exports PDF and PNG.
set -e
cd "$(dirname "$0")"
python3 generate_schematic.py
kicad-cli sch erc --severity-all -o logger/erc.rpt logger/logger.kicad_sch || true
kicad-cli sch export netlist -o logger/logger.net logger/logger.kicad_sch >/dev/null
kicad-cli sch export pdf -o logger/logger_schematic.pdf logger/logger.kicad_sch >/dev/null
pdftoppm -r 200 -png -singlefile logger/logger_schematic.pdf logger/logger_schematic
